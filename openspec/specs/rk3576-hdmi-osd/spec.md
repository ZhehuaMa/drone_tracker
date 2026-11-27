# RK3576 HDMI OSD 规格

## Purpose

在生产 RK3576 板上将进程内配对图像、目标框及遥测输出到 HDMI。明确可选构建、显示格式、故障清理和部署验收边界，使新增显示能力不会强迫既有无显示部署引入外部仓库或改变跟踪行为。

## Requirements

### Requirement: OSD 由本仓库独立构建和部署

OSD 源码 SHALL 在本仓库内维护。构建与运行 MUST NOT 要求外部参考仓库、外部 OSD 可执行程序或第二个采集程序。生产安装入口 SHALL 仍为 `drone_tracker_node`。

`DRONE_TRACKER_BUILD_OSD` SHALL 默认为 OFF。关闭时 SHALL 不新增显示硬件库依赖。开启时 SHALL 仅支持 RK3576，且缺少显示开发依赖时明确报告。公共算法和帧接口 MUST NOT 暴露或传递链接显示硬件实现。可选低层反馈 SHALL 由 `DRONE_TRACKER_OSD_LOW_LEVEL_FEEDBACK` 显式启用，默认关闭。

#### Scenario: 既有构建环境没有显示 SDK
- **WHEN** 使用默认 OSD 关闭构建
- **THEN** 既有节点和测试可按原依赖构建，不查找新增的显示 SDK 或 quadrotor_msgs

#### Scenario: 外部仓库不存在
- **WHEN** 环境具备已声明的目标 SDK 但不存在参考仓库目录
- **THEN** OSD 开启构建仍可完成，安装后的程序不引用该仓库路径

### Requirement: 显示配置独立且不可静默降级

运行参数 `osd.enabled` SHALL 默认为 false。默认显示请求 SHALL 为 `/dev/dri/card0` 上的 `HDMI-A-1`、720×480、名义 60 Hz。实际刷新允许设备提供的约 59.94 Hz 模式，并 SHALL 记录实际值。系统 SHALL 校验配置、设备、模式和所需显示层能力。请求不可满足时 SHALL 明确失败，不静默选择其他输出。

全部 `osd.*` 参数 SHALL 为启动配置，运行期修改明确拒绝。OSD 未编译却请求启用 SHALL 在初始化报错。显式启用时显示初始化失败 SHALL 回收部分资源并报告节点初始化失败。OSD 关闭时 SHALL 不打开显示设备、不启动渲染线程。

#### Scenario: 请求启用但未编译
- **WHEN** OSD 关闭构建收到 `osd.enabled=true`
- **THEN** 初始化失败并说明缺少构建能力，不声称 HDMI 已开启

#### Scenario: 显示设备被占用
- **WHEN** 显式启用 OSD 但无法取得所需显示设备控制权
- **THEN** 报告设备及原因并清理，不自动停止桌面服务或修改系统设置

### Requirement: 启动 OSD 前必须关闭桌面显示

部署人员或外部启动流程 MUST 在启动 `osd.enabled=true` 的节点前停止桌面显示服务。关闭桌面显示表示桌面服务停止且桌面进程释放目标显示设备，不是仅关闭窗口或使屏幕变黑。部署流程 MUST 确认目标显示设备已由桌面释放，才能启动 OSD。

OSD 初始化 SHALL 可靠取得或验证独占显示控制权，即确认本后端拥有目标设备的显示控制权且不与桌面共享占用。系统 MUST NOT 仅依据 `drmIsMaster()` 返回成功判定满足这一条件。无法确认独占控制权时，系统 SHALL 清理部分资源并拒绝节点初始化。错误信息 SHALL 包含设备、失败原因及关闭桌面并确认设备释放后重试的提示。节点 MUST NOT 自行停止或恢复桌面服务。

OSD 运行期间，部署流程 MUST 保持桌面显示关闭，包括持续预览模式 OFF 后实时预览，以及其他模式 OFF 后冻结画面的阶段。部署人员或外部流程 MUST 在节点退出并释放显示资源后才恢复桌面。

#### Scenario: 桌面仍占用显示设备
- **WHEN** 桌面服务仍运行并占用目标显示设备，用户启动启用 OSD 的节点
- **THEN** 节点拒绝初始化，清理部分资源并提示关闭桌面及确认设备释放，不自行停止桌面服务

#### Scenario: 控制权查询出现误判
- **WHEN** 桌面仍占用目标显示设备，但 `drmIsMaster()` 对 OSD 文件描述符返回成功
- **THEN** 后端不将该返回值作为独占控制权的唯一证据，不满足独占条件时仍拒绝初始化

#### Scenario: 关闭桌面后启动并退出
- **WHEN** 部署人员停止桌面服务并确认设备已释放，再启动启用 OSD 的节点，且其余显示配置有效
- **THEN** 后端取得或验证独占控制权后完成显示初始化，桌面保持关闭，直至节点退出并释放资源后才可恢复

#### Scenario: 采集停止但 OSD 仍显示
- **WHEN** 启用 OSD 的节点收到 OFF，持续预览相机仍显示视频或其他输入显示冻结画面
- **THEN** 桌面继续保持关闭，不把 OFF 当作显示资源已释放

### Requirement: 支持现有只读帧格式与成对显示

显示后端 SHALL 支持 Gray8 和 Bgr8 只读帧，并按实际行跨度读取有效像素。Gray8 显示 SHALL 保持灰度中性，Bgr8 显示 SHALL 保持通道顺序。视频与图形缓冲区 SHALL 归显示侧管理。系统 MUST NOT 为显示新增 Y10 采集解包或重新读取相机。

多个硬件显示层 SHALL 在同一个显示更新中呈现同一版本的视频、框和本地状态。若平台无法提供这一同步能力，系统 SHALL 报告不可用，不降级为可能错配的更新方式。

#### Scenario: 有行填充的灰度图
- **WHEN** 输入宽 1920 像素但每行占用字节数大于 1920
- **THEN** HDMI 不把填充字节当作图像，灰度块的 R、G、B 通道保持一致

#### Scenario: 红蓝色块彩色图
- **WHEN** 输入 Bgr8 红蓝色块和对应框
- **THEN** HDMI 红蓝颜色不交换，框位置符合最终视频缩放矩形

