# rk3576-camera-recording Specification

## Purpose

为 RK3576 生产板的 SC233HGS 相机提供未叠加业务图形的实时视频记录，支持故障回溯和真实数据收集。该能力约束录制生命周期、画面与时间内容、持久化进度、资源竞争和非断电验证边界，使用户能够区分可检查的视频证据与尚未实证的掉电保全能力。

## Requirements

### Requirement: 录像显式启用并随相机整轮运行

系统 SHALL 默认关闭录像，通过 `recording.enabled=true` 显式启用。该能力 SHALL 仅支持 RK3576 SC233HGS 相机。录像 SHALL 随既有 ON/OFF 运行，ON 建立新会话，OFF 停止接收并收尾。持续预览模式指 RK3576 正式 ROS 相机且 osd.enabled=true；该模式服务启动 SHALL 只开采集与预览，MUST NOT 自动准备录像进程、像素副本或视频文件。OFF SHALL 仅关闭录像会话，健康采集与 HDMI 继续。录像 MUST NOT 取决于是否发现或跟踪到目标。录像 MUST NOT 取决于 ROS 调试图像或 OSD（屏幕显示叠加）是否开启。系统 SHALL 拒绝运行期修改 `recording.*`。录像 SHALL 保持原 ROS 话题、跟踪状态数值和模型行为。

RK3576 录像专属参数无效、不支持的录像输入，以及存储、编码或录像启动故障 SHALL 标记本轮录像失败并报告，MUST NOT 阻止节点初始化或仍健康的相机与跟踪运行。相机采集、模型及跟踪配置仍按各自规格校验。新录像 MUST NOT 自动启用 ROS bag 消息记录。

录像 SHALL 依赖相机帧源的有界启动预热。持续预览 SHALL 复用当前视频流的合格状态，MUST NOT 为 ON 重新预热或补录此前预览。预热是交付图像前观察时间连续递增的阶段，规则由 `rk3576-sc233hgs-camera-frame-source` 定义。ON SHALL 准备会话，只有完成驱动缓冲归还、停止检查及预热期限最终检查的合格帧 SHALL 进入录像提交边界。归还前允许把候选画面暂存于未发布槽，但 MUST NOT 允许编码器读取；最终检查失败或停止时 SHALL 撤销暂存。观察丢弃帧 MUST NOT 编码、缓存补发或生成视频帧记录。首个被录像接受的合格帧之前 SHALL 不创建视频段。

录像已准备但相机尚无合格帧时，OFF SHALL 保存零帧用户取消结果；持续预览相机 SHALL 继续原预热。预热失败 SHALL 保存零帧相机失败结果及原始原因。系统 SHALL 有限回收已有录像资源，不创建占位视频或声称视频录制成功。会话元数据关闭成功 MUST NOT 被视为有效视频完成。存储不可写时 SHALL 至少在节点日志保留原因，不要求向不可写位置生成文件。

#### Scenario: 整轮无目标
- **WHEN** 录像启用，ON 后持续没有目标，ROS 图像和 OSD 均关闭
- **THEN** 相机预热成功后录像持续产生，OFF 后不再接收新帧，业务图像开关不影响录制

#### Scenario: 预热观察帧不进入视频
- **WHEN** 相机前十帧被预热丢弃，第十一帧成为首个合格帧，录像资源正常
- **THEN** 首次录像提交来自第十一帧，之前没有视频像素副本、编码帧或补发，首段从首个接受帧开始

#### Scenario: 首帧之前取消或失败
- **WHEN** 相机尚未交付合格帧就收到 OFF，或相机预热未稳定而失败
- **THEN** 会话分别标记首帧前取消或相机预热失败，视频帧数为零且无占位视频，已有录像资源有限回收，原始原因保留

#### Scenario: 重复触发
- **WHEN** 活跃轮次再次收到 ON，或空闲时收到 OFF
- **THEN** 不重复创建录像会话，空闲停止安全，每次真正新轮使用独立身份

#### Scenario: 默认兼容
- **WHEN** 使用未包含 recording 参数的旧配置
- **THEN** 不创建录像进程、视频文件或录像像素副本，相机仍执行自身预热规则，录像关闭不禁用预热

