#include <catch_amalgamated.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "net_test_support.h"
#include "network/FrameHandler.h"
#include "network/NetError.h"
#include "network/TcpConnection.h"
#include "network/TcpServer.h"
#include "network/WinsockRuntime.h"

using icp::net::FrameHandler;
using icp::net::LogSink;
using icp::net::NetError;
using icp::net::NetLogLevel;
using icp::net::ServerState;
using icp::net::TcpConnection;
using icp::net::TcpServer;
using icp::net::TcpServerConfig;
using icp::net::WinsockSession;

namespace
{

/// 定长切帧 + 原样回显的测试用 handler（不涉及任何 Modbus 语义）。
class FixedFrameHandler : public FrameHandler
{
public:
    explicit FixedFrameHandler(std::size_t frameSize, std::size_t maxBuffered = 4096)
        : frameSize_(frameSize), maxBuffered_(maxBuffered)
    {
    }

    bool tryExtractFrame(std::vector<std::uint8_t>& buffer,
                         std::vector<std::uint8_t>& frame) override
    {
        if (buffer.size() < frameSize_)
        {
            return false;
        }
        const std::ptrdiff_t take = static_cast<std::ptrdiff_t>(frameSize_);
        frame.assign(buffer.begin(), buffer.begin() + take);
        buffer.erase(buffer.begin(), buffer.begin() + take);
        return true;
    }

    void onFrame(TcpConnection& connection, const std::vector<std::uint8_t>& frame) override
    {
        frames_.fetch_add(1);
        if (echoEnabled_.load())
        {
            (void)connection.send(frame);
        }
    }

    void onConnected(TcpConnection& connection) override
    {
        (void)connection;
        connected_.fetch_add(1);
    }

    void onDisconnected(TcpConnection& connection, NetError reason) override
    {
        (void)connection;
        lastReason_.store(reason);
        disconnected_.fetch_add(1);
    }

    std::size_t maxBufferedBytes() const override { return maxBuffered_; }

    std::atomic<int> connected_{0};
    std::atomic<int> frames_{0};
    std::atomic<int> disconnected_{0};
    std::atomic<NetError> lastReason_{NetError::Ok};
    std::atomic<bool> echoEnabled_{true};

private:
    std::size_t frameSize_;
    std::size_t maxBuffered_;
};

/// 故意违反切帧契约：返回 true 但一个字节也不消费。
class NonConsumingFramer : public FrameHandler
{
public:
    bool tryExtractFrame(std::vector<std::uint8_t>& buffer,
                         std::vector<std::uint8_t>& frame) override
    {
        if (buffer.empty())
        {
            return false;
        }
        frame.assign(buffer.begin(), buffer.end());
        return true;  // 没有 erase：违反契约
    }

    void onFrame(TcpConnection& connection, const std::vector<std::uint8_t>& frame) override
    {
        (void)connection;
        (void)frame;
        frames_.fetch_add(1);
    }

    void onDisconnected(TcpConnection& connection, NetError reason) override
    {
        (void)connection;
        lastReason_.store(reason);
        disconnected_.fetch_add(1);
    }

    std::atomic<int> frames_{0};
    std::atomic<int> disconnected_{0};
    std::atomic<NetError> lastReason_{NetError::Ok};
};

/// 收到 'X' 帧就抛异常，用于验证"异常不逃出会话线程、只杀该连接"。
class ThrowingOnXHandler : public FrameHandler
{
public:
    bool tryExtractFrame(std::vector<std::uint8_t>& buffer,
                         std::vector<std::uint8_t>& frame) override
    {
        if (buffer.empty())
        {
            return false;
        }
        frame.assign(buffer.begin(), buffer.begin() + 1);
        buffer.erase(buffer.begin());
        return true;
    }

    void onFrame(TcpConnection& connection, const std::vector<std::uint8_t>& frame) override
    {
        if (!frame.empty() && frame[0] == static_cast<std::uint8_t>('X'))
        {
            throw std::runtime_error("故意抛出的 handler 异常");
        }
        (void)connection.send(frame);
    }

