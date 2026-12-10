#!/usr/bin/python3
"""Bounded ROS startup/ON/OFF checks on the explicitly selected testing board."""
import json
import math
import os
from pathlib import Path
import signal
import subprocess
import time
import yaml
import rclpy
from rclpy.qos import QoSProfile, ReliabilityPolicy
from rcl_interfaces.srv import GetParameters
from std_msgs.msg import Header, Int8
from vision_msgs.msg import Detection2D

root = Path('/home/firefly/codex-intrinsics-20261210')
models = Path('/home/firefly/yab26/models')
base = yaml.safe_load((root/'drone_tracker/share/drone_tracker/parameters/rk3576_ar0234_camera_params.yaml').read_text())
params = base['drone_tracker_node']['ros__parameters'] if 'drone_tracker_node' in base else next(iter(base.values()))['ros__parameters']
params.update(video_source='/dev/video0', need_save=False, visualized_result=False)
params['osd']['enabled'] = False
params['recording']['enabled'] = False
params['mv_camera'].update(sensor_model='ar0234', capture_mode='continuous', trigger_rate_hz=0.0,
    media_device='/dev/media0', sensor_entity='m00_b_mvcam 4-003b', width_px=1920, height_px=1200,
    output_width_px=0, output_height_px=0, fps=60, pixel_size_um=3.0, focal_length_mm=4.0)
params['tracker'].update(yolo_engine=str(models/'balloon_best_zoo6_int8_fp16_cls.rknn'),
    nano_template_backbone=str(models/'template_backbone.rknn'), nano_search_backbone=str(models/'search_backbone.rknn'),
    nano_head=str(models/'head.rknn'))
scenarios = [('camera-lens4',4.0,None),('camera-lens8',8.0,None),('camera-partial',4.0,900.0),
             ('video-derived',4.0,None)]
rclpy.init()
node = rclpy.create_node('intrinsics_acceptance_controller')
trigger = node.create_publisher(Header, '/fpv/tracker_trigger', QoSProfile(depth=1,reliability=ReliabilityPolicy.BEST_EFFORT))
state=[]; boxes=[]
node.create_subscription(Int8,'/fpv/tracker_state',lambda m: state.append(m.data),10)
node.create_subscription(Detection2D,'/fpv/target_bbox',lambda m: boxes.append(m.header.stamp.sec),10)
client=node.create_client(GetParameters,'/drone_tracker_node/get_parameters')
results=[]
try:
 for name,lens,override in scenarios:
    state.clear(); boxes.clear()
    current=json.loads(json.dumps(params))
    current['mv_camera']['focal_length_mm']=lens
    if override is not None: current['camera']={'fx':override}
    else: current.pop('camera',None)
    if name=='video-derived': current['video_source']=str(root/'input.mov')
    config=root/(name+'.yaml'); config.write_text(yaml.safe_dump({'drone_tracker_node':{'ros__parameters':current}}))
    log=root/(name+'.log')
    started=time.monotonic()
    with log.open('w') as output:
      process=subprocess.Popen([str(root/'drone_tracker/lib/drone_tracker/drone_tracker_node'),
          '--ros-args','--params-file',str(config)],stdout=output,stderr=subprocess.STDOUT)
      try:
        deadline=time.monotonic()+25
        while time.monotonic()<deadline:
          if process.poll() is not None: raise RuntimeError(f'{name}: node exited {process.returncode} during startup')
          if client.service_is_ready():
            request=GetParameters.Request(); request.names=['mv_camera.focal_length_mm']
            future=client.call_async(request)
            rclpy.spin_until_future_complete(node,future,timeout_sec=1)
            if future.done() and future.result() is not None: break
          rclpy.spin_once(node,timeout_sec=.1)
        else: raise RuntimeError(f'{name}: ROS startup deadline')
        # ON is best effort; repeat until the first source output confirms admission.
        deadline=time.monotonic()+12
        while time.monotonic()<deadline and not boxes:
          message=Header(); message.frame_id='ON'; message.stamp=node.get_clock().now().to_msg(); trigger.publish(message)
          rclpy.spin_once(node,timeout_sec=.2)
          if process.poll() is not None: raise RuntimeError(f'{name}: node exited during ON')
        if not boxes: raise RuntimeError(f'{name}: no bbox publication after ON')
        until=time.monotonic()+1
        while time.monotonic()<until: rclpy.spin_once(node,timeout_sec=.1)
        message=Header(); message.frame_id='OFF'; message.stamp=node.get_clock().now().to_msg(); trigger.publish(message)
        until=time.monotonic()+1
        while time.monotonic()<until: rclpy.spin_once(node,timeout_sec=.1)
      finally:
        if process.poll() is None: process.send_signal(signal.SIGINT)
        try: exit_code=process.wait(timeout=12)
        except subprocess.TimeoutExpired:
          process.kill(); process.wait(); raise RuntimeError(f'{name}: shutdown exceeded deadline')
    if exit_code!=0: raise RuntimeError(f'{name}: node exit {exit_code}')
    text=log.read_text()
    import re
    match=re.search(r'Camera Intrinsics: fx=([^ ]+) \(([^)]+)\), fy=([^ ]+) \(([^)]+)\), cx=([^,]+), cy=([^\n]+)',text)
    if not match: raise RuntimeError(f'{name}: effective camera log missing')
    values=[float(match.group(i)) for i in (1,3,5,6)]
    width,height=(100,80) if name=='video-derived' else (1920,1200)
    expected=[override if override is not None else lens*1000/3*width/1920,lens*1000/3*height/1200,width/2,height/2]
    if not all(math.isclose(a,b,rel_tol=1e-12,abs_tol=1e-12) for a,b in zip(values,expected)):
      raise RuntimeError(f'{name}: {values} != {expected}')
    results.append(dict(scenario=name,exit=exit_code,duration_seconds=time.monotonic()-started,
        bbox_messages=len(boxes),states=state,intrinsics=values,fx_source=match.group(2),fy_source=match.group(4)))
    (root/'results.json').write_text(json.dumps(results,indent=2)+'\n')
    print(json.dumps(results[-1]),flush=True)
finally:
 node.destroy_node();rclpy.shutdown()
