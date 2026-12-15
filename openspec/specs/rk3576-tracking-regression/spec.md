# rk3576-tracking-regression Specification

## Purpose

将外场录像中的跟踪框消失片段固定为可重复运行的测试，使维护者能够比较代码修改前后的输出连续性、恢复耗时和异步处理行为。该能力在没有人工目标标注时保留评价边界，并通过输入身份、记录完整性及运行条件检查防止无依据的性能结论。

## Requirements

### Requirement: 固定二十秒用例及帧选择

系统 SHALL 支持配置中的独立录像用例，并保留参考用例 `wlcb-1513-loss-recovery`。该参考来源 SHALL 仍为 `test-01-20260929-1513` 原录像的 `[55,75)` 秒，固定版本仍含 1,200 帧及原帧映射。区间 SHALL 按源录像逐帧整数显示时间选择，满足 `start <= pts < end`；方括号表示包含起点，圆括号表示不包含终点。系统 MUST NOT 通过关键帧就近截取或固定帧率重采样改变帧集合。新用例 SHALL 使用自己的源身份、帧映射和边界。负数、非有限值、不可精确表示为整数微秒的边界及越出录像有效时间范围的区间 SHALL 拒绝。

#### Scenario: 固定边界保留
- **WHEN** 准备参考用例且原始帧时间为 55.015721 秒及 74.992663 秒
- **THEN** 两帧分别为用例首末帧，保留原视频从零开始的帧号 3302 和 4501；时间小于 55 秒或不小于 75 秒的帧不进入用例

#### Scenario: 同一源录像配置不同区间
- **WHEN** 两个不同用例身份分别选择同一录像的 `[10,15)` 和 `[30,38)`
- **THEN** 各自生成正确的帧集合及区间身份，不要求每项都是二十秒或 1,200 帧

### Requirement: 素材不可变及像素身份可验证

SHA-256 是文件内容校验值。系统 SHALL 保存每个用例的源录像、逐帧日志、姿态数据、配置及派生素材校验值。片段 SHALL 保持源录像的解码亮度像素、图像尺寸和原顺序，不增加有损压缩、缩放或彩色往返转换。参考用例 SHALL 保持 1920×1200。用例记录 SHALL 保存实际尺寸和帧数，并校验与解码结果一致。系统 MUST NOT 覆盖原始文件。缺文件、帧数不符或校验失败 SHALL 在模型加载前拒绝。

#### Scenario: 输入悄悄变化
- **WHEN** 用例片段被替换，而清单仍为原校验值
- **THEN** 运行被拒绝并指明不匹配文件，不生成成功指标或沿用旧用例身份

#### Scenario: 非参考录像尺寸
- **WHEN** 新用例源录像为 1280×720，且配套算法配置与相机参数有效
- **THEN** 派生素材及身份保留 1280×720，不能为满足旧常量而缩放为 1920×1200

### Requirement: 原帧间隔及姿态使用同一时间基准

系统 SHALL 保留首帧相对选定区间起点的偏移和所有原帧间隔。整段模式 SHALL 使用源录像已验证的时间起点，不把有偏移的首帧强移到零。姿态 SHALL 来自对应录像的云台记录，并包含不晚于选择起点的最近一条初始姿态。帧、姿态及预测时刻 SHALL 映射到本轮一致的时间基准。姿态不得提前使用尚未到期的数据；缺失、非法或重复倒退的必要时间记录 SHALL 拒绝或标记本轮无效。

#### Scenario: 非零首帧与姿态同步
- **WHEN** 参考用例首帧片段偏移为 15,721 微秒，后续姿态样本在片段第 20 毫秒到期
- **THEN** 首帧不被移到零时刻，20 毫秒姿态在到期前不可用于当前姿态补偿

#### Scenario: 整段录像缺少必要姿态
- **WHEN** 整段模式缺少源录像起点所需的初始姿态
- **THEN** 拒绝该用例并报告缺失输入，不生成模拟姿态或静默跳过开头帧

### Requirement: 每轮从片段开头及清空状态开始

系统 SHALL 每轮使用相同配置从该用例首个选中帧开始，并清空检测请求、结果、历史缓存及跟踪状态。每轮 SHALL 保存完整选定时间范围记录和全范围指标。额外分析窗口 SHALL 来自该用例配置，边界相对于选定区间起点，且必须落在选定范围内。参考用例 SHALL 保留 `[13.5,17.5)` 秒核心窗口；其他用例不得被自动套用此窗口。片段开始前的完整录像状态不得被继承。历史现场时刻、处理帧号和补帧数 MUST NOT 被作为未来运行必须一致的结果。

#### Scenario: 连续两轮输入一致
- **WHEN** 同一批次启动两轮回放，第一轮末尾仍有检测结果
- **THEN** 第二轮不读取旧结果，仍从该用例首个选中帧重新检测；两轮各自生成完整范围及所配置窗口的指标

#### Scenario: 五秒片段没有核心窗口
- **WHEN** 用例选择 `[10,15)` 且没有声明额外分析窗口
- **THEN** 只生成相对范围 `[0,5)` 的全范围指标，不生成越界的默认核心窗口

### Requirement: 全部帧准备就绪后开始回放

系统 SHALL 在每轮准备阶段将该用例全部选中帧预解码并保存在内存中，不设置 256 MiB 输入缓存上限或替代的固定内存上限。系统 SHALL 在实际缓存像素上核对逐帧校验值，并在模型加载前完成验证。只有全部选中帧准备成功且模型就绪后 SHALL 建立回放时钟。系统 SHALL 单列准备耗时、已验证帧数、缓存字节数、进程及系统内存观测。准备错误 SHALL 保留原因且拒绝正式比较。系统 MUST NOT 因帧数增加而自动截短输入或切换为流式解码。

#### Scenario: 解码慢于录像但准备成功
- **WHEN** 二十秒素材需要 45 秒解码，全部 1,200 帧校验通过并缓存，且独立的准备预算尚未达到
- **THEN** 解码时间单列为准备耗时；模型就绪后才开始按原时间戳进行二十秒回放，参考首帧仍在回放起点后 15.721 毫秒到期

#### Scenario: 准备阶段失败
- **WHEN** 预解码出现内存分配失败、帧数不符或任一缓存帧像素校验不符
- **THEN** 保存具体准备失败原因，不加载模型、不建立有效回放时钟，也不将该轮纳入正式集合

