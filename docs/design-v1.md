# 工业设备多协议通信仿真与自动化测试平台 —— 设计基线 v1.1

- 项目代号：IndustrialCommunicationPlatform（ICP）
- 定稿日期：2026-12-15
- 版本：**v1.1（2026-12-16）**，相对 v1.0 的唯一变更见文末「修订记录」
- 状态：P1 已完成并通过验收，等待进入 P2
- 技术栈：C++17 / Winsock2 / CMake / Catch2 / Qt6 / Python3 + pytest + pymodbus / SQLite3 / Git
- 目标平台：Windows 10/11 + Visual Studio Community 2022（MSVC v143）

> 本文是本项目的**唯一设计基线**。任何实现与本文件冲突时，先改本文件再改代码，不允许代码里出现"文档没写"的约定。

---

## 0. 现有代码审查结论与处置

审查对象：`D:\chnjiaoronghe-proj\chanjiao-proj1`（Device / DeviceManager / main）、`D:\chnjiaoronghe-proj\TcpCommunication`（TcpServer / TcpClient / main）。

### 0.1 环境事实（已实测）

| 项 | 事实 | 影响 |
|---|---|---|
| 版本控制 | 根目录**无 `.git`**、无 `.gitignore`、无 README | 无法回溯，产物会污染仓库 |
| 构建系统 | 两套独立 `.sln/.vcxproj`，各自一个 `main()` | 无法形成"一工程多 target" |
| C++ 标准 | vcxproj 中**无 `LanguageStandard`** → MSVC 默认 C++14 | `std::optional` / `string_view` 不可用 |
| 源码编码 | **GBK/ANSI 无 BOM** | GitHub、CMake 输出、pytest 报告均乱码 |
| 警告等级 | `Level3`，无 `/W4`、无 `/WX` | signed/unsigned 混用等问题被静默 |

### 0.2 阻断级问题（必须重构，不重构无法进入后续阶段）

| # | 位置 | 问题 | 后果 |
|---|---|---|---|
| B1 | Device | 单值 `double dataValue`，无 UnitID、无寄存器数组、无 holding/input 区域 | Modbus 层无处落脚 |
| B2 | 全局 | 无 UnitID 概念，`addDevice` 只校验 deviceId | "一设备一从站"无法实现 |
| B3 | DeviceManager | 无互斥锁；`findDevice` 返回裸 `Device*` 指向 vector 元素 | 多会话线程数据竞争；`push_back` 扩容后指针悬垂 |
| B4 | TcpServer | `start()` 一体化阻塞：accept 一次 → 内部跑 `sendMessages()` → 才 `stop()` | 不能启停分离，无法被 pytest 驱动 |
| B5 | TcpServer | 仅一个 `clientSocket` 成员 | 只支持单客户端 |
| B6 | TcpServer/Client | `recv` 到多少当一条消息，零帧边界处理 | 粘包/拆包必然出错 |
| B7 | 工程 | 非 CMake、无 Git、编译产物混在源码目录 | 不满足交付要求 |

### 0.3 重要问题

| # | 位置 | 问题 | 处置 |
|---|---|---|---|
| I1 | TcpServer/Client | 各自 `WSAStartup` / 各自 `WSACleanup`；`stop()` 与析构重复调用 `WSACleanup` | 进程级单例 `WinsockGuard` |
| I2 | TcpServer::stop | 先 `closesocket` 再 `join`，recv 线程可能仍阻塞在同一句柄 | 置标志 → `shutdown(SD_BOTH)` → `join` → `closesocket` |
| I3 | TcpServer::start | 未设 `SO_REUSEADDR` | 端口 TIME_WAIT 后重启 bind 失败 |
| I4 | TcpServer::stop | 不幂等，析构重复执行 | 状态机 Idle/Running/Stopping |
| I5 | 收发 | `recv<=0` 不分正常关闭与错误，从不记录 `WSAGetLastError()` | 断连原因不可查 |
| I6 | 控制台 | 主线程 `getline(cin)` 阻塞，recv 线程同时写 cout | stdin/stdout 争用，输入被覆盖 |
| I7 | Device | `showInfo()` 内直接 `std::cout` | 模型层耦合输出，UI/日志无法复用 |
| I8 | Device | getter 返回 `std::string` 值拷贝 | 日志高频拷贝 |
| I9 | Device | `setDataValue` 不校验范围 | 编码 int16 时溢出（UB） |
| I10 | Device | 设备类型用中文字符串 | 类型分支不可靠 |
| I11 | Device.h:1 | 裸 `#pragma`（无参数） | MSVC C4068 无效指令 |
| I12 | 全局 | 端口 `8888` 硬编码 | 应为 1502 可配置 |
| I13 | 全局 | 无日志系统，全 `std::cout` | 无法入库、无法供 UI |
| I14 | 全局 | 无 `TCP_NODELAY` | 小报文被 Nagle 合并，pytest 间歇超时 |
| I15 | 全局 | 无 `WIN32_LEAN_AND_MEAN` | winsock2.h 与 windows.h 可能冲突 |
| I16 | main.cpp | `cin >> choice` 失败后流进 failbit | 后续输入永久失效 |