    void onDisconnected(TcpConnection& connection, NetError reason) override
    {
        (void)connection;
        lastReason_.store(reason);
        disconnected_.fetch_add(1);
    }

    std::atomic<int> disconnected_{0};
    std::atomic<NetError> lastReason_{NetError::Ok};
};

/// 收集日志，用于断言错误路径确实走了日志接缝（不依赖控制台）。
class LogCollector
{
public:
    LogSink sink()
    {
        return [this](NetLogLevel level, const std::string& text) { add(level, text); };
    }

    void add(NetLogLevel level, const std::string& text)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.emplace_back(level, text);
    }

    std::size_t countLevel(NetLogLevel level) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t count = 0;
        for (const auto& entry : entries_)
        {
            if (entry.first == level)
            {
                ++count;
            }
        }
        return count;
    }

    std::size_t size() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.size();
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::pair<NetLogLevel, std::string>> entries_;
};

/// 测试统一用动态端口 + loopback：不占固定端口，用例之间互不干扰。
TcpServerConfig makeConfig()
{
    TcpServerConfig config;
    config.port = 0;
    config.bindAddress = "127.0.0.1";
    return config;
}

std::vector<std::uint8_t> makeBytes(std::size_t size, std::uint8_t seed)
{
    std::vector<std::uint8_t> data(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        data[i] = static_cast<std::uint8_t>((seed + i * 13U) & 0xFFU);
    }
    return data;
}

/// 连接 + 发一帧 + 收回声，返回回声内容。
std::vector<std::uint8_t> roundTrip(std::uint16_t port, const std::vector<std::uint8_t>& payload)
{
    std::vector<std::uint8_t> received;
    icp::net::SocketHandle client = icp::test::connectTo(port);
    if (!client.valid())
    {
        return received;
    }
    if (!icp::test::sendAll(static_cast<SOCKET>(client.get()), payload))
    {
        return received;
    }
    (void)icp::test::receiveUpTo(static_cast<SOCKET>(client.get()), payload.size(), received);
    return received;
}

}  // namespace

TEST_CASE("TcpServer: 启动与停止基本流程", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServer server(handler, makeConfig());

    REQUIRE(server.state() == ServerState::Idle);
    REQUIRE_FALSE(server.isRunning());
    REQUIRE(server.connectionCount() == 0);

    REQUIRE(server.start() == NetError::Ok);
    REQUIRE(server.isRunning());
    REQUIRE(server.state() == ServerState::Running);
    REQUIRE(server.boundPort() > 0);
    REQUIRE(server.lastError() == NetError::Ok);

    server.stop();
    REQUIRE_FALSE(server.isRunning());
    REQUIRE(server.state() == ServerState::Idle);
    REQUIRE(server.connectionCount() == 0);
}

TEST_CASE("TcpServer: start() 非阻塞返回（< 100ms）", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(4);
    TcpServer server(handler, makeConfig());

    const auto begin = std::chrono::steady_clock::now();
    REQUIRE(server.start() == NetError::Ok);
    const auto elapsed = std::chrono::steady_clock::now() - begin;

    REQUIRE(elapsed < std::chrono::milliseconds(100));

    // 立即返回不等于没在监听：马上就能连上。
    icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
    REQUIRE(client.valid());

    server.stop();
}

TEST_CASE("TcpServer: 重复 start、重复 stop 与 Idle 下 stop", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(4);

    SECTION("未启动时 stop() 安全")
    {
        TcpServer server(handler, makeConfig());
        server.stop();
        server.stop();
        REQUIRE(server.state() == ServerState::Idle);
    }

    SECTION("重复 start() 返回 AlreadyRunning，且不破坏已有监听")
    {
        TcpServer server(handler, makeConfig());
        REQUIRE(server.start() == NetError::Ok);
        const std::uint16_t port = server.boundPort();

        REQUIRE(server.start() == NetError::AlreadyRunning);
        REQUIRE(server.lastError() == NetError::AlreadyRunning);
        REQUIRE(server.state() == ServerState::Running);
        REQUIRE(server.boundPort() == port);  // 原监听没被弄坏

        server.stop();
    }

    SECTION("连续两次 stop() 幂等")
    {
        TcpServer server(handler, makeConfig());
        REQUIRE(server.start() == NetError::Ok);
        server.stop();
        server.stop();
        REQUIRE(server.state() == ServerState::Idle);
        REQUIRE(server.connectionCount() == 0);
    }
}

