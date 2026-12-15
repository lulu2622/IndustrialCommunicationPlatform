#pragma once

#include <string>

namespace icp
{

/// 返回项目语义化版本号，形如 "0.1.0"。
/// 存在意义：为构建系统提供一个最小但真实的符号，用于验证
/// /W4、/WX、/utf-8、C++17 与 Catch2 链接链是否全部打通。
/// 线程安全：无状态，任意线程可调用。
/// @return 版本号字符串，非空。
std::string versionString();

/// 返回编译期实际生效的 C++ 标准版本号（C++17 应为 201703L）。
/// 存在意义：验证 /Zc:__cplusplus 是否生效——MSVC 不加该选项时会恒定
/// 报告 199711L，导致"以为在用 C++17，实际按 C++98 语义编译"。
/// 线程安全：无状态，任意线程可调用。
/// @return 形如 201703L 的标准版本宏值。
long long cppStandard();

}  // namespace icp
