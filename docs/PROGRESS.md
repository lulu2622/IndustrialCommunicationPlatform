# PROGRESS —— 阶段进度记录与续接指引

> 每完成一个阶段更新一次。新开聊天时，请先让助手读这两个文件：
> `IndustrialCommunicationPlatform/docs/PROGRESS.md`（本文件）
> `IndustrialCommunicationPlatform/docs/design-v1.md`（设计基线 v1.0，任何实现冲突以它为准）

---

## 项目快照

| 项 | 值 |
|---|---|
| 项目名 | 工业设备多协议通信仿真与自动化测试平台（ICP） |
| 当前阶段 | **P1 已完成（2026-12-16，4/4 批次全绿 + §6.1 验收通过 + Debug/Release 双配置验证通过）**，P2 待启动 |
| 设计基线版本 | **v1.1（2026-12-16 修订）**；v1.0 于 2026-12-15 定稿 |
| 工程根 | `D:\chnjiaoronghe-proj\IndustrialCommunicationPlatform` |
| 备份 | `D:\chnjiaoronghe-proj\backup-20261215`（58 个文件，SHA256 全量校验通过） |
| 旧代码 | 已移入工程内 `legacy/`，只读、原编码（GBK）未转换、不参与编译 |
| 目标工期 | 8 周（每天 2～3 小时） |
| 已确认的关键决策 | 一设备一 UnitID（1/2/3）；int16 定点 + float32 ABCD 字序演示；Qt 放 W6；默认端口 1502 可配置；Catch2 作为 C++ 单测框架 |

## 开发环境（实测确认）

| 组件 | 实际值 |
|---|---|
| Visual Studio | 2022，安装于 `E:\APP\VS2022`（17.14 / MSVC 14.44.35207） |
| CMake | 3.31.6-msvc6（VS 内置，**不在 PATH**，脚本已自动定位） |
| Ninja | 1.12.1（VS 内置，当前未使用，保留备选） |
| Windows SDK | 10.0.26100.0 |
| Git | 2.54.0 |
| Python | 3.13.16 |

---

## 阶段看板

| 阶段 | 周 | 状态 | 完成 | 交付物 | 验收结论 |
|---|---|---|---|---|---|
| **P0 环境与基座** | W1 上半 | **已完成** | 2026-12-15 | CMake 多 target 骨架、Git 仓库、Catch2 v3.5.2 内置、ctest 链路 | **通过**（见 P0 验收记录） |
| P1 设备与寄存器模型 | W1 下半 | **已完成（4/4）** | 2026-12-16 | RegisterMap ✅ Device ✅ DeviceManager ✅ DeviceSimulator ✅ | **通过**（见 P1 整体验收记录、P1 Release 配置验证记录） |
| P2 TCP 通信 | W2 | **进行中（2/4）** | — | B1 NetError/WinsockRuntime/SocketHandle/TcpConnection ✅；B2 FrameHandler/TcpServer/SessionManager ✅；余 SocketHandle 之外的多客户端压测与 TcpClient | 每批实测通过后各自提交 |
| P3 Modbus 协议 | W3 | 待开始 | — | Mbap/MbapParser/Pdu/PduCodec/Exception/ByteOrder + 单测 | — |
| P4 服务整合 | W4 | 待开始 | — | ModbusSlaveService/DeviceService/LogService/icp_server_console | — |
| P5 Python 自动化测试 | W5 | 待开始 | — | pytest ≥25 用例 + run_tests.bat 扩展 | — |
| P6 Qt 界面 | W6 | 待开始 | — | 五页面 + 信号槽 | — |
| P7 SQLite | W7 | 待开始 | — | 建表 + 四仓储 + WAL | — |
| P8 整合交付 | W8 | 待开始 | — | README/架构图/报告/截图/视频/简历问答 | — |

状态取值：待开始 / 进行中 / 待验收 / 已完成 / 阻塞

---

## P0 验收记录

### 实际执行结果（非预期输出）

| 步骤 | 命令 | 结果 |
|---|---|---|
| configure | `cmake --preset vs2022` | 成功；MSVC 19.44.35228.0，Windows SDK 10.0.26100.0，生成到 `build/vs2022` |
| build | `cmake --build --preset debug` | 成功；产出 `icp_core.lib`、`catch2_amalgamated.lib`、`tests_cpp.exe`，**零警告** |
| ctest | `ctest --preset debug` | **1/1 通过**，`100% tests passed, 0 tests failed`；用例 `core.smoke` 含 4 条断言 |
| 一键脚本 | `scripts\build.bat` / `scripts\run_tests.bat` | 均 exit 0，输出 `[OK]` |
| git | `git log --oneline -1` | `021af68 chore(repo): init CMake skeleton, catch2 v3.5.2 and ctest chain (P0)` |

### 编译选项落地核验（读取生成的 vcxproj）

| target | LanguageStandard | WarningLevel | TreatWarningAsError | 其他 |
|---|---|---|---|---|
| `icp_core` | stdcpp17 | Level4 | **true** | `/utf-8`、`/Zc:__cplusplus`、`/permissive-`、`/MP` |
| `tests_cpp` | stdcpp17 | Level4 | 未开启 | 同上 |
| `catch2_amalgamated` | stdcpp17 | **TurnOffAllWarnings** | 未开启 | 第三方代码豁免项目警告策略 |

### 其他核验

- 解决方案内项目仅 `icp_core`、`catch2_amalgamated`、`tests_cpp`（+ CMake 内置辅助项），**零 legacy 引用** → 旧代码确实不参与编译。
- 新源码全部 **UTF-8 无 BOM**（`Version.h`、`Version.cpp`、`test_smoke.cpp`、`CMakeLists.txt`、`README.md`、`.editorconfig` 逐字节检查）。
- `legacy/chanjiao-proj1/Device.cpp` 与备份**逐字节相同**（1271 字节，SequenceEqual=True）→ 未做编码转换。
- 入库 29 个文件；`build/`、`x64/`、`*.obj`、`*.pdb`、`*.exe`、`.vs/`、`*.vcxproj.user` 全部被忽略。

---

## P0 踩到的坑（已解决，供后续避坑）

