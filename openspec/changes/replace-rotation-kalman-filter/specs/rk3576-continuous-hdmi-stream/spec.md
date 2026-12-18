# Spec Delta

## MODIFIED Requirements

### Requirement: 新轮任务和输出与旧轮隔离

Keep distinct stream and round IDs. New rounds SHALL accept only post-boundary tasks. OFF SHALL block late-frame ROS and HDMI output and deduplicate the invalid box under `target-observations`. Offer that box before bag sealing without waiting for inference or storage. Device resources SHALL stay valid through pending access. Previously submitted ROS messages retain normal delivery semantics.

#### Scenario: 旧请求完成于新轮之后

- **WHEN** OFF invalidates round 1 and round 2 begins after old resource use has ended
- **THEN** round 2 can reuse the models without consuming round 1 tasks, results, or predictor state

#### Scenario: 从预览进入新轮

- **WHEN** the preview showed frame 100 and a new round starts at a later dispatch boundary
- **THEN** the round uses tasks after that boundary and HDMI does not regress to a frame from before it

#### Scenario: 失效通知与迟到推理竞争

- **WHEN** OFF closes ordinary output admission, sends the final invalid box, and the old inference then returns
- **THEN** no late valid box or target outline appears, and HDMI continues to preview without generating ROS debug images