TEST_CASE("TcpServer: 动态端口与单客户端回显", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(64);
    TcpServerConfig config = makeConfig();
    config.port = 0;
    TcpServer server(handler, config);

    REQUIRE(server.start() == NetError::Ok);
    REQUIRE(server.boundPort() > 0);

    const std::vector<std::uint8_t> payload = makeBytes(64, 7);
    const std::vector<std::uint8_t> echo = roundTrip(server.boundPort(), payload);

    REQUIRE(echo == payload);
    REQUIRE(server.totalAccepted() == 1);
    REQUIRE(icp::test::waitFor([&handler]() { return handler.frames_.load() >= 1; }));

    server.stop();
}

TEST_CASE("TcpServer: 5 客户端并发不串包", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(16);
    TcpServer server(handler, makeConfig());
    REQUIRE(server.start() == NetError::Ok);

    const std::size_t clientCount = 5;
    std::vector<icp::net::SocketHandle> clients;
    clients.reserve(clientCount);
    for (std::size_t i = 0; i < clientCount; ++i)
    {
        icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
        REQUIRE(client.valid());
        clients.push_back(std::move(client));
    }

    REQUIRE(icp::test::waitFor([&server]() { return server.connectionCount() == 5; }));

    std::vector<std::vector<std::uint8_t>> payloads;
    for (std::size_t i = 0; i < clientCount; ++i)
    {
        payloads.push_back(makeBytes(16, static_cast<std::uint8_t>(0x10 + i)));
        REQUIRE(icp::test::sendAll(static_cast<SOCKET>(clients[i].get()), payloads[i]));
    }

    for (std::size_t i = 0; i < clientCount; ++i)
    {
        std::vector<std::uint8_t> echo;
        REQUIRE(icp::test::receiveUpTo(static_cast<SOCKET>(clients[i].get()), 16, echo) == 16);
        REQUIRE(echo == payloads[i]);  // 每个客户端只收到自己那份
    }

    REQUIRE(server.totalAccepted() == 5);

    server.stop();
}

TEST_CASE("TcpServer: 客户端断开后槽位在 2 秒内回收", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServer server(handler, makeConfig());
    REQUIRE(server.start() == NetError::Ok);

    {
        icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
        REQUIRE(client.valid());
        REQUIRE(icp::test::waitFor([&server]() { return server.connectionCount() == 1; }));
    }  // 客户端句柄析构 → 正常关闭

    REQUIRE(icp::test::waitFor([&server]() { return server.connectionCount() == 0; }, 2000));
    REQUIRE(icp::test::waitFor([&handler]() { return handler.disconnected_.load() == 1; }));

    server.stop();
}

TEST_CASE("TcpServer: 存在空闲客户端时 stop() 在 3 秒内完成", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServer server(handler, makeConfig());
    REQUIRE(server.start() == NetError::Ok);

    icp::net::SocketHandle first = icp::test::connectTo(server.boundPort());
    icp::net::SocketHandle second = icp::test::connectTo(server.boundPort());
    REQUIRE(first.valid());
    REQUIRE(second.valid());
    REQUIRE(icp::test::waitFor([&server]() { return server.connectionCount() == 2; }));

    const auto begin = std::chrono::steady_clock::now();
    server.stop();
    const auto elapsed = std::chrono::steady_clock::now() - begin;

    REQUIRE(elapsed < std::chrono::seconds(3));
    REQUIRE(server.state() == ServerState::Idle);
    REQUIRE(server.connectionCount() == 0);
}

