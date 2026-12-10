# rk3576-ros-camera 规格

## Purpose

使 RK3576 正式 ROS 节点能够通过原有 ON/OFF 消息控制真实相机，并在周期软件触发或连续采集下运行既有检测跟踪算法。明确参数、图像时间、线程收尾及实机证据边界，使接入稳定性与模型识别质量分别可验证。

## Requirements

### Requirement: 相机入口和配置显式且固定

The production node SHALL accept camera shorthand consisting of `video` followed by one or more decimal digits, and absolute `/dev` paths. It SHALL verify actual device capabilities. `rk3576_camera.launch.py` SHALL accept `params_file` and explicit `video_source`, and override only the input path. Camera configuration SHALL identify the sensor model, media device, sensor entity, dimensions, device frame rate, and `capture_mode`. `mv_camera.sensor_model` SHALL accept `ar0234` or `sc233hgs`, with `ar0234` as the default when omitted. Capture mode SHALL be `continuous` or `software_trigger`. Software triggering SHALL require a finite `trigger_rate_hz` between 1 and device fps; continuous mode SHALL require zero. SC233HGS software triggering SHALL fail during initialization with a clear unsupported-mode error. Camera fields SHALL use the `mv_camera` prefix and retain `sensor_model`, `media_device`, `sensor_entity`, and `buffer_count` names.

Camera input SHALL require `use_history_timestamp=false` and `use_sim_time=false`. `need_save` SHALL control only ROS message recording and MUST NOT cause camera initialization to fail merely because it is true. Model paths SHALL retain the existing four-file role rules. Camera geometry SHALL follow `camera-intrinsics`: each omitted `camera.fx/fy` SHALL be derived from physical inputs, valid explicit focal overrides SHALL remain in delivered-image pixels, and the center SHALL be calculated from the delivered resolution. An intrinsic is a camera geometry value used to convert image pixels into camera directions. The node SHALL reject legacy ROS `camera.cx/cy` inputs with migration guidance. Runtime changes to input, mode, rates, intrinsics, models, algorithms, clocks, recording, or sensor model SHALL fail explicitly.

Original-camera recording SHALL use independent `recording.*` startup parameters and follow `rk3576-camera-recording`. Only SC233HGS camera input SHALL actually enable the recording requested by `recording.enabled=true`. An AR0234 or video input requesting it SHALL complete node initialization and explicitly report unsupported recording after ON. Invalid SC233HGS recording-only configuration SHALL complete node initialization and report recording failure for that round after ON. Runtime `recording.*` changes SHALL fail. Disabled recording SHALL preserve capture configuration and mode without creating recording processes or video files. Continuous preview means RK3576 production camera input with `osd.enabled=true`; it SHALL capture and display after successful initialization while tracking and recording wait for ON. With `osd.enabled=false`, capture SHALL retain the original ON/OFF lifecycle. Original-camera recording MUST NOT implicitly enable a ROS bag, which is a recording of ROS messages.

#### Scenario: 合法软件模式
- **WHEN** AR0234 uses 1920 by 1200 input, device fps 60, software triggering at 20 Hz, valid models, and resolvable intrinsics
- **THEN** with `osd.enabled=false`, initialization waits for ON without capturing and does not treat trigger rate as device fps

#### Scenario: 多位设备号
- **WHEN** `video_source=video10` or `/dev/video10` satisfies the other camera requirements
- **THEN** the node treats it as a camera device rather than a video file

#### Scenario: 标定前使用模拟内参
- **WHEN** 1920 by 1200 input supplies user-confirmed simulated `fx=fy=1000.0` and omits center inputs
- **THEN** integration testing is permitted with calculated center `(960,600)`, and evidence identifies the simulated source without claiming measured calibration or rotation accuracy
- **THEN** applying measured focal calibration requires replacing the overrides and restarting

#### Scenario: 记录请求
- **WHEN** camera input requests `need_save=true`
- **THEN** initialization succeeds and ON attempts ROS bag recording; continuous preview can display earlier and this request does not enable original-camera recording

