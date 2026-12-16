#include "network/NetError.h"

// 仅本翻译单元需要 Windows 头；公共头 network/NetError.h 保持纯净。
#include <windows.h>

namespace icp::net
{

namespace
{

thread_local int t_lastSystemError = 0;

}  // namespace

const char* toString(NetError error) noexcept
{
    switch (error)
    {
    case NetError::Ok:
        return "Ok";
    case NetError::WouldBlock:
        return "WouldBlock";
    case NetError::TimedOut:
        return "TimedOut";
    case NetError::ClosedByPeer:
        return "ClosedByPeer";
    case NetError::Reset:
        return "Reset";
    case NetError::Shutdown:
        return "Shutdown";
    case NetError::NotConnected:
        return "NotConnected";
    case NetError::BufferOverflow:
        return "BufferOverflow";
    case NetError::ConnectionLimit:
        return "ConnectionLimit";
    case NetError::InvalidArgument:
        return "InvalidArgument";
    case NetError::NotRunning:
        return "NotRunning";
    case NetError::AlreadyRunning:
        return "AlreadyRunning";
    case NetError::SystemError:
        return "SystemError";
    case NetError::HandlerContractViolation:
        return "HandlerContractViolation";
    default:
        return "Unknown";
    }
}

int lastSystemError() noexcept
{
    return t_lastSystemError;
}

void clearLastSystemError() noexcept
{
    t_lastSystemError = 0;
}

void detail::recordSystemError(int code) noexcept
{
    t_lastSystemError = code;
}

std::string describeSystemError(int code)
{
    if (code == 0)
    {
        return "无错误";
    }

    wchar_t buffer[512] = {};
    const DWORD length = ::FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        static_cast<DWORD>(code),
        0,
        buffer,
        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
        nullptr);

    if (length == 0)
    {
        return "系统错误码 " + std::to_string(code);
    }

    std::wstring text(buffer, length);
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
    {
        text.pop_back();
    }
    if (text.empty())
    {
        return "系统错误码 " + std::to_string(code);
    }

    const int utf8Bytes = ::WideCharToMultiByte(
        CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Bytes <= 0)
    {
        return "系统错误码 " + std::to_string(code);
    }

    std::string utf8(static_cast<std::size_t>(utf8Bytes), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(),
                          utf8Bytes, nullptr, nullptr);
    return utf8;
}

}  // namespace icp::net