#### Scenario: 无效录像参数不阻止初始化
- **WHEN** SC233HGS 配置 `recording.enabled=true` 且录像码率为零，随后收到 ON
- **THEN** 节点完成初始化；本轮报告录像参数错误且不创建有效视频，健康采集与跟踪继续

#### Scenario: 服务预览不启动录像
- **WHEN** 持续预览模式 recording.enabled=true，启动服务后十秒没有 ON
- **THEN** HDMI 更新，但没有录像工作进程、视频文件或录像像素副本

#### Scenario: 已预热相机开始录像
- **WHEN** 同一流已持续预览且预热完成，随后 ON
- **THEN** 新录像准备后从新接收边界开始，不重新开流，不补录预览，首个接受帧定义视频起点

### Requirement: 保存原尺寸且未叠加业务图形的画面

录像 SHALL 来自相机采集边界的完整 NV12 有效画面。NV12 是由八位亮度平面及交织色度平面构成的图像格式。录像 MUST NOT 包含检测框、跟踪框、文字或 OSD，MUST NOT 从已绘图的 ROS 或显示输出采集。系统 MUST NOT 对录像增加裁剪、缩放、翻转或图像增强。编码前有效像素 SHALL 与该采集帧一致，保留色彩范围及矩阵标记；未知标记 SHALL 明确记录，不做隐式范围拉伸。驱动行填充 MUST NOT 进入可见图像。

录像采用有损视频压缩时，文档 SHALL 明确解码像素不保证与算法输入逐字节一致。系统 MUST NOT 将相机 ISP（图像信号处理器）处理后的录像称为无损传感器原始数据。

#### Scenario: 显示中存在跟踪框
- **WHEN** 同帧被跟踪并在 HDMI 画面显示跟踪框与遥测文字
- **THEN** 录像仍保存无业务绘图的原尺寸画面，公共算法灰度输入没有被绘图修改

#### Scenario: 带行填充采集
- **WHEN** NV12 输入每行字节数大于可见宽度
- **THEN** 编码前 Y/UV 有效像素与原采集一致，不将填充显示为图像，不丢失色度

### Requirement: 流式视频分段可独立读取

Segments SHALL default to 60 seconds (range 10 through 600), start with the first independent frame at or after the cut and decode without a final index or previous segment. Each MOV SHALL store its initial capture microseconds in Artist and use segment-relative presentation timestamps. Per-frame metadata SHALL retain session-relative timing and complete byte boundaries.

#### Scenario: 跨段读取
- **WHEN** a second segment begins
- **THEN** it decodes independently from its first sample

#### Scenario: Defaults and gaps
- **WHEN** no codec or quality is configured and captures are 40 ms apart
- **THEN** hardware quality 90 MOV preserves the 40 ms difference even after dropped inputs

#### Scenario: Recording starts without a bitrate override
- **WHEN** the service restarts with h264
- **THEN** independent .ts segments use 90 Mbps unless overridden, for example with 12000000 bit/s

#### Scenario: Recording starts with an explicit bitrate
- **WHEN** h264 uses recording.bitrate_bps=12000000
- **THEN** the encoder targets 12 Mbps

#### Scenario: Invalid settings
- **WHEN** the codec is unknown or JPEG quality is zero or above 100
- **THEN** configuration fails before encoding

#### Scenario: 文件尾被截断
- **WHEN** a segment is truncated during a frame
- **THEN** earlier complete frames remain readable in the independent prefix

### Requirement: 时间和采集身份可追溯

系统 SHALL 保留驱动帧序号、原始驱动时间及标志、映射后的微秒采集时间和轮次身份。持续预览录像 SHALL 另关联视频流会话与独立录像会话，MUST NOT 将同流多个会话当作重新开流。视频显示时间 PTS SHALL 从实际采集时间计算，不以帧计数制造固定采样时间。时间换算精度及段内起点 SHALL 记录。录像掉帧 SHALL 保留真实时间间隔，不插入重复帧伪装连续采集。时间 MUST NOT 被宣称为未经验证的曝光时刻。

