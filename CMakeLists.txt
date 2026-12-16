# =============================================================================
#  工业设备多协议通信仿真与自动化测试平台 (ICP)
#  顶层构建脚本 —— 阶段 P0
# -----------------------------------------------------------------------------
#  设计基线：docs/design-v1.md
#  目标：C++17 / MSVC v143 / x64 / 全局 /W4，icp_core 额外 /WX
#  约定：源代码一律 UTF-8（无 BOM），编译期强制 /utf-8
# =============================================================================
cmake_minimum_required(VERSION 3.21)

project(IndustrialCommunicationPlatform
    VERSION 0.1.0
    DESCRIPTION "Industrial device multi-protocol simulation and automated test platform"
    LANGUAGES CXX)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# --- 语言标准：严格 C++17，关闭编译器扩展 --------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- 产物目录：固定到 build/<preset>/bin/<Config>，不污染源码树 -----------
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
# Visual Studio 为多配置生成器，必须按配置逐个指定产物路径
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG         ${CMAKE_BINARY_DIR}/bin/Debug)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE       ${CMAKE_BINARY_DIR}/bin/Release)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO ${CMAKE_BINARY_DIR}/bin/RelWithDebInfo)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL    ${CMAKE_BINARY_DIR}/bin/MinSizeRel)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_DEBUG         ${CMAKE_BINARY_DIR}/lib/Debug)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE       ${CMAKE_BINARY_DIR}/lib/Release)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELWITHDEBINFO ${CMAKE_BINARY_DIR}/lib/RelWithDebInfo)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_MINSIZEREL    ${CMAKE_BINARY_DIR}/lib/MinSizeRel)

# --- MSVC 通用编译选项 -----------------------------------------------------
if(MSVC)
    add_compile_options(
        /utf-8          # 源文件与执行字符集均为 UTF-8，中文日志/注释不乱码
        /W4             # 高警告等级（设计基线要求）
        /permissive-    # 关闭 MSVC 宽松模式，更贴近标准语义
        /Zc:__cplusplus # 让 __cplusplus 反映真实标准（默认恒为 199711L）
        /MP             # 多源文件并行编译
    )
endif()

# --- 公共头目录 ------------------------------------------------------------
set(ICP_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

# =============================================================================
#  icp_core —— 纯 C++ 逻辑库
#  铁律：不得包含任何 Windows / Qt 头文件，保证协议层可被毫秒级单测。
# =============================================================================
add_library(icp_core STATIC
    src/Version.cpp
    src/device/RegisterMap.cpp
    src/device/Device.cpp
    src/device/DeviceManager.cpp
    src/device/DeviceSimulator.cpp
)
target_include_directories(icp_core PUBLIC ${ICP_INCLUDE_DIR})
# 设计基线：仅 icp_core 开启「警告即错误」
target_compile_options(icp_core PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/WX>)
set_target_properties(icp_core PROPERTIES FOLDER "core")

# =============================================================================
#  icp_net / icp_db / icp_service / icp_server_console / icp_gui
#  分别于 P2 / P7 / P4 / P4 / P6 阶段在此处追加，依赖方向严格单向：
#      core <- net <- service -> gui
#      core <- db  <- service
# =============================================================================

# =============================================================================
#  单元测试（Catch2 v3.5.2，源码内置，零网络依赖）
# =============================================================================
include(CTest)

if(BUILD_TESTING)
    add_library(catch2_amalgamated STATIC
        third_party/catch2/catch_amalgamated.cpp
    )
    target_include_directories(catch2_amalgamated PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2
    )
    # 第三方代码不受本项目警告策略约束：以 /W0 覆盖目录级 /W4，且绝不开 /WX
    target_compile_options(catch2_amalgamated PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W0>)
    set_target_properties(catch2_amalgamated PROPERTIES FOLDER "third_party")

    # CONFIGURE_DEPENDS：新增测试文件后无需手动重配 CMake
    file(GLOB ICP_TEST_SOURCES CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/cpp/*.cpp
    )

    add_executable(tests_cpp ${ICP_TEST_SOURCES})
    target_link_libraries(tests_cpp PRIVATE icp_core catch2_amalgamated)
    set_target_properties(tests_cpp PROPERTIES FOLDER "tests")

    add_test(NAME core.smoke COMMAND tests_cpp --reporter console --durations yes)
endif()