### 0.4 复用决策

| 现有代码 | 决策 | 理由 |
|---|---|---|
| `Device` | **重构，保留语义** | 设备实体概念可留，数据模型必须换 |
| `DeviceManager` | **重构** | 容器 + 并发模型都要换，方法名可沿用 |
| `TcpServer` | **重写** | 阻塞式单客户端模型与目标根本冲突 |
| `TcpClient` | **保留骨架，重写收发** | connect/收线程/disconnect 结构正确，需补缓冲、错误区分、RAII |
| 两个 `main.cpp` | **废弃** | 交互式菜单无法被自动化测试驱动 |
| `.vcxproj/.sln` | **废弃** | 迁 CMake，VS2022 直接打开 CMakeLists |

处置方式：旧文件整体移入 `legacy/` 目录，只读保留，不参与编译，进入 Git 历史以证明演进过程。

---

## 1. 架构

### 1.1 分层

```
展示层  icp_gui (Qt6 Widgets)
        ├─ 主控制台  ├─ 设备列表  ├─ 寄存器监控  ├─ 日志  └─ 测试结果
                 ↑ 信号槽队列投递 + 只读快照（禁止反向调用）
应用服务层  icp_service
        DeviceService / ModbusSlaveService / SessionManager / LogService / TestRunner
                 ↑
基础设施层  icp_net(TcpServer, TcpConnection, TcpClient, SocketHandle, WinsockGuard)
            icp_core(protocol: Mbap/MbapParser/Pdu/PduCodec/Exception/ByteOrder
                     device:  Device/RegisterMap/DeviceManager/DeviceSimulator)
            icp_db(Database/DeviceRepository/RegisterRepository/CommLogRepository/TestResultRepository)
```

**架构铁律**：`icp_core` 不包含任何 Windows 或 Qt 头文件。协议层必须是纯 C++ 逻辑，否则无法被 Catch2 快速单测，"协议可信"就无从谈起。

### 1.2 CMake target 与依赖

| Target | 类型 | 依赖 |
|---|---|---|
| `icp_core` | 静态库 | 无 |
| `icp_net` | 静态库 | icp_core, ws2_32 |
| `icp_db` | 静态库 | icp_core, sqlite3（源码内置） |
| `icp_service` | 静态库 | icp_core, icp_net, icp_db |
| `icp_server_console` | 控制台 exe | icp_service |
| `icp_gui` | Win32 exe | icp_service, Qt6::Widgets |
| `tests_cpp` | exe | icp_core, Catch2 |

依赖方向严格单向，不允许反向。

### 1.3 请求处理数据流

```
socket bytes
  → 每连接接收缓冲区(std::vector<uint8_t>)
  → MbapParser::tryExtractFrame  （长度字段驱动切帧）
  → PduDecoder::decode           （功能码 → 请求结构）
  → 参数校验                     （数量/越界/只读/范围 → 可能生成异常响应）
  → DeviceManager::findByUnitId  （UnitID 路由）
  → RegisterMap::read / write    （偏移 + 编码 + clamp）
  → PduEncoder::encode
  → 回填 TID / PID=0 / Length / UnitID
  → 整包 send（循环至全部发出）
```