| 问题 | 原因 | 解决 |
|---|---|---|
| `build.bat` 报 `'ke：优先' is not recognized` | bat 是 UTF-8，cmd 按 OEM(GBK) 代码页读取，中文注释被打碎后当命令执行 | 批处理脚本一律**纯 ASCII**（脚本内已写明该约束） |
| legacy 里的 `.vs/*.vsidx` 被误入库 | `.gitignore` 写成 `/.vs/` 只匹配根目录 | 改为 `.vs/`（任意层级匹配） |
| `*.sln`/`*.vcxproj*` 规则会误伤 legacy 历史工程 | 全局模式覆盖了 legacy | 只忽略 `*.vcxproj.user`，让历史工程定义进入版本历史 |
| git 行尾规范化会改写 legacy | 默认 `text=auto` 会转换行尾 | `.gitattributes` 中 `legacy/** -text` 禁止转换 |
| CMake 不在 PATH | 用 VS 内置 CMake，未加入环境变量 | 脚本用 `vswhere` 自动定位 `E:\APP\VS2022\...\cmake.exe` |

---

## P1 实际开发顺序与分批进度

### 顺序调整（2026-12-16 与用户确认）

原任务书顺序为 Device → RegisterMap → DeviceManager → DeviceSimulator，但 Device 需要**组合一个 RegisterMap 成员**，RegisterMap 尚未存在时第一批无法独立编译。经用户确认，实际执行顺序改为：

| 批次 | 模块 | 状态 |
|---|---|---|
| 第 1 批 | **RegisterMap** | ✅ 已完成并通过实测，提交 `5c92bd5` |
| 第 2 批 | **Device** | ✅ 已完成并通过实测，提交 `3381666` |
| 第 3 批 | **DeviceManager** | ✅ 已完成并通过实测，提交 `40496b7` |
| 第 4 批 | **DeviceSimulator** | ✅ 已完成并通过实测，提交 `bc0e471` |
| 第 5 批 | **整体集成验收（§6.1）** | ✅ 已完成，结论见下方「P1 整体验收记录」 |

理由：RegisterMap 不依赖任何模块，可完整实现并测透；它先落地后，Device 的接口一次成型，避免"先做 Device、再回头改成员"的返工。

**目录归属**：`RegisterMap` 放在 `include/device/` 与 `src/device/`（任务书规定）。`design-v1.md` 目录结构一节本就列在 `include/device/` 下，故**不需要修改设计基线**。

### 第 1 批验收记录（RegisterMap，2026-12-16）

| 项 | 内容 |
|---|---|
| 新增文件 | `include/device/RegisterMap.h`（193 行）、`src/device/RegisterMap.cpp`（453 行）、`tests/cpp/test_register_map.cpp`（672 行） |
| 修改文件 | `CMakeLists.txt`：`icp_core` 源文件列表追加 `src/device/RegisterMap.cpp` |
| configure | `cmake --preset vs2022` → 成功（Windows SDK 10.0.26100.0） |
| build | `cmake --build --preset debug` → 成功，**零警告**（`icp_core` 在 `/WX` 下通过） |
| ctest | `ctest --preset debug` → **1/1 通过**，`100% tests passed, 0 tests failed` |
| 用例统计 | **19 个 TEST_CASE**（RegisterMap 18 + P0 smoke 1），**7403 条断言全部通过** |
| 编码 | 4 个文件逐一检查：**UTF-8 无 BOM** |

本批实现的行为约定（后续 Device/协议层必须遵守）：

| 约定 | 具体规则 |
|---|---|
| 返回码 | `RegError{Ok, OutOfBounds, ReadOnlyArea, InvalidArgument}`；**只要寄存器被改动就返回 Ok**，clamp 用 `WriteResult::clamped` 表达 |
| clamp 语义 | 写请求超物理范围 → clamp 后**照常落盘**，`clamped=true`、`requested≠applied`；P3 协议层据此映射异常码 03 |
| Input 区 | 三种写入一律 `ReadOnlyArea`，内容不变；P3 映射异常码 02 |
| 越界 | `offset >= 64` 或 `offset+count > 64` → `OutOfBounds`，批量读**不写出任何字节** |
| int16 | 补码往返不依赖 `static_cast<int16_t>(uint16_t)`（该转换实现定义），改为显式减/加 0x10000 |
| float32 | 双寄存器在**同一把锁内**读写；`offset=63` 直接 `OutOfBounds`；NaN/Inf 拒绝 |
| 字序 | `ABCD` = offset+0 为高字；`CDAB` = offset+0 为低字；两种各 1000 组随机位模式往返通过 |

### 第 2 批验收记录（Device，2026-12-16）

| 项 | 内容 |
|---|---|
| 新增文件 | `include/device/Device.h`（116 行）、`src/device/Device.cpp`（128 行）、`tests/cpp/test_device.cpp`（251 行） |
| 修改文件 | `CMakeLists.txt`：`icp_core` 追加 `src/device/Device.cpp` |
| 实测 | 构建零警告；`ctest` 1/1 通过；全量 **27 用例 / 7515 断言**；其中 `[device]` **8 用例 / 112 断言**、`[register]` 18 用例 / 7399 断言 |
| 编码 | 3 个文件 UTF-8 无 BOM |
| Git | `3381666 feat(p1): implement Device ... (batch 2/4)`，已推送 |

**Device 线程安全模型（三层，Device 自身零锁）**

| 层 | 内容 | 同步手段 |
|---|---|---|
| 不可变元数据 | `deviceId` / `name` / `type` / `unitId` | 构造后 `const`，只读无需同步 |
| 启用开关 | `enabled` | `std::atomic<bool>`，acquire/release |
| 寄存器 | 整张 `RegisterMap` | 其内部 `std::mutex`，外部无绕过路径 |

构造校验：`deviceId > 0`、`unitId ∈ [1,247]`、`name` 非空；非法时抛 `std::invalid_argument`（构造失败无法用返回值表达，且 Device 不可移动、无法用 `optional<Device>` 承载）。
`static_assert` 级测试锁定"不可拷贝/不可移动"，防止后人加拷贝构造把寄存器表复制成两份。

### DeviceManager 实现契约（第 3 批，按用户 5 条约束逐条落地）

| 用户约束 | 落地方式 |
|---|---|
| 对外优先值快照 | 列表/UI 一律用 `DeviceSnapshot`（值语义：deviceId/name/type/unitId/enabled） |
| shared_ptr 删除语义 | `removeDevice` 后对象仍存活至最后一个持有者释放；管理器不再可见，`findByUnitId` 返回 `nullptr`；文档与测试显式覆盖 |
| shared_ptr ≠ 线程安全 | 读写安全由 `RegisterMap` 内部锁保证；`shared_ptr` 只保证对象不析构 |
| Device 内部同步 | 沿用上述三层模型，**不新增第四层锁** |
| 不长期持锁 | 管理器锁内只做 `map` 查找并拷出 `shared_ptr`，出锁后再访问设备 |