#### Scenario: 整段模式使用全部缓存
- **WHEN** 未配置帧选择区间且录像有 2,000 帧，全部缓存成功
- **THEN** 准备及完整性记录均以 2,000 帧为准，不使用固定的 1,200 帧或固定缓存字节数作判定

### Requirement: 输入按实际时间独立推进

回放 SHALL 使用单调时钟，即不受系统校时影响的时钟，按原帧时间独立供帧。跟踪更新阻塞时输入 SHALL 继续推进。消费恢复后 SHALL 保持生产端排空积压、仅处理最新帧的行为。系统 SHALL 区分供帧迟到、队列满拒收与消费端跳过。发生超过固定运行配置预算的供帧迟到 SHALL 使该轮不具备正式比较资格。

#### Scenario: 恢复期间输入继续
- **WHEN** 跟踪更新暂停 388 毫秒，输入持续供给且队列尚未满
- **THEN** 新帧仍入队，消费恢复时保留最新帧并记录实际跳过身份；不得通过放慢录像使全部新帧都进入跟踪更新

### Requirement: 测试入口与生产契约隔离

新增实时回归入口 SHALL 使用真实模型及生产跟踪、姿态和框发布逻辑。测试专用素材读取不得扩展生产视频帧源支持的编码。系统 MUST NOT 修改既有顺序回放的配置和逐帧放慢行为。原有 ROS 话题名称和消息类型及四种跟踪状态数值 SHALL 保留。新增 LOS、浮点框、时间参考及 QoS SHALL 与正式节点共同遵守 target-observations；测试 MUST NOT 单独模拟一套旧框发布路径。测试 SHALL 与正式业务实例隔离。

#### Scenario: 原顺序回放保持兼容
- **WHEN** 新回归工具已构建，而维护者运行原 `rk3576_tracker_replay` 配置
- **THEN** 原入口仍使用原顺序处理和送帧规则，不要求新增用例字段或改成取最新帧

### Requirement: 无人工标注时只评价运行行为

A valid box has a completed publish call, a valid tracking flag, finite coordinates, and positive width and height. The suite SHALL report the valid-message ratio, periods of invalid output, clear and recovery counts, and their causes. The suite SHALL generate operational metrics without manual target labels. It SHALL report tracking accuracy only for cases with verified ground truth. Model confidence or overlap between model outputs MUST NOT substitute for labels.

#### Scenario: 框持续但没有标注
- **WHEN** the candidate valid-box ratio rises on a case without manual target labels
- **THEN** the report shows more valid output and withholds claims about accuracy and false tracks

### Requirement: 实际发布与预测时间分别统计

系统 SHALL 从实际发布调用结束的单调时间计算发布间隔。系统 SHALL 分别保存输入帧时间、所选观测参考时间及两个话题各自的发布调用时间。观测参考是消息描述的采集或合格姿态时刻，不是实际发布时刻。系统 SHALL 报告帧到发布的年龄和观测参考落后量，并保存 capture/pose/fallback 的选择依据。旧 prediction_us 字段 SHALL 保留其格式版本对应的含义，不静默重解释历史日志。正常发布返回只表示调用完成，不表示订阅端已经收到。连续无效输出与没有发布消息 SHALL 分开统计。

#### Scenario: 长调用导致消息时间早于发布
- **WHEN** 预测时间相对片段为 14.486205 秒，发布发生在约 14.874 秒
- **THEN** 报告保留两种时间并显示相应延迟，不将 14.486205 秒当作实际发布时间

#### Scenario: 相同参考时间被抑制
- **WHEN** 100 次实际消费中有 10 次因参考时间重复而不发布观测
- **THEN** 分别报告 100 次消费、90 对观测和 10 次重复抑制，不能将抑制当成有效率提高或诊断丢失

### Requirement: 耗时及生命周期指标可从原始数据重算

系统 SHALL 保存检测请求接受、拒绝、开始、完成、读取、覆盖、取消及缓存未命中的数量。初始化与补跟踪 SHALL 分别记录次数、尝试和成功失败步数、实际耗时。更新耗时 SHALL 由调用起止计算。清框理由 SHALL 区分无目标、低匹配度、跳变和无结果超时，不把连续未确认一律计为漏检。指标必须关联明确身份，不靠最近时间猜测来源。

#### Scenario: 成功检测未被使用
- **WHEN** 一个成功结果被下一结果覆盖，另一个成功结果来源已淘汰
- **THEN** 两种事件分别计数，不把它们计为没有目标或初始化失败

### Requirement: 指标缺失与统计边界明确

每个指标 SHALL 保存版本、单位、窗口、样本数及可用状态。未知、记录缺口和没有发生该类事件 SHALL 区分。分位数 SHALL 采用排序后第 `ceil(p×N)` 项，空样本为 null；中位数在偶数样本下取中间两项均值。窗口边界处未恢复的无效区间 SHALL 标注截断，不能伪造恢复时刻。

#### Scenario: 新版本无需补跟踪
- **WHEN** 完整回放没有发生补跟踪，而原始记录完整
- **THEN** 补跟踪次数为 0，补跟踪耗时为 null 且理由为没有事件，不把它记为零耗时或诊断丢失

### Requirement: 原始证据与运行完整性保留

系统 SHALL 另存每轮身份、原始事件、实际供帧记录、框消息及计算结果。报告 SHALL 区分完整结束、超时、解码错误、诊断缺口、时钟异常和输出失败。丢失必要事件的轮次 MUST NOT 进入正式比较集合。没有正常结束标记不得仅凭文件存在声明完整。JSONL 表示每行一个 JSON 记录，CSV 表示按列组织的数据表。

#### Scenario: 慢样本的结束事件丢失
- **WHEN** 一个长调用有开始事件但没有结束事件，诊断记录存在缺口
- **THEN** 报告耗时未知并使该轮不具备正式比较资格，不删除该样本后生成更好的 P95

### Requirement: 基线显式冻结且候选不覆盖参考

基线是显式选定的参考运行集合。系统 SHALL 按用例分别为基线和候选各要求至少三次独立、完整、合格的运行。每次运行 SHALL 覆盖该用例全部选定帧和完整时间范围。首次基线 SHALL 来自同一用例的实际重跑。系统 MUST NOT 以现场约 388 毫秒、其他录像或其他测试模式的测量代替基线。候选运行及比较 MUST NOT 自动更新基线或覆盖已有输出。

