#include <catch_amalgamated.hpp>

#include <string>

#include "network/NetError.h"
#include "network/WinsockRuntime.h"

using icp::net::NetError;
using icp::net::WinsockRuntime;
using icp::net::WinsockSession;

TEST_CASE("WinsockRuntime: 引用计数、幂等释放与归零后重建", "[net][winsock]")
{
    WinsockRuntime& runtime = WinsockRuntime::instance();

    // 本用例不依赖前序状态：先要求初始为 0（其它用例都用 RAII 且在作用域内归还）。
    REQUIRE(runtime.refCount() == 0);
    REQUIRE_FALSE(runtime.isReady());

    // 首次 acquire 触发 WSAStartup
    REQUIRE(runtime.acquire());
    REQUIRE(runtime.isReady());
    REQUIRE(runtime.refCount() == 1);

    // 第二次 acquire 只加计数，不重复 Startup
    REQUIRE(runtime.acquire());
    REQUIRE(runtime.refCount() == 2);

    runtime.release();
    REQUIRE(runtime.refCount() == 1);
    REQUIRE(runtime.isReady());

    // 归零才真正 Cleanup
    runtime.release();
    REQUIRE(runtime.refCount() == 0);
    REQUIRE_FALSE(runtime.isReady());

    // 归零后重复 release 必须安全（修基线 I1 的"重复清理"）
    runtime.release();
    REQUIRE(runtime.refCount() == 0);
    REQUIRE_FALSE(runtime.isReady());

    // 归零后可以重新初始化（对应 P2 验收 2.1 的反复启停场景）
    REQUIRE(runtime.acquire());
    REQUIRE(runtime.isReady());
    REQUIRE(runtime.refCount() == 1);
    runtime.release();
    REQUIRE(runtime.refCount() == 0);
}

TEST_CASE("WinsockSession: RAII 自动持有与归还", "[net][winsock]")
{
    WinsockRuntime& runtime = WinsockRuntime::instance();
    REQUIRE(runtime.refCount() == 0);

    {
        WinsockSession session;
        REQUIRE(session.valid());
        REQUIRE(runtime.refCount() == 1);
        REQUIRE(runtime.isReady());
    }

    REQUIRE(runtime.refCount() == 0);
    REQUIRE_FALSE(runtime.isReady());

    // 嵌套两层，引用计数正确累加
    {
        WinsockSession outer;
        REQUIRE(outer.valid());
        {
            WinsockSession inner;
            REQUIRE(inner.valid());
            REQUIRE(runtime.refCount() == 2);
        }
        REQUIRE(runtime.refCount() == 1);
    }
    REQUIRE(runtime.refCount() == 0);
}

TEST_CASE("NetError: 错误名、错误码记录与可读文本", "[net][winsock]")
{
    icp::net::clearLastSystemError();
    REQUIRE(icp::net::lastSystemError() == 0);

    REQUIRE(std::string(icp::net::toString(NetError::Ok)) == "Ok");
    REQUIRE(std::string(icp::net::toString(NetError::Reset)) == "Reset");
    REQUIRE(std::string(icp::net::toString(NetError::ClosedByPeer)) == "ClosedByPeer");

    REQUIRE(icp::net::describeSystemError(0) == "无错误");

    // 10061 = WSAECONNREFUSED：系统消息库里有条目，应能翻译成非空文本
    const std::string refused = icp::net::describeSystemError(10061);
    REQUIRE_FALSE(refused.empty());
    REQUIRE(refused != "系统错误码 10061");

    // 无法翻译的码要给出兜底文本，而不是抛异常或返回空
    const std::string unknown = icp::net::describeSystemError(-12345);
    REQUIRE_FALSE(unknown.empty());
}