### Requirement: 运行显示故障隔离与安全退出

运行中的显示故障 SHALL 记录明确原因并停止后续显示提交。故障 MUST NOT 改写算法状态或停止既有跟踪和 ROS 发布。首版恢复显示 SHALL 要求重启节点，不自动重连。

退出时系统 SHALL 唤醒并结束显示等待。系统 SHALL 确认设备不再读取缓冲区后释放资源。重复清理 SHALL 安全。程序 MUST NOT 默认改变 CPU 调频、绑核或系统显示服务状态。显式提供线程 CPU 策略时，显示线程 SHALL 在开始工作前按统一策略应用并确认亲和性，显示后端不自行决定核心。未提供策略时 SHALL 保持默认不改变绑核。绑定启动失败 SHALL 按初始化失败处理，不静默降级。

#### Scenario: 显示提交失败
- **WHEN** 运行中显示提交返回错误
- **THEN** 显示后端进入失败状态并记录原因，跟踪与既有 ROS 输出继续按原契约工作

#### Scenario: 等待刷新时退出
- **WHEN** 显示线程正在等待完成事件而节点退出
- **THEN** 等待可被结束或有界超时，资源在设备不再访问后回收，不遗留渲染线程

#### Scenario: 显式指定显示核心
- **WHEN** 统一策略将显示职责指定为 CPU 6
- **THEN** 显示线程在工作前确认 CPU 6，失败时报告初始化错误；运行中显示故障仍保持既有隔离行为

#### Scenario: 未提供线程策略
- **WHEN** 程序没有显式线程 CPU 策略
- **THEN** 显示线程保留原有继承行为，不自行绑核

### Requirement: 验收区分模拟测试与生产板证据

持续预览模式指 RK3576 正式 ROS 相机且 osd.enabled=true。该模式的新生命周期验收 SHALL 遵守 rk3576-continuous-hdmi-stream 的定向时长和场景，MUST NOT 再要求重复本要求中的历史长测；其他模式的下述验收要求保持。

验收 SHALL 包含无硬件的配对、生命周期、遥测过期及故障测试。实际 HDMI 验收 SHALL 在 `HZ-RK3576_WuKong Board` 上进行，不能以开发板 1、2 或参考仓库结果替代。

记录 SHALL 包含板卡、程序与配置身份、模型文件指纹、相机或视频输入、显示模式及依赖版本。系统 SHALL 使用生产板系统 RKNN Runtime 2.3.2 和驱动 0.9.8，不以容器库覆盖系统库。

OSD 启动验收 SHALL 覆盖桌面仍占用时拒绝初始化，以及停止桌面并释放设备后正常初始化。记录 SHALL 包含桌面服务状态、目标显示设备占用与控制权证据，以及退出后资源释放和桌面恢复结果。独立 HDMI 探针通过 MUST NOT 替代真实模型联合负载验收。

非持续预览模式同一进程 SHALL 完成至少 20 轮 ON/OFF 和额外至少 10 分钟持续负载。记录 SHALL 包含 CPU、内存、线程、文件描述符、停止耗时、提交/替换/显示计数，以及 OSD 开关对照的跟踪吞吐。屏幕刷新和新帧率 SHALL 分别记录。未完成或缺少设备的检查 SHALL 明确保留未完成状态。

#### Scenario: 带真实模型的生产板运行
- **WHEN** 非持续预览模式使用已批准模型和明确输入完成启停与持续负载
- **THEN** 报告展示图像框配对、冻结遥测更新、资源趋势和关闭 OSD 的对照结果，不把未捕获目标伪装成模型质量通过

#### Scenario: 只有模拟测试通过
- **WHEN** 缺少生产板或显示设备，只有模拟测试和构建通过
- **THEN** HDMI 与持续负载验收仍为未完成，不标记整个变更实现验收完成

#### Scenario: 持续预览定向验收
- **WHEN** 新相机模式按持续预览能力完成同进程启停和有效联合负载
- **THEN** 报告 OFF 前后新视频递增、目标清除、设备持续占用及退出释放，不把 OFF 当作显示关闭

### Requirement: 显示分段计时由启动参数控制

系统 SHALL 提供默认 `false` 的启动参数 `osd.timing_enabled`。开启时 SHALL 提供显示阶段耗时诊断。关闭时 SHALL 停止新增的样本采集与计时日志。OSD 关闭时 SHALL 不因计时参数开启显示资源。运行期修改 SHALL 明确拒绝。

#### Scenario: 默认运行
- **WHEN** 用户未设置计时参数并启用 HDMI
- **THEN** 保持现有显示与计数日志，不输出新增阶段耗时

#### Scenario: 运行中改变计时开关
- **WHEN** 用户请求运行期修改 osd.timing_enabled
- **THEN** 参数修改被拒绝，提示需要启动时配置

### Requirement: 显示耗时边界可区分且不受校时影响

开启诊断后系统 SHALL 分别报告源图复制、缩放转换、叠加绘制、合成准备、显示提交、显示切换等待和显示处理总耗时。系统 SHALL 使用不受系统时间校正影响的单调时钟测量持续时间。系统 SHALL 区分父区间总耗时与子阶段，避免重复相加。未执行阶段 SHALL 标记为无样本。

系统 SHALL 报告被取出结果的待显示槽等待时间，以及成功显示结果从提交到完成的时间。后者 MUST NOT 被称为采集到屏幕的完整延迟。显示完成事件 MUST NOT 被声称为屏幕像素实际发光时刻。

#### Scenario: 绘制较慢
- **WHEN** 一次成功显示的绘制阶段耗时 400 ms，显示切换等待耗时 10 ms
- **THEN** 两阶段分别报告对应样本，总耗时包含两者且不会将父区间再相加

#### Scenario: 系统时间前跳
- **WHEN** 显示处理期间系统时间前跳一天，单调时钟经过 20 ms
- **THEN** 对应诊断持续时间为 20 ms，不产生一天的延迟样本

#### Scenario: 缩放失败
- **WHEN** 缩放转换发生错误，后续显示提交没有执行
- **THEN** 日志保留失败身份和已测阶段，提交阶段无样本，不伪装为零耗时成功显示

