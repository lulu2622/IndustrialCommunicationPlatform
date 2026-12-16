#include "network/TcpConnection.h"

#include <winsock2.h>

#include <stdexcept>
#include <utility>

namespace icp::net
{

namespace
{

/// 单次 send 的最大长度：INT_MAX 以内，避免 size_t → int 溢出。
constexpr std::size_t kMaxSendChunk = 1024 * 1024;

/// 发送缓冲不可写时的等待切片（缓解 WSAEWOULDBLOCK 忙等）。
constexpr int kSendWaitSliceMs = 20;

/// 等待句柄可写（最多 timeoutMs）。返回 false 表示超时或无进展。
bool waitWritable(SOCKET socketHandle, int timeoutMs) noexcept
{
    fd_set writeSet;
    fd_set exceptSet;
    FD_ZERO(&writeSet);
    FD_ZERO(&exceptSet);
    FD_SET(socketHandle, &writeSet);
    FD_SET(socketHandle, &exceptSet);

    timeval timeout = {};
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;

    const int rc = ::select(0, nullptr, &writeSet, &exceptSet, &timeout);
    return rc > 0;
}

}  // namespace

TcpConnection::TcpConnection(std::uint64_t id, SocketHandle socket, std::string peerAddress)
    : id_(id), peerAddress_(std::move(peerAddress)), socket_(std::move(socket))
{
    if (!socket_.valid())
    {
        throw std::invalid_argument("TcpConnection: 句柄无效，无法接管所有权");
    }
}

TcpConnection::~TcpConnection()
{
    // 先打断可能存在的阻塞 IO，再由 SocketHandle 析构关闭句柄（关闭只发生一次）。
    close();
}

std::string TcpConnection::peerAddress() const
{
    return peerAddress_;
}

NetError TcpConnection::send(const std::uint8_t* data, std::size_t size)
{
    if (size == 0)
    {
        return NetError::Ok;
    }
    if (data == nullptr)
    {
        return NetError::InvalidArgument;
    }

    std::lock_guard<std::mutex> lock(sendMutex_);

    if (!open_.load(std::memory_order_acquire) || !socket_.valid())
    {
        return NetError::NotConnected;
    }

    const SOCKET native = static_cast<SOCKET>(socket_.get());
    std::size_t offset = 0;

    while (offset < size)
    {
        if (!open_.load(std::memory_order_acquire))
        {
            return NetError::Shutdown;
        }

        const std::size_t remaining = size - offset;
        const std::size_t chunk = remaining < kMaxSendChunk ? remaining : kMaxSendChunk;

        const int rc = ::send(native, reinterpret_cast<const char*>(data + offset),
                              static_cast<int>(chunk), 0);

        if (rc > 0)
        {
            offset += static_cast<std::size_t>(rc);
            bytesSent_.fetch_add(static_cast<std::size_t>(rc), std::memory_order_relaxed);
            continue;
        }

        if (rc == 0)
        {
            // 极罕见：send 返回 0 表示对端已不可写。
            detail::recordSystemError(0);
            return NetError::Reset;
        }

        const int code = ::WSAGetLastError();
        detail::recordSystemError(code);

        switch (code)
        {
        case WSAEWOULDBLOCK:
            if (!open_.load(std::memory_order_acquire))
            {
                return NetError::Shutdown;
            }
            if (!waitWritable(native, kSendWaitSliceMs))
            {
                return NetError::TimedOut;
            }
            continue;

        case WSAETIMEDOUT:
            return NetError::TimedOut;

        case WSAENOTCONN:
            return NetError::NotConnected;

        case WSAECONNRESET:
        case WSAECONNABORTED:
            return NetError::Reset;

        case WSAESHUTDOWN:
            return NetError::Shutdown;

        case WSAEINTR:
            continue;

        default:
            return NetError::SystemError;
        }
    }

    return NetError::Ok;
}

NetError TcpConnection::send(const std::vector<std::uint8_t>& data)
{
    return send(data.data(), data.size());
}

void TcpConnection::close() noexcept
{
    open_.store(false, std::memory_order_release);
    socket_.shutdownBoth();
}

void TcpConnection::noteReceivedBytes(std::size_t count) noexcept
{
    bytesReceived_.fetch_add(count, std::memory_order_relaxed);
}

std::uintptr_t TcpConnection::nativeSocket() const noexcept
{
    return socket_.get();
}

}  // namespace icp::net