#### Scenario: 运行期改频率
- **WHEN** an initialized node receives an update to `mv_camera.trigger_rate_hz`
- **THEN** it rejects the update and explains that restart is required

#### Scenario: 合法 SC233HGS 连续配置
- **WHEN** SC233HGS uses continuous capture, zero trigger rate, valid models, and resolvable intrinsics
- **THEN** tracking waits for ON; OSD-enabled preview starts automatically, other capture waits for ON, and no trigger command is sent or trigger-specific configuration required

#### Scenario: SC233HGS 配置软件触发被拒绝
- **WHEN** SC233HGS requests software triggering
- **THEN** initialization reports that the sensor does not support that mode without starting capture or silently switching to continuous mode

#### Scenario: 运行期改传感器型号
- **WHEN** an initialized node receives an update to `mv_camera.sensor_model`
- **THEN** it rejects the update and explains that restart is required

#### Scenario: 独立录像配置
- **WHEN** SC233HGS requests `need_save=true` and valid `recording.enabled=true`
- **THEN** initialization succeeds, continuous preview may display, and ON independently attempts the ROS bag and original-camera video sessions regardless of debug-image or OSD switches

#### Scenario: 运行中修改录像周期
- **WHEN** a running node receives a change to `recording.sync_interval_ms`
- **THEN** it rejects the change and explains that restart is required

#### Scenario: 其他输入启用新录像
- **WHEN** AR0234 or video input requests `recording.enabled=true`
- **THEN** initialization succeeds and ON explicitly reports independent video recording unavailable while `need_save` retains control of ROS bag recording

#### Scenario: Jetson 输入行为保留
- **WHEN** Jetson input requests `recording.enabled=true`
- **THEN** the existing Jetson rule rejects that configuration independently of the RK3576 recording split

#### Scenario: AR0234 持续预览
- **WHEN** valid AR0234 software capture has `osd.enabled=true` before ON
- **THEN** service startup captures at the configured period and displays preview without invoking tracking; OFF does not stop periodic sensor capture

#### Scenario: Physical focal values replace static examples
- **WHEN** native 1920 by 1200 camera input uses a 4 mm lens, 3 micrometer pixels, and omits focal overrides and center inputs
- **THEN** initialization resolves `fx=fy` near `1333.3333333333333` and center `(960,600)`
### Requirement: ON 和 OFF 控制完整运行轮次

非持续预览模式的 ON SHALL 启动整轮采集与跟踪，MUST NOT 解释为单次拍照命令。软件模式 SHALL 在采集就绪后开始周期触发。连续模式 SHALL 不发送触发命令。OFF SHALL 停止后续触发并结束本轮，重复 ON 不增加工作线程，空闲 OFF 安全。启动失败 SHALL 回滚已有资源。首帧超时 SHALL 遵守相机帧源契约。

非持续预览模式的新轮 SHALL 清空旧队列、统计和跟踪状态，建立新时间基准。模型 SHALL 跨轮复用。收尾 SHALL 清除旧检测请求和结果，并等待在途模型访问结束。相机不报告文件 EOF；普通设备失败后的下一次 ON SHALL 重新打开核验设备。

非持续预览模式 SC233HGS 每轮 SHALL 遵守 `rk3576-sc233hgs-camera-frame-source` 的有界启动预热。预热是交付图像前的时间递增观察期。预热观察帧 MUST NOT 提交算法，也 MUST NOT 产生对应的检测框或图像消息。预热阶段 SHALL 能响应 OFF，不等待预热期限结束。预热未稳定或致命元数据错误 SHALL 作为相机失败结束本轮，MUST NOT 伪装成算法 TargetLost。预热 SHALL 只增加内部诊断阶段，不改变四个 TrackerState 数值或既有六个业务话题的名称与类型。Jetson SHALL 保持原有行为。RK3576 AR0234、SC233HGS 与视频 SHALL 保持各自启停规则，新增观测时间按 `target-observations` 执行。