### Requirement: 新画面间隔与显示替换统计可关联

系统 SHALL 测量同一连续显示段内相邻两次新视频成功显示的时间间隔。重复底图和遥测更新 MUST NOT 计为新视频。非持续预览模式的停止、新轮、输入结束或过期等待 SHALL 断开间隔链。持续预览模式 SHALL 仅在视频流结束、重启或进入过期等待时断开间隔链，MUST NOT 因 ON/OFF 重置健康视频序号或间隔。连续段首帧 SHALL 不生成间隔样本。

系统 SHALL 在同一诊断窗口报告轮次、实际窗口时长、提交、替换、成功显示、拒绝和显示更新次数的增量。不同轮次 SHALL 分组。持续预览 SHALL 另以视频流身份关联连续画面，并区分预览/配对包；轮次变化只分组，不重置流计数。系统 MUST NOT 把全部显示更新次数当作新视频帧率。

#### Scenario: 一秒显示两帧
- **WHEN** 同一轮两次新视频成功显示相隔 500 ms，期间重复显示三次底图
- **THEN** 新画面间隔样本为 500 ms，三次底图更新不增加新视频计数

#### Scenario: 停止后重新开始
- **WHEN** 非持续预览模式停止五分钟后开始新轮并显示首帧
- **THEN** 新轮首帧没有前驱间隔，不将五分钟报告为卡顿

#### Scenario: OFF 仍连续显示
- **WHEN** 持续预览 OFF 前配对图像与 OFF 后预览图像相隔 40 ms
- **THEN** 流内新画面间隔保留 40 ms，分组标明跟踪状态和包类型改变，不制造流重启

### Requirement: 显示诊断采用有界周期汇总

系统 SHALL 按约一秒的单调时间窗口汇总诊断。每个阶段 SHALL 给出样本数、平均值、最大值和近似 P95/P99。P95/P99 表示覆盖 95%/99% 样本的耗时界限；输出 SHALL 说明近似分桶精度和溢出含义。无样本 SHALL 明确表示，不输出伪造分位数。

新视频、重复底图及失败样本 SHALL 可区分。诊断 SHALL 使用有界内存，且 MUST NOT 在显示热路径逐帧写日志或文件。日志格式化与输出 MUST NOT 持有显示提交锁。正常停止或显示故障 SHALL 保留不足一秒的最后窗口；强制杀进程和断电不在此保证范围。

#### Scenario: 窗口没有新帧
- **WHEN** 一秒内仅更新冻结底图
- **THEN** 重复底图阶段可有样本，新视频间隔无样本，二者分别报告

#### Scenario: 小样本窗口
- **WHEN** 某阶段一个窗口只有两个样本
- **THEN** 输出 count=2、均值和最大值，并将分位数标为近似值，不宣称精确长尾分布

### Requirement: 计时验证保持原显示语义并提供生产证据

计时开关 SHALL 保持图像框配对、只读像素、单份待显示结果和显示失败隔离语义。验收 SHALL 覆盖模拟时间、替换、停止、新轮、过期等待和失败路径。实机诊断 SHALL 在生产 HZ-RK3576_WuKong Board 完成，并记录程序、配置、模型指纹、输入、显示模式和系统依赖身份。

非持续预览模式实机验收 SHALL 对计时开关各完成至少三轮、每轮至少 60 秒的对照，并报告采集、消费、显示速率与资源变化。吞吐中位数下降超过 5% 时 SHALL 标记测量开销目标未通过并调查。未运行的检查 SHALL 保持未完成，不以模拟或容器结果代替。

#### Scenario: 只有无硬件测试
- **WHEN** 模拟测试通过但尚未在生产板运行
- **THEN** 生产瓶颈和计时开销结论仍标为未验证

#### Scenario: 持续预览生命周期计时
- **WHEN** 持续预览按 rk3576-continuous-hdmi-stream 完成定向检查
- **THEN** 保留既有计时边界、开关和统计定义，使用定向时长，不宣称复验历史六轮计时开销

### Requirement: 可选择且可回退的 OSD 渲染路径

系统 SHALL 提供启动参数 `osd.render_path`，用于选择 RK3576 HDMI OSD 的渲染实现。允许值 SHALL 为 `cached-overlay` 和 `legacy`，默认值 SHALL 为 `cached-overlay`。`cached-overlay` 表示以持久化覆盖层和缩短的视频处理链路生成输出；`legacy` 表示保留变更前的渲染实现，用于对照和现场回退。渲染路径 SHALL 只选择像素处理实现，MUST NOT 选择不同的相机生命周期。持续预览模式选择 legacy 时 SHALL 同样在 OFF 后继续视频。该参数 SHALL 与其他 `osd.*` 参数一样只在启动时生效，运行期修改 SHALL 明确拒绝。

#### Scenario: 默认启用优化路径
- **WHEN** 用户启用 OSD 且未设置 `osd.render_path`
- **THEN** 系统使用 `cached-overlay` 渲染路径

#### Scenario: 启动时选择旧路径
- **WHEN** 用户以 `osd.render_path=legacy` 启动节点
- **THEN** 系统使用变更前的 OSD 渲染路径，并保持已有 HDMI 输出语义

#### Scenario: 拒绝无效路径
- **WHEN** 用户以 `osd.render_path` 的未知值启动节点
- **THEN** 系统以明确的配置错误拒绝启动 OSD，而不是静默选择另一条路径

#### Scenario: 拒绝运行期切换
- **WHEN** 用户请求在节点运行期间修改 `osd.render_path`
- **THEN** 系统拒绝该修改，并继续使用启动时选定的路径

#### Scenario: legacy 不是启停回退
- **WHEN** 持续预览相机选择 legacy，跟踪后收到 OFF
- **THEN** 视频继续并清框，不恢复旧版采集 OFF 行为

### Requirement: 优化路径保持显示语义