### 第 3 批验收记录（DeviceManager，2026-12-16）

| 项 | 内容 |
|---|---|
| 新增文件 | `include/device/DeviceManager.h`、`src/device/DeviceManager.cpp`、`tests/cpp/test_device_manager.cpp` |
| 修改文件 | `CMakeLists.txt` 追加 `src/device/DeviceManager.cpp`；`RegisterMap.h/.cpp` 新增 `writeInputInternal`；`test_register_map.cpp` 为该接口补测试 |
| 实测 | 构建零警告；`ctest` 1/1 通过；全量 **38 用例 / 7670 断言**；`[device-manager]` **11 用例 / 148 断言** |
| 提交 | `40496b7 feat(p1): implement DeviceManager with preset factory and shared_ptr lifetime (batch 3/4)`，已推送 |

**预设设备默认值（实测从寄存器读出的原始字）**

| 设备 | H0 当前值 | H1 上限 | H2 下限 | H3 状态 | H4/H5 float32(ABCD) | Input0 镜像 |
|---|---|---|---|---|---|---|
| 温度 U1 | `0x00FA`（250→25.0℃） | `0x0320`（800→80.0） | `0xFF9C`（-100→-10.0） | 1 | `0x41C8`/`0x0000`（25.0f） | `0x00FA` |
| 压力 U2 | `0x04E2`（1250→1.250MPa） | `0x1F40`（8000→8.000） | `0x0000`（0.000） | 1 | `0x3FA0`/`0x0000`（1.25f） | `0x04E2` |
| 湿度 U3 | `0x0258`（600→60.0%RH） | `0x0384`（900→90.0） | `0x012C`（300→30.0） | 1 | `0x4270`/`0x0000`（60.0f） | `0x0258` |

**本批的两处补充说明**

1. **`RegisterMap::writeInputInternal`**：第 1 批把 Input 区做成完全只读，但预设初始化与模拟器都必须刷新 Input 偏移 0 的镜像。因此新增一个"设备侧专用"入口，`writeRaw(Input)` 仍然返回 `ReadOnlyArea` —— 协议侧的写拒绝语义零变化，测试用例同时验证了两条路径。
2. **1..3 保留给预设**：`addDevice` 对 `unitId ≤ 3` 直接返回 `UnitIdReserved`，避免显式添加抢占预设地址后预设永远建不出来；`addPresetDevice` 内部走不加锁的 `insertUnlocked`，不受该限制。按用户决定，`allocateNextUnitId()` 本阶段**不实现**（避免空函数冒充功能），留作后续扩展。

### 第 4 批验收记录（DeviceSimulator，2026-12-16）

| 项 | 内容 |
|---|---|
| 新增文件 | `include/device/DeviceSimulator.h`（105 行）、`src/device/DeviceSimulator.cpp`（259 行）、`tests/cpp/test_device_simulator.cpp`（309 行） |
| 修改文件 | `CMakeLists.txt` 追加 `src/device/DeviceSimulator.cpp`；`RegisterMap.h/.cpp` 新增 `writeInt16Mirrored` 与 `readRawPair` |
| configure | `cmake --preset vs2022` → 成功 |
| build | `cmake --build --preset debug` → 成功，**零警告**（`icp_core` 在 `/WX` 下通过） |
| ctest | `ctest --preset debug` → **1/1 通过**，`100% tests passed`，1.99s |
| 用例统计 | 全量 **46 用例 / 7721 断言**；`[simulator]` **8 用例 / 51 断言**；`[simulator]` 连续 5 次运行均全绿（无 flaky） |
| 编码 | 本批 9 个源文件全部 **UTF-8 无 BOM** |
| 提交 | `bc0e471 feat(p1): implement DeviceSimulator with bounded random walk and interruptible timer (batch 4/4)`，已推送 |

**模拟器行为约定（设计基线 §1.4 的落地）**

| 项 | 规则 |
|---|---|
| 波动模型 | 受限随机游走：`当前值 + uniform(-step, +step)`；越过量程按镜像反射 `2*边界 - 值`，最后再 `std::clamp` 兜底，保证数值连续且绝不越界 |
| 默认步长 | 温度 ±0.5℃、压力 ±0.02MPa、湿度 ±1.0%RH；可经构造参数覆盖，校验条件为 `>0 且 ≤ 量程半宽` |
| 刷新间隔 | 默认 500ms；构造传入非正数抛 `std::invalid_argument`；测试使用 20ms |
| 停止机制 | `condition_variable::wait_for` + `stopRequested_` 谓词；`stop()` 置位后 `notify_all`，实测 500ms 周期下 `stop()` 耗时 **< 200ms**（不会被整轮刷新拖住） |
| 线程生命周期 | 单工作线程，`start()` 创建 / `stop()` join，**禁止 detach**；析构函数兜底调用 `stop()` |
| 幂等性 | 重复 `start()` 不建第二个线程；重复 `stop()` 空操作；停止后可再次启动；从未 start 时 `stop()` 安全 |
| 一致性 | 主值与镜像由 `RegisterMap::writeInt16Mirrored` 在**同一次加锁**内写入；校验必须用 `readRawPair` 成对读 |
| 范围与停用 | 三种设备的值始终在 `[-40,125]` / `[0,10]` / `[0,100]`；`enabled=false` 的设备不刷新 |

**本批踩到并修掉的两处问题（值得记住）**

1. **`writeInt16Mirrored` 为什么必须存在**：Holding 0 与 Input 0 若各自 `writeInt16`/`writeInputInternal`，两次加锁之间存在"主值已更新、镜像还是上一轮"的时间窗，违反"不能出现数据不一致"的验收要求。改为单锁内两写后消除该窗口。
2. **测试侧必须成对读**：首轮实测 `[simulator]` 出现 `mirrorOk=false`，诊断后发现不是写入有问题（单设备实测 `holding=0x00FB input=0x00FB` 完全一致），而是测试用两次独立 `readRaw` 校验，写线程正好夹在两次读之间，读到"旧主值 + 新镜像"的伪不一致。为此新增 `RegisterMap::readRawPair`，在同一次加锁内取两区。
3. 顺带修掉一处脆弱断言：重启后只比较"某一个点的值"会因随机游走数轮后回到原值而偶发失败，改为连续采样 10 次、只要出现过不同值即判定线程在刷新。

