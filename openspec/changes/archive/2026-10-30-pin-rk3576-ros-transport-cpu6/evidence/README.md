# 通信核心分配验收记录

日期：2026-10-30（Asia/Shanghai）。变更：`pin-rk3576-ros-transport-cpu6`。

## 验收对象与结论

生产板为 `HZ-RK3576_WuKong Board`，ADB 序列号 `a4649c048860c947`，内核 `6.1.141-rt36`。
使用板端 ROS 2 Humble、Fast DDS 2.6.12、系统 RKNN Runtime 2.3.2 和既有三个模型的部署文件。
本次新候选通过隔离通信和实际相机入口检查。未替换正式 release，也未向在线域发送解锁、任务开始或飞控模式命令。

候选 ARM64 节点 SHA-256：`fc204c68c751c57c50da3def08622772e92c642cac8cdf0e1fd7cef6cab8c994`。
构建使用默认 x86_64 交叉编译镜像，身份见 `raw-index.json`。目标程序确认为 ARM64。

## 自动检查

- `./build.sh --test`：66/66 CTest 通过，191.75 秒；独立原生操作系统内存限制检查 1/1 通过。
- 新增检查覆盖版本 1 缺省和显式通信职责、非法值、嵌套切换、创建异常、恢复异常的错误交付、真实节点直接构造、模型所在核心及节点基类失败清理。
- 双进程探针覆盖首次发现、第二轮端点重建、无竞争与有界竞争，并用零延迟阈值和故意缺失消息证明失败判定有效。
- 首次运行中，QEMU 用户态运行器无法完成两个 ARM64 进程之间的节点发现；显式回环对端没有修复。同一离线容器中相同源码的原生程序通过，实际 ARM64 板也通过。因此交叉构建在独立目录运行相同探针的原生版本，ARM64 探针仍构建并用于板端验收。没有放宽消息和延迟断言。
- 节点构造与控制恢复检查仍运行 ARM64/QEMU 程序；普通原生检查不作为板端时延证据。
- 本环境没有配置或提供 `clang-tidy`、`clangd`，未执行这两项检查；编译和定向运行检查通过。

## 生产板隔离通信

运行域为 `ROS_DOMAIN_ID=182`，通信限制本机。接收端创建职责为 CPU 6，回调在 CPU 4。
独立发布进程先加入发现，再依次匹配两个不同端点，每轮发布 1100 条消息，周期 10 ms。
有界竞争辅助进程仅使用 CPU 4，每 10 ms 忙等约 7.5 ms，继承普通 nice=0，有固定退出期限。
两轮发送覆盖至少 22 秒竞争窗口；辅助进程已退出。

| 轮次 | 收到/丢失 | 回调 P50 / P95 / 最大值（ms） | DDS P50 / P95 / 最大值（ms） |
|---|---|---|---|
| 0 | 1100 / 0 | 0.265 / 0.554 / 1.163 | 0.126 / 0.151 / 0.700 |
| 1 | 1100 / 0 | 0.279 / 0.466 / 0.849 | 0.120 / 0.143 / 0.709 |

回调时延使用同一板上的单调时钟，即不会随系统校时跳变的计时来源。DDS 时延使用中间件提供的系统时钟源、接收时间之差。没有一秒及以上交付停顿。
`transport-contention.log` 保存两轮原始报告；`transport-thread-samples.json` 保存各观察窗口的线程掩码和代表性符号。
只读观察读取 `/proc`、进程栈和库符号，不附加暂停调试器，不移动线程。通过接收、事件和发现函数识别通信线程，无法识别的线程保留空符号。
共享内存接收线程使用 CPU 6；约 3.35 秒的观察窗口中等待调度 8.60–10.79 ms。线程数量是观察结果，不是绑定规则。

## 候选实际入口

仅临时停止 `drone-tracker.service`。其他三个服务保持运行。候选在隔离域启动，使用正式相机配置的副本。
副本仅关闭 ROS bag 和相机录像，避免把短测写入正式录像目录；诊断保持 basic，并使用原诊断采集服务。
采集前已记录 V4L2 设备与 `/dev/media2` 拓扑。

使用实际 SC233HGS 相机和既有气球 YOLO、NanoTrack 模板/搜索 Backbone、Head 文件。预览成功后，执行两轮仅针对跟踪节点的 ON/OFF。
Both rounds received `Detecting=0`, `TargetFound=1`, and `Tracking=2` in order. The test sent no `MISSION` message to the bridge or the external mission process.
HDMI 显示持续更新，没有新增显示失败或拒绝；16 次诊断报告均为 `degraded=0 error=0`。
候选收到 SIGINT 后正常清理，退出码为 0。

五个阶段（预览、ON1、OFF1、ON2、OFF2）的栈观察均显示：九个已识别 DDS/RMW 通信相关线程使用 CPU 6、nice=0，主线程使用 CPU 4、nice=-19。
业务入口日志与掩码确认跟踪 4、YOLO 5、显示 6、采集/分发 7。录像已关闭，因此本次没有录像进程职责验证。
`candidate-results.json` 保存恢复结果、状态和线程观察；`candidate-log-excerpt.log` 保存阶段与职责原始日志摘录。

## 恢复与验收边界

测试后所有候选、发布、竞争及观察进程均已结束。已恢复原 `drone-tracker.service`，四个服务全部 active/running。
正式链接仍指向 `/opt/drone_tracker/releases/bundle-20261029T095519Z-4177`。
相机配置、CPU 策略和 `/usr/lib/librknnrt.so` 的前后 SHA-256 均相同，见 `board-baseline.json` 与 `candidate-results.json`。
系统 Runtime 指纹仍为 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`。

本次证明通信职责和实际节点入口工作。两个短跟踪窗口没有目标真值校核，不代表精度、长时性能、录像、实飞或完整遥控任务链路验收。
先前临时迁移试验的 0.35–1.35 ms 等数字仅是设计动机，不是本次新候选结果。
The previously observed 0.80–1.30 second delay in the external mission process was outside the scope of this change.The display continued to use the flight mode confirmed by the flight controller and the existing mission banner rules.

完整原始文件位于 `raw-index.json` 指定的主机、板端临时目录；其中记录文件大小和 SHA-256。仓库保留精简观察和关键日志，以便不依赖临时目录复核主要结论。