非持续预览模式启用录像时，每次 ON SHALL 尝试建立独立录像会话，从相机完成归还、停止及预热期限最终检查后的合格帧边界开始录制，包括没有目标的期间。OFF SHALL 停止录像接收并结束该会话，不继续采集。重复 ON MUST NOT 创建第二个录像会话。录像专属配置无效或不受支持、录像资源故障或运行故障 SHALL 只使该轮录像失败并报告，MUST NOT 阻止节点初始化或停止仍健康的采集、跟踪或 OSD。其他相机、模型及跟踪配置仍按原规则校验。相机/跟踪本身故障 SHALL 按原规则结束整轮。录像收尾 SHALL 有有限等待预算并与相机停止、模型等待分别报告；超时 MUST NOT 无限阻塞 ON/OFF。

非持续预览模式录像准备与相机预热 SHALL 使用独立起点和预算；录像准备耗时 MUST NOT 缩短开流后的预热期限。预热中 OFF 或失败 SHALL 按 `rk3576-camera-recording` 保存零帧取消或失败结果，不伪造视频。录像时间起点及基于视频输入的健康检查 SHALL 从合格帧边界建立，MUST NOT 把等待预热误报为编码或持久化停滞。

持续预览模式 ON SHALL 建立跟踪及显式启用的记录会话，MUST NOT 重开相机或重置流时间基准。OFF SHALL 先关闭任务与结果接收、清框并切无框预览，再安全收尾模型与记录。收尾 MUST NOT 阻塞预览或遥测。停止中 SHALL 仅保留最后期望 ON/OFF。SC233HGS SHALL 只在流启动时执行原预热，OFF MUST NOT 取消预热。相机故障 SHALL 非零退出，恢复不依赖 ON；跟踪故障 SHALL 结束本轮并保持健康预览。模型 SHALL 跨轮复用，旧访问结束前不得重置。


新轮在旧模型访问结束后 SHALL 清空观测时间守卫和 LOS 速度历史。普通与持续预览两种轮次 SHALL 使用相同的观测复位规则。重复 ON MUST NOT 清空正在运行轮次的观测状态。OFF SHALL 按 target-observations 发送一次显式失效通知，先拒绝旧帧正常输出，再安全封存记录；不能让该通知重开相机或等待推理、写盘。

#### Scenario: 首次启动失败后重试
- **WHEN** 非持续预览模式首次 ON 时设备不可用，设备恢复后再次 ON
- **THEN** 首轮无残留工作线程，第二轮重新打开设备并使用新轮状态

#### Scenario: 检测中停止再启动
- **WHEN** 旧轮 YOLO 尚在推理时收到 OFF，随后清理完成并再次 ON
- **THEN** 旧轮帧安全存活到访问结束，新轮不获取旧结果，模型无需重新加载

#### Scenario: 没有目标仍录制
- **WHEN** ON 后一直处于 Detecting，随后收到 OFF
- **THEN** 录像覆盖该轮预热后的合格采集期间，OFF 后停止接收，视频不包含检测框或 OSD

#### Scenario: 预热中 OFF
- **WHEN** 非持续预览 SC233HGS 已开流但尚未输出合格帧时收到 OFF
- **THEN** 及时停止并回收本轮，不发布观察帧对应的框或图像，不因没有首帧误报预热失败

#### Scenario: 预热失败后新轮
- **WHEN** 非持续预览一轮因时间重复未能在界限内稳定，清理后再次收到 ON
- **THEN** 新轮重新预热，旧轮无帧或失败状态不占用新轮时间基准，不自动发送 TargetLost

#### Scenario: 录像准备后相机预热失败
- **WHEN** 非持续预览录像资源已准备，相机随后因预热未稳定结束本轮
- **THEN** 保留相机失败原因与零帧录像结果，有限回收录像资源，不把失败归因于编码器没有输出