`cached-overlay` 路径 SHALL 遵守 `osd-presentation` 能力定义的图像与跟踪结果同帧配对、单待显示项、原子显示、输入停止冻结和状态新鲜度语义。该路径 SHALL 支持已有的 `Gray8` 与 `Bgr8` 输入以及逐行步长。兼容 BGR 输入 SHALL 使用一次同步 RGA 缩放转换；灰度输入 SHALL 允许两次同步 RGA 操作以保持中性色彩。硬件无法表达的行布局 SHALL 在平台边界使用可复用缓冲重排，源读视图 SHALL 保留到同步处理结束。该回退 SHALL NOT 降低以下性能验收门槛。持续预览模式 SHALL 支持无算法结果的预览包，OFF SHALL 清框但继续视频。osd.enabled SHALL 保持启动参数，MUST NOT 将跟踪 OFF 解释为运行期关闭 OSD。渲染路径选择 SHALL NOT 改变 ROS 话题、消息类型、跟踪状态数值或模型处理结果。

#### Scenario: 新视频帧和遥测配对显示
- **WHEN** 一个已消费视频帧及其目标框和跟踪状态进入 `cached-overlay` 路径
- **THEN** HDMI 的同一次可见更新显示该视频帧及与其配对的目标框和状态

#### Scenario: 仅遥测变化
- **WHEN** 没有新视频帧但已有画面的遥测显示内容发生变化
- **THEN** 系统保留当前视频画面，只更新覆盖信息，并在一次原子显示更新后呈现结果

#### Scenario: OSD 关闭后冻结
- **WHEN** 非持续预览输入因 OFF 停止，但 OSD 仍启用
- **THEN** 保留最后实际显示视频并按既有冻结规则处理覆盖信息

#### Scenario: 带填充步长的输入
- **WHEN** `cached-overlay` 路径接收行步长大于可见像素宽度的 `Gray8` 或 `Bgr8` 帧
- **THEN** HDMI 输出的裁剪、颜色和行边界正确，且不读取下一行的填充字节作为可见像素

#### Scenario: 持续预览关闭跟踪
- **WHEN** cached-overlay 相机模式收到 OFF 并继续交付图像
- **THEN** 新视频和无框 OSD 同次更新，原底图位置不留下目标装饰

### Requirement: 优化路径具有独立阶段诊断

当 `osd.timing_enabled=true` 且使用 `cached-overlay` 时，系统 SHALL 周期报告 `source_prepare`、`scale_convert`、`layout`、`overlay_upload`、`commit`、`flip_wait`、`render_total`、`pending_wait`、`submit_to_display` 和 `new_frame_interval`。`source_prepare` 表示从取得源帧读视图到源帧可供图像处理使用的耗时；即使该阶段不发生全帧复制，也 SHALL 产生有效样本。`legacy` 路径 SHALL 继续使用既有 `source_copy` 和既有阶段名称，便于与历史数据对照。

#### Scenario: 收集优化路径阶段数据
- **WHEN** 用户以 `osd.render_path=cached-overlay` 和 `osd.timing_enabled=true` 运行 OSD，且系统持续显示新视频帧
- **THEN** 周期日志包含所有优化路径阶段的样本数、均值和最大值，并能区分源准备与覆盖层上传耗时

#### Scenario: 关闭计时
- **WHEN** 用户以 `osd.timing_enabled=false` 启动优化路径
- **THEN** 系统不采集或输出新增的阶段计时样本

#### Scenario: 旧路径保留历史标签
- **WHEN** 用户以 `osd.render_path=legacy` 和 `osd.timing_enabled=true` 启动 OSD
- **THEN** 周期日志继续报告 `source_copy`，且不把该阶段改名为 `source_prepare`

### Requirement: 优化路径满足生产板流畅度和延迟门槛

系统 MUST 在 HZ-RK3576_WuKong Board、系统 RKNN Runtime 2.3.2、RKNPU 驱动 0.9.8、真实三个模型和固定回放输入的完整跟踪负载下满足本要求。非持续预览模式每次测量 SHALL 运行至少 70 秒，并排除前 10 秒预热数据；`cached-overlay` 与 `legacy` SHALL 在同一板卡、同一系统设置和同一输入下各运行至少三次。持续预览模式新生命周期验收 SHALL 使用 rk3576-continuous-hdmi-stream 的定向窗口，MUST NOT 要求重复原六轮固定回放；有效 ON 窗口 SHALL 仍核对以下数值门槛。不能形成可比有效负载时 SHALL 保留相应项未完成。

稳定阶段中，`cached-overlay` 的 `render_total` 均值 SHALL 不超过 40 ms，第 95 百分位 SHALL 不超过 65.536 ms，HDMI 新视频帧显示速率 SHALL 不低于 25 fps，`submit_to_display` 均值 SHALL 不超过 60 ms。

#### Scenario: 同板 A/B 性能验收
- **WHEN** 非持续预览模式验证人员按固定输入和相同系统设置完成三组 `legacy` 与三组 `cached-overlay` 测量
- **THEN** 报告分别列出每组稳定阶段的 `render_total` 均值和第 95 百分位、HDMI 新视频帧显示速率以及 `submit_to_display` 均值
- **THEN** 三组 `cached-overlay` 测量均满足规定门槛

#### Scenario: 保护跟踪吞吐量
- **WHEN** 比较同板、同输入的 OSD 关闭基线与 `cached-overlay` 满负载结果
- **THEN** 跟踪消费帧率下降不超过 5%，且不出现新增的持续队列积压

#### Scenario: 持续预览性能不以名义刷新替代
- **WHEN** 新相机模式完成同板同模型的 ON 有效窗口与 OSD 关闭基线
- **THEN** 核对既有 render_total、submit_to_display、新视频和吞吐门槛，列出实际窗口，不声称完成原六轮回放

### Requirement: 优化路径通过持续运行和切换验收

持续预览模式 SHALL 按 rk3576-continuous-hdmi-stream 完成定向 ON/OFF 检查，OFF 继续视频而非关闭 OSD。其他模式 SHALL 在生产板完成至少 20 轮业务 ON/OFF 和至少 10 分钟完整跟踪负载；osd.enabled 是启动参数，不要求运行期修改。持续运行期间 SHALL 保持帧与遥测配对正确，不得出现新增的画面撕裂、错误颜色、缓冲复用污染、死锁或进程异常退出。退出或显示设备故障 SHALL 继续遵守已有故障隔离和资源释放要求。

