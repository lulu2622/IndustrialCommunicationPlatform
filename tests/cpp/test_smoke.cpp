/// P0 冒烟测试：验证"构建链 + 编译选项 + 测试框架"这条链路本身是可用的。
/// 它不测业务逻辑（业务逻辑从 P1 开始），只回答一个问题：
/// 这个工程能不能在 /W4、/WX、/utf-8、C++17 约束下真正编译、链接并跑出测试结果。
#include <catch_amalgamated.hpp>

#include <string>

#include "Version.h"

namespace
{

/// 粗略校验 "x.y.z" 形态：只含数字与两个点，非空。
bool looksLikeSemanticVersion(const std::string& text)
{
    if (text.empty())
    {
        return false;
    }

    int dotCount = 0;
    for (const char ch : text)
    {
        if (ch == '.')
        {
            ++dotCount;
            continue;
        }
        if (ch < '0' || ch > '9')
        {
            return false;
        }
    }
    return dotCount == 2;
}

}  // namespace

TEST_CASE("icp_core skeleton is usable", "[smoke]")
{
    SECTION("version string is non-empty and x.y.z shaped")
    {
        const std::string version = icp::versionString();
        REQUIRE_FALSE(version.empty());
        REQUIRE(looksLikeSemanticVersion(version));
    }

    SECTION("compiler really runs in C++17 mode")
    {
        // 若 /Zc:__cplusplus 未生效，MSVC 会返回 199711L，此断言即失败。
        // 这条断言的价值：防止"配置写了 C++17 但实际按旧标准编译"。
        REQUIRE(icp::cppStandard() >= 201703L);
    }

    SECTION("version string is stable across calls")
    {
        REQUIRE(icp::versionString() == icp::versionString());
    }
}
