#include "network/WinsockRuntime.h"

#include "network/NetError.h"

#include <winsock2.h>

namespace icp::net
{

WinsockRuntime& WinsockRuntime::instance()
{
    // 函数内静态对象：C++11 起保证线程安全的一次性初始化。
    static WinsockRuntime runtime;
    return runtime;
}

bool WinsockRuntime::acquire()
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (refCount_ == 0)
    {
        WSADATA data = {};
        const int rc = ::WSAStartup(MAKEWORD(2, 2), &data);
        if (rc != 0)
        {
            detail::recordSystemError(rc);
            ready_ = false;
            return false;
        }
        if (LOBYTE(data.wVersion) != 2 || HIBYTE(data.wVersion) != 2)
        {
            // 只有 1.x 支持：明确失败而不是"看起来成功却行为异常"。
            ::WSACleanup();
            ready_ = false;
            detail::recordSystemError(0);
            return false;
        }
        ready_ = true;
    }

    ++refCount_;
    return ready_;
}

void WinsockRuntime::release()
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (refCount_ == 0)
    {
        return;
    }

    --refCount_;
    if (refCount_ == 0 && ready_)
    {
        ::WSACleanup();
        ready_ = false;
    }
}

bool WinsockRuntime::isReady() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return ready_;
}

int WinsockRuntime::refCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return refCount_;
}

WinsockSession::WinsockSession() : acquired_(WinsockRuntime::instance().acquire()) {}

WinsockSession::~WinsockSession()
{
    if (acquired_)
    {
        WinsockRuntime::instance().release();
    }
}

}  // namespace icp::net