#### Scenario: 重复开启与关闭
- **WHEN** 非持续预览模式在生产板上连续完成 20 轮业务 ON/OFF，OSD 始终启用
- **THEN** 每轮关闭均冻结最后实际显示的视频帧，每轮恢复均能继续显示新的严格配对画面

#### Scenario: 十分钟满负载运行
- **WHEN** 非持续预览模式生产板使用真实模型和固定输入连续运行完整跟踪与 `cached-overlay` OSD 至少 10 分钟
- **THEN** 进程持续运行，画面保持正确，且诊断中不存在持续增长的待显示积压或异常长时间无新画面

#### Scenario: 相机切换保留实时图像
- **WHEN** 持续预览相机完成规定 20 轮跟踪 ON/OFF
- **THEN** 每轮 OFF 清除目标且视频递增，ON 使用新轮配对图像，相机只开流一次

### Requirement: HDMI HUD 采用固定参考版本的默认视觉布局

HDMI HUD 指叠加在视频上的飞行、跟踪和告警图形。系统 SHALL 以 `rk_hdmi_osd` 提交 `3e605a26c7c135b468ef2a3638ffd47144594603` 的 `layout::Layout` 默认配置为 720×480 视觉基准。该基准包括 16×32 点阵主字体、小号辅助字体、白字黑描边、白色四角角标、左上角机名与青色副标题。系统 SHALL 按参考分区显示：左列为高度、地速、航向、卫星与 RSSI 标签；右列为飞行模式、跟踪状态、解锁计时、电池数据及其下方的纬度和经度；上中为返航箭头与距离；下方为时钟、帧序号、消息、持续解锁状态及告警；限时触发提示位于左列副标题下方。RSSI 信号强度条及其百分数 SHALL 位于原左下电量条区域。该区域 MUST NOT 再表示剩余电量。状态色 SHALL 与参考布局一致：Detecting 白、TargetFound 青、Tracking 绿、TargetLost 红。

经纬度、持续解锁状态以及 RSSI 替换显示 SHALL 遵守本能力新增布局要求；这是固定参考布局的显式扩展。

对于有效数值，显示单位与格式 SHALL 遵守参考布局，包括地速 km/h、相对高度 m、整包电压 V、单节电压 V、电流 A、已耗电量 mAh 与解锁计时 `T+mm:ss`。系统 SHALL 保持参考布局的主列、中心和下方区域在逻辑画布中的相对位置；输出尺寸变化时 SHALL 整体缩放，不分别漂移元素。系统 SHALL 不以参考项目的演示画面作为运行数据来源。

#### Scenario: 默认画布展示完整有效数据
- **WHEN** HDMI 为 720×480，收到新鲜模式、姿态、GPS、电池、返航和 RSSI 数据，且本地跟踪状态为 Tracking
- **THEN** 屏幕显示参考布局的两侧信息列、上中返航区、下方状态区、角标与绿色跟踪横幅
- **THEN** 地速以 km/h 而非 m/s 显示，解锁计时以 `T+mm:ss` 显示

#### Scenario: 画布尺寸改变
- **WHEN** 相同输入分别显示在 720×480 和另一个受支持的 HDMI 画布尺寸上
- **THEN** 字体、角标、符号与各信息区随同一逻辑画布缩放，目标框仍与视频对齐

#### Scenario: 新增遥测不改变主字体
- **WHEN** 默认画布显示有效坐标和已解锁状态
- **THEN** 右侧 `MAH` 下方显示完整 `LAT`、`LON` 行，底部中央持续显示 `ARMED`
- **THEN** 新字段使用与 `MAH` 相同的主字体，其他既有区域除触发提示位置和 RSSI 替换区域外保持原布局

### Requirement: 中心瞄准与返航图形符合参考样式

系统 SHALL 在画面中心绘制参考样式的红色圆环准星。姿态有效且新鲜时，系统 SHALL 绘制随俯仰与横滚变化的白色多级俯仰梯；姿态未知或过期时 MUST NOT 保留旧俯仰梯。返航点与所需姿态、位置均有效且新鲜时，系统 SHALL 在上中区域显示琥珀色返航箭头和距离；否则 SHALL 隐藏箭头并将距离标为未知或隐藏。圆环准星 SHALL 不代表目标已锁定。

#### Scenario: 姿态与返航有效
- **WHEN** 姿态为俯仰 3°、横滚 -2°，返航方向相对机头为 90°，返航距离为 240 m
- **THEN** 中心红色准星保持固定，白色俯仰梯按姿态偏移与旋转，上中箭头指向相对机头右方并显示约 240 m

#### Scenario: 遥测过期
- **WHEN** 姿态或返航所需输入超过 `osd.telemetry_timeout_ms` 且没有新有效数据
- **THEN** 对应俯仰梯或返航箭头消失，屏幕不继续把旧方向显示为当前值

### Requirement: 单目标框采用参考角框和锁定装饰

系统 SHALL 对当前有效目标绘制参考样式的角框。目标框标签指附着在目标框旁的目标名称或跟踪状态文字，以及承载这些文字的底色和边框。系统 MUST NOT 绘制目标框标签文字、标签底色或标签边框。此规则 SHALL 同时适用于输入含目标名称和输入标签为空的情况。

Tracking 表示本地跟踪状态值 `2`。该状态下系统 SHALL 保留锁定外角框及中心菱形，并继续允许参考样式的透明度脉冲。目标框颜色 SHALL 遵守本地状态的白、青、绿、红映射。角框及锁定装饰的尺寸、线宽和位置 SHALL 保持既有规则。显示框 SHALL 继续使用现有帧配对结果和视频几何映射。目标装饰 SHALL 只裁剪到有效视频范围。当前算法没有置信度和目标编号时，系统 MUST NOT 显示百分比、目标编号或第二个模拟目标。

HUD 指独立于目标框的飞行、跟踪和告警信息叠加。除本能力规定的新增经纬度、持续解锁状态、触发提示迁移、温度与电量条替换为 RSSI，以及 `osd-presentation` 规定的任务横幅寿命外，系统 SHALL 保持所有其他 OSD 项目的内容、位置、字体、颜色、透明度及显示规则。`ON MISSION` SHALL 要求已收到活动任务事件，以及新鲜、已连接、已解锁的 OFFBOARD 确认。移除标签后，被标签遮住的底图、HUD 或目标装饰 SHALL 按原有内容重新可见；系统 MUST NOT 通过涂黑原标签区域掩盖这些内容。