#### Scenario: 候选指标更好
- **WHEN** 候选三轮结果优于参考，维护者只执行比较
- **THEN** 生成该用例的新比较目录，参考运行集合及其校验值不变

#### Scenario: 不同录像不能拼成三轮
- **WHEN** A 有两次合格参考运行而 B 有一次
- **THEN** 两个用例都不足以冻结正式基线，不能把三轮合并为一个参考集合

### Requirement: 不同版本先检查可比条件

正式代码比较 SHALL 要求用例像素和时序、帧选择区间、姿态、模型、算法配置、具体板卡、Runtime/驱动、关键依赖、CPU 策略、并发负载、观测模式及指标口径一致。分析窗口、输入准备方式及独立截止预算 SHALL 属于比较条件。观测协议版本、publish_prediction、los.rate_filter_tau、图像 QoS 和记录话题策略 SHALL 属于比较条件。旧 current-time 与新 capture/pose-time 不得自动进入同一正式比较组。允许并列说明性展示，但 SHALL 明示协议差异及不可比标记，不生成同条件性能通过结论。程序代码身份允许不同。用例 SHALL 按身份及内容匹配，不依赖套件中的位置。差异或必要身份缺失 SHALL 显示不可比原因。模型或算法参数改变 SHALL 进入新的比较组，不得作为原组代码改进结论。

仅当配置显式选择亲和性实验并提供预先冻结的处理清单时，CPU 分配及清单逐项声明的配套身份差异 SHALL 作为实验处理维度校验。处理清单是此次允许差异的精确字段、两侧预期值与来源校验值记录。其余比较条件 SHALL 继续逐项一致。普通比较 MUST NOT 使用此例外。亲和性实验例外 MUST NOT 放宽观测协议版本、消息时间戳、浮点框或视线角（LOS）语义的一致性要求。

#### Scenario: 新模型与旧模型比较
- **WHEN** 输入相同，但候选模型 SHA-256 不同
- **THEN** 报告模型差异及不可比，不自动输出代码性能改善或通过结论

#### Scenario: 同名用例改变区间
- **WHEN** 参考用例为 `[55,75)`，同名候选改为 `[55,70)`
- **THEN** 报告帧选择及范围差异，不把较短运行产生的指标作为原基线的改善

#### Scenario: 旧默认与新默认不同
- **WHEN** 基线使用旧处理时间整数框，候选使用默认采集时间浮点框
- **THEN** 原基线不被覆盖，报告列出时间与精度协议差异；可并列展示运行行为，但不宣布同条件代码性能改进

#### Scenario: 未声明亲和性差异
- **WHEN** 普通版本比较的两侧 CPU 策略不同
- **THEN** 仍报告不可比，不自动推断为亲和性实验

#### Scenario: 已声明实验仍有其他变化
- **WHEN** 亲和性实验允许跟踪从继承范围改为 CPU 5，但候选还改变队列容量或模型校验值
- **THEN** 报告未声明的条件差异并拒绝正式比较，不通过删除整个 CPU 或工具身份对象绕过校验

### Requirement: 自动报告新旧差值及跨轮差异

系统 SHALL 生成中文报告和机器可读 JSON/CSV，列出各轮值、跨轮中位数与范围、新旧差值及变化百分比。差值 SHALL 为候选减基线。基线为零且候选非零时百分比 SHALL 为 null 并说明零基数；两者均零时为 0%。比例差值 SHALL 明确以百分点显示。系统不得平均逐帧耗时倒数作为实际吞吐率。

#### Scenario: 有界百分比及单位
- **WHEN** 最大发布间隔中位数由 400 ms 变为 250 ms，覆盖事件次数由 0 变为 2
- **THEN** 前者报告差值 -150 ms、变化 -37.5%；后者报告差值 +2、百分比 null 和零基数说明

### Requirement: 比较结果与通过判定分离

系统 SHALL 默认报告增加、减少、不变及不可比，不生成未经定义的总体质量评分。性能通过判定仅 SHALL 使用显式、版本化的指标门槛；未提供门槛时报告未设置判定规则。门槛变更 SHALL 可追溯且不得随候选结果自动调整。异步结果允许变化，不要求新旧逐帧 CSV 字节一致。

#### Scenario: 一项变快但输出减少
- **WHEN** 候选更新耗时降低，同时有效框比例降低，且没有通过判定规则
- **THEN** 分别展示两项变化并标记未设置判定规则，不用单一速度指标宣布整体改进

### Requirement: 目标平台与总截止时间明确

真实模型和性能比较 SHALL 在指定的同一块 HZ-RK3576_WuKong Board、系统 RKNN Runtime 2.3.2 和 RKNPU 驱动 0.9.8 上执行。每轮 SHALL 具有外部控制器实施的有限截止时间。截止 SHALL 由完整选定时间长度及配置中独立的准备和收尾预算确定，并在运行前固定、记录。帧选择区间 MUST NOT 被作为准备或程序运行超时。长录像不得继续使用固定 120 秒截断。ARM64 容器和无设备测试不得替代生产板结论。工具不得自动改变正式服务、频率策略或系统 Runtime。

#### Scenario: 尚未完成的超时运行
- **WHEN** 单次运行达到其已记录的截止时间仍未完成
- **THEN** 控制器结束隔离测试实例并保存不完整原因，该轮不进入正式基线；不得扩大截止时间继续等候

#### Scenario: 选择二十秒不代表程序只能运行二十秒
- **WHEN** 配置选择 `[55,75)`，准备使用 45 秒且未超过独立准备预算
- **THEN** 工具仍执行全部选定帧的二十秒回放，不因程序已运行二十秒而提前结束

### Requirement: Superseded requests reconcile without invented inference

被替换请求是已接受但执行前被更新输入取代的请求。回归收集 SHALL 保留其取消原因及后继请求身份。替换次数 SHALL 与拒绝、执行、正常无目标检测及清理取消分别计数。

#### Scenario: Pending request replaced twice
- **WHEN** A 正在执行，已接受的 B 被 C 替换，C 又被 D 替换
- **THEN** B 和 C 各有一个被替换终态，D 保留其接受身份，B 和 C 均不增加推理次数或无目标次数