#### Scenario: 录像故障后下一轮重试
- **WHEN** 合法录像目录当前不可写，ON 启动相机，随后 OFF，权限恢复后再次 ON
- **THEN** 首轮报告录像失败但跟踪继续，第二轮在旧录像资源已回收时建立新会话，不混入旧轮帧

#### Scenario: 录像收尾超时
- **WHEN** OFF 后录像写盘不能在收尾预算内完成
- **THEN** 报告录像未正常完成，停止提交，隔离旧会话资源，不无限等待写盘，也不改变模型在途访问的安全等待规则

#### Scenario: 录像参数无效但跟踪可运行
- **WHEN** SC233HGS 配置 `recording.enabled=true`，但录像目录或码率无效，随后收到 ON
- **THEN** 节点已完成初始化；本轮明确报告录像失败，健康的相机、跟踪和 HDMI 显示继续运行

#### Scenario: 持续预览反复启停
- **WHEN** 相机持续预览中反复 ON/OFF
- **THEN** 相机只开流一次，视频时间递增，每次实际新轮重置跟踪且不混入旧结果，录像仍逐轮建立和结束

#### Scenario: 持续预览预热中 OFF
- **WHEN** 持续预览 SC233HGS 仍在合法预热且收到 OFF
- **THEN** 跟踪和记录关闭，流预热继续，观察帧不提交任何像素输出，之后合格帧用于预览

#### Scenario: 持续预览相机故障
- **WHEN** 未发送 ON 的服务开流失败，或运行预览时相机失败
- **THEN** 保存原因并安全非零退出，不等待下一次 ON 重开设备

#### Scenario: 两种轮次均清空观测历史
- **WHEN** 分别在 osd.enabled=false 与合法持续预览模式完成两轮 ON/OFF
- **THEN** 两模式的新轮首次 LOS 均从零角速度开始，旧轮时间守卫和消息不能进入新轮；持续模式仍只开流一次

### Requirement: 图像与预测消息保持原有语义

系统 SHALL 保留输入 /fpv/gimbal（sensor_msgs/msg/Imu）、/fpv/odom（nav_msgs/msg/Odometry）、/fpv/tracker_trigger（std_msgs/msg/Header）。系统 SHALL 保留输出 /fpv/target_bbox（vision_msgs/msg/Detection2D）、/fpv/tracker_image（sensor_msgs/msg/Image）、/fpv/tracker_state（std_msgs/msg/Int8）。系统 SHALL 增加 /fpv/target_los（geometry_msgs/msg/TwistStamped）输出和仅供记录的 /mavros/imu/data（sensor_msgs/msg/Imu）输入。QoS，即消息队列与可靠性设置，SHALL 按 target-observations 更新 gimbal、tracker_image 及新增端点；其他业务端点保持不变。

节点 SHALL 通过唯一帧源消费者取最新排队帧，保留其原尺寸像素与帧源时间。图像开启时 SHALL 发布独立 BGR8 图像，时间为原帧时间，绘图不修改共享灰度帧。框与 LOS SHALL 按 target-observations 采用同一参考时刻，默认采集时间。框 SHALL 保留浮点精度，检测有效时 frame_id 为 camera_frame，否则为空；无有效姿态时 SHALL 仅使 LOS 无效。未消费帧 SHALL 保持既有不发布结果行为。持续预览帧 MUST NOT 产生检测框、LOS、状态或 /fpv/tracker_image。调试图像 SHALL 仍仅在 visualized_result=true 且当前轮次实际消费图像时发布；OFF 后旧轮不得启动新的帧结果发布，唯一例外是按 target-observations 发送一次显式无效控制通知；已交给 ROS 中间件的消息允许延迟送达。姿态参考与重复抑制 SHALL 按 target-observations 执行，缺姿态时 KF 可保留单位阵回退，但不能据此生成有效 LOS。

During an active round, published debug images SHALL be eligible for sampled bag recording under `rk3576-session-topic-recording`. Debug-image publication SHALL remain independent of LOS validity and duplicate suppression.