本录像会话视频时间起点 SHALL 为首个被录像接受的合格帧，其 PTS SHALL 为零。会话 SHALL 分别记录开流、预热完成、首个合格帧和视频起点。持续预览中发生在会话前的流事件 SHALL 明确标注其流身份和先后关系，不声称它们发生在本次 ON 后。会话 SHALL 记录接收起止边界、会话首个合格提交及独立结束原因；录像 OFF 时相机仍 Running SHALL 如实保留，不把预热等待填入视频。尚无合格帧或尚无录像接受帧时，对应身份与时间 SHALL 标注未知。

每段 SHALL 提供追加式帧记录，关联上述信息、段号、编码时间和完整视频帧结束位置。会话记录 SHALL 包含程序、模型、配置身份及实际相机和编码参数。驱动序号缺口、算法队列丢弃、录像丢帧 SHALL 分别计数并保留可定位区间。

会话 SHALL 另存预热阈值、耗时、检查量、丢弃量、重复次数和结果。预热元数据 SHALL 使用相机的有界证据，MUST NOT 计入实际视频帧数或写入视频帧记录。全部出队、合格帧、预热丢弃、终止处置 SHALL 依相机契约对账。持续预览 SHALL 通过流计数快照差值报告会话窗口，MUST NOT 将启动以来的出队总量记成本轮量；录像提交、接受、拒收、编码和尾部处置 SHALL 另行对账。暂存后相机归还失败、最终预热期限检查失败或停止时，该帧 SHALL 按原身份记录撤销和终止处置，MUST NOT 计入录像接受、编码或视频帧记录。

#### Scenario: 首个合格帧定义视频起点
- **WHEN** ON 后经过预热，采集时间 T 的合格帧首次被录像接受
- **THEN** 首帧 PTS 为零，保留原始时间 T 和预热耗时，不生成从 ON 到 T 的重复图像

#### Scenario: 中间一帧丢失
- **WHEN** 采集时间为 0、20、40 ms 的三帧中，20 ms 帧因录像拥塞未保存
- **THEN** 保存画面的时间差仍为 40 ms，附属记录说明录像丢帧，不把第二个保存画面改标为 20 ms

#### Scenario: 跨轮帧序号重复
- **WHEN** OFF 后再次 ON，驱动帧序号重新从相同数值开始
- **THEN** 会话与轮次身份区分两轮，附属时间记录不混合

#### Scenario: 同流两次录像
- **WHEN** 相机驱动序号持续增加，同一流先后完成两个 ON/OFF 录像会话
- **THEN** 会话身份不同且流身份相同，各自首帧 PTS 为零，元数据不伪造第二次预热或流停止

#### Scenario: 停止录像不停止相机
- **WHEN** OFF 关闭会话而相机继续 Running
- **THEN** 会话结束原因是本轮用户停止，采集状态仍 Running，窗口统计不混入之后预览

### Requirement: 周期持久化进度真实可观测

系统 SHALL 默认每 1000 ms 请求一次录像文件持久化，允许配置 500、1000、2000 ms。应用层视频缓冲 SHALL 在正常写盘条件下至少每 200 ms 清空一次。持久化表示请求操作系统将数据同步到存储，MUST NOT 仅以应用缓冲 flush 成功作为持久化完成。新建文件及完成标记涉及的目录变化 SHALL 同步。单次失败 SHALL 保留错误，MUST NOT 推进成功同步位置。

附属提交记录 SHALL 只引用此前已成功同步的视频边界。附属记录自身 SHALL 同步后才对外声明整套提交成功。系统 SHALL 报告最后成功同步对应的帧时间、同步耗时、当前距上次成功同步的时间，以及最新采集时间与该帧时间的差。未建立同步位置时 SHALL 标注未知，不显示为零落后。

最新采集时间 SHALL 指最新合格相机帧时间，包括录像拒收的合格帧，不包括预热样本。视频无进展监控 SHALL 从首个合格帧到达录像提交边界开始。预热等待 MUST NOT 被计作视频持久化停滞，持续拒收合格帧 MUST NOT 延后无进展起点。已开始的实际文件同步 SHALL 继续遵守同步超时规则。

默认 1000 ms 配置下，持久化落后超过 2 秒 SHALL 报告退化。持续有输入而 5 秒无持久化进展，或一次同步超过 5 秒 SHALL 停止录像提交并报告失败。系统 MUST NOT 静默延长同步周期、无限增长缓冲或在采集/跟踪执行路径等待存储同步。

