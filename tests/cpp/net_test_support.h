#pragma once

// =============================================================================
//  net_test_support.h —— 网络层测试的公共小工具（仅测试编译，不属于 icp_net）
// -----------------------------------------------------------------------------
//  测试要造"两端真实 socket"，因此这里直接用 Winsock；生产代码只允许
//  src/network/SocketHandle.cpp 出现 closesocket，测试中的句柄一律交给
//  icp::net::SocketHandle 托管，避免测试自己漏句柄。
// =============================================================================

// WIN32_LEAN_AND_MEAN / NOMINMAX 由 CMake 对 tests_cpp 私有定义，
// 保证 winsock2.h 先于 windows.h、且不会被 winsock.h 污染。
#include <winsock2.h>
#include <windows.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "network/SocketHandle.h"

namespace icp::test
{

/// 一对已建立连接的 loopback socket：client ↔ server。
struct LoopbackPair
{
    icp::net::SocketHandle client;
    icp::net::SocketHandle server;
    std::uint16_t port = 0;

    bool valid() const noexcept { return client.valid() && server.valid(); }
};

/// 建立 loopback 连接对。失败时返回的 pair.valid() == false。
/// 顺序：listen(port=0) → getsockname 取端口 → connect（loopback 立即完成）→ accept。
inline LoopbackPair makeLoopbackPair()
{
    LoopbackPair pair;

    const SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET)
    {
        return pair;
    }
    icp::net::SocketHandle listenerHandle(static_cast<std::uintptr_t>(listener));

    sockaddr_in bindAddress = {};
    bindAddress.sin_family = AF_INET;
    bindAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bindAddress.sin_port = 0;

    if (::bind(listener, reinterpret_cast<const sockaddr*>(&bindAddress),
               static_cast<int>(sizeof(bindAddress))) != 0)
    {
        return pair;
    }
    if (::listen(listener, 1) != 0)
    {
        return pair;
    }

    sockaddr_in boundAddress = {};
    int boundLength = static_cast<int>(sizeof(boundAddress));
    if (::getsockname(listener, reinterpret_cast<sockaddr*>(&boundAddress), &boundLength) != 0)
    {
        return pair;
    }
    pair.port = static_cast<std::uint16_t>(ntohs(boundAddress.sin_port));

    const SOCKET clientSocket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (clientSocket == INVALID_SOCKET)
    {
        return pair;
    }
    pair.client = icp::net::SocketHandle(static_cast<std::uintptr_t>(clientSocket));

    if (::connect(clientSocket, reinterpret_cast<const sockaddr*>(&boundAddress),
                  static_cast<int>(sizeof(boundAddress))) != 0)
    {
        return pair;
    }

    const SOCKET accepted = ::accept(listener, nullptr, nullptr);
    if (accepted == INVALID_SOCKET)
    {
        return pair;
    }
    pair.server = icp::net::SocketHandle(static_cast<std::uintptr_t>(accepted));

    return pair;
}

/// 给 socket 设置接收超时，避免测试在错误路径上永久阻塞。
inline void setReceiveTimeout(SOCKET socketHandle, int milliseconds)
{
    timeval timeout = {};
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = (milliseconds % 1000) * 1000;
    ::setsockopt(socketHandle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout),
                 static_cast<int>(sizeof(timeout)));
}

/// 从 socket 读入至多 expected 字节（超时/断开时提前返回），返回实际字节数。
inline std::size_t receiveUpTo(SOCKET socketHandle, std::size_t expected,
                               std::vector<std::uint8_t>& out)
{
    out.clear();
    out.reserve(expected);
    std::vector<std::uint8_t> chunk(1024);

    while (out.size() < expected)
    {
        const std::size_t remaining = expected - out.size();
        const std::size_t want = remaining < chunk.size() ? remaining : chunk.size();
        const int rc =
            ::recv(socketHandle, reinterpret_cast<char*>(chunk.data()), static_cast<int>(want), 0);
        if (rc <= 0)
        {
            break;
        }
        out.insert(out.end(), chunk.begin(), chunk.begin() + rc);
    }
    return out.size();
}

/// 当前进程的句柄数，用于"循环创建销毁不泄漏"断言。
inline DWORD processHandleCount()
{
    DWORD count = 0;
    ::GetProcessHandleCount(::GetCurrentProcess(), &count);
    return count;
}

/// 作为客户端连接 loopback 服务端。失败返回无效句柄。成功时自动设置接收超时。
inline icp::net::SocketHandle connectTo(std::uint16_t port, int receiveTimeoutMs = 2000)
{
    const SOCKET clientSocket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (clientSocket == INVALID_SOCKET)
    {
        return icp::net::SocketHandle{};
    }
    icp::net::SocketHandle handle(static_cast<std::uintptr_t>(clientSocket));

    sockaddr_in serverAddress = {};
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    serverAddress.sin_port = htons(port);

    if (::connect(clientSocket, reinterpret_cast<const sockaddr*>(&serverAddress),
                  static_cast<int>(sizeof(serverAddress))) != 0)
    {
        icp::net::SocketHandle failed;
        return failed;
    }

    setReceiveTimeout(clientSocket, receiveTimeoutMs);
    return handle;
}

/// 全量发送（小报文测试用）。返回是否全部写出。
inline bool sendAll(SOCKET socketHandle, const std::vector<std::uint8_t>& data)
{
    std::size_t offset = 0;
    while (offset < data.size())
    {
        const int rc = ::send(socketHandle,
                              reinterpret_cast<const char*>(data.data() + offset),
                              static_cast<int>(data.size() - offset), 0);
        if (rc <= 0)
        {
            return false;
        }
        offset += static_cast<std::size_t>(rc);
    }
    return true;
}

/// 轮询等待谓词成立（测试用，容忍 100ms 的 acceptor 心跳与 reap 延迟）。
template <typename Predicate>
inline bool waitFor(Predicate predicate, int timeoutMs = 2000, int stepMs = 5)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (predicate())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(stepMs));
    }
    return predicate();
}

}  // namespace icp::test