TEST_CASE("TcpServer: 停止后可以再次启动", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServer server(handler, makeConfig());

    REQUIRE(server.start() == NetError::Ok);
    const std::uint16_t firstPort = server.boundPort();
    REQUIRE(!roundTrip(firstPort, makeBytes(8, 1)).empty());
    server.stop();

    REQUIRE(server.start() == NetError::Ok);
    REQUIRE(server.isRunning());
    REQUIRE(server.boundPort() > 0);

    const std::vector<std::uint8_t> payload = makeBytes(8, 2);
    REQUIRE(roundTrip(server.boundPort(), payload) == payload);

    server.stop();
}

TEST_CASE("TcpServer: onConnected / onDisconnected 回调语义", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServer server(handler, makeConfig());
    REQUIRE(server.start() == NetError::Ok);

    {
        icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
        REQUIRE(client.valid());
        REQUIRE(icp::test::waitFor([&handler]() { return handler.connected_.load() == 1; }));
    }

    REQUIRE(icp::test::waitFor([&handler]() { return handler.disconnected_.load() == 1; }));
    REQUIRE(handler.lastReason_.load() == NetError::ClosedByPeer);
    REQUIRE(handler.connected_.load() == 1);
    REQUIRE(handler.disconnected_.load() == 1);

    server.stop();
}

TEST_CASE("TcpServer: maxConnections 上限拒绝新连接", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServerConfig config = makeConfig();
    config.maxConnections = 2;
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    icp::net::SocketHandle first = icp::test::connectTo(server.boundPort());
    icp::net::SocketHandle second = icp::test::connectTo(server.boundPort());
    REQUIRE(first.valid());
    REQUIRE(second.valid());
    REQUIRE(icp::test::waitFor([&server]() { return server.connectionCount() == 2; }));

    icp::net::SocketHandle third = icp::test::connectTo(server.boundPort());
    REQUIRE(third.valid());  // TCP 握手能完成，但随即被服务端拒绝

    REQUIRE(icp::test::waitFor([&server]() { return server.rejectedCount() == 1; }));
    REQUIRE(server.isRunning());  // 拒绝不影响服务端

    const std::vector<std::uint8_t> payload = makeBytes(8, 3);
    REQUIRE(icp::test::sendAll(static_cast<SOCKET>(first.get()), payload));
    std::vector<std::uint8_t> echo;
    REQUIRE(icp::test::receiveUpTo(static_cast<SOCKET>(first.get()), 8, echo) == 8);
    REQUIRE(echo == payload);

    server.stop();
}

TEST_CASE("TcpServer: 缓冲恰好填满上限仍然可用", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    // 上限 64 + 帧长 32：一次 64 字节正好填满，切出两帧，不应误判溢出
    FixedFrameHandler handler(32, 64);
    TcpServer server(handler, makeConfig());
    REQUIRE(server.start() == NetError::Ok);

    const std::vector<std::uint8_t> payload = makeBytes(64, 5);
    REQUIRE(roundTrip(server.boundPort(), payload) == payload);
    // 客户端在 roundTrip 返回后关闭，所以这里不能断言"没断过"；
    // 关键是不能因溢出被断开（正常对端关闭是 ClosedByPeer）。
    REQUIRE(handler.lastReason_.load() != NetError::BufferOverflow);
    REQUIRE(handler.frames_.load() == 2);

    server.stop();
}

TEST_CASE("TcpServer: 接收缓冲超过上限即按 BufferOverflow 关闭", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    // 帧长 100 > 上限 64：永远切不出帧，数据只能堆在缓冲里 → 必然溢出
    FixedFrameHandler handler(100, 64);
    LogCollector logs;
    TcpServerConfig config = makeConfig();
    config.logSink = logs.sink();
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
    REQUIRE(client.valid());

    std::vector<std::uint8_t> overflow = makeBytes(80, 9);  // 80 > 64
    REQUIRE(icp::test::sendAll(static_cast<SOCKET>(client.get()), overflow));

    REQUIRE(icp::test::waitFor([&handler]() { return handler.disconnected_.load() == 1; }));
    REQUIRE(handler.lastReason_.load() == NetError::BufferOverflow);
    REQUIRE(logs.countLevel(NetLogLevel::Error) >= 1);
    REQUIRE(server.isRunning());

    server.stop();
}