### P1 整体验收记录（2026-12-16）

工程级检查（任务书第八节 / design-v1 §6.1）：

| 检查项 | 验证方式 | 结果 |
|---|---|---|
| 头文件与源文件一一对应 | `include/device/*.h` ↔ `src/device/*.cpp` 目录比对 | 4 ↔ 4 全对应（另有 `Version.h`/`Version.cpp`） |
| CMakeLists 收录全部源文件 | 读 `CMakeLists.txt` | `icp_core` 5 个源文件：`Version.cpp`、`RegisterMap.cpp`、`Device.cpp`、`DeviceManager.cpp`、`DeviceSimulator.cpp`，无遗漏 |
| 仍为 C++17 | `CMAKE_CXX_STANDARD 17` / `REQUIRED ON` / `EXTENSIONS OFF` | 是 |
| `icp_core` 无 Windows / Winsock / Qt 头 | 在 `include/`、`src/` 全量 grep `windows.h` / `winsock2` / `QtCore` / `QWidget` / `#include <Q` | **0 命中** |
| 编译警告 | `/W4` + `icp_core` 额外 `/WX` | **零警告**（`icp_core` 在 /WX 下通过） |
| Catch2 用例数 ≥15 且全通过 | 全量运行 `tests_cpp.exe` | **46 用例 / 7721 断言全部通过** |
| 新源码编码 | 逐文件读首 3 字节 | 9 个 device 源文件（含测试）**全部 UTF-8 无 BOM** |

§6.1 的 1.1–1.8 逐条对照：

| # | 标准 | 覆盖位置 | 结论 |
|---|---|---|---|
| 1.1 | UnitID 1/2/3 创建成功，重复 UnitID 被拒 | `test_device_manager` 预设工厂与唯一性用例 | 通过 |
| 1.2 | raw 250 → 25.0℃，反向一致 | `test_register_map` int16 往返用例 | 通过 |
| 1.3 | raw -253 → -25.3℃（补码正确） | `test_register_map` 负数用例（显式 ±0x10000 而非实现定义的强转） | 通过 |
| 1.4 | 超范围写入 clamp + 返回错误码，无溢出 | `test_register_map` 越界写用例（`clamped=true`、`requested≠applied`） | 通过 |
| 1.5 | float32 ABCD/CDAB 双向可逆 | `test_register_map` 两种字序各 1000 组随机位模式往返 | 通过 |
| 1.6 | 8 线程 × 10 万次读写后数据一致 | `test_device_manager` 并发压测用例 | 通过 |
| 1.7 | `40001→偏移 0`、`30001→Input 偏移 0` 代码与文档双向印证 | `displayAddress` / `offsetFromDisplayAddress` 双向换算用例 | 通过 |
| 1.8 | 越界 `offset+count>64` 返回 02 | 批量读越界用例：返回 `RegError::OutOfBounds` 且**不写出任何字节** | P1 层通过；**异常码 02 的报文映射属 P3 职责**，本阶段不做 |

**结论：P1 四模块全部交付、实测全绿、§6.1 八项在 P1 范围内全部满足。按用户指令到此为止，未进入 P2。**

**P1 收尾待办**

1. ✅ `docs/protocol.md` 已于 2026-12-16 产出（用户确认放在 P1 收尾阶段完成），内容严格照抄 §2.4–2.6，见下方「P1 文档收尾记录」。
2. 本文件与 `protocol.md` 的更新作为**单独一条文档提交**（不 squash、不混入代码提交）。

### P1 文档收尾记录（docs/protocol.md，2026-12-16）

| 项 | 内容 |
|---|---|
| 文件 | `docs/protocol.md`（9602 字节，UTF-8 无 BOM） |
| 依据 | `design-v1.md` §2.1–2.6 原文；三台设备「当前值」默认值另取 P1 任务书（基线 §2.4–2.6 表格只给了上/下限默认，未列 Holding 0 当前值） |
| 结构 | 地址语义（显示地址 vs 0-based offset，含换算示例）→ 区域语义 → 编码规则 → 表容量与越界 → 三台设备寄存器表 → 新增设备 → 异常码（P3 映射）→ 样例报文 → 一致性核对记录 |
| 一致性核验 | 脚本机械比对 21 个寄存器行 × 9 列（区域、报文 offset、显示地址、名称、类型、缩放、单位、物理范围、可写）= **189 个单元格与基线逐字相同，0 差异** |
| 默认值核验 | 与 `PresetProfile` 及第 3 批实测原始字一致：温度 250/800/-100/1/`0x41C8`,`0x0000`；压力 1250/8000/0/1/`0x3FA0`,`0x0000`；湿度 600/900/300/1/`0x4270`,`0x0000`；Input0 分别 250/1250/600 |
| 边界 | **未新增寄存器、未扩展协议功能、未修改 design-v1.md 任何参数**；异常码 01/02/03/04 明确标注由 P3 映射，P1 只返回 `RegError` 与 `WriteResult` |
| 文档中标注、未擅自修改的 3 处（已于 2026-12-16 由用户裁决，见下方「设计基线 v1.1 修订」） | ① 基线 §2.2 的 int16 编码写法与实现细节不同 → **已批准修订基线**；② 基线要求 clamp 时"记 WARN" → **接受延后到 P4**；③ Holding 0 当前值默认不在基线表格内 → **暂不改基线，注明来源为 P1 任务书** |

### 设计基线 v1.1 修订（2026-12-16，用户批准）

| 项 | 内容 |
|---|---|
| 版本 | v1.0 → **v1.1** |
| 唯一变更 | §2.2 编码规则中 int16 一行：删除指定写法 `static_cast<uint16_t>(static_cast<int16_t>(raw))`，改为语义描述「按二进制补码位模式编码与解码」，并明确**禁止依赖超范围 `uint16_t → int16_t` 转换的实现定义行为** |
| 未改动的部分 | 偏移、显示地址、类型、缩放、量程、默认值、异常码映射、其余章节**逐字未动**；语义结果与 v1.0 完全等价 |
| 代码一致性 | `RegisterMap.cpp` 的 `toInt16`（`raw ≤ 0x7FFF` 直转，否则 int32 `- 0x10000`）与 `toRaw`（对称 `+ 0x10000`）均不依赖实现定义行为，与 v1.1 口径一致；实现无需改动 |
| 新增单测 | `test_register_map.cpp` 增加 `RegisterMap: int16 全范围边界编解码`（3 个 SECTION）：编码边界 `-32768→0x8000`、`-1→0xFFFF`、`32767→0x7FFF`；解码边界 `0x8000/0xFFFF/0x7FFF`；以及 **-32768..32767 全范围 65536 个值逐个编码再解码无损**（按失败计数断言，避免 65536 次断言淹没统计） |
| 实测 | `[register]` 19 用例 / 7427 断言；全量 **47 用例 / 7742 断言**；ctest 1/1 通过（2.06 s）；零警告 |