#### Scenario: Cancellation record missing
- **WHEN** B 已接受但从未执行，且既没有替换终态，也没有清理取消终态记录
- **THEN** 该轮仍为不完整，并被排除在正式比较之外

### Requirement: Comparison metadata and recovery pixels have separate availability

来源比较元数据包含用于比较的来源身份与框；恢复像素是重新初始化所需的来源图像。报告 SHALL 区分来源比较元数据不可用和来源图像已淘汰。报告 SHALL 保留与结果关联的比较依据、实际重叠度、恢复资格及未确认计数变化。

#### Scenario: Image miss with usable metadata
- **WHEN** 请求 62 读取来源帧 744 时，历史图像已推进至帧 748–777，且来源元数据给出的交并比为 0.584
- **THEN** 报告保留历史图像未命中，标记元数据可用，记录重叠度 0.584；除非实际执行初始化且失败，否则不将该事件标为初始化失败

#### Scenario: Missing comparison does not mean no target
- **WHEN** 正检测结果因必要元数据不可用而不能比较
- **THEN** 报告记录检测到了目标以及比较不可用，不将其记为已完成的无目标检测或测得的零重叠

### Requirement: Age evidence preserves original time and statistical boundaries

报告 SHALL 在对应时间戳已知时，分别统计排队等待、检测执行及来源采集到结果消费的年龄。无法确定的时间关系 SHALL 保持未知。年龄证据 MUST NOT 暗示存在按结果年龄拒绝的策略。

#### Scenario: Long queue followed by short detection
- **WHEN** 请求排队约 497 ms，随后执行约 73 ms
- **THEN** 报告分别保留两个时间区间，并在计算总年龄时计入结果消费前的延迟

### Requirement: Version comparisons preserve measurement compatibility

正式比较 SHALL 标明请求处置及元数据可用性指标的定义。缺少新字段的历史日志 SHALL 将该字段报告为不可用。除非明确变更指标版本并声明口径变化，既有指标 SHALL 保留其定义。新增观测证据 SHALL 显式版本化。旧日志缺少浮点发布框、LOS 或独立话题结果时，这些字段 SHALL 标为 unavailable；系统 MUST NOT 用整数显示框反推原始小数观测。未识别的新格式 SHALL 明确拒绝，而不是按旧布局解析。

#### Scenario: Reference predates metadata availability records
- **WHEN** 参考日志记录了历史图像未命中，但没有独立元数据可用性字段
- **THEN** 新字段在参考版本中为不可用，既有可比较指标仍可独立使用，且不伪造元数据成功次数

#### Scenario: 旧日志没有 LOS 证据
- **WHEN** 读取格式 1 的旧诊断记录，而候选使用包含浮点观测证据的新格式
- **THEN** 按各自版本解析，旧 LOS 指标为 unavailable，旧整数框不能冒充新协议下的精确发布框

### Requirement: Controlled evaluation includes costs of the new arbitration

Code comparisons SHALL hold the cases, effective models, tracker settings, board, runtime, driver, and run qualification rules fixed. A declared model comparison SHALL hold the same conditions fixed except for the declared model roles. Reports SHALL include output continuity, publication intervals, recovery work, request latency, superseded request counts, and process memory. Unlabeled recordings MUST NOT substantiate accuracy or ground-truth loss recognition latency.

#### Scenario: More valid output with unchanged watchdog
- **WHEN** a candidate raises the valid output ratio while unusable results keep resetting the existing watchdog
- **THEN** the report records both observations and makes no claim about bounded confirmation age or correct tracking

### Requirement: 单配置文件驱动回归套件

回归套件是配置中按顺序列出的独立录像用例集合。公开测试入口 SHALL 只接收一个配置文件路径。测试操作、录像列表、文件路径、重复次数、运行条件及比较设置 SHALL 来自该配置。系统 MUST NOT 接受旧命令行测试参数或环境变量对这些字段的覆盖。构建脚本和测试框架自身的参数不属于此接口。

#### Scenario: 一份配置列出两段录像
- **WHEN** 维护者传入一份包含两个用例和三次重复的配置
- **THEN** 工具读取该配置并按声明的两个用例建立运行计划，不要求另传 `--fixture`、`--rounds` 或 `--output`

#### Scenario: 命令行覆盖被拒绝
- **WHEN** 维护者在配置路径之外传入 `--rounds 5`
- **THEN** 工具在准备输入或加载模型前拒绝，并提示把重复次数写入配置

### Requirement: 配置校验及快照

系统 SHALL 在执行前校验整份配置及全部用例的必要输入。空列表、重复用例身份、未知字段、无效区间及输出冲突 SHALL 指明字段位置并拒绝。配置中的相对路径 SHALL 相对于配置文件所在目录解析。每次操作 SHALL 保存原配置及解析后的不可变快照，后续执行不得重新读取外部配置而改变计划。

#### Scenario: 后续用例配置无效
- **WHEN** 第二个用例的区间终点小于起点
- **THEN** 工具报告第二项对应字段，且不先运行第一个用例

#### Scenario: 执行期间原配置被修改
- **WHEN** 第一个用例执行期间，外部配置的第二个用例区间被改写
- **THEN** 第二个用例仍使用本次操作已保存的区间，报告保留该快照身份

### Requirement: 省略帧选择区间即选择全部帧

帧选择区间（frame-selection interval）表示源录像时间轴上的选帧范围。系统 SHALL 接受可选 `frame_selection_interval`，其中必须同时提供 `start_seconds` 和 `end_seconds`。`end_seconds` SHALL 接受数值或显式标记 `end`；标记 SHALL 解析为已验证的录像结束边界。省略整个字段 SHALL 选择该录像全部解码帧。系统 MUST NOT 将该字段解释为程序运行时间限制。显式 null、空对象、缺少一端或没有选中任何帧 SHALL 拒绝。

#### Scenario: 显式半开区间
- **WHEN** 配置为 `[55,75)`，源帧时间包含 54.999999、55、74.999999 和 75 秒
- **THEN** 仅选择 55 秒和 74.999999 秒的帧，准备及模型加载耗时不改变选帧结果