TEST_CASE("TcpServer: 切帧器不消费数据被判契约违规", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    NonConsumingFramer handler;
    LogCollector logs;
    TcpServerConfig config = makeConfig();
    config.logSink = logs.sink();
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
    REQUIRE(client.valid());

    REQUIRE(icp::test::sendAll(static_cast<SOCKET>(client.get()), makeBytes(4, 4)));

    REQUIRE(icp::test::waitFor([&handler]() { return handler.disconnected_.load() == 1; }));
    REQUIRE(handler.lastReason_.load() == NetError::HandlerContractViolation);
    REQUIRE(logs.countLevel(NetLogLevel::Error) >= 1);
    REQUIRE(server.isRunning());

    server.stop();
}

TEST_CASE("TcpServer: onFrame 抛异常只影响该连接", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    ThrowingOnXHandler handler;
    LogCollector logs;
    TcpServerConfig config = makeConfig();
    config.logSink = logs.sink();
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    {
        icp::net::SocketHandle bad = icp::test::connectTo(server.boundPort());
        REQUIRE(bad.valid());
        REQUIRE(icp::test::sendAll(static_cast<SOCKET>(bad.get()),
                                   std::vector<std::uint8_t>{static_cast<std::uint8_t>('X')}));
        REQUIRE(icp::test::waitFor([&handler]() { return handler.disconnected_.load() == 1; }));
        REQUIRE(handler.lastReason_.load() == NetError::SystemError);
    }

    REQUIRE(server.isRunning());
    REQUIRE(logs.countLevel(NetLogLevel::Error) >= 1);

    // 服务端仍能正常服务新连接
    const std::vector<std::uint8_t> payload = {static_cast<std::uint8_t>('A')};
    REQUIRE(roundTrip(server.boundPort(), payload) == payload);

    server.stop();
}

TEST_CASE("TcpServer: 小 recvChunk 仍能正确聚合大帧", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(200);
    TcpServerConfig config = makeConfig();
    config.recvChunkBytes = 32;  // 每次最多收 32 字节，200 字节要 7 次才凑齐
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    const std::vector<std::uint8_t> payload = makeBytes(200, 6);
    REQUIRE(roundTrip(server.boundPort(), payload) == payload);
    REQUIRE(handler.frames_.load() == 1);

    server.stop();
}

TEST_CASE("TcpServer: 反复 start/stop 不泄漏线程与句柄", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    FixedFrameHandler handler(8);
    TcpServer server(handler, makeConfig());

    DWORD baseline = 0;
    const int cycles = 10;

    for (int cycle = 0; cycle < cycles; ++cycle)
    {
        REQUIRE(server.start() == NetError::Ok);

        {
            icp::net::SocketHandle first = icp::test::connectTo(server.boundPort());
            icp::net::SocketHandle second = icp::test::connectTo(server.boundPort());
            REQUIRE(first.valid());
            REQUIRE(second.valid());

            const std::vector<std::uint8_t> payload = makeBytes(8, static_cast<std::uint8_t>(cycle));
            REQUIRE(icp::test::sendAll(static_cast<SOCKET>(first.get()), payload));
            std::vector<std::uint8_t> echo;
            REQUIRE(icp::test::receiveUpTo(static_cast<SOCKET>(first.get()), 8, echo) == 8);
            REQUIRE(echo == payload);
        }  // 两个客户端关闭

        server.stop();
        REQUIRE(server.state() == ServerState::Idle);

        if (cycle == 2)
        {
            // 头两轮含首次触发的惰性初始化，取第三轮结束后的句柄数做基线
            baseline = icp::test::processHandleCount();
        }
    }

    REQUIRE(baseline > 0);
    REQUIRE(icp::test::processHandleCount() <= baseline + 8);  // 每轮 1 listen + 2 conn
    REQUIRE(server.totalAccepted() == static_cast<std::size_t>(cycles) * 2);
}