### 1.4 线程模型

| 线程 | 职责 | 停止方式 |
|---|---|---|
| 主线程 | Qt 事件循环 / 控制台命令 | — |
| Accept 线程 | `accept()` 循环，交给 SessionManager | 关闭监听 socket → accept 失败返回 → join |
| 会话线程（每连接 1 个） | 阻塞 recv → 切帧 → 处理 → send | 置标志 → `shutdown(SD_BOTH)` → join → close |
| 模拟线程（1 个） | 每 500ms 刷新物理量并同步寄存器镜像 | `condition_variable` + 停止标志 |
| 日志线程（1 个） | 队列出队 → 写文件 / 写库 | 队列投毒唤醒 → join |

选择"每连接一线程 + 阻塞 IO"而非 IO 多路复用：初学友好、逻辑线性、20 连接内够用。连接数上升时的线程开销写入 `known_limits.md`，作为面试讲解点。

### 1.5 并发安全约定

- `DeviceManager` 内部单锁，读写均过锁；对外只提供快照，避免 UI 长持锁。
- 会话线程只操作自身 socket 与 `DeviceManager` 接口，不触碰其他会话状态。
- 日志用 `mutex + condition_variable` 生产者消费者队列，锁内不做磁盘 IO。
- UI 更新一律通过 `Qt::QueuedConnection`，工作线程零直接控件访问。

---

## 2. 寄存器映射（协议实现的行为规范）

### 2.1 三条基础规则

1. **地址换算**：报文中的"起始地址"是 **0-based 偏移**。
   `holding 显示地址 = 40001 + offset`，`input 显示地址 = 30001 + offset`。
   **显示地址绝不出现在报文里**，只出现在文档、日志和 UI。
2. **区域语义**：`Holding`（FC03 读，FC06/FC16 写）；`Input`（FC04 只读，写请求回异常 02）。
3. **16 位寄存器一律大端**，线上先发高字节：`(hi<<8) | lo`。

### 2.2 编码规则

| 项 | 规则 |
|---|---|
| int16 | 按**二进制补码位模式**编码与解码；`-253` → `-25.3℃`。**实现不得依赖"超范围 `uint16_t` → `int16_t` 强制转换"这一实现定义行为**（`static_cast<int16_t>(x)` 在 `x > 32767` 时无标准保证），应显式按补码偏移（±2¹⁶）或等价的可移植写法换算（v1.1 修订） |
| uint16 | 原值直传，仅用于状态字 |
| 物理值↔raw | `raw = llround(value * scale)`；超出物理范围则 clamp 并记 WARN；`value = raw / scale` |
| float32 | 占连续 2 个寄存器，字序 **ABCD（高字在前）**：`offset+0 = bits>>16`，`offset+1 = bits & 0xFFFF`，字节内大端 |
| 位模式提取 | 必须 `std::memcpy`，禁止指针类型双关强转（严格别名违规） |
| 字序可配置 | `enum class WordOrder { ABCD, CDAB }`，默认 ABCD，两种均需单测往返 |

### 2.3 统一表容量

每台设备的 `holding` 与 `input` 各 **64 个寄存器**（偏移 0–63）。0–5 已定义，6–63 保留为 0。
越界判定：`offset + count > 64` → 异常 02。不做动态扩张，避免越界读到未定义值。

### 2.4 温度传感器（UnitID = 1）

| 区域 | 偏移 | 显示地址 | 名称 | 类型 | 缩放 | 单位 | 物理范围 | 可写 |
|---|---|---|---|---|---|---|---|---|
| Holding | 0 | 40001 | 当前温度 | int16 | 10 | ℃ | -40.0 ~ 125.0（raw -400~1250） | 是 |
| Holding | 1 | 40002 | 上限报警 | int16 | 10 | ℃ | 同上，默认 80.0 | 是 |
| Holding | 2 | 40003 | 下限报警 | int16 | 10 | ℃ | 同上，默认 -10.0 | 是 |
| Holding | 3 | 40004 | 运行状态 | uint16 | 1 | — | 0=停止 1=运行 | 是（仅 0/1） |
| Holding | 4 | 40005 | 浮点演示·高字 | float32(hi) | — | ℃ | 同温度 | 是 |
| Holding | 5 | 40006 | 浮点演示·低字 | float32(lo) | — | ℃ | 同上 | 是 |
| Input | 0 | 30001 | 温度采值镜像 | int16 | 10 | ℃ | 同偏移 0 | 否 |