#### Scenario: 整段录像超过二十秒或一百二十秒
- **WHEN** 一段可完整解码的录像长 180 秒，且其配置省略 `frame_selection_interval`
- **THEN** 计划包含该录像所有帧和完整时间边界，不在 20 秒或 120 秒处截断选帧

#### Scenario: 每项独立处理省略值
- **WHEN** 用例 A 指定 `[55,75)`，用例 B 省略区间
- **THEN** A 只选择指定范围，B 选择自己的全部帧，不继承 A 的边界

#### Scenario: 从指定起点到录像结束
- **WHEN** 区间配置为 `start_seconds: 165, end_seconds: end`
- **THEN** 选择源时间不小于 165 秒的全部帧，包含最后一个解码帧，并在准备记录中保存解析出的数值终点；源录像不足以选中任何帧时拒绝

### Requirement: 指定外场四用例配置

系统 SHALL 提供四个独立外场用例配置项，源目录为 `/Users/mazhehua/Desktop/乌兰察布测试数据/叠框视频_20261010`。三个来自同一录像的区间 SHALL 各自重新初始化状态并建立独立基线。指定叠框视频的像素 SHALL 作为输入身份，不得静默替换为未叠框版本。媒体不可访问或配套时序、姿态不满足正式运行条件时 SHALL 报告缺失，不声明准备或实机验收成功。

2026-10-16 用户明确豁免本次 test-02 实机运行。四项配置和全部帧能力 SHALL 继续保留；本次续跑 SHALL 仅列出三个 test-03 区间，各三次新参考和三次新候选，共十八轮，准备预算固定为 3600 秒、收尾为 10 秒。报告 SHALL 显式标记 test-02 为用户跳过、未通过本次实测，不把旧失败或其他用例算作其合格运行。

#### Scenario: test-02 全帧用例
- **WHEN** 准备用例 `wlcb-1605-whole`
- **THEN** 来源为指定目录的 `test-02-20260929-1605.叠框.mp4`，配置省略 `frame_selection_interval`，选择该文件全部帧并保留末帧

#### Scenario: test-03 第一段
- **WHEN** 准备用例 `wlcb-104206-020-035`
- **THEN** 来源为指定目录的 `test-03-20260929-104206.叠框.mp4`，仅选择源时间满足 `20 <= pts < 35` 秒的帧

#### Scenario: test-03 第二段
- **WHEN** 准备用例 `wlcb-104206-100-130`
- **THEN** 来源为同一指定 test-03 文件，仅选择源时间满足 `100 <= pts < 130` 秒的帧；不继承第一段的跟踪状态

#### Scenario: test-03 第三段
- **WHEN** 准备用例 `wlcb-104206-165-end`
- **THEN** 来源为同一指定 test-03 文件，选择源时间不小于 165 秒至正常录像结束的全部帧；不把该区间当成 165 秒运行超时

### Requirement: 多用例串行隔离

系统 SHALL 按配置顺序逐用例、逐轮串行执行。前一轮的模型、图像缓存、队列和隔离子进程释放后 SHALL 才启动下一轮。输出 SHALL 按用例身份和轮次隔离。单轮失败 SHALL 保留原因，并在资源已回收时继续后续计划；不能确认资源已回收时 SHALL 停止套件并列出未执行项。

#### Scenario: 两段录像不继承状态
- **WHEN** 用例 A 结束时已有跟踪目标，随后运行 B
- **THEN** B 从自己的首个选中帧重新检测，不能读取 A 的检测结果、历史帧或跟踪状态

#### Scenario: 失败轮不隐藏后续计划
- **WHEN** A 的一轮解码失败且其资源已回收
- **THEN** 保存 A 的失败证据并继续后续计划，套件最终结果包含该失败

### Requirement: 套件报告逐用例保留结论

系统 SHALL 为每个用例生成独立比较，并生成包含全部计划用例的汇总报告。参考集合、候选集合及门槛 SHALL 按用例身份匹配。缺少用例、必要窗口不同或任一项不完整 SHALL 显式呈现。系统 MUST NOT 跨录像合并样本、平均百分比或用其他用例改善抵消失败。没有门槛时 SHALL 保留未设置判定规则的状态。

#### Scenario: 一项改善而另一项缺少候选
- **WHEN** A 有完整比较且发布间隔减少，B 没有三次合格候选运行
- **THEN** 汇总分别显示 A 的变化及 B 的不完整原因，不宣布整个套件通过

### Requirement: 测试供帧线程放置可验证

系统 SHALL 接受可选的 `run.settings.supplier_cpu`，其含义是只允许测试供帧线程运行的一个 CPU 编号。省略 SHALL 保持继承行为。指定值 SHALL 为非负整数，且板端预检 SHALL 要求它在线并位于控制器的允许 CPU 集合。系统 SHALL 在回放时钟建立前设置并核对供帧线程的实际 CPU 集合。失败 SHALL 拒绝回放，不静默回退。请求值 SHALL 进入比较条件，实际线程身份、调度策略及 CPU 集合 SHALL 保存为独立证据。此设置 MUST NOT 改变生产策略、频率、跟踪线程放置或原供帧有效性限制。

#### Scenario: 明确使用一个允许的隔离核心
- **WHEN** 控制器允许 CPU 0–7 且配置 `supplier_cpu: 4`
- **THEN** 仅供帧线程的实际允许集合为 CPU 4，回放时钟在成功回读后建立，参考与候选身份保存相同请求值

#### Scenario: 请求不可用的 CPU
- **WHEN** 请求值为布尔值、负数，或板端不在线/不允许的 CPU
- **THEN** 明确拒绝，不开始回放，也不自动换为其他核心

### Requirement: 成对观测证据可按话题重算

系统 SHALL 保存每对观测的轮次、观测序号、纳秒消息时间、浮点框、LOS 数值及各自有效性。两个发布调用 SHALL 分别具有起止和成功失败证据。重复或倒退抑制 SHALL 有独立原因。浮点发布数值 SHALL 保留 double 精度，不能仅从整数显示框推算。EOF、异常与诊断缺口 SHALL 保持原有完整性规则。正常发布返回 MUST NOT 被当作订阅端已收到。

#### Scenario: 一个 update 发布两个话题
- **WHEN** 一个被消费的更新生成一对 bbox/LOS，两个调用均正常完成
- **THEN** 可关联两条消息及各自调用，不把第二次调用误判为重复 update，也不把消息频率累计成两倍框频率