### P1 Release 配置验证（2026-12-16）

进入 P2 前的补充验证。**未修改任何 P1 核心逻辑与测试代码**，仅执行构建与测试。

| 项 | 内容 |
|---|---|
| 预设现状 | `CMakePresets.json`（version 3）只有 1 个 configure preset `vs2022`（VS2022 多配置生成器，一份配置同时服务 Debug/Release）；build preset 有 `debug`、`release` 两个；**test preset 只有 `debug` 一个，没有 `release`** |
| 处理方式 | 不新增/不编造 preset 名称。configure 仍用 `vs2022`；编译用既有的 `release` build preset；测试用 CTest 自带的 `-C Release` 选择配置（非 preset，属现有 CMake 能力） |
| configure | `cmake --preset vs2022` → 成功（Windows SDK 10.0.26100.0，生成到 `build/vs2022`） |
| build | `cmake --build --preset release` → 成功；追加 `--clean-first` 全量重编 9 个源文件，`icp_core`、`catch2_amalgamated`、`tests_cpp` 全部生成，**警告/错误行数 = 0**（`icp_core` 在 `/WX` 下通过） |
| ctest | `ctest --test-dir build/vs2022 -C Release --output-on-failure` → **1/1 通过**，`100% tests passed, 0 tests failed out of 1`，Total 1.45 s |
| 用例统计 | Release 直跑 `build\vs2022\bin\Release\tests_cpp.exe`：**47 用例 / 7742 断言全部通过**，与 Debug 完全一致 |
| 分标签对照 | `[register]` 19/7427、`[device]` 8/112、`[device-manager]` 11/148、`[simulator]` 8/51、`[float]` 5/7025、`[concurrency]` 3/9 —— 六组断言数与 Debug 逐项相同 |
| 失败项 | 无 |
| 已知无害提示 | Release 直跑时 Catch2 会输出 `Unexpected SEH unhandled exception filter on disengage`（规格 §1.2 记录的 v3.5.2 Windows 已知提示，不影响退出码与结果，ctest 默认不显示） |
| 结论 | **Debug 与 Release 双配置一致全绿**，P1 正式标记完成 |
| test preset 补齐（同日，用户批准） | 当时 test preset 只有 `debug`，Release 用 `ctest -C Release` 代替。经用户批准在 `CMakePresets.json` 的 `testPresets` 中**新增 `release`**（`configurePreset` 仍为 `vs2022`、`configuration` 为 `Release`、`outputOnFailure` 与 debug 相同），**未修改 `debug` 预设**。验证：`cmake --list-presets` / `=build` / `=test` 三类均正确列出；`ctest --preset release` **1/1 通过（1.37 s）**；`ctest --preset debug` 回归 **1/1 通过（1.70 s）**；Release 直跑仍 **47 用例 / 7742 断言全通过**。提交 `chore(cmake): add release test preset` |

**当前 CMake / CTest 命令口径（后续阶段沿用）**

```powershell
$cmake = 'E:\APP\VS2022\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ctest = 'E:\APP\VS2022\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
cd D:\chnjiaoronghe-proj\IndustrialCommunicationPlatform
& $cmake --preset vs2022                 # 唯一的 configure preset，Debug/Release 共用
& $cmake --build --preset debug          # 或 --preset release
& $ctest --preset debug                  # Debug
& $ctest --preset release                # Release（2026-12-16 补齐 test preset 后可用）
```

> Debug 与 Release 两种配置均已实测：configure `vs2022`（多配置生成器，一份配置服务两种配置）、build `debug`/`release`、test `debug`/`release`，四条链路全部可用。

---

## P1 任务清单（已全部完成，留档）

1. ✅ `include/device/Device.h` / `src/device/Device.cpp`（第 2 批）：`unitId`、`DeviceType` 枚举、`RegisterMap` 成员；旧工程的原型 Device 未迁入（legacy 只读保留）。
2. ✅ `include/device/RegisterMap.h` / `src/device/RegisterMap.cpp`（第 1 批）：`holding`/`input` 各 64 个 `uint16_t`；`readInt16`/`writeInt16`/`readFloat32`/`writeFloat32`（ABCD 与 CDAB 双字序）；物理值↔raw 的 `scale` 换算与 clamp；越界返回错误码（不抛异常）。路径由任务书的 `device/` 取代早期草稿的 `protocol/`，与设计基线目录结构一致。
3. ✅ `include/device/DeviceManager.h` / `src/device/DeviceManager.cpp`（第 3 批）：`std::map<int, shared_ptr<Device>>` + 单锁保护容器 + `findByUnitId`/`findByDeviceId`/`getAllDevicesSnapshot`/`getDeviceCount` + 预设设备工厂（默认值注入）。
4. ✅ `include/device/DeviceSimulator.h` / `src/device/DeviceSimulator.cpp`（第 4 批）：温度/压力/湿度受限随机游走，量程内反射 + clamp。
5. ✅ `tests/cpp/test_register_map.cpp`、`test_device.cpp`、`test_device_manager.cpp`、`test_device_simulator.cpp`：对齐 §6.1 的 1.1–1.8。**字序用例并入 `test_register_map.cpp`，未单独建 `test_byte_order.cpp`**；共 46 用例（远超 ≥15 的要求）。
6. ✅ 新增 `docs/protocol.md`：寄存器映射正式文档（2026-12-16 完成，内容与 design-v1 §2.4–2.6 逐字一致，见「P1 文档收尾记录」）。
7. ✅ 本文件阶段看板与变更记录已更新。

P1 完成标志：`ctest --preset debug` 全绿且用例数 ≥15，`icp_core` 在 `/WX` 下仍零警告 —— **均已满足（47 用例 / 7742 断言，零警告）**；并且 Release 配置已单独验证一致全绿（见「P1 Release 配置验证」）。