`cached-overlay` 和 `legacy` 表示现有两条 HDMI 渲染路径。两条路径 SHALL 遵守相同的标签移除及任务显示规则。没有有效框、画面等待或冻结时，系统 SHALL 清除全部目标装饰。

#### Scenario: 有效 Tracking 单目标
- **WHEN** 一帧携带一个有效框和 Tracking 状态，但没有置信度或目标编号
- **THEN** 同次 HDMI 更新显示绿色角框、锁定外角框和中心菱形
- **THEN** 不显示目标框标签文字、底色、边框或伪造字段

#### Scenario: 输入提供目标名称或空标签
- **WHEN** 相同有效框与 Tracking 状态分别携带 `TRACKING`、其他非空目标名称和空标签
- **THEN** 三次输出的目标装饰像素一致，均不绘制标签面板或回退状态文字

#### Scenario: 保留独立状态文字与其他 OSD 项目
- **WHEN** 固定视频、框、遥测和绘制时刻下移除标签，右上角状态为 `TRK TRACKING`
- **THEN** 除新增经纬度、持续解锁状态、触发提示迁移及温度与电量条替换为 RSSI 的区域外，右上角文字、遥测、准星、俯仰梯、返航图形、角标、时钟、帧序号和告警保持原有内容及显示规则
- **THEN** 仅比较标签移除效果时，原标签覆盖区域之外的可见像素保持一致，原覆盖区域显露原有底图或图形；与旧版 HUD 比较时，上述显示变化单独列明

#### Scenario: 任务文字覆盖继续有效
- **WHEN** 一帧携带有效 Tracking 框，且任务状态与飞行状态满足 `osd-presentation` 的任务确认条件
- **THEN** 右上角继续显示 `ON MISSION`，目标角框及锁定装饰保持既有样式，框旁没有标签面板

#### Scenario: 两条路径输出一致且移动不留残影
- **WHEN** 相同输入分别通过 `legacy` 与 `cached-overlay` 绘制，随后目标框移至新位置
- **THEN** 两条路径在每次更新后的可见图形一致，旧位置不残留目标装饰或标签像素

#### Scenario: 目标丢失或停止
- **WHEN** 下一帧无有效框，或显示进入等待、停止、播放结束与输入故障状态
- **THEN** 旧角框、外角框及菱形均不再可见，且没有标签残留

#### Scenario: Mission completion preserves a continuing target
- **WHEN** 收到任务 `false`，当前有效配对目标仍为 Tracking=2
- **THEN** 两条渲染路径均将 `ON MISSION` 替换为 `TRK TRACKING`，不改变该目标的几何或样式

### Requirement: 动态文字沿用参考视觉但尊重现有数据语义

系统 SHALL 以参考样式显示模式、跟踪状态、持续解锁状态、独立触发提示、电池等级和告警。告警优先级 SHALL 遵守 `osd-ros-telemetry` 现有要求。严重告警 SHALL 使用红色并闪烁；低电量与连接异常 SHALL 使用可辨识的琥珀或红色。左下条 SHALL 只表示有效新鲜 RSSI，MUST NOT 从电池剩余比例取得条长或百分数；单节电压、已耗 mAh、返航距离等字段缺失时 SHALL 使用未知标记或隐藏，MUST NOT 把零值当成有效读数。触发提示 SHALL 只由已有 `/fpv/tracker_trigger` 事件驱动，且 SHALL 限时消失。时钟 SHALL 说明其使用的时间基准；帧序号 SHALL 来自实际显示图像的真实序号；持续预览 SHALL 使用视频流内原图序号，而非跟踪消费次数。跟踪关闭和启动提示 SHALL 与算法状态及 MISSION 规则分开。

持续解锁状态 SHALL 遵守 `osd-ros-telemetry` 的有效性及未知状态要求。解锁文字 MUST NOT 使用限时触发提示的显示位置或闪烁规则。

#### Scenario: 电池数据不完整
- **WHEN** 电池电压有效，但单节电压、已耗电量和剩余比例未知
- **THEN** 右侧显示有效整包电压，其他电池字段标为未知或隐藏；有效 RSSI 的条形独立显示，不出现虚构的电池 `0.00` 或 `00000`

#### Scenario: 冻结时仍有告警
- **WHEN** 非持续预览模式视频因 OFF 冻结，而新鲜遥测报告失效保护
- **THEN** 参考风格告警与现有中文冻结提示同时可读，目标框保持清除

#### Scenario: OFF 时实时告警
- **WHEN** 持续预览 OFF 后视频继续且新遥测报告失效保护
- **THEN** 告警和跟踪关闭可同时辨认，帧序号继续递增，没有输入停止冻结提示

#### Scenario: 触发提示和持续解锁状态并存
- **WHEN** 新鲜连接状态报告 `armed=true`，且限时 `TRIG OFF` 提示尚未到期
- **THEN** 底部中央持续显示绿色 `ARMED`，左列副标题下方单独显示 `TRIG OFF`
- **THEN** 两秒触发提示到期后只清除触发提示，`ARMED` 保持可见

### Requirement: 两条渲染路径和实机均可验证 HUD 对齐

`cached-overlay` 与 `legacy` 是现有的两条 HDMI 渲染路径。两者 SHALL 在相同输入、画布和时间状态下输出同一 HUD 元素、颜色、位置、透明度与目标框几何；两者 SHALL 保持现有帧框原子配对和冻结语义。系统 SHALL 提供可重复生成的参考风格基准图与本仓库图像快照对照，覆盖正常跟踪、字段缺失、告警闪烁、目标移动和冻结。像素差异 SHALL 按明确列出的数据语义例外与字体授权差异解释，不得把未比较的区域称为已对齐。生产板验收 SHALL 在 HZ-RK3576_WuKong Board 上确认屏幕可读性、颜色、透明叠加及持续负载；仅有主机快照 MUST NOT 被称为完整验收。