#### Scenario: flush 成功但同步失败
- **WHEN** 应用缓冲写入成功但文件数据同步返回错误
- **THEN** 报告录像失败，最后成功同步位置保持原值，不把刚写入的帧标记为已持久化

#### Scenario: 尚在等待合格输入
- **WHEN** 会话已准备但相机仍在合法预热期内，没有视频输入
- **THEN** 报告等待合格输入，视频同步位置与落后量未知，不误报编码或视频持久化停滞；实际文件同步错误仍正常报告

#### Scenario: 合格输入持续但拒收
- **WHEN** 首个合格输入已到提交边界，之后持续有合格输入但录像始终未推进持久化
- **THEN** 从该首个合格输入起 5 秒触发无进展失败，不因从未接受帧而无限等待

#### Scenario: 视频同步后附属记录中止
- **WHEN** 视频同步成功，但附属提交记录在完成同步之前中止
- **THEN** 已有提交记录不超前于视频，缺失记录明确标注；重启检查不声称全部时间关联完整

#### Scenario: 队列积压
- **WHEN** 每秒完成同步但最新采集画面比最后同步画面晚三秒
- **THEN** 报告三秒持久化落后及退化状态，不声称最多只会损失一秒

### Requirement: 录像资源有界且故障隔离

系统 SHALL 使用有界原始帧与编码数据缓冲。原始录像缓冲 SHALL 不超过 4 帧且不超过 64 MiB；已编码待写数据 SHALL 不超过 8 MiB，编码器内部缓冲 SHALL 另外记录其上限与实测占用。录像忙时 SHALL 丢弃当前新录像原始帧并计数，不阻塞相机，不抢取跟踪队列帧。系统 MUST NOT 在未知编码依赖下任意丢弃已编码帧后继续宣称录像有效。

录像崩溃、同步阻塞、编码失败和存储失败 SHALL 不终止健康跟踪或 OSD。持续预览录像切换 SHALL 保护仍在提交帧的会话资源。OFF 边界前暂存而未发布的候选 SHALL 撤销，已接受帧 SHALL 安全收尾。全部采集访问结束前 MUST NOT 销毁会话接收对象。准备和收尾 MUST NOT 阻塞预览取帧或 ROS 遥测。录像资源准备及正常收尾的父进程等待预算 SHALL 各不超过 3 秒，模型本身的安全等待不计入该预算。旧工作进程未退出时 SHALL 隔离其资源并拒绝追加录像工作进程，不累积内存或重用在用缓冲；跟踪新轮仍可运行。

#### Scenario: 录像工作进程崩溃
- **WHEN** 录像进程被 SIGKILL 强制终止而相机与模型正常
- **THEN** 节点报告本轮录像失败，继续采集、跟踪和既有显示，不自动重复创建本轮录像进程

#### Scenario: 旧存储操作不能退出
- **WHEN** OFF 收尾超时且旧录像工作进程仍未退出，随后再次 ON
- **THEN** 新轮跟踪可启动，录像报告旧资源待回收，不创建更多录像进程，不提前复用旧缓冲

#### Scenario: OFF 位于暂存和发布之间
- **WHEN** 当前录像帧已暂存但尚未最终发布，此时 OFF 关闭接收边界
- **THEN** 候选撤销，不算作已接受/编码帧，驱动正常归还，后续相机预览继续

#### Scenario: 准备中取消
- **WHEN** ON 的录像准备尚未完成便收到 OFF，之后准备成功
- **THEN** 旧会话资源安全收尾而不接入相机，不产生停止边界后的录像帧，预览未被准备等待阻塞

### Requirement: 持久目录保护既有证据与系统空间

默认目录 SHALL 为 `/var/lib/drone_tracker/recordings`。启用时 SHALL 验证绝对路径及实际挂载点；首版 SHALL 仅接受本地 ext4 持久文件系统，拒绝内存和网络文件系统。会话及段文件 SHALL 排他创建，不覆盖同名内容。

