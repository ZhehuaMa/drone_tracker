# 完整生产负载核心比较：当前尚未取得有效对照

日期：2026-10-29。变更：`add-rk3576-tracking-diagnostic-process`。

## 当前结论

目前不能判断 CPU 6 与 CPU 7 哪个更适合完整生产负载。已经完成并保留一轮 CPU 6 实验，但相机场景没有可见气球，NanoTrack 始终未运行。它只能证明当前场景下的采集、检测、显示和录像等工作正常，不能当作包含目标跟踪的有效比较样本。

The CPU 7 comparison had yet to run. Repeating the same scene without a ready target would not answer the full-load comparison. The camera and all experiment processes stopped. The installed release, configuration, models, system runtime, service enablement, and existing `drone-interceptor.service` and `apm-bridge.service` processes retained their initial state.Task 7.3 remained incomplete.

## 已执行的首轮

新建执行代理：`/root/full_load_cpu6_run01`。每次登录和传输仅使用 `ssh firefly-production`，并加载 ROS Humble 环境。没有使用其他 SSH 地址、SCP 或 ADB。

该轮使用冻结的当前 ARM64 格式 2 安装，包含此前已经通过 63/63 自动检查的诊断收集优化。板卡为 HZ-RK3576_WuKong，机器身份 `1fe0a397f2ae4343896c7cf9d253a608`，启动身份 `1a0efa8a-41e6-4a05-a088-7ce650cdb07a`，内核 `6.1.141-rt36`。系统保留 RKNN Runtime 2.3.2、RKNPU 驱动 0.9.8，以及系统 Runtime 摘要 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`。

相机使用实际生产配置的 SC233HGS、`/dev/video22`、1920×1200 NV12 和 60 FPS。原画录像保持 12 Mbps、60 秒分段、1000 ms 同步；内部 ROS 消息录像保持 `need_save=true`。HDMI 保持 720×480、60 Hz 和启用计时，调试图像发布保持关闭。仅将输出目录、诊断端点重定向到本轮隔离目录。收集器固定在 CPU 6，业务职责保持原策略。

没有使用旧基准程序中“关闭内部消息录像、开启调试图像、关闭 HDMI 计时”的配置覆盖。实验 ROS 域为 198，只提供合成姿态和位置，不连接正式飞行控制域。

| 检查 | 首轮事实 |
| --- | --- |
| 硬件工作负载总时间 | 约 70.27 秒 |
| 外部截止窗口 | 约 75.88 秒，正常结束，低于 150 秒 |
| 正式测量 | 约 60 秒，3601 次消费调用，约 60.0155 FPS |
| 跟踪调用 P99 | 0.056397 ms；因没有实际跟踪，不可作为完整负载性能结论 |
| 全程检测完成 | 251 次，接受目标 0 次 |
| 正式窗口检测完成 | 227 次 |
| NanoTrack 初始化、补帧、跟踪输出 | 均为 0 |
| 最终状态 | 全部测量输出为 Detecting，即尚在寻找目标 |
| 原画录像 | 3954 帧，接收、编码、写入、同步一致，丢弃和取消均为 0 |
| 内部消息录像和 HDMI | 数据库可读取，实际显示与提交均存在 |
| 真实诊断事件缓冲 | 无缺口，完成和健康检查通过 |
| 提交耗时采样 | Node 数组溢出 2326 条，不能当作完整的提交开销样本 |
| 合成输入 | 名义 50 Hz，实测每话题约 45.07 Hz；控制循环受同步观察器影响 |
| 进程与原件 | 全部收尾，控制组无残留，38/38 普通文件传输摘要一致 |

P99 是排序后第 `ceil(0.99 × 样本数)` 个耗时。诊断事件完整与性能采样完整是两件不同的事；不能因前者没有缺口而忽略后者的溢出。

## 场景检查

按照用户要求，从本轮已经录制的视频中离线提取首帧和中间帧，没有额外运行相机采集实验。中间帧显示模糊的近处硬件和窗口，没有可见气球。全程基础事件也没有接受到目标。最高已记录阶段分数约 0.4224，低于生产 0.5 阈值；本次没有降低阈值、替换模型或注入虚构的检测框。

图像原件位于：

- `.docker-artifacts/cpu6-cpu7-full-production-20261029/run01-cpu6/scene-first.png`
- `.docker-artifacts/cpu6-cpu7-full-production-20261029/run01-cpu6/scene-middle.png`

要测试完整的实际跟踪负载，需要相机画面中具备清晰可见、能够被既有模型接受的气球目标。已向用户说明并请求目标就绪信息。

## 测试观察器修订

首轮存在两项独立于生产跟踪算法的观察器问题：

1. 原提交测量数组对每个生产者固定预留 49152 项。首轮完整运行产生的 Node 提交超过这个容量。后续新批次预先改为 6 秒预热、45 秒测量，给采样容量留出余量，不改生产 C++ 或增加诊断内存预算。
2. 资源采样在合成输入发布循环中每秒同步扫描进程和传感器，造成发布间隔长尾。后续把它移到独立的实验控制进程，继续运行在 CPU 0–3，并记录实际输入频率和漏过时隙。不会向业务进程增加日志线程。

初始方案原文和全部原件保留。新的八轮使用 `batch02-` 前缀，核心顺序仍为 6、7、7、6、7、6、6、7；每轮由不同新建子代理执行。不会把首轮样本拼入新批次，也不会因性能结果不利而补挑样本。正式录像分段仍为 60 秒，短窗口不承诺覆盖分段切换。

具体方案见 [protocol.md](protocol.md)，原方案见 [protocol-initial.md](protocol-initial.md)。独立复算程序 [compare_runs.py](compare_runs.py) 已对首轮实际 CSV、基础事件和资源数据复算，结果见 [attempt01-independent-analysis.json](attempt01-independent-analysis.json)。当前有效比较轮数为 CPU 6：0，CPU 7：0。

## 原件与后续条件

完整原件位于 `.docker-artifacts/cpu6-cpu7-full-production-20261029/`，板端隔离目录为 `/home/hzhy/cpu6-cpu7-full-production-20261029`。包含预检、冻结安装、原始及修订控制脚本、实际 YAML、调用/提交 CSV、诊断二进制与只读导出、原画视频、内部 ROS 数据库、完整资源记录、截止、收尾和传输核验。所有首次失败或无效条件都明确保留。

继续比较的条件是：新的观察器完成静态核对，且相机目标就绪。之后执行完整的新八轮，而不是复用某一轮无目标的低耗时作为优势。当前没有新的 CPU 优胜结论，没有执行任务 7.3 的完整十组成对验收，也没有更改正式绑定策略。