TEST_CASE("TcpServer: 达到 maxFramesPerRecv 上限后剩余完整帧仍会处理", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    // 单轮只允许切 2 帧；客户端一次发 6 帧后**不再发送任何数据**。
    FixedFrameHandler handler(4);
    TcpServerConfig config = makeConfig();
    config.maxFramesPerRecv = 2;
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    icp::net::SocketHandle client = icp::test::connectTo(server.boundPort());
    REQUIRE(client.valid());

    const std::vector<std::uint8_t> payload = makeBytes(24, 3);  // 6 个 4 字节帧
    REQUIRE(icp::test::sendAll(static_cast<SOCKET>(client.get()), payload));

    // 不在客户端做任何追加发送：能否切完全部帧完全取决于服务端自己继续处理缓冲。
    std::vector<std::uint8_t> echo;
    REQUIRE(icp::test::receiveUpTo(static_cast<SOCKET>(client.get()), 24, echo) == 24);
    REQUIRE(echo == payload);
    REQUIRE(icp::test::waitFor([&handler] { return handler.frames_.load() == 6; }, 2000));
    REQUIRE(handler.frames_.load() == 6);

    server.stop();
}

/// maxBufferedBytes 可开关地抛异常：验证"上限查询抛异常"也只杀当前连接。
class ThrowingMaxBufferedHandler : public FrameHandler
{
public:
    bool tryExtractFrame(std::vector<std::uint8_t>& buffer,
                         std::vector<std::uint8_t>& frame) override
    {
        if (buffer.empty())
        {
            return false;
        }
        frame.assign(buffer.begin(), buffer.begin() + 1);
        buffer.erase(buffer.begin());
        return true;
    }

    void onFrame(TcpConnection& connection, const std::vector<std::uint8_t>& frame) override
    {
        (void)connection.send(frame);
    }

    void onDisconnected(TcpConnection& connection, NetError reason) override
    {
        (void)connection;
        lastReason_.store(reason);
        disconnected_.fetch_add(1);
    }

    std::size_t maxBufferedBytes() const override
    {
        if (throwEnabled_.load())
        {
            throw std::runtime_error("maxBufferedBytes 故意抛异常");
        }
        return 4096;
    }

    std::atomic<bool> throwEnabled_{true};
    std::atomic<int> disconnected_{0};
    std::atomic<NetError> lastReason_{NetError::Ok};
};

TEST_CASE("TcpServer: maxBufferedBytes 抛异常只关闭当前连接", "[net][server]")
{
    WinsockSession session;
    REQUIRE(session.valid());

    ThrowingMaxBufferedHandler handler;
    LogCollector logs;
    TcpServerConfig config = makeConfig();
    config.logSink = logs.sink();
    TcpServer server(handler, config);
    REQUIRE(server.start() == NetError::Ok);

    {
        icp::net::SocketHandle first = icp::test::connectTo(server.boundPort());
        REQUIRE(first.valid());
        // 会话开始处就会查询上限并抛异常，服务端必须自行关闭该连接。
        REQUIRE(icp::test::waitFor([&handler] { return handler.disconnected_.load() >= 1; }, 2000));
        REQUIRE(handler.lastReason_.load() == NetError::SystemError);
    }

    // 异常被吞在会话线程里：服务端仍在运行，且计数正确。
    REQUIRE(server.state() == ServerState::Running);
    REQUIRE(server.lastError() == NetError::Ok);
    REQUIRE(logs.countLevel(NetLogLevel::Error) >= 1);

    // 关掉抛异常后，新连接必须能正常收发，说明前一个连接的异常没有污染服务端。
    handler.throwEnabled_.store(false);
    const std::vector<std::uint8_t> payload = makeBytes(16, 9);
    REQUIRE(roundTrip(server.boundPort(), payload) == payload);
    REQUIRE(server.state() == ServerState::Running);

    server.stop();
}