系统 SHALL 实施目录总用量与文件系统剩余空间双重保护，包含未完成文件及附属记录。默认总用量上限 SHALL 为 20 GiB，剩余空间保护线 SHALL 为 5 GiB；两值 SHALL 可配置为正数。到达任一保护线或实际写入失败 SHALL 停止录像并报告，MUST NOT 自动删除既有视频或使健康跟踪停止。系统 MUST NOT 为测试填满生产板文件系统。

#### Scenario: 默认临时路径不可用
- **WHEN** 将录像目录指向挂载为 tmpfs 的 /tmp 子目录
- **THEN** 节点初始化成功；ON 后明确报告该轮录像目录不是持久存储，不创建有效视频，健康跟踪继续

#### Scenario: 触及空间保护线
- **WHEN** 下一次写入将超过录像配额或剩余空间保护线
- **THEN** 停止录像接收并报告空间不足，保留既有视频，跟踪继续

### Requirement: 异常结束保留原件并明确恢复边界

Inspection SHALL preserve original files, distinguish incomplete sessions through completion markers and report missing or truncated records and commit boundaries separately without blocking camera startup. It MUST NOT rewrite or transcode recordings or claim decode success from prefix checks. Both formats SHALL retain timing for offline replay. The dedicated MJPEG input need not support H.264.

#### Scenario: 未完成会话重新启动
- **WHEN** an incomplete TS or MOV and truncated frame log remain
- **THEN** recording creates a fresh directory and inspection distinguishes complete records, unknown tail and last commit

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

### Requirement: 活跃采集中的录像会话边界可确认

持续预览相机 SHALL 允许在不停止采集的情况下建立和关闭录像会话。会话 SHALL 仅接受准备成功且位于其开放边界内的合格帧。当前帧的暂存、发布和撤销 SHALL 归属同一会话。关闭接收后 MUST NOT 将新帧发布到旧会话或下一会话。旧资源未回收时 SHALL 保留既有拒绝新增录像资源规则。

#### Scenario: 相邻会话不串帧
- **WHEN** 会话 1 收尾期间再次 ON，旧资源尚未安全回收
- **THEN** 不增加录像进程或复用其共享区，健康预览和跟踪继续；旧帧不进入会话 2

### Requirement: Recording reports acceptance for the exact current candidate

Acceptance means an original camera frame has passed final capture checks and entered its session's bounded encoder-input queue. A receipt SHALL report accepted only after that publication succeeds. Staging, worker readiness, or a change in aggregate counters MUST NOT alone establish acceptance.

#### Scenario: OFF cancels staged pixels
- **WHEN** OFF closes acceptance after pixels are staged but before final publication
- **THEN** the receipt reports cancellation and the candidate is not accepted

#### Scenario: Recording queue rejects an input
- **WHEN** the current frame cannot enter the bounded recording queue
- **THEN** its receipt reports rejection even if earlier or later frames are accepted

#### Scenario: Session attaches during a frame visit
- **WHEN** a frame visit began without a recording receiver and a session attaches before that visit ends
- **THEN** that frame does not inherit acceptance from the newly attached session

### Requirement: Recording status identifies the current request synchronously

A recording request generation identifies one requested ON session within a stream. Registering ON SHALL immediately expose its stream, tracking round, generation, and pending status. Preparation, readiness, and terminal status SHALL retain that identity. An older request's status MUST NOT authorize the current round.

#### Scenario: Previous completion is still visible
- **WHEN** a new ON request is registered after an older recording completed
- **THEN** the new request is pending under its own identity before asynchronous preparation begins

#### Scenario: Old worker cannot be reclaimed
- **WHEN** a new request cannot allocate recording resources because an old worker remains in use
- **THEN** the new request reports terminal unavailability under its own identity

### Requirement: Accepted startup frames enter ordinary video immediately

Startup is the interval from ON to the first successful tracker initialization. An accepted startup frame SHALL enter ordinary encoding and writing without waiting for target detection. Recorder preparation and startup filtering SHALL NOT retain earlier unaccepted preview pixels for later replay.

#### Scenario: No target is found
- **WHEN** the ready recorder accepts frames 100 through 120 and the detector finds no target
- **THEN** the recording contains those accepted frames despite startup filtering remaining active