状态 SHALL 保持 Detecting=0、TargetFound=1、Tracking=2、TargetLost=3，仅变化时发布，每轮首次状态仍可发布。OFF 和设备失败 MUST NOT 被伪装为算法 TargetLost。没有曝光证据时 MUST NOT 宣称图像时间代表曝光时刻。

#### Scenario: 帧时间与当前时间不同
- **WHEN** 保留帧时间为 T、publish_prediction=true 且合格姿态时间为 T+20000 微秒，图像输出开启
- **THEN** 图像使用 T，框与 LOS 使用 T+20000 及该时刻姿态，不把图像改标为观测参考时间

#### Scenario: 无目标新轮
- **WHEN** 两轮首次消费都处于 Detecting 且没有有效目标
- **THEN** 每轮都可发布状态 0，框与 LOS 的 frame_id 均为空，不为验收伪造捕获

#### Scenario: 预览不扩展 ROS 图像
- **WHEN** 持续预览 visualized_result=true，ON 前和 OFF 后持续有图像
- **THEN** HDMI 更新但没有预览帧对应的业务输出；OFF 只允许一次显式失效观测。ON 有效消费窗口才可发布调试图像，图像保留采集时间和独立 BGR8 像素

#### Scenario: 缺姿态不阻止独立显示
- **WHEN** 当前轮获得有效跟踪框但缺少相机姿态，且开启 OSD 和 visualized_result
- **THEN** 框可有效、LOS 无效，同帧 HDMI 与调试图像继续按各自规则处理，不新增预览线程或相机消费者

### Requirement: 每轮故障和采集量可诊断

节点 SHALL 报告相机终止原因、模式、请求/实际触发频率、调用错误、周期跳过、收到/入队/丢弃/消费帧数和时间来源。常规统计 SHALL 每秒最多汇总一次，结束时 SHALL 保存最终统计到输出日志，错误 SHALL 及时报告。相机停止耗时与整个节点停止耗时 SHALL 分别报告，模型推理等待不得隐藏。持续预览 SHALL 分别报告流累计计数和轮次快照差值，ON/OFF MUST NOT 重置采集计数。诊断 SHALL 区分分发、跟踪待处理替换、实际消费及预览/配对显示量。OFF 接受、清框和模型/记录收尾 SHALL 分别计时。预热证据 SHALL 关联流启动而非伪造每轮重新预热。

SC233HGS 诊断 SHALL 增加预热阶段、阈值、耗时、检查量、丢弃量、重复次数、最终连续计数和首个合格帧身份。收到的合格帧与全部成功出队 SHALL 使用不同计数。预热丢弃、终止处置、驱动序号缺口和队列满丢弃 SHALL 分别报告。未交付首帧时 SHALL 标记首帧时间未知，不输出伪造的零延迟。预热失败 SHALL 区分无帧超时、未稳定时间超限、检查量超限及致命元数据错误。

#### Scenario: 推理慢于拍摄
- **WHEN** 采集持续而模型消费落后并出现队列满
- **THEN** 分别报告采集、队列丢弃与消费数量，不自动降低触发频率，不把队列丢弃称为相机拒绝触发

#### Scenario: 正常启动丢弃观察帧
- **WHEN** 一轮出队 11 帧后完成预热，其中 10 帧被观察丢弃且没有驱动缺帧
- **THEN** 报告预热丢弃 10、合格帧 1、出队总量 11，不把预热丢弃计为驱动或队列丢帧

#### Scenario: 一条流包含多轮跟踪
- **WHEN** 持续预览流已采集 1000 帧，在其间完成两轮 ON/OFF
- **THEN** 流累计采集保持 1000，两个跟踪轮分别报告窗口差值和消费量，OFF 期间预览采集不算作跟踪消费

### Requirement: ROS 实机验收不替代模型质量

