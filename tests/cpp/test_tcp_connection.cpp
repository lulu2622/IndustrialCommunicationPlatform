#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "net_test_support.h"
#include "network/NetError.h"
#include "network/SocketHandle.h"
#include "network/TcpConnection.h"
#include "network/WinsockRuntime.h"

using icp::net::NetError;
using icp::net::SocketHandle;
using icp::net::TcpConnection;
using icp::net::WinsockSession;

namespace
{

/// 生成确定性的测试载荷，便于逐字节比对。
std::vector<std::uint8_t> makePayload(std::size_t size)
{
    std::vector<std::uint8_t> payload(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        payload[i] = static_cast<std::uint8_t>((i * 37U + 11U) & 0xFFU);
    }
    return payload;
}

}  // namespace

TEST_CASE("TcpConnection: 构造接管所有权与基本属性", "[net][connection]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    icp::test::LoopbackPair pair = icp::test::makeLoopbackPair();
    REQUIRE(pair.valid());

    const std::string expectedPeer = "127.0.0.1:" + std::to_string(pair.port);

    {
        TcpConnection connection(7, std::move(pair.server), expectedPeer);

        REQUIRE(connection.id() == 7);
        REQUIRE(connection.isOpen());
        REQUIRE(connection.peerAddress() == expectedPeer);
        REQUIRE(connection.bytesSent() == 0);
        REQUIRE(connection.bytesReceived() == 0);
    }

    // 连接对象析构后：它持有的句柄已被关闭，对端 recv 应拿到 0（或重置）
    icp::test::setReceiveTimeout(static_cast<SOCKET>(pair.client.get()), 2000);
    std::vector<std::uint8_t> tail(8);
    const int rc = ::recv(static_cast<SOCKET>(pair.client.get()),
                          reinterpret_cast<char*>(tail.data()), static_cast<int>(tail.size()), 0);
    REQUIRE(rc <= 0);
}

TEST_CASE("TcpConnection: 全量发送不丢字节、计数器准确", "[net][connection]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    icp::test::LoopbackPair pair = icp::test::makeLoopbackPair();
    REQUIRE(pair.valid());

    TcpConnection connection(11, std::move(pair.server),
                             "127.0.0.1:" + std::to_string(pair.port));

    const std::vector<std::uint8_t> payload = makePayload(10000);
    REQUIRE(connection.send(payload) == NetError::Ok);
    REQUIRE(connection.bytesSent() == payload.size());

    std::vector<std::uint8_t> received;
    const SOCKET clientSocket = static_cast<SOCKET>(pair.client.get());
    icp::test::setReceiveTimeout(clientSocket, 2000);
    REQUIRE(icp::test::receiveUpTo(clientSocket, payload.size(), received) == payload.size());
    REQUIRE(received == payload);

    // 分两次发送，内容必须按发送顺序拼接（发送互斥保证顺序）
    const std::vector<std::uint8_t> first = makePayload(300);
    std::vector<std::uint8_t> second(200, 0x5A);
    REQUIRE(connection.send(first) == NetError::Ok);
    REQUIRE(connection.send(second) == NetError::Ok);
    REQUIRE(connection.bytesSent() == 10000 + first.size() + second.size());

    std::vector<std::uint8_t> again;
    REQUIRE(icp::test::receiveUpTo(clientSocket, first.size() + second.size(), again) ==
            first.size() + second.size());
    REQUIRE(std::equal(first.begin(), first.end(), again.begin()));
    REQUIRE(std::equal(second.begin(), second.end(), again.begin() + first.size()));
}

TEST_CASE("TcpConnection: close 幂等并拒绝后续发送", "[net][connection]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    icp::test::LoopbackPair pair = icp::test::makeLoopbackPair();
    REQUIRE(pair.valid());

    TcpConnection connection(13, std::move(pair.server), "127.0.0.1:1");
    REQUIRE(connection.isOpen());

    connection.close();
    REQUIRE_FALSE(connection.isOpen());

    // 重复 close 必须安全（幂等）
    connection.close();
    REQUIRE_FALSE(connection.isOpen());

    const std::vector<std::uint8_t> data = makePayload(16);
    REQUIRE(connection.send(data) == NetError::NotConnected);
    REQUIRE(connection.bytesSent() == 0);
}

TEST_CASE("TcpConnection: 空发送与非法参数", "[net][connection]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    icp::test::LoopbackPair pair = icp::test::makeLoopbackPair();
    REQUIRE(pair.valid());

    TcpConnection connection(17, std::move(pair.server), "127.0.0.1:1");

    // 长度为 0 视为成功空操作
    REQUIRE(connection.send(nullptr, 0) == NetError::Ok);
    const std::vector<std::uint8_t> empty;
    REQUIRE(connection.send(empty) == NetError::Ok);

    // 长度非 0 但指针为空属于编程错误
    REQUIRE(connection.send(nullptr, 5) == NetError::InvalidArgument);
}

TEST_CASE("TcpConnection: 句柄无效时构造抛 invalid_argument", "[net][connection]")
{
    // 空 SocketHandle 表示没有句柄，构造必须显式失败而不是造出一个"假连接"
    REQUIRE_THROWS_AS(TcpConnection(1, SocketHandle{}, "127.0.0.1:1"), std::invalid_argument);
}

TEST_CASE("SocketHandle: 移动语义与释放语义", "[net][connection]")
{
    SocketHandle empty;
    REQUIRE_FALSE(empty.valid());
    REQUIRE(empty.get() == SocketHandle::kInvalidSocket);

    WinsockSession session;
    REQUIRE(session.valid());

    icp::test::LoopbackPair pair = icp::test::makeLoopbackPair();
    REQUIRE(pair.valid());

    const std::uintptr_t raw = pair.server.get();
    SocketHandle moved(std::move(pair.server));
    REQUIRE(moved.valid());
    REQUIRE(moved.get() == raw);
    REQUIRE_FALSE(pair.server.valid());  // 源对象交出了所有权

    const std::uintptr_t released = moved.release();
    REQUIRE_FALSE(moved.valid());
    REQUIRE(released == raw);

    // release 之后句柄归调用方；用新的 SocketHandle 接回来，保证只关一次
    SocketHandle reclaimed(released);
    REQUIRE(reclaimed.valid());
}

TEST_CASE("SocketHandle: 循环创建销毁不泄漏句柄", "[net][connection]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    // 预热：让 Winsock 内部缓存、Catch2 输出等一次性分配先完成
    for (int i = 0; i < 5; ++i)
    {
        icp::test::LoopbackPair warmup = icp::test::makeLoopbackPair();
        REQUIRE(warmup.valid());
    }

    const DWORD baseline = icp::test::processHandleCount();

    for (int i = 0; i < 100; ++i)
    {
        icp::test::LoopbackPair pair = icp::test::makeLoopbackPair();
        REQUIRE(pair.valid());
    }

    const DWORD after = icp::test::processHandleCount();
    REQUIRE(after <= baseline + 16);
}