#### Scenario: Preparation has not completed
- **WHEN** qualified frames 90 through 99 arrive before the receiver attaches
- **THEN** those frames remain outside this video and are not subsequently replayed

### Requirement: Startup coordination preserves existing resource and failure limits

Receipt generation SHALL preserve the four-frame and 64 MiB raw-recording limits. Capture and control callbacks MUST NOT wait for encoder or storage completion. Preparation and close SHALL retain their separate three-second budgets. Warmup SHALL retain its independent budget. Existing qualified-input progress checks SHALL remain effective during startup filtering.

#### Scenario: Qualified inputs are continuously rejected
- **WHEN** a prepared session receives qualified inputs but makes no persistence progress
- **THEN** the existing five-second no-progress rule terminates that recording rather than leaving startup waiting indefinitely

#### Scenario: Recording preparation fails
- **WHEN** resource preparation fails or exceeds its existing budget
- **THEN** the current request publishes a terminal failure that allows healthy tracking to continue

### Requirement: Startup coverage evidence distinguishes acceptance from saved video

Coverage evidence SHALL retain the first executed YOLO source and first successful initialization source when those events occur. YOLO is the asynchronous target detector. A source identifies the original image, rather than the later processing frame. Evidence SHALL distinguish accepted, verified-written, unavailable, cancelled, and not-applicable outcomes. Acceptance alone MUST NOT be reported as verified-written coverage.

#### Scenario: Initialization uses an older image
- **WHEN** detection executes on frame 100 and successful tracker initialization processes that result while handling frame 108
- **THEN** evidence identifies frame 100 as the initialization source

#### Scenario: Accepted pixels are lost to a recording failure
- **WHEN** a startup source was accepted but recording fails before writing it
- **THEN** coverage reports the failure and does not claim verified-written coverage

#### Scenario: Diagnostics are off
- **WHEN** initial detection and initialization occur with diagnostics disabled
- **THEN** bounded source evidence remains available for recording coverage without enabling diagnostic event collection

#### Scenario: No initialization occurs
- **WHEN** OFF ends a normally recorded round without any successful tracker initialization
- **THEN** the initialization source is absent with an explicit no-initialization outcome rather than a fabricated frame identity

### Requirement: Coverage metadata remains bounded and compatible

Startup counters SHALL separate preparation omissions, recording rejections, pending-task replacements, and recorder drops. New coverage metadata SHALL be additive and bounded per round. Missing startup fields in older recordings SHALL mean unknown coverage. Verification SHALL match exact session and frame identities against saved frame records.

#### Scenario: Healthy video starts after preparation
- **WHEN** eight qualified startup frames preceded attachment and all later offered frames were accepted
- **THEN** evidence reports eight preparation omissions separately from zero recorder drops

#### Scenario: Historical recording has no receipts
- **WHEN** inspection reads a November 4 recording without the new startup fields
- **THEN** ordinary recording inspection still works and startup coverage is unknown

#### Scenario: Written coverage is verified
- **WHEN** exact startup source identities match saved frame records and video readback confirms the corresponding frames
- **THEN** the verification result can report verified-written coverage for those sources

### Requirement: Hardware codec selection
Enabled recording SHALL default to Rockchip hardware MJPEG (one independent JPEG per frame) in fragmented MOV files with recording.jpeg_quality from 1 through 100, default 90. Startup recording.codec SHALL accept only mjpeg and h264. Invalid settings or hardware failures SHALL fail explicitly without software fallback.

#### Scenario: H.264 keyframes
- **WHEN** H.264 is selected
- **THEN** MPEG-TS uses a positive bitrate (default 90000000), no B frames and verified independent keyframes (IDR) requested about once per second. Its two-second IDR deadline starts with qualified input, excludes warmup and cannot be reset by rejection.

### Requirement: Live codec comparison
Validation SHALL compare matched short intervals per codec on the same development board with tracking, diagnostics, ROS topic capture, display and board resource monitoring enabled. It SHALL report timing offsets, drops, service impact, storage use and limits of the evidence.

#### Scenario: Check shared timeline
- **WHEN** a saved frame also appears in diagnostics and a frame-stamped ROS message
- **THEN** decoded timing agrees within container precision and the original capture time matches across records, with receipt-only topics assessed separately