### 2.5 压力传感器（UnitID = 2）

| 区域 | 偏移 | 显示地址 | 名称 | 类型 | 缩放 | 单位 | 物理范围 | 可写 |
|---|---|---|---|---|---|---|---|---|
| Holding | 0 | 40001 | 当前压力 | int16 | 1000 | MPa | 0.000 ~ 10.000（raw 0~10000） | 是 |
| Holding | 1 | 40002 | 上限报警 | int16 | 1000 | MPa | 默认 8.000（8000） | 是 |
| Holding | 2 | 40003 | 下限报警 | int16 | 1000 | MPa | 默认 0.000（0） | 是 |
| Holding | 3 | 40004 | 运行状态 | uint16 | 1 | — | 0/1 | 是 |
| Holding | 4 | 40005 | 浮点演示·高字 | float32(hi) | — | MPa | 0~10 | 是 |
| Holding | 5 | 40006 | 浮点演示·低字 | float32(lo) | — | MPa | 0~10 | 是 |
| Input | 0 | 30001 | 压力采值镜像 | int16 | 1000 | MPa | 同上 | 否 |

### 2.6 湿度传感器（UnitID = 3）

| 区域 | 偏移 | 显示地址 | 名称 | 类型 | 缩放 | 单位 | 物理范围 | 可写 |
|---|---|---|---|---|---|---|---|---|
| Holding | 0 | 40001 | 当前湿度 | int16 | 10 | %RH | 0.0 ~ 100.0（raw 0~1000） | 是 |
| Holding | 1 | 40002 | 上限报警 | int16 | 10 | %RH | 默认 90.0（900） | 是 |
| Holding | 2 | 40003 | 下限报警 | int16 | 10 | %RH | 默认 30.0（300） | 是 |
| Holding | 3 | 40004 | 运行状态 | uint16 | 1 | — | 0/1 | 是 |
| Holding | 4 | 40005 | 浮点演示·高字 | float32(hi) | — | %RH | 0~100 | 是 |
| Holding | 5 | 40006 | 浮点演示·低字 | float32(lo) | — | %RH | 0~100 | 是 |
| Input | 0 | 30001 | 湿度采值镜像 | int16 | 10 | %RH | 同上 | 否 |

新增设备：分配新的 UnitID（4–247），沿用同一套表结构（偏移 0–5 语义一致），保证客户端代码可复用。

### 2.7 异常码映射

| 场景 | 异常码 | 依据 |
|---|---|---|
| 功能码非 03/04/06/10 | **01** 非法功能 | 规范 |
| 数量为 0；FC03/04 数量 >125；FC16 数量 >123；FC16 字节数 ≠ 数量×2 | **03** 非法数据值 | 规范 |
| `offset + count > 64` | **02** 非法数据地址 | 规范 |
| 写 Input 区 | **02** 非法数据地址 | 规范 |
| 写入值超物理范围（clamp 后 ≠ 请求值） | **03** 非法数据值 | 规范 |
| 运行状态写入非 0/1 | **03** 非法数据值 | 规范 |
| UnitID 不存在；UnitID = 0（广播，本项目不支持） | **04** 从站设备故障 | **项目约定**（非规范强制，需在协议文档注明） |
| 帧内 Length 与实际字节数不符 | 不响应，丢帧 + WARN 日志 | 项目约定 |
| Protocol ID ≠ 0 | 关闭连接 + ERROR 日志 | 规范 |

### 2.8 样例报文（pytest 期望值来源，照规范写死，禁止从被测端抄）