#### Scenario: 有效框而无效 LOS
- **WHEN** 框有效但缺少合法相机姿态
- **THEN** 框有效率与 LOS 有效率独立统计，不能把无效 LOS 当作目标丢失

### Requirement: OFF 通知与帧结果分开统计

系统 SHALL 将显式 OFF 无效通知标为控制事件，关联轮次而不伪造输入帧或 update 身份。通知 SHALL 保留两个话题各自的调用证据。帧级有效框比例、更新吞吐及帧发布间隔 MUST NOT 纳入该控制通知。重复 OFF 的去重 SHALL 可验证。控制与帧发布之间的缺口 MUST NOT 被解释为算法 TargetLost。

#### Scenario: 一轮最后的停止通知
- **WHEN** 一轮发布了 90 对帧观测并在 OFF 时尝试一对无效控制通知
- **THEN** 帧观测仍统计为 90 对，通知单列；不能因为停止通知使帧级有效框比例下降或吞吐增大

### Requirement: 回归职责策略显式启用

系统 SHALL 通过单一套件配置接受可选、版本化的回归 CPU 亲和性策略。亲和性表示线程允许执行的 CPU 集合。省略策略 SHALL 保留既有行为及 `supplier_cpu` 语义。绑定策略 SHALL 明确控制、跟踪、YOLO、日志进程及监督范围。未知字段、非法核心、与供帧请求冲突或外部生产策略冲突 SHALL 在回放前拒绝。该功能 MUST NOT 修改生产默认映射、接口、频率、优先级、模型或算法。

#### Scenario: 启用指定回归映射
- **WHEN** 合法配置指定供帧 4、跟踪 5、YOLO 6、日志进程 7、控制 1、监督范围 0–3
- **THEN** 受管入口按该配置设置并读回实际范围，生产策略文件字节保持不变

#### Scenario: 保留旧供帧配置
- **WHEN** 配置只有 `supplier_cpu: 4` 而没有新的职责策略
- **THEN** 继续只约束供帧，不增加跟踪、YOLO、日志或控制绑定

#### Scenario: 外部策略不能覆盖配置
- **WHEN** 环境设置了与本次显式回归策略冲突的 `DRONE_TRACKER_CPU_CONFIG`
- **THEN** 启动报告冲突，不采用环境覆盖套件快照，也不静默忽略冲突

### Requirement: 供帧就绪与回放放行分离

受管线程 SHALL 在工作前完成绑定及实际掩码核验。供帧线程 SHALL 在控制与跟踪范围缩小前获得合法的创建范围并完成就绪握手。就绪 SHALL 不供应帧或建立回放时钟。全部缓存像素验证和模型就绪后 SHALL 才放行供帧。任一握手失败或取消 SHALL 回收停驻线程。系统 MUST NOT 以当前单核继承范围替代初始授权范围，也不得越过初始允许集合、在线状态或内核控制组限制扩大范围。

#### Scenario: 跟踪与供帧使用不同核心
- **WHEN** 初始合法范围为 0–7，供帧请求 4，跟踪请求 5
- **THEN** 供帧在控制与跟踪缩小范围前确认 CPU 4 并停驻；回放开始时跟踪实际为 CPU 5，供帧仍为 CPU 4

#### Scenario: 内核只允许 CPU 5
- **WHEN** 初始允许集合或控制组有效集合不含 CPU 4，而配置请求供帧 4
- **THEN** 预检失败，不尝试扩展到 4，也不产生有效回放时钟

#### Scenario: 准备后模型构造失败
- **WHEN** 供帧已就绪但后续模型加载失败
- **THEN** 供帧不发送任何帧，退出路径能唤醒并回收停驻线程，不留下孤立子进程

### Requirement: 实际工作位置可关联

系统 SHALL 保存受管角色的进程标识、线程标识、请求范围、读回掩码、调度策略及单调时间。执行 CPU 是采样点当时实际运行的核心编号。系统 SHALL 对更新起止、恢复初始化、实际补跟踪步及 YOLO 关键执行点记录执行 CPU，并关联轮次、更新或请求身份。观测 SHALL 使用预分配、有上限的存储，记录容量、采样规则、丢失或溢出及观测耗时。必要证据缺失、掩码不符或有损观测 SHALL 拒绝放置验收。

#### Scenario: 一次恢复包含二十个补跟踪步
- **WHEN** 绑定候选的一次更新执行二十个实际补跟踪步
- **THEN** 可以用同一轮次及更新身份关联各步的执行 CPU、阶段耗时和跟踪线程读回 CPU 5；不能用文件中写有 CPU 5 代替工作点证据

#### Scenario: 观测缓存溢出
- **WHEN** 实际观测条数超过预先声明容量
- **THEN** 报告溢出数量及该轮证据不完整，不静默覆盖旧记录或扩大成功声明


#### Scenario: 准备范围与已登记角色范围按时间区分
- **WHEN** 控制线程在准备阶段允许 0–7，之后登记读回 CPU 1，外部扫描可能跨越该登记时点
- **THEN** 保留每个线程读取开始时间；登记前的原范围不冒充回放掩码改变，登记时点及之后读到不符合已登记范围的掩码仍使验收失败

### Requirement: 库辅助线程单独观测

系统 SHALL 在模型就绪及计时回放期间保存实际线程清单、线程标识、名称、掩码和已知所属进程。受管角色 SHALL 与无法直接识别职责的库内部线程分开呈现。未归属线程 SHALL 明示未知，不假定 RKNN、OpenCV 或 ROS 中间件的固定线程数或最终掩码。供帧、跟踪、YOLO 及日志的验收 SHALL 基于各自实际证据。系统 MUST NOT 为实现本功能增加生产线程或通过猜测线程编号批量绑定库线程。

#### Scenario: 推理库产生额外线程
- **WHEN** 运行时发现没有受管角色登记的三个线程
- **THEN** 报告三个实际线程及各自掩码，保留未知归属；不宣称它们都在 YOLO CPU 6 上

#### Scenario: 预解码线程结束
- **WHEN** FFmpeg 使用八个解码线程完成全部输入准备，随后进入计时回放
- **THEN** 准备阶段与回放阶段线程清单可区分，不把八个解码线程计作回放持续计算工作

