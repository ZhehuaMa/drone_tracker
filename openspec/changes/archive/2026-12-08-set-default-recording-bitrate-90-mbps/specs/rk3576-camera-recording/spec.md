# Spec Delta

## MODIFIED Requirements

### Requirement: 流式视频分段可独立读取

输出 SHALL 为 H.264 视频编码和 MPEG-TS 流式封装，每段为独立 `.ts` 文件。默认段长 SHALL 为 60 秒，配置范围 SHALL 为 10–600 秒。达到段长后 SHALL 在下一个 IDR 切段；IDR 是无需参考之前画面即可开始解码的关键帧。每段 SHALL 包含独立解码所需参数和流信息，MUST NOT 依赖前一段或结束时才生成的全文件索引。

持续有输入时系统 SHALL 约每秒请求 IDR，并核验实际输出。系统 SHALL 不使用引入重排延迟的 B 帧。连续有输入但超过两秒没有预期 IDR SHALL 报告编码失败。默认目标码率 SHALL 为 90000000 bit/s；配置 SHALL 为编码器接受的正整数，不接受时明确失败，不静默切换软件编码或其他格式。

上述输入 SHALL 指到达录像提交边界的合格相机帧。首帧 IDR 等待 SHALL 从首个合格输入开始，不从 ON 或预热开始。预热期间 SHALL 不触发缺少 IDR 的错误；持续拒收合格帧 MUST NOT 重置无进展期限。

#### Scenario: 跨段读取
- **WHEN** 连续录制超过 60 秒并开始第二段
- **THEN** 第二段首帧为 IDR，单独复制第二段也可用通用工具解码，首段无需第二段完成即可读取

#### Scenario: 文件尾被截断
- **WHEN** 测试副本在末尾视频数据中间被截断
- **THEN** 截断前完整且解码依赖齐全的前缀仍可由通用工具读取，不要求存在正常结束标记

#### Scenario: Recording starts without a bitrate override
- **WHEN** recording is enabled for a supported SC233HGS camera and the startup configuration omits `recording.bitrate_bps`
- **THEN** the encoder is configured with a target of `90000000` bit/s (90 Mbps)

#### Scenario: Recording starts with an explicit bitrate
- **WHEN** recording is enabled for a supported SC233HGS camera and the startup configuration supplies `recording.bitrate_bps=12000000`
- **THEN** the encoder is configured with a target of `12000000` bit/s (12 Mbps)

### Requirement: 非断电验收明确性能与证据限制

正式验收 SHALL 在指定 HZ-RK3576_WuKong Board 上进行，并记录相机、模型、程序、MPP 库、RKNN Runtime 2.3.2 和 RKNPU 驱动 0.9.8 的身份。本能力 MUST NOT 安排实际断电、拔电、强制重启、碰撞或损坏性测试，完成条件 MUST NOT 依赖这些测试。

验收 SHALL 覆盖同步顺序与故障注入、至少 100 个文件副本截断偏移、一次实机录像子进程强制终止及一次父进程异常终止。录像文件 SHALL 使用通用解码工具核验完整可解码前缀，不修改生产回放入口。报告 SHALL 明确这些检查不模拟设备断电缓存丢失，不证明真实掉电最大损失时长或介质损坏后可恢复。

非持续预览模式沿用用户 2026-09-24 调整，生产板 SHALL 使用 12 Mbps、1000 ms 同步周期完成一次连续 5 分钟的跟踪、录像与 OSD 并发运行，并验证正常 OFF 和再次 ON。五分钟 SHALL 从首个合格帧之后计时，不包含预热。验收不再要求多同步周期重复对照、20 轮 ON/OFF、30 分钟负载或相对基线的 P95/吞吐比值门槛。

健康运行 SHALL 无录像应用主动丢帧，采集、录像与输出数量 SHALL 可对账；各分段 SHALL 能独立解码。默认同步落后 P99 SHALL 不超过 2 秒，并报告最大值。P99 表示 99% 样本不超过该值。预热丢弃 SHALL 单列，MUST NOT 将正常阶段丢帧归类为预热。尚未建立同步位置的样本 SHALL 单列，不当作零计算。

报告 SHALL 保留可取得的准备、预热、首帧、同步耗时和资源数据。预热取消、失败、稳态异常及新轮隔离 SHALL 以已有组件验证和必要的针对性检查确认，不新增重复压力测试。无法取得的进程写入量或功耗 SHALL 明确未测。完成本次五分钟检查 MUST NOT 表述为长期稳定性、性能无损或续航已验证。

按用户确认，本次验收不包含小目标、快速运动、暗光三类现场的人工画质检查及 8/12/16 Mbps 对照。报告 SHALL 明确这些场景的画质未验证，MUST NOT 用默认码率、可解码结果或本变更完成状态声称场景质量合格。该限制不取消原尺寸、无业务叠加、同帧像素分流及通用解码验证要求。

持续预览模式的新生命周期和录像切换验收 SHALL 使用 rk3576-continuous-hdmi-stream 的定向计划，每次性能或负载运行 MUST NOT 超过 180 秒，MUST NOT 再要求本要求的历史五分钟联合长测。既有编码、截断、同步顺序和故障证据 SHALL 可复用；新会话切换、候选撤销和计数边界 SHALL 补充针对性检查。其他模式的原验收保持。

#### Scenario: 所有模拟检查通过
- **WHEN** 故障注入、文件截断及进程终止检查均通过，未执行任何断电实验
- **THEN** 记录已验证的进程/文件恢复能力，同时明确真实掉电恢复未验证，不把本变更留作等待断电测试，也不宣称掉电验收通过

#### Scenario: 实际录像影响正常使用
- **WHEN** 五分钟检查中录像导致跟踪或显示中断，或者录像丢帧、文件无法解码
- **THEN** 记录未通过并修复问题，不能只凭视频文件成功生成宣布完成

#### Scenario: 持续预览会话定向验收
- **WHEN** 生产板新模式完成规定联合窗口及重复录像启停，并检查分段和会话记录
- **THEN** 各录像会话可读，OFF 后没有新接受帧，HDMI 仍实时，记录明确短测不证明长期、掉电或未测场景画质