```
读温度（UnitID=1, offset=0, count=1, TID=0x0001）
  请求: 00 01 00 00 00 06 01 03 00 00 00 01
  响应: 00 01 00 00 00 05 01 03 02 00 FA        ; 0x00FA = 250 → 25.0℃

写温度 26.5℃（offset=0, 265 = 0x0109）
  请求: 00 02 00 00 00 06 01 06 00 00 01 09
  响应: 00 02 00 00 00 06 01 06 00 00 01 09    ; 原样回显

读越界（offset=100, count=1）
  请求: 00 03 00 00 00 06 01 03 00 64 00 01
  响应: 00 03 00 00 00 03 01 83 02              ; 异常 02

非法功能码 0x05
  请求: 00 04 00 00 00 06 01 05 00 00 00 01
  响应: 00 04 00 00 00 03 01 85 01              ; 异常 01
```

### 2.9 协议常量（写入 `Mbap.h` 并注释出处）

- MBAP = TID(2) + PID(2，固定 0) + Length(2) + UnitID(1)，共 7 字节，全大端。
- `Length = 1(UnitID) + PDU 长度`，合法范围 2–254。
- FC03 请求 PDU：`03 | 起始(2) | 数量(2)`；响应：`03 | 字节数(1) | 数据(2N)`。
- FC06 请求/响应：`06 | 地址(2) | 值(2)`，响应原样回显。
- FC16 请求：`10 | 起始(2) | 数量(2) | 字节数(1) | 数据(2N)`；响应：`10 | 起始(2) | 数量(2)`。
- 异常响应：`(功能码|0x80) | 异常码(1)`。
- TCP 端口：默认 **1502**，命令行 `--port` / 配置文件可改，禁止硬编码。

---

## 3. 数据库表结构

| 表 | 字段 |
|---|---|
| `device` | id, name, type, unit_id UNIQUE, enabled, created_at |
| `register_def` | id, device_id FK, area, offset, data_type, scale, unit, min_value, max_value, writable |
| `register_sample` | id, device_id, area, offset, raw_value, ts（可选采样历史） |
| `comm_log` | id, ts, direction, peer, unit_id, fc, level, summary |
| `test_run` | id, ts, suite, total, passed, failed, skipped, duration_ms |
| `test_case_result` | id, run_id FK, case_name, status, message, duration_ms |

约定：全参数化 SQL（无字符串拼接）、外键 + 索引、`PRAGMA journal_mode=WAL`、`busy_timeout=5000`、单连接 + 内部互斥。

---

## 4. 目录结构

```
IndustrialCommunicationPlatform/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── .gitignore
├── .clang-format
├── legacy/                    # 旧代码只读留档，不参与编译
├── include/{device,network,protocol,service,database}/
├── src/{device,network,protocol,service,database}/
├── third_party/{catch2,sqlite3}/   # 源码内置，零网络依赖
├── ui/                        # Qt 界面
├── tests/{cpp,python}/
├── scripts/{build.bat,run_tests.bat}
├── docs/{design-v1.md,protocol.md,architecture.md,test_report.md,known_limits.md,interview_notes.md}
├── screenshots/
└── build/                     # 不入库
```

`include/` 与 `src/` 一一对应：`include/device/Device.h` ↔ `src/device/Device.cpp`。

---

## 5. 阶段计划

| 阶段 | 周 | 内容 | 完成标志 |
|---|---|---|---|
| **P0** 环境与基座 | W1 上半 | 新建 CMake 工程、`git init`、`.gitignore`、UTF-8 统一、`/std:c++17`、`/W4`、Catch2 内置、`icp_core` 骨架 | `cmake --build` 成功，`ctest` 有 1 个用例通过 |
| **P1** 设备与寄存器模型 | W1 下半 | Device(UnitID/DeviceType/RegisterMap)、RegisterMap、DeviceManager(map+锁+快照)、DeviceSimulator | 单测 ≥15 用例全绿 |
| **P2** TCP 通信 | W2 | SocketHandle、WinsockGuard、TcpServer(非阻塞)、TcpConnection(缓冲)、SessionManager、TcpClient | 并发/分段/粘包/启停 50 次全过 |
| **P3** Modbus 协议 | W3 | Mbap、MbapParser、Pdu、PduCodec、Exception、ByteOrder | Catch2 ≥30 用例，含样例报文逐字节比对 |
| **P4** 服务整合 | W4 | ModbusSlaveService、DeviceService、LogService、icp_server_console | pymodbus 读到 25.0℃，异常码逐条一致 |
| **P5** Python 测试 | W5 | conftest、独立 modbus_client、6 个测试文件、run_tests.bat | 一键全绿 ≥25 用例 + JUnit XML |
| **P6** Qt 界面 | W6 | 五页面 + 信号槽 | 实时监控、万条日志不卡、优雅退出 |
| **P7** SQLite | W7 | 建表、四仓储、WAL | 重启读回一致、10 万条查询 <200ms |
| **P8** 整合交付 | W8 | README、架构图、测试报告、截图、视频、简历与面试问答 | 干净 clone 一条命令构建全通过 |

