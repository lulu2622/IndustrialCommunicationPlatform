# 工业设备多协议通信仿真与自动化测试平台 (ICP)

一套**纯软件**的工业设备通信仿真平台：模拟虚拟工业设备、Modbus TCP 服务端与上位机客户端，
并提供 Qt 桌面可视化、Python 自动化测试与 SQLite 数据持久化。不依赖任何真实工业硬件。

> **当前进度：P0（工程基座）已完成。** 阶段计划与验收清单见 `docs/PROGRESS.md` 与 `docs/design-v1.md`。

---

## 环境要求

| 组件 | 版本 | 说明 |
|---|---|---|
| Visual Studio Community 2022 | 17.x（MSVC v143） | 需勾选"使用 C++ 的桌面开发"工作负载 |
| CMake | ≥ 3.21 | VS2022 自带 3.31.x，脚本会自动定位 |
| Windows SDK | 10.0.26100 或更高 | 随 VS 安装 |
| Python | 3.9+ | P5 阶段用于自动化测试 |
| Git | 2.x | 版本控制 |

本项目**不需要**额外安装 Catch2：Catch2 v3.5.2 单文件版（`catch_amalgamated.*`）已内置在
`third_party/catch2/`，编译时直接参与构建，零网络依赖。

---

## 构建与测试

### 方式一：一键脚本（推荐）

```bat
scripts\build.bat        :: 配置 + 编译
scripts\run_tests.bat    :: 配置 + 编译 + ctest
```

产物位置：`build\vs2022\bin\Debug\`（静态库在 `build\vs2022\lib\Debug\`）。

### 方式二：命令行（CMake Presets）

```bat
cmake --preset vs2022
cmake --build --preset debug
ctest --preset debug
```

### 方式三：Visual Studio 2022

用 VS2022 的「打开本地文件夹」功能选中本仓库根目录（含 `CMakeLists.txt`），
VS 会自动识别 `CMakePresets.json`。也可直接打开 `build\vs2022\*.sln`（需先执行过 configure）。

---

## 目录结构

```
IndustrialCommunicationPlatform/
├── CMakeLists.txt            # 顶层构建脚本（多 target，依赖单向）
├── CMakePresets.json         # vs2022 / debug / release / test 预设
├── include/                  # 公共头文件（与 src 一一对应）
│   ├── Version.h
│   └── device|protocol|network|service|database/   # 后续阶段填充
├── src/                      # 实现代码
├── tests/
│   ├── cpp/                  # Catch2 单元测试
│   └── python/               # pytest（P5）
├── third_party/catch2/       # Catch2 v3.5.2 单文件版（已内置）
├── scripts/                  # build.bat / run_tests.bat
├── docs/                     # 设计基线与阶段记录
├── legacy/                   # 旧版 VS 工程，只读留档，不参与编译
├── ui/                       # Qt 界面（P6）
└── build/                    # 构建产物，不入库
```

---

## 构建配置要点

| 项 | 取值 | 位置 |
|---|---|---|
| C++ 标准 | C++17，严格（`CXX_EXTENSIONS OFF`） | `CMakeLists.txt` |
| 源码编码 | UTF-8（无 BOM），编译期 `/utf-8` | `.editorconfig` + `CMakeLists.txt` |
| 警告等级 | `/W4`；`icp_core` 额外 `/WX`（警告即错误） | `CMakeLists.txt` |
| 符合性 | `/permissive-`、`/Zc:__cplusplus` | `CMakeLists.txt` |
| 第三方代码 | Catch2 单独 `/W0`，不受本项目警告策略约束 | `CMakeLists.txt` |

`/Zc:__cplusplus` 是刻意加的：MSVC 默认把 `__cplusplus` 恒定报成 `199711L`，
会让"写了 C++17 却按旧语义编译"的问题无法被察觉。`tests/cpp/test_smoke.cpp` 里
有一条断言专门守护这一点。

---

## 文档

| 文件 | 内容 |
|---|---|
| `docs/design-v1.md` | **设计基线**：现有代码审查、架构、模块划分、寄存器映射表、异常码、阶段计划、验收标准、工程约定 |
| `docs/PROGRESS.md` | 阶段进度看板、下一步任务、遗留问题、变更记录 |

**新开对话继续开发时**，请先让助手读这两个文件，再开工。

---

## 已知限制（P0 阶段）

- 仅有构建链路与冒烟测试，尚无业务代码（P1 起）。
- `legacy/` 内为旧版工程原型，编码为 GBK，按你的要求**保持原样不做转换**，仅作演进留档，不参与编译。
- 构建使用 Visual Studio 生成器（MSBuild）；Ninja 生成器可在需要更快增量编译时于 P2 加入预设。
