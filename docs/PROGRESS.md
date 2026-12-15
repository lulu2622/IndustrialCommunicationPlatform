# PROGRESS —— 阶段进度记录与续接指引

> 每完成一个阶段更新一次。新开聊天时，请先让助手读这两个文件：
> `IndustrialCommunicationPlatform/docs/PROGRESS.md`（本文件）
> `IndustrialCommunicationPlatform/docs/design-v1.md`（设计基线 v1.0，任何实现冲突以它为准）

---

## 项目快照

| 项 | 值 |
|---|---|
| 项目名 | 工业设备多协议通信仿真与自动化测试平台（ICP） |
| 当前阶段 | **P0 已完成（2026-12-15），下一阶段 P1 待开始** |
| 设计基线版本 | v1.0（2026-12-15 定稿） |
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
| P1 设备与寄存器模型 | W1 下半 | 待开始 | — | Device/RegisterMap/DeviceManager/Simulator + 单测 | — |
| P2 TCP 通信 | W2 | 待开始 | — | SocketHandle/WinsockGuard/TcpServer/TcpConnection/SessionManager/TcpClient | — |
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

## 下一步：P1 任务清单（设备与寄存器模型）

1. `include/device/Device.h` / `src/device/Device.cpp`：`unitId`、`DeviceType` 枚举、`RegisterMap` 成员；删除 Console I/O。
2. `include/protocol/RegisterMap.h` / `src/protocol/RegisterMap.cpp`：`holding`/`input` 各 64 个 `uint16_t`；`readInt16`/`writeInt16`/`readFloat32`/`writeFloat32`（ABCD 与 CDAB 双字序）；物理值↔raw 的 `scale` 换算与 clamp；越界返回错误码（不抛异常）。
3. `include/device/DeviceManager.h` / `src/device/DeviceManager.cpp`：`std::map<int, Device>` + `std::mutex` + `findByUnitId` + `snapshot()`。
4. `include/device/DeviceSimulator.h` / `src/device/DeviceSimulator.cpp`：温度/压力/湿度波动生成（带范围约束）。
5. `tests/cpp/test_device.cpp`、`test_register_map.cpp`、`test_byte_order.cpp`：对齐 design-v1.md §6.1 的 1.1–1.8，共 ≥15 用例。
6. 新增 `docs/protocol.md`：寄存器映射正式文档（与 design-v1.md §2 一致）。
7. 更新本文件阶段看板与变更记录。

P1 完成标志：`scripts\run_tests.bat` 全绿且用例数 ≥15，`icp_core` 在 `/WX` 下仍零警告。

---

## 待确认 / 遗留问题

| # | 事项 | 状态 |
|---|---|---|
| 1 | Git 提交身份目前是占位 `ICP Developer <icp@localhost>`，需改成你自己的 name/email | **待你处理**（不代改） |
| 2 | 外层空目录 `D:\chnjiaoronghe-proj\docs` 删除时被进程占用，内容已迁走 | 待清理（无影响） |
| 3 | 新增设备 UnitID 分配策略（手工指定 vs 自动取最小空闲） | 待定，默认手工指定 + 唯一性校验 |
| 4 | 是否需要 `register_sample` 历史采样表 | 待定，P7 视进度决定 |
| 5 | Catch2 在 `-V` 详细模式下会打印 `Unexpected SEH unhandled exception filter on disengage`（v3.5.2 在 Windows 的已知无害提示；默认 ctest 输出不显示） | 保持现状，P8 写入 `known_limits.md` |

---

## 变更记录

| 日期 | 版本 | 变更 |
|---|---|---|
| 2026-12-15 | design v1.0 | 完成现有代码审查（7 项阻断、16 项重要）；定稿架构、寄存器映射表、异常码、8 周阶段计划与验收清单 |
| 2026-12-15 | P0 done | 备份并迁移旧工程至 `legacy/`；新建 CMake 多 target 工程；Catch2 v3.5.2 内置；ctest 链路实测通过；Git 首次提交 `021af68` |