### Requirement: 亲和性实验身份与失败门槛完整

亲和性实验 SHALL 保存版本化处理清单及其校验值。清单 SHALL 固定两侧源码、二进制、项目库、构建环境、共同观测工具和允许变化字段的精确值。清单仅 SHALL 接受亲和性及经审阅的配套身份差异。输入、模型、算法、Runtime、驱动、外部依赖、负载条件和指标定义 MUST 保持一致。诊断协议、CRC 校验、事件配对、完整结束、截止和供帧迟到限制 SHALL 保持原有判定。

#### Scenario: 工具身份差异被审计
- **WHEN** 两个源码树的回归驱动文件校验值不同，且差异逐文件对应已冻结的亲和性实现或共同观测接入
- **THEN** 实验报告保留原始两侧身份、允许字段路径、预期值和差异来源；任何额外文件变化仍使其不可比

#### Scenario: 诊断记录损坏
- **WHEN** 绑定轮的 CPU 证据正确但原始诊断 CRC 校验失败
- **THEN** 该轮仍不合格，不能以放置成功覆盖诊断失败

### Requirement: 新鲜未绑定与绑定对照完整保留

本次验收 SHALL 对三个既有 test-03 区间各执行三轮新未绑定参考及三轮新绑定候选，共十八轮。两侧 SHALL 使用不同且可追溯的源码和二进制身份。共同观测接入 SHALL 在两侧一致，参考 SHALL 明示算法基线及观测补丁。两侧供帧 SHALL 固定 CPU 4，保持全帧预解码、准备预算 3600 秒、收尾预算 10 秒、迟到界限 50000 微秒和队列容量 32。历史记录 MUST NOT 冒充新运行。test-02 SHALL 保持用户跳过。

#### Scenario: 比较三个既有区间
- **WHEN** 执行 `[20,35)`、`[100,130)`、`[165,end)` 的本次计划
- **THEN** 每个区间独立拥有三份新参考和三份新候选，保留原输入像素、姿态、模型和参数；各轮不继承前轮跟踪状态

#### Scenario: 慢轮或零有效框
- **WHEN** 某一轮合法完成但恢复很慢或没有有效框，另一轮超时
- **THEN** 前两类仍保留原始值并参与各自合法统计，超时轮保留失败原因；不删除失败轮后宣称原定十八轮全部合格

### Requirement: 放置验收与收益结论分离

报告 SHALL 逐区间给出各轮计数、中位数、范围、候选减参考的差值及百分比。报告 SHALL 包含更新、YOLO、请求排队、恢复工作量、输出连续性、内存和实际 CPU 证据。无预先声明的版本化门槛 SHALL 标记未设置判定规则。报告 MUST NOT 因绑定成功宣称准确率、性能提高或 NPU 与内存争用已隔离。板端环境恢复 SHALL 有可核查证据后才完成本次验收交付。

#### Scenario: 绑定成功但结果分散
- **WHEN** 所有受管工作点均位于预期核心，而三轮恢复耗时仍明显波动
- **THEN** 报告放置已确认及耗时原始分布，不强行归因为调度，也不宣布整体性能通过

### Requirement: 两侧共同保持已验证像素的独立供应

Gray8 表示每像素一个字节的八位灰度图。HostFrame 是 RK3576 后端实际拥有图像与时间戳的帧对象。

回归供帧 SHALL 共享已完成校验且不再修改的完整 Gray8 缓存，避免在计时供应中再次分配整幅像素。共享帧 SHALL 保持真实 HostFrame 后端类型、像素、步长和原时间戳。源 SHALL 保留完整缓存直到停止。帧及读取视图 SHALL 通过自身所有权在源清理后继续有效。生产深复制接口 SHALL 保持原有独立复制行为。该支持修复 SHALL 同时进入参考及候选，且 SHALL 作为独立共同补丁保存；参考 SHALL 明示共同观测与共同供帧支持修复。

#### Scenario: 已验证像素经过原时间轴供应
- **WHEN** 全部缓存校验成功并按原计划供应三帧
- **THEN** 三帧仍按原时间戳进入原队列；计时供应不向 OpenCV 申请新像素存储，不改变队列拒绝及帧计数

#### Scenario: 源清理后仍持有帧或视图
- **WHEN** 消费者保留一帧，源停止并清空缓存，随后帧也被释放但读取视图仍存活
- **THEN** 读取视图仍可读取原像素和步长，正式生产深复制仍与调用方像素独立

#### Scenario: 没有可保留所有权的外部缓冲
- **WHEN** 调用方请求保留一个没有引用计数所有权的外部 Gray8 缓冲区
- **THEN** 接口拒绝该请求，不返回可能悬空的帧

### Requirement: Optional frame labels are verified with the recording

A case SHALL accept optional `ground_truth.labels` as newline-delimited JSON. For a labeled excerpt it SHALL accept `ground_truth.video` and the zero-based `ground_truth.source_start_frame` together. Preparation SHALL verify the mapping by frame order, dimensions, presentation timestamps, and decoded luminance pixels. The suite SHALL require exactly one matching label row for each selected source frame.

#### Scenario: Full recording and excerpt
- **WHEN** a label file describes the full source recording and only `ground_truth.labels` is supplied
- **THEN** label frame zero maps to source frame zero

#### Scenario: Verified nonzero excerpt
- **WHEN** a labeled video starts at source frame 120 and the selected source frames are 122 through 126
- **THEN** the fixture includes label rows 2 through 6 only and records both source and fixture frame identities

#### Scenario: Unproven excerpt
- **WHEN** an excerpt has the same frame count as the expected source span but different luminance pixels or presentation timing
- **THEN** fixture preparation fails before the case can run

#### Scenario: Missing or duplicate frame row
- **WHEN** a label file omits a selected frame or repeats an index
- **THEN** fixture preparation fails and identifies the invalid input

### Requirement: An empty label row records balloon absence

Each label row SHALL provide a zero-based `frame_index`, clip-relative `timestamp_seconds`, and `ground_truth` array. An empty array SHALL mean the balloon was absent. A present frame SHALL contain one `balloon` box in `bbox_xyxy_inclusive` format. Coordinates SHALL include both endpoint pixels and lie inside the frame. The suite SHALL reject malformed labels and multi-object rows. Scoring SHALL use box annotations.