硬门槛：上一阶段验收清单全部打勾才进入下一阶段。

---

## 6. 验收清单

### 6.1 P1 设备与寄存器模型

| # | 标准 | 验证 |
|---|---|---|
| 1.1 | UnitID 1/2/3 创建成功，重复 UnitID 被拒 | 单测 |
| 1.2 | raw 250 → 25.0℃，反向一致 | 单测往返 |
| 1.3 | raw -253 → -25.3℃（补码正确） | 单测 |
| 1.4 | 超范围写入 clamp + 返回错误码，无溢出 | 单测 |
| 1.5 | float32 ABCD/CDAB 双向可逆 | 随机 1000 组 |
| 1.6 | 8 线程 × 10 万次读写后数据一致 | 压测 |
| 1.7 | `40001→偏移 0`、`30001→input 偏移 0` 代码与文档双向印证 | 代码审查 |
| 1.8 | 越界 offset+count>64 返回 02 | 单测 |

### 6.2 P2 TCP

| # | 标准 |
|---|---|
| 2.1 | `start()` 立即返回，`stop()` 幂等；启停 50 次无 WSAEADDRINUSE、无句柄增长 |
| 2.2 | 5 客户端并发，报文不串包 |
| 2.3 | 200 字节分 200 次发送仍正确聚合；一次 3 帧正确切分 |
| 2.4 | 客户端被杀后服务端存活，记录 WSAECONNRESET |
| 2.5 | `stop()` 后 3 秒内线程全退，无 detach、无残留进程 |
| 2.6 | 代码中无裸 `closesocket`（grep 验证） |

### 6.3 P3 协议

| # | 标准 |
|---|---|
| 3.1 | MBAP 7 字段解析正确，Length = 1 + PDU 长度 |
| 3.2 | 半包（只到第 5 字节）不出帧，补齐后出帧 |
| 3.3 | 一包三帧依次切出，无残留错位 |
| 3.4 | Length 不符 → 丢帧 + WARN |
| 3.5 | PID ≠ 0 → 关闭连接 |
| 3.6 | 四条样例报文逐字节一致 |
| 3.7 | 数量 0 / >125 / >123 / 字节数不符 → 03 |
| 3.8 | 非法功能码 → `fc|0x80` + 01 |
| 3.9 | 16 位大端 + float 字序单测全绿 |
| 3.10 | pymodbus 四功能码全部成功 |

### 6.4 P4 服务整合

| # | 标准 |
|---|---|
| 4.1 | UnitID 1/2/3 命中各自寄存器空间，不串数据 |
| 4.2 | UnitID=99 → 04 |
| 4.3 | 写 input 30001 → 02 |
| 4.4 | 写 40004 值为 5 → 03 |
| 4.5 | 控制台 `read 1 40001` 输出 25.0 ℃ 且与寄存器一致 |

### 6.5 P5～P8

- P5：≥25 用例覆盖 10 类场景；动态端口；失败打印原始报文 hex；JUnit XML；结果入 `test_run`。
- P6：启停生效、每秒刷新不卡、万条日志不卡、优雅退出、工作线程零直接控件访问。
- P7：建表幂等、全参数化、重启读回、10 万条 <200ms、WAL 生效。
- P8：一条命令构建 + 测试全通过 + README/架构图/报告/截图/视频/简历问答齐备。

---

## 7. 风险与对策