---

## P2 实际开发顺序与分批进度

依赖方向（设计基线 §1.2）：`icp_core ← icp_net ← (P3 协议层 / P4 服务层)`。`icp_core` 未改动，仍不含任何 Windows / Qt 头。

### B1（已提交 `51fe16a`，4 文件 + 1 测试文件）

| 文件 | 职责 |
|---|---|
| `include/network/NetError.h` / `src/network/NetError.cpp` | 错误分类 + `toString` + thread_local `lastSystemError` + `describeSystemError`（内部 `FormatMessageW`） |
| `include/network/WinsockRuntime.h` / `src/network/WinsockRuntime.cpp` | 进程级 `WSAStartup/WSACleanup` 引用计数 + `WinsockSession` RAII |
| `include/network/SocketHandle.h` / `src/network/SocketHandle.cpp` | 唯一所有者；`std::uintptr_t` 存原生句柄；全工程**唯一**一处 `closesocket` |
| `include/network/TcpConnection.h` / `src/network/TcpConnection.cpp` | 移动接管 `SocketHandle`、全量 `send`（自带发送互斥）、幂等 `close`（只 shutdown 不关句柄） |

实测：`[net]` 10 用例 / 186 断言全通过，Debug 与 Release 均零警告。

### B2（本批，4 文件新增 + 5 文件改动）

| 文件 | 职责 |
|---|---|
| `include/network/FrameHandler.h` | P2↔P3 切帧接缝（以仓库实际接口为准）：<br>`bool tryExtractFrame(std::vector<std::uint8_t>& buffer, std::vector<std::uint8_t>& frame)`<br>`void onFrame(TcpConnection& connection, const std::vector<std::uint8_t>& frame)`<br>`void onConnected(TcpConnection& connection)`<br>`void onDisconnected(TcpConnection& connection, NetError reason)`<br>`std::size_t maxBufferedBytes() const`<br>回调只拿 `TcpConnection&`，禁止保存引用、禁止抛异常、禁止回调内 `stop()` |
| `include/network/TcpServer.h` / `src/network/TcpServer.cpp` | 门面：bind/listen、acceptor 线程、会话表编排、`start/stop` 生命周期、状态与计数 |
| `src/network/SessionManager.h` / `src/network/SessionManager.cpp` | 内部实现：槽位表 + 每连接会话线程 + `reapFinished` / `requestStopAll` / `joinAll` |
| `tests/cpp/test_tcp_server.cpp` | 16 个 TcpServer 用例（B2 提交时）；审核修复后 18 个 |
| `tests/cpp/net_test_support.h` | 新增 `connectTo` / `sendAll` / `waitFor` 三个测试工具 |
| `CMakeLists.txt` | `icp_net` 增加 `SessionManager.cpp`、`TcpServer.cpp` |
| `include/network/TcpServer.h` | 补 `#include "network/NetError.h"`（原缺，导致头文件无法独立编译）+ 新增 `recvWait` 配置字段 |
| `include/network/SocketHandle.h`、`TcpConnection.h` | **仅注释修正**：`shutdown` 不能唤醒已阻塞的 recv（见「B2 实测发现」） |

生命周期状态机：`Idle → Running → Stopping → Idle`；`start()` 非阻塞返回（bind/listen + 起线程后立即返回），重复 `start()` 返回 `AlreadyRunning` 且不动已有监听；`stop()` 幂等，固定顺序：置停标志 → join acceptor → 关监听句柄 → `requestStopAll`（置标志 + shutdown，不 join）→ `joinAll` → 回 Idle。全部锁纪律：`lifecycleMutex_` 只串行化编排，`stateMutex_` 只护短状态读写，`SessionManager::mutex_` 只护槽位表，join/shutdown/handler 调用一律在锁外，**无一处 detach**。

### B2 实测数据（2026-12-16，本机）

| 范围 | 用例 | 断言 |
|---|---|---|
| `[server]`（B2 新增） | 16 | 206 |
| `[net]`（B1+B2） | 26 | 392 |
| 全量 `tests_cpp` | 73 | 8134 |

- Debug：`cmake --preset vs2022` → `cmake --build --preset debug` **零警告**（`icp_net` 在 `/W4 /WX` 下）→ `ctest --preset debug` **2/2 通过（7.67 s）**；全量直跑 **73 用例 / 8134 断言全通过**，连续多轮重跑无 flaky。
- Release：`cmake --build --preset release` **零警告** → `ctest --preset release` **2/2 通过（7.29 s）**，全量直跑同样 **73 用例 / 8134 断言全通过**。
- 覆盖的边界：重复 start / 重复 stop / Idle 下 stop / 停止后再启动、`maxConnections` 拒绝新连接、客户端断开后槽位回收、空闲客户端下 stop 耗时、缓冲恰好填满上限、超上限即 `BufferOverflow`、切帧器返回 true 却不消费（`HandlerContractViolation`）、`onFrame` 抛异常只杀该连接、小 `recvChunk` 聚合大帧、5 客户端并发不串包、**10 轮 start/stop 往返后进程句柄数不超过基线 +8 且累计计数正确（线程与 Socket 无泄漏）**。

### B2 实测发现（两处真问题，均已修在代码里而非放宽测试）

1. **Windows 上 `shutdown(SD_BOTH)` 与 `SO_RCVTIMEO` 都不能唤醒已阻塞的 `recv`**（本机 `setsockopt` 返回 0、100 ms 超时设定成功，但 `recv` 仍不返回）。最初"停止时靠 shutdown 叫醒会话线程"的设计因此会让 `stop()` 永久卡在 `joinAll()`。改为会话线程用 `select + recvWait(100 ms)` 先等可读、超时即回循环顶部重查 `stopRequested`；`stop()` 才能在有空闲客户端时也稳定在数十毫秒内完成。`TcpServerConfig` 因此新增 `recvWait`（默认 100 ms，配置校验 1 ms–60 s）。
2. **`reapFinished` 用 `std::remove_if` + `make_move_iterator` 收槽位时，出现 acceptor 线程卡死**（Debug 版实测：`reap locked size=2` 之后不再有任何进展，`stop()` 卡在 `join acceptor`）。改为手工遍历 + `push_back` + `erase(iterator)` 后复现消失，多轮连跑稳定。根因未进一步定位，已记入遗留问题 #9。