非持续预览模式开发板 2 SHALL 对同一 YOLO 和纯 FP16、纯 INT8 两组 NanoTrack 模型分别完成软件及连续模式基础 ROS 检查。FP16/INT8 分别指 16 位浮点和八位整数；每组模板、搜索和 Head 文件采用同一精度。报告 SHALL 记录程序、模型、配置的文件指纹、设备身份及 Runtime/驱动版本。

非持续预览固定 INT8 软件模式 SHALL 在同一节点进程完成至少 20 轮 ON/OFF，并额外至少 30 分钟持续负载。验收 SHALL 覆盖重复 ON/OFF、启动失败后恢复、采集失败、主动退出、图像开关、无目标消息与旧轮隔离。资源报告 SHALL 包含主机内存、线程和文件描述符；持续增长或停止失败 SHALL 解释并解决。服务退出或非持续预览模式停止相机 SHALL 在 1 秒内完成；节点整体停止 SHALL 单独测量。退出后 SHALL 核对设备占用和控制恢复。未测 NPU 设备内存 SHALL 明确标注。

系统 SHALL 通过可控模型与真实公共算法验证状态转换和旧轮隔离。真实模型未捕获 SHALL 单独报告，MUST NOT 用降低阈值、改变类别或人工首框替代。前序回放 7.2、7.3 和 Jetson 等价性 MUST NOT 因本变更完成而标记通过。

持续预览模式的新生命周期验收 SHALL 按 rk3576-continuous-hdmi-stream 在指定生产板完成，MUST NOT 用开发板 2 或历史长测替代。相机停止门槛 SHALL 仅用于真实停流，OFF SHALL 验证持续视频与清框。该模式 SHALL 遵守单次运行不超过 180 秒的定向计划。

#### Scenario: 输入稳定但没有识别目标
- **WHEN** 真实相机正确供帧、ROS 输出和资源检查通过，但真实模型一直未捕获
- **THEN** 对应接入检查可以通过，报告保留模型质量未通过或未评价结论

#### Scenario: 只做短测
- **WHEN** 20 Hz 完成有限触发检查，但尚未完成同进程启停和持续负载
- **THEN** 保留对应验收任务未完成，不以历史 shell 测试替代新实现负载

#### Scenario: 生产持续预览短测
- **WHEN** 生产板完成新模式未触发预览、ON/OFF、联合负载和最终退出
- **THEN** 报告生命周期、旧轮隔离与资源结果，同时保留模型质量、曝光时间和长期稳定性未验证的边界

### Requirement: 短时比较 bag 开关对跟踪和 HDMI 帧率的影响

RK3576 生产板 SHALL 使用同一型号板卡、同一相机输入、相同模型、独立录像开关和 HDMI 配置，对比 `need_save=false` 与 `need_save=true`。生产配置及帧率对照 SHALL 保持 `visualized_result=false`；该参数只控制调试图像输出。跟踪帧率 SHALL 按测量窗口内实际消费帧数除以单调时钟经过秒数计算。HDMI 视频帧率 SHALL 按实际成功显示的新视频帧数除以同一时间基准的经过秒数计算，不得将仅更新叠加层的刷新计作新视频帧。报告 SHALL 同时给出两个开关状态的原始计数、测量时长、帧率、绝对差值、相对差值和采集、bag 队列及 HDMI 丢帧数。任何单次性能或负载测试的总运行时间 MUST NOT 超过 180 秒；不得将较长历史测试拼接成此次验收。

#### Scenario: 同板成对对照
- **WHEN** 同一生产板对同一 SC233HGS 场景分别运行 `need_save=false` 和 `need_save=true`，两轮均设置 `recording.enabled=true`、`visualized_result=false` 并启用 HDMI，且成对测试在 180 秒内结束
- **THEN** 报告分别列出跟踪实际消费帧率和 HDMI 实际显示新帧率及其差值，并列出两轮的丢帧、bag 状态、输入和模型身份；不得只用参数设定帧率或 HDMI 刷新率替代实测值