#### Scenario: 两路径正常画面
- **WHEN** 同一组视频、遥测和 Tracking 框分别经 `cached-overlay` 与 `legacy` 输出
- **THEN** HUD 和框的可见内容一致，且框与该视频帧配对

#### Scenario: 快照通过但未上板
- **WHEN** 主机快照和无硬件测试均通过，但生产板 HDMI 尚未观察
- **THEN** 视觉与性能实机验收仍标为未完成

### Requirement: 经纬度完整显示在右侧电量数据下方

系统 SHALL 在右侧已耗电量 `MAH` 下方依次显示 `LAT` 与 `LON`。两行 SHALL 与右侧电量文字的右边缘对齐。坐标 SHALL 使用与 `MAH` 完全相同的 16×32 主字体、白字黑描边和缩放规则。系统 MUST NOT 缩小字体、截断数字或省略符号来容纳坐标。两行的完整文字和描边 SHALL 位于画布内。坐标 SHALL 与底部解锁状态、触发提示、跟踪阶段提示、时钟和冻结/告警文字分别可读。此要求不改变既有目标框几何或叠加顺序。

#### Scenario: 默认布局与最大长度坐标
- **WHEN** 720×480 画布显示纬度 `-90`、经度 `-180` 和 `MAH 00410`
- **THEN** `MAH` 下方完整显示 `LAT -90.000000` 与 `LON -180.000000`
- **THEN** 坐标保持 16×32 主字体并右对齐，画布边缘不裁掉文字或描边

#### Scenario: 冻结与告警共存
- **WHEN** 画面冻结且失效保护告警有效，同时位置有效新鲜
- **THEN** 坐标、冻结提示、告警和底部解锁状态分别可读，不互相覆盖

#### Scenario: 非默认画布
- **WHEN** 相同位置分别在 720×480 和 1280×720 画布显示
- **THEN** 坐标与 `MAH` 按既有逻辑画布规则一起缩放，并保持同等字号及右侧分区关系

### Requirement: 底部解锁状态与限时触发提示具有独立位置

系统 SHALL 在底部中央显示 `ARMED`、`DISARMED` 或 `ARM --`。三种文字 SHALL 使用与 `MAH` 相同的主字体和黑描边，并保持各自文字框水平居中。限时 `TRIG ON`、`TRIG OFF` SHALL 移到左列副标题下方、高度行上方的空白区。其既有两秒显示期限 SHALL 保持。触发提示、任务覆盖、跟踪关闭或启动提示及冻结/告警文字 MUST NOT 覆盖底部解锁状态。解锁状态的文字、颜色及有效性 SHALL 遵守 `osd-ros-telemetry`。

收到新鲜、已连接且 `armed=false` 的飞行状态时，系统 SHALL 移除等待中或已显示的任务横幅。解锁状态指示 SHALL 与跟踪启停独立。两条渲染路径 SHALL 使用相同的上锁与任务显示规则。

#### Scenario: 已解锁且触发提示生效
- **WHEN** 有效连接状态报告 `armed=true`，且收到 `ON`
- **THEN** 底部中央显示绿色 `ARMED`，左列副标题下方显示独立 `TRIG ON`
- **THEN** 触发提示到期后底部仍显示 `ARMED`

#### Scenario: 未解锁且任务覆盖生效
- **WHEN** 右上角显示 `ON MISSION`，随后收到新鲜、已连接且 `armed=false` 的飞行状态
- **THEN** 底部中央持续显示白色 `DISARMED`
- **THEN** 健康显示链路在 500 ms 内移除任务横幅，不等待跟踪状态发布

#### Scenario: 未知状态仍有固定占位
- **WHEN** 飞行状态过期且跟踪启动提示正在显示
- **THEN** 底部中央持续显示琥珀色 `ARM --`，跟踪启动提示位于原有独立区域
- **THEN** 旧任务横幅在飞行状态超时后不再满足显示条件

### Requirement: 新字段在两条渲染路径中一致且更新不留残影

`cached-overlay` 与 `legacy` 是现有两条 HDMI 渲染路径。相同输入、画布与时刻下，两条路径 SHALL 输出相同的坐标、解锁状态及独立触发提示。内容变短、变长、变为未知或恢复时，系统 SHALL 清除旧文字及描边。仅新增字段或相关提示变化时，其他 HUD 元素和目标层 SHALL 保持既有规则。未变化的坐标与解锁文字 MUST NOT 使缓存路径持续重画这些字段。

#### Scenario: 状态变短及坐标失效
- **WHEN** `DISARMED` 改为 `ARMED`，并且较长的实际坐标改为 `LAT --`、`LON --`
- **THEN** 两条路径的输出一致，没有旧后缀或描边残影

#### Scenario: 时间经过但状态未变
- **WHEN** 坐标和解锁状态保持有效且不变，绘制时刻跨过 300 毫秒闪烁周期及解锁后三秒
- **THEN** 新增字段保持可见，缓存路径无需重画这些稳定字段，其他告警仍按原规则闪烁

### Requirement: 温度行由固定 RSSI 标签取代

系统 MUST NOT 绘制 `TMP` 标签、温度数值或温度未知占位。系统 SHALL 在默认 720×480 逻辑画布的 `(22,278)` 绘制白色 `RSSI` 主字体标签。主字体指既有 16×32 点阵字及黑描边。该标签 SHALL 在 RSSI 未知时保留。系统 MUST NOT 在标签旁重复绘制 RSSI 数字；唯一百分数 SHALL 位于条形右侧。

#### Scenario: 温度变化不影响画面
- **WHEN** 固定其他显示输入，温度从 31 变为 -20、未知或过期
- **THEN** 所有显示像素一致，原温度区域仅有 `RSSI` 标签，不出现 `TMP`

### Requirement: 黄色条与旁边百分数共同表示 RSSI

RSSI 是遥控接收链路质量百分数。系统 SHALL 保留原条形位置和尺寸：黑色轨道 `(20,330,150,12)`、内部可用宽度 148 像素及高度 10 像素。有效整数 `p` SHALL 以 `floor(148*p/100)` 个黄色像素宽度填充。系统 SHALL 在原百分数起点 `(178,318)` 以白色主字体显示右对齐三字符整数及 `%`。填充 SHALL 始终为既有黄色，不随 RSSI 或电池告警变红。电池比例和温度 MUST NOT 影响此区域。