#### Scenario: One-pixel target and a negative frame
- **WHEN** one row contains the balloon box `[10,20,10,20]` and the next row contains `ground_truth: []`
- **THEN** the first row supplies a one-pixel box and the second supplies a target-absent frame

### Requirement: Verified labels are reproducible scoring inputs

The prepared fixture SHALL retain the selected labels, their validated frame mapping, and checksums for the label inputs and derived labels. Both cohorts of a comparison SHALL use the same label and scoring identities. The scoring identity SHALL identify the formulas and matching rules. Missing or altered required evidence SHALL prevent formal scored comparison.

#### Scenario: Labels change after preparation
- **WHEN** the label rows in an existing fixture are edited without regenerating the recorded fixture
- **THEN** validation reports the checksum mismatch before replay and the fixture cannot produce qualified results

#### Scenario: Different annotation versions on each side
- **WHEN** two qualified run sets differ in their label or scoring identity
- **THEN** the comparison reports the differing identity and marks the case incomparable

### Requirement: Score the published box for the labeled source frame

Scored runs SHALL use capture-time floating-point box observations from completed publish calls. The suite SHALL join evidence by the source frame identity and retain one per-frame scoring record. Known skipped frames, suppressed publications, invalid boxes, and misplaced valid boxes SHALL have distinct outcomes. The suite SHALL exclude OFF control messages. Ambiguous or missing required diagnostics SHALL disqualify the scored run.

#### Scenario: Delayed publication and a skipped frame
- **WHEN** frame A's box is published after the capture time of frame B and B is recorded as skipped
- **THEN** A's box is scored on A and B has a skipped-frame outcome

#### Scenario: Incomplete publication diagnostics
- **WHEN** a required observation payload or publication record is missing
- **THEN** the run is ineligible for formal scored comparison and the report identifies missing evidence

### Requirement: Visible-frame success uses two overlap cutoffs

Intersection over union (IoU) is the area shared by two boxes divided by the area covered by either box. The suite SHALL independently count visible frames with IoU at least 0.50 and at least 0.75. Each rate SHALL divide its hits by all selected visible frames in the window. Visible frames with a known missing box SHALL be misses. The suite SHALL report each cutoff's hits, denominator, and rate.

#### Scenario: Partial overlap and a skipped visible frame
- **WHEN** two selected frames contain a balloon, one has a valid box with IoU 0.62, and the other is skipped
- **THEN** success is 1 of 2 at 0.50 and 0 of 2 at 0.75

### Requirement: Coverage, placement, and false tracks have separate denominators

The suite SHALL report valid-box coverage over visible frames. For visible frames with valid boxes, it SHALL report overlap success at both cutoffs and center error in pixels. For absent frames, it SHALL report the rate of valid published boxes over all absent frames. A rate with an empty denominator SHALL be unavailable with a reason.

#### Scenario: Mixed visibility with a false track
- **WHEN** two frames are labeled absent and only the first has a valid box
- **THEN** the false-track rate is 1 of 2 and neither frame enters a visible-frame metric

#### Scenario: Continuous visibility
- **WHEN** every frame in a window is labeled visible
- **THEN** the window reports visible-frame scores and marks the false-track rate unavailable

### Requirement: Acquisition is measured against labeled visibility

At each IoU cutoff, the suite SHALL measure time from the start of each continuous visible interval to its first hit. It SHALL distinguish initial acquisition from reacquisition after confirmed absence. It SHALL report visible miss streaks. Durations SHALL use source timestamps and report intervals that end without a hit. Publication latency SHALL remain a separate measurement.

#### Scenario: Balloon returns
- **WHEN** a balloon returns at source time 1.000 seconds and the first valid box with IoU of 0.75 follows at 1.032 seconds
- **THEN** the first hit ends the reacquisition period at both cutoffs after 32 milliseconds if no earlier box passed either cutoff

#### Scenario: No hit before the end of visibility
- **WHEN** a visible interval ends without a hit at 0.75
- **THEN** the suite reports an interval without acquisition at 0.75 and retains its observed duration

### Requirement: Runs can select a verified model bundle

The suite SHALL accept an optional `run.model_bundle` manifest of the detector and three NanoTrack files. Each of the four unique model roles SHALL declare a file path and SHA-256 checksum. The suite SHALL verify the effective files before timing starts and SHALL record their checksums in the run's comparison identity. The recording's model identities SHALL remain traceable. The existing board loaders SHALL determine model compatibility.

#### Scenario: Replacement detector on the existing fixture
- **WHEN** a complete bundle specifies a new compatible YOLO model with a matching checksum and the three recorded NanoTrack models
- **THEN** the suite runs the new YOLO model on the original fixture and records the effective checksums

#### Scenario: Omitted bundle
- **WHEN** the run does not specify a model bundle
- **THEN** the run selects the recorded models and can relocate identical model files through the existing `model_paths` setting

#### Scenario: Invalid model input
- **WHEN** a role is missing, a file changes after declaring its checksum, or a selected bundle cannot load on RK3576
- **THEN** replay never starts and the round records a model input or compatibility failure

### Requirement: Explicit model comparisons isolate declared model changes

The suite SHALL accept an explicit model comparison containing both expected bundle manifests and the exact changed roles. Every round SHALL match its side's declared model checksums. At least three independent qualified rounds per side and case SHALL use the same build and other conditions. An unexpected difference SHALL make the result incomparable and identify the field. A case MUST NOT combine model comparison and a CPU affinity experiment.

#### Scenario: YOLO-only comparison
- **WHEN** three qualified reference and three qualified candidate rounds use the same build, fixture, labels, settings, and board and replace only the declared YOLO role
- **THEN** the comparison identifies both bundles and reports per-clip runtime and scoring deltas

#### Scenario: Unexpected tracker or model change
- **WHEN** the comparison declares a YOLO-only swap and the candidate also changes a NanoTrack role or a tracker parameter
- **THEN** the comparison identifies the extra change and is incomparable

#### Scenario: Fewer than three qualified rounds
- **WHEN** one model cohort has two qualified rounds and a failed third round
- **THEN** the comparison retains the failure and provides no formal model delta for the case

#### Scenario: No model comparison declaration
- **WHEN** an ordinary code comparison has different effective model checksums on its two sides
- **THEN** it reports the model difference and marks the runs incomparable