同时修正了两处**注释与实际行为不符**的地方（`SocketHandle::shutdownBoth`、`TcpConnection::close` 原写"让阻塞中的 recv 立即返回"），避免后续维护照着错注释改代码。

### B2 审核修复（用户 review 后，2026-12-16）

1. **`maxFramesPerRecv` 达到上限后剩余完整帧滞留**。旧实现切满配额就 `break` 回外层 `select`，客户端不再发数据时缓冲区里的完整帧永久不被处理。修法：外层循环顶部新增 `framesPending` 分支——配额用完只置标志，**下一轮不进 select，先把缓冲区里的帧继续切完**（每轮仍受 `maxFramesPerRecv` 限制，不会长时间占线程）；配额判断也从"取帧之后"前移到"取帧之前"，避免取了帧却不处理。
2. **`maxBufferedBytes()` 异常未捕获**。改为 `resolveMaxBuffered()` 统一封装（会话开始处、每次 recv 之后、pending 分支内都走它），捕获即记 Error 日志 + `reason = SystemError` + 关闭该连接；整个 `runSession` 主体再加一层 `catch (...)` 兜底（与 `onDisconnected`/`close` 分开），保证异常永不逃出会话线程（逃逸会 `std::terminate`）。
3. 新增用例：`达到 maxFramesPerRecv 上限后剩余完整帧仍会处理`（配额 2、一次发 6 帧、客户端静默，断言 2 s 内切完 6 帧且回声完整）、`maxBufferedBytes 抛异常只关闭当前连接`（断言该连接 `SystemError` + Error 日志 + 服务端仍 `Running`，随后新连接收发正常）。**回归有效性已实测**：临时回退为旧行为后该用例失败（`8 == 24`，只处理了 2 帧），修复后通过。
4. 修复后实测：`[server]` 18 用例 / 224 断言；全量 **75 用例 / 8152 断言**（原 73 用例全部回归通过）；Debug `ctest --preset debug` 2/2（8.69 s）、Release `ctest --preset release` 2/2（7.97 s），两配置编译均零警告。

P2 剩余：B3（TcpClient）、B4（多客户端压测/关闭竞态与句柄泄漏专项审查）。P3 Modbus 仍未开始。

---

## 待确认 / 遗留问题

| # | 事项 | 状态 |
|---|---|---|
| 1 | Git 提交身份 | **已解决（2026-12-16）**：仓库级配置为 `lulu2622 <2622767192@qq.com>`，P0 四条提交作者已改写为该身份 |
| 2 | 外层空目录 `D:\chnjiaoronghe-proj\docs` 删除时被进程占用，内容已迁走 | 待清理（无影响） |
| 3 | 新增设备 UnitID 分配策略 | **已落地（2026-12-16，第 3 批）**：默认手动指定，`Device` 构造显式传入 `unitId`（1..247）；预设由工厂固定 1/2/3；显式添加限 4..247，`unitId ≤ 3` 返回 `UnitIdReserved`；重复 UnitID/DeviceID 一律拒绝；`allocateNextUnitId()` 本阶段不实现，留作扩展 |
| 4 | 是否需要 `register_sample` 历史采样表 | 待定，P7 视进度决定 |
| 5 | Catch2 在 `-V` 详细模式下会打印 `Unexpected SEH unhandled exception filter on disengage`（v3.5.2 在 Windows 的已知无害提示；默认 ctest 输出不显示） | 保持现状，P8 写入 `known_limits.md` |
| 6 | **clamp 时的 WARN 日志**：基线 §2.2 要求"超出物理范围则 clamp 并记 WARN"；P1 无日志设施 | **延后到 P4 接入 `LogService`**（用户 2026-12-16 决定）。P1 期间以 `WriteResult{clamped, requested, applied}` 表达截断并可被测试断言；**基线中的 WARN 要求保留不删** |
| 7 | **Holding 0「当前值」默认值**：基线 §2.4–2.6 表格只给了上/下限默认，未列当前值 | **暂不修改基线**（用户 2026-12-16 决定）。25.0℃ / 1.250MPa / 60.0%RH 继续作为 `PresetProfile` 的初始值并保留对应测试；来源为 **P1 任务书**，`docs/protocol.md` 不将其写入寄存器映射规范 |
| 8 | **P1 此前只验证了 Debug 配置**，Release 从未运行 | **已解决（2026-12-16）**：Release 编译 + 测试全绿，47 用例 / 7742 断言与 Debug 逐项一致、零警告。附带发现 `CMakePresets.json` 只有 `release` build preset、**没有 `release` test preset**，已按用户批准补上该 test preset（`chore(cmake): add release test preset`），现 `ctest --preset release` 可直接使用 |
| 9 | **`reapFinished` 早期实现（`std::remove_if` + `make_move_iterator`）在 Debug 下卡死 acceptor 线程**；改为手工遍历 + `push_back`/`erase` 后消失 | **待深入定位根因**（B2 记档）。当前实现已稳定通过 Debug 连跑 3 次与 Release 全套；B4 关闭竞态专项时需再复查该路径，并考虑用压力用例（高频短连接）复现原写法，确认不是被掩盖的真实竞态 |

---

## 变更记录