| 风险 | 对策 |
|---|---|
| Qt6 环境配置失败 | Qt 6.x MSVC2022 64bit 官方包；CMake 显式 `CMAKE_PREFIX_PATH`；P0–P5 无 Qt 也能交付完整项目 |
| TCP 帧边界处理错误 | 长度字段驱动切帧 + 专项单测（半包/粘包/1 字节分段） |
| Length 语义误解 | 明确 `Length = 1 + PDU 长度`，写入本文档 §2.9 并单测核对 |
| 线程退出死锁 | 置标志 → shutdown → join，禁 detach，禁持锁 join |
| Socket 泄漏 | `SocketHandle` RAII，禁止裸句柄传递 |
| Winsock 链接失败 | `target_link_libraries(ws2_32)`；公共头统一 `WIN32_LEAN_AND_MEAN` |
| 自证式假通过 | 规范样例逐字节比对 + pymodbus 独立对端 + 抓包（可选） |
| SQLite 并发 busy | 单连接 + 互斥 + WAL + busy_timeout |
| 端口冲突 | fixture 动态取空闲端口；服务端端口可配置 |
| 进度失控 | 明确不做：UDP、Modbus RTU/串口、实时曲线、登录、Docker |
| 迁移期双逻辑并存 | P1 一次性完成替换，旧代码进 `legacy/` 不参与编译 |
| 依赖需联网下载 | Catch2 单头 + sqlite3 amalgamation 源码内置 |

---

## 8. 规范与测试依据

1. Modbus Application Protocol Specification **V1.1b3**（modbus.org, 2012）——功能码、PDU、异常码、数量上限。
2. Modbus Messaging on TCP/IP Implementation Guide **V1.0b**（modbus.org, 2006）——MBAP、Length 语义、TID、端口。
3. **RFC 9293**（TCP）——字节流语义与半关闭，理论依据。
4. **IEEE 754-2019**——32 位浮点位模式；字序为项目约定。

三条硬纪律：
- 测试期望值照规范写死，**不从被测端输出抄**。
- 每个功能码必须有第三方实现（pymodbus）交叉验证。
- 规范与实现冲突时，以规范为准，并记录偏差原因。

---

## 9. 工程约定

| 项 | 约定 |
|---|---|
| 编码 | 全部 UTF-8（无 BOM）+ 编译 `/utf-8` |
| 标准 | C++17，`CMAKE_CXX_STANDARD_REQUIRED ON` |
| 警告 | `/W4`；`icp_core` 加 `/WX` |
| 命名 | 类型 PascalCase；函数 camelCase；成员 `m_` 前缀；常量 `kPascalCase` |
| 头文件 | `#pragma once` + 必要的传统 guard，禁止裸 `#pragma` |
| 资源 | 全部 RAII，禁 new/delete 裸用，禁 detach |
| 注释 | 公共接口必须有职责/参数/线程安全说明 |
| 提交 | `feat/fix/docs/test/chore(scope): 描述`，每阶段至少 3 次提交 |
| 分支 | `main` 保护，阶段开发在 `stage/pX-xxx` 分支，验收后合入 |

---

## 附：修订记录

| 版本 | 日期 | 章节 | 变更 | 批准 |
|---|---|---|---|---|
| v1.0 | 2026-12-15 | — | 定稿：架构、寄存器映射、异常码、阶段计划与验收清单 | 用户 |
| v1.1 | 2026-12-16 | §2.2 编码规则（int16 行） | 删除"`static_cast<uint16_t>(static_cast<int16_t>(raw))`"这一指定写法，改为**语义描述**：按二进制补码位模式编码/解码，并明确禁止依赖超范围 `uint16_t → int16_t` 转换的实现定义行为。语义结果与 v1.0 完全等价，不改变任何寄存器参数、量程或默认值 | 用户（P1 收尾，2026-12-16） |

**v1.1 的边界说明**

- 仅涉及 §2.2 表中 int16 那一行，其余章节逐字未动。
- 不改变任何数值：偏移、显示地址、类型、缩放、量程、默认值、异常码映射全部保持 v1.0 原文。
- 记录该变更的理由：`static_cast<int16_t>(uint16_t)` 在 `x > 32767` 时属实现定义行为，MSVC 上恰好得到补码，但换编译器或换优化等级不保证；P1 实现已改为显式 ±2¹⁶ 换算，本修订使基线文字与实现口径一致。
