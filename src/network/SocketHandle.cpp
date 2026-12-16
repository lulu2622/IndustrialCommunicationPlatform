#include "network/SocketHandle.h"

// 仅本翻译单元需要 Winsock 头（WIN32_LEAN_AND_MEAN 由 CMake 对 icp_net 私有定义）。
#include <winsock2.h>

namespace icp::net
{

namespace
{

SOCKET toNativeSocket(std::uintptr_t raw) noexcept
{
    return static_cast<SOCKET>(raw);
}

}  // namespace

SocketHandle::SocketHandle(std::uintptr_t nativeSocket) noexcept
    : raw_(nativeSocket == static_cast<std::uintptr_t>(INVALID_SOCKET) ? kInvalidSocket
                                                                        : nativeSocket)
{
}

SocketHandle::~SocketHandle()
{
    closeCurrent();
}

void SocketHandle::closeCurrent() noexcept
{
    if (raw_ == kInvalidSocket)
    {
        return;
    }
    // 全工程唯一的 closesocket 调用（验收 2.6 的 grep 断言点）。
    ::closesocket(toNativeSocket(raw_));
    raw_ = kInvalidSocket;
}

SocketHandle::SocketHandle(SocketHandle&& other) noexcept : raw_(other.raw_)
{
    other.raw_ = kInvalidSocket;
}

SocketHandle& SocketHandle::operator=(SocketHandle&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }
    closeCurrent();
    raw_ = other.raw_;
    other.raw_ = kInvalidSocket;
    return *this;
}

void SocketHandle::shutdownBoth() noexcept
{
    if (raw_ == kInvalidSocket)
    {
        return;
    }
    // 失败（已关闭、已断开）不需要区分：调用方只关心"阻塞的 recv 是否被叫醒"。
    ::shutdown(toNativeSocket(raw_), SD_BOTH);
}

std::uintptr_t SocketHandle::release() noexcept
{
    const std::uintptr_t value = raw_;
    raw_ = kInvalidSocket;
    return value;
}

}  // namespace icp::net