| 日期 | 版本 | 变更 |
|---|---|---|
| 2026-12-15 | design v1.0 | 完成现有代码审查（7 项阻断、16 项重要）；定稿架构、寄存器映射表、异常码、8 周阶段计划与验收清单 |
| 2026-12-15 | P0 done | 备份并迁移旧工程至 `legacy/`；新建 CMake 多 target 工程；Catch2 v3.5.2 内置；ctest 链路实测通过；Git 首次提交 `021af68` |
| 2026-12-16 | P1 第 1 批 | 与用户确认实际开发顺序改为 RegisterMap → Device → DeviceManager → DeviceSimulator（理由：Device 组合 RegisterMap，先定接口避免返工）；完成 RegisterMap 头/源/单测三文件，`icp_core` 加入 `src/device/RegisterMap.cpp`；实测 19 用例 / 7403 断言全通过、零警告、UTF-8 无 BOM；提交 `5c92bd5` |
| 2026-12-16 | P1 第 2 批 | 完成 Device（身份校验、atomic 启用开关、三层同步模型、不可拷贝静态断言）；实测 `[device]` 8 用例 / 112 断言通过，全量 27 用例 / 7515 断言全绿；提交 `3381666` |
| 2026-12-16 | P1 第 3 批 | 完成 DeviceManager（预设工厂注入 design-v1 §2.4–2.6 默认值、UnitID/DeviceID 唯一性、1..3 保留、值快照、shared_ptr 删除后生命周期语义、单锁只护容器）；`RegisterMap` 补 `writeInputInternal`（设备侧专用，协议侧拒绝语义不变）；实测 `[device-manager]` 11 用例 / 148 断言（含 8 线程 × 10 万次并发）通过，全量 38 用例 / 7670 断言全绿；提交 `40496b7` |
| 2026-12-16 | P1 第 4 批 | 完成 DeviceSimulator（受限随机游走 + 量程反射、默认 500ms 可配间隔、condition_variable 即时停止、单线程 join 不 detach、start/stop 幂等、停止后可重启、停用设备不刷新）；`RegisterMap` 补 `writeInt16Mirrored`（单锁双区同写）与 `readRawPair`（成对读，供一致性校验）；实测 `[simulator]` 8 用例 / 51 断言、全量 46 用例 / 7721 断言全绿、连续 5 次无 flaky、零警告；提交 `bc0e471` |
| 2026-12-16 | P1 验收 | 执行任务书第八节 / §6.1 整体验收：目录对应、CMake 源文件齐全、C++17、`icp_core` 无 Windows/Winsock/Qt 头（0 命中）、零警告、46 用例 ≥15 全通过、UTF-8 无 BOM；§6.1 第 1.8 项的异常码 02 映射明确划归 P3。**P1 完成，未进入 P2** |
| 2026-12-16 | P1 文档收尾 | 新增 `docs/protocol.md`（寄存器映射正式文档）：严格依 §2.1–2.6 整理，机械比对 21 行 × 9 列共 189 个单元格与基线逐字一致；显示地址与 0-based offset 单列成节；异常码标注归 P3 映射；未改动 `design-v1.md`。`PROGRESS.md` 同步记录 |
| 2026-12-16 | 基线 v1.1 | 经用户批准修改 `design-v1.md` §2.2 的 int16 一行：改为"按二进制补码位模式编解码、禁止依赖超范围 uint16→int16 强转"的语义描述，并在文末新增「附：修订记录」；其余章节逐字未动。补 `int16 全范围边界编解码` 单测（极值 + -32768..32767 逐个往返）；实测 `[register]` 19 用例 / 7427 断言，全量 47 用例 / 7742 断言，ctest 1/1 通过、零警告。`protocol.md` 的编码规则与核对表同步更新；clamp WARN 日志延后 P4、Holding 0 默认值不改基线，均记入遗留问题 |
| 2026-12-16 | 测试预设补齐 | 经用户批准在 `CMakePresets.json` 的 `testPresets` 新增 `release`（`configurePreset: vs2022`、`configuration: Release`、`outputOnFailure: true`），`debug` 预设与所有 build/configure 预设**未改动**。`cmake --list-presets` / `=build` / `=test` 均正确列出；`ctest --preset release` 1/1 通过（1.37 s）、`ctest --preset debug` 回归 1/1 通过（1.70 s）、Release 直跑 47 用例 / 7742 断言全通过。提交 `chore(cmake): add release test preset` |
| 2026-12-16 | P1 Release 验证 + P1 收尾 | 按用户指令在进入 P2 前补做 Release 验证：确认预设现状（1 个多配置 configure preset `vs2022`、build `debug`/`release`、test 仅 `debug`，**无 release test preset**，未擅自新增）；`cmake --preset vs2022` → `cmake --build --preset release --clean-first` 全量重编 **零警告** → `ctest -C Release` **1/1 通过（1.45 s）**，Release 直跑 **47 用例 / 7742 断言全通过**，六组标签断言数与 Debug 逐项一致，无失败项；未改动任何核心逻辑与测试。**P1 正式标记完成，未进入 P2**。本文件新增「P1 Release 配置验证」小节、CMake/CTest 命令口径、遗留 #8 |
| 2026-12-16 | P2 第 1 批（B1） | 完成 `NetError` / `WinsockRuntime`（引用计数 + `WinsockSession`）/ `SocketHandle`（`std::uintptr_t` + 唯一一处 `closesocket`）/ `TcpConnection`（移动接管句柄、全量 send、幂等 close）；`icp_net` target 建立并接 `/W4 /WX`；`[net]` 10 用例 / 186 断言通过，Debug/Release 均可用；提交 `51fe16a` |
| 2026-12-16 | P2 第 2 批（B2） | 完成 `FrameHandler` 接缝 + `TcpServer`（select + 100ms 轮询 acceptor、`Idle→Running→Stopping→Idle` 状态机、固定顺序 stop）+ `SessionManager`（槽位表、每连接会话线程、`reapFinished`/`requestStopAll`/`joinAll` 三段式停止）；新增 15 个 TcpServer 用例（另加 1 个 10 轮 start/stop 句柄泄漏专项，共 16 个）；实测 `[server]` 16 用例 / 206 断言、`[net]` 26 用例 / 392 断言、全量 73 用例 / 8134 断言，Debug 与 Release 双双全绿、零警告。期间定位并修掉两处真问题：①Windows 上 `shutdown`/`SO_RCVTIMEO` 不能唤醒阻塞 recv → 会话线程改 `select + recvWait` 轮询（`TcpServerConfig` 新增 `recvWait`）；②`reapFinished` 用 `remove_if + move_iterator` 收槽位导致 acceptor 卡死 → 改手工遍历（根因未定位，记遗留 #9）。未开始 TcpClient 与 Modbus |
| 2026-12-16 | P2 审核修复（B2） | 按用户 review 修复两项：①`maxFramesPerRecv` 达上限后剩余完整帧滞留——外层循环新增 `framesPending`，下一轮先切帧再等新数据（每轮仍受配额限制），配额判断前移到取帧之前；②`maxBufferedBytes()` 异常未捕获——统一走 `resolveMaxBuffered()`（会话开始、每次 recv 后、pending 分支均保护），整个 `runSession` 主体加 `catch (...)` 兜底，异常绝不逃出会话线程。新增 2 用例（配额 2 发 6 帧静默客户端；`maxBufferedBytes` 抛异常只杀该连接），并实测"回退旧行为即失败（8 == 24）"。实测 `[server]` 18/224、`[net]` 28/410、全量 **75 用例 / 8152 断言** Debug 与 Release 双双全绿，`ctest --preset debug` 8.69 s、`ctest --preset release` 7.97 s，零警告 |
