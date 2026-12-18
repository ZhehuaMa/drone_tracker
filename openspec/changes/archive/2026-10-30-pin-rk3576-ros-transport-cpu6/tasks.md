# Tasks

## 1. 通信职责配置与兼容

- [x] 1.1 扩展策略表达，在 `src/platform/cpu_affinity.h` 和 `src/platform/cpu_affinity.cpp` 增加 `ros_transport` 职责、名称和核心解析；版本 1 缺省时解析为 `control`，显式非法值返回字段错误，无配置与 `inherit` 保持原行为。
- [x] 1.2 使部署校验与运行时一致，更新 `deployment/cpu-policy.py` 和 `deployment/cpu-affinity.yaml`；模板明确通信 6，原六职责保持原值，校验器接受旧文件并拒绝非法新增字段。
- [x] 1.3 验证新旧策略契约，扩展 `src/platform/rk3576/tests/cpu_affinity_test.cpp` 与 `deployment/tests/test_cpu_policy.py`，覆盖缺省、显式通信职责、空值、非整数、越界及继承模式；相关自动检查通过。
- [x] 1.4 说明策略使用方式，更新 `deployment/README.md` 的职责表、版本 1 兼容和重启生效规则；示例与生产模板一致，明确配置加载成功不等于实际传输线程已验证。

## 2. 创建边界与控制恢复

- [x] 2.1 提供可重复的职责切换与恢复入口，在 `src/platform/cpu_affinity.*` 应用并读回通信职责和调用前掩码；正常及异常路径均有明确恢复结果，恢复错误不能被一次性标志或日志吞掉。
- [x] 2.2 覆盖职责恢复失败边界，扩展亲和性测试，验证已初始化控制后再次切换、嵌套通信范围、创建异常、恢复失败错误交付及原掩码恢复；通过相关自动检查，且未引入优先级修改。
- [x] 2.3 建立 ROS 创建先于模型的启动顺序，修改 `src/drone_tracker_main.cpp` 和 `src/drone_tracker_node.*`；ROS 初始化和节点基类构造前确认通信职责，所有应用通信资源在该阶段创建，再明确恢复控制职责并初始化后端，完整构造前不处理回调。
- [x] 2.4 验证真实节点的启动和失败清理，扩展现有 `src/tests/ros_video_test.cpp` 或相邻初始化测试，覆盖直接节点构造、模型初始化时控制核心、正常退出及初始化失败；相关 ROS 自动检查通过，Jetson 和未配置路径不增加 RK3576 绑定要求。
- [x] 2.5 说明新的初始化边界，更新 `deployment/README.md` 的创建阶段、控制恢复、后续端点和错误行为；说明单线程回调执行器仍在控制核心，OSD 确认策略保持不变。

## 3. 真实 ROS 传输定向检查

- [x] 3.1 提供可复用的中间件验证目标，在 `src/tests/` 增加定向 ROS 通信测试并接入 `CMakeLists.txt`；复用生产职责入口，支持独立发布进程、发现、后续端点创建与至少两轮启停，输出实际掩码、序号及单调时钟延迟，失败返回非零。
- [x] 3.2 验证通信测试自身的判定，运行无竞争及有界竞争检查，确认通信创建核心和控制回调核心可区分，漏消息和延迟阈值失败可见；报告样本数、丢失数、P50、P95 与最大值，不将普通线程继承测试当作 DDS 验证。
- [x] 3.3 说明板端复现步骤，在部署说明或测试说明中记录隔离 `ROS_DOMAIN_ID`、CPU 4 有界竞争、真实中间件线程只读观察方法及候选进程清理；示例不向在线飞控域发送命令。

## 4. 构建与生产板联合验证

- [x] 4.1 生成通过自动检查的 ARM64 候选，运行 `./build.sh --test`，记录构建身份和新增检查结果；容器或 QEMU 结果与板端结果分开报告，失败项不得省略。
- [x] 4.2 保存可恢复的板端基线，通过 ADB 记录生产板身份、内核、四个服务状态、生产 release 与配置指纹及系统 RKNN 库指纹；候选和测试配置放入独立目录，不覆盖生产链接或系统库。
- [x] 4.3 验证生产板真实传输分配，在同版本 Fast DDS 的隔离域中运行至少 20 秒 CPU 4 有界竞争、发现、后续端点与重复启停；保存只读实际线程掩码及延迟报告，接收相关线程使用 CPU 6、控制回调使用 CPU 4，且无一秒及以上交付停顿。
- [x] 4.4 验证候选生产入口，在隔离域以既有三个模型和相机配置测试副本启动预览并执行节点自身 ON/OFF；核对实际启动的业务职责、显示与诊断状态和退出清理，未形成真实目标跟踪或录像负载时明确记录边界。
- [x] 4.5 恢复测试前的板端运行状态，停止候选、消息发布和竞争辅助进程，恢复先前运行的服务；读回服务状态并确认原生产 release、配置和系统 Runtime 指纹保持原值。
- [x] 4.6 Save a short report and an index of the raw results in this change’s `evidence/` directory. Identify the prior temporary experiment, new communication acceptance results, candidate entry-point checks, and system checks that did not run. Record the remaining external mission process delay as outside the scope of this change.