#### Scenario: RSSI 与电量不同
- **WHEN** 电池比例为 96%，RSSI 为 85
- **THEN** 条形填充 125 像素，右侧显示 `85%`，不显示 `96%`，标签旁没有第二份百分数

#### Scenario: 零满量程和弱信号
- **WHEN** RSSI 依次为 0、10 和 100
- **THEN** 填充宽度依次为 0、14 和 148 像素，百分数依次为 `0%`、`10%` 和 `100%`，有效填充均为黄色

#### Scenario: 电池变化和电池告警独立
- **WHEN** RSSI 固定为 85，电池比例、整包电压或电池告警等级发生变化
- **THEN** RSSI 区域像素不变，右侧电池文字和电池告警仍按既有数据更新

### Requirement: RSSI 未知和恢复时不残留旧填充

RSSI 尚未收到、非法或过期时，系统 SHALL 保留 `RSSI` 标签与百分数位置的 `--%`。系统 SHALL 清除之前的黄色填充和旧数字。系统 MUST NOT 用 `0%` 表示未知。新的有效 RSSI 到达后 SHALL 在下一次显示更新恢复相应条长和百分数。此规则 SHALL 在实时、无框预览与冻结底图状态一致。

#### Scenario: 有效到未知再恢复
- **WHEN** RSSI 从 100 变为未知，再恢复为 9
- **THEN** 百分数依次为 `100%`、`--%` 和 `9%`；未知时无黄色填充，恢复时只有 13 像素填充，没有旧数字或旧填充

#### Scenario: 没有 RSSI 但有电池
- **WHEN** OSD 首次显示时没有 RSSI，电池仍报告 96%
- **THEN** RSSI 标签与 `--%` 可见，黄色填充为空，不从电池生成 96% 或默认零

### Requirement: RSSI 两路径一致并保持局部更新

`legacy` 表示完整重画路径，`cached-overlay` 表示缓存未变化图形的路径。两者 SHALL 对相同 RSSI、画布和时刻生成相同像素。720×480 与 1280×720 输出 SHALL 遵守既有整体缩放规则。RSSI 内容缩短、未知、恢复时 SHALL 清除旧图形。仅 RSSI 变化时，其替换区域之外的 HUD 和目标层 SHALL 保持不变。RSSI 值不变时，缓存路径 MUST NOT 重画 RSSI 字段。

#### Scenario: 两尺寸与两路径切换数值
- **WHEN** 在 720×480 和 1280×720 分别输入 100、9、未知、85，使用相同画面和时刻
- **THEN** 两条路径各次输出逐像素一致，没有残影，其他区域与目标层保持一致

#### Scenario: 稳定和局部更新
- **WHEN** 在固定时刻重复绘制 RSSI 85，再仅将 RSSI 改为 40
- **THEN** 重复绘制不增加 RSSI 字段的重画工作，改值只影响 RSSI 百分数与条形区域

### Requirement: HDMI probe defaults to the generated input

The HDMI probe shows a test image on the connected display. Without `--camera`, it SHALL use the existing generated input. This mode SHALL leave camera devices unopened.

#### Scenario: Run the original two-argument command

- **WHEN** an operator runs `osd_hdmi_probe 120 1`
- **THEN** the probe runs one 120-second generated-input window and shows the existing moving test box
- **AND** no camera device is opened

#### Scenario: Run with no arguments

- **WHEN** an operator runs `osd_hdmi_probe` without arguments
- **THEN** the probe uses three seconds and two openings as its defaults

### Requirement: HDMI probe can display a local test box on live camera video

A camera-capable probe SHALL accept `--camera <camera.yaml>` to select live input. It SHALL read the camera settings from the supplied deployed tracker configuration. With live input, the existing on-screen display (OSD) SHALL draw a single moving green test box over the camera video.

#### Scenario: Display live input using the production configuration

- **WHEN** the operator runs `osd_hdmi_probe 120 1 --camera /opt/drone_tracker/config/camera.yaml` on an RK3576 board with the devices available
- **THEN** the probe shows the configured camera's live video with one moving green test box for a 120-second window starting with the first usable frame

### Requirement: The probe test box stays local to HDMI

In camera mode, the probe SHALL use its test box only for HDMI display. It MUST NOT run detection or tracking models, publish target observations, subscribe to live telemetry, or start a recording.

#### Scenario: The deployed configuration enables recording

- **WHEN** the probe reads a valid deployed camera configuration with recording enabled
- **THEN** the probe displays live video and the local box without starting recording or publishing messages
- **AND** telemetry fields use the existing unknown-value display

### Requirement: Camera-enabled probe failures are explicit

The probe SHALL exit nonzero with a diagnostic when camera mode is unavailable, the requested configuration is invalid, or the configured source fails. It MUST NOT fall back to the generated input after an explicit camera request.

#### Scenario: The camera configuration path is missing

- **WHEN** the operator supplies `--camera /nonexistent/camera.yaml` to a camera-capable build
- **THEN** the probe reports invalid camera configuration and exits nonzero before opening camera or display devices

#### Scenario: The build contains only the generated-input probe

- **WHEN** the operator supplies `--camera <camera.yaml>` to the HDMI-only standalone build
- **THEN** the probe reports that camera support is unavailable in that build and exits nonzero

#### Scenario: Camera startup fails after HDMI is acquired

- **WHEN** the probe owns HDMI and the configured camera fails to open
- **THEN** the probe reports the camera failure and exits nonzero
- **AND** it releases the HDMI device

### Requirement: Camera probe releases resources between openings

The probe SHALL release its camera and display resources on normal completion, handled interruption, and startup or runtime failure. A timed camera window SHALL count toward a successful run only if it displayed camera frames.

#### Scenario: Run two live-camera windows

- **WHEN** the operator runs `osd_hdmi_probe 5 2 --camera /opt/drone_tracker/config/camera.yaml` on the production board
- **THEN** both openings display live video independently
- **AND** the probe releases both devices after the last opening so the tracker service can open them again

#### Scenario: Interrupt the live-camera probe

- **WHEN** the operator interrupts the probe while it is showing live camera frames
- **THEN** the probe stops and releases both devices
