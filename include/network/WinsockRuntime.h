#pragma once

// =============================================================================
//  WinsockRuntime.h —— 进程级 Winsock 生命周期（P2 / B1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §0.3 I1（各自 Startup/Cleanup 会重复清理）、§7
//
//  职责：把 WSAStartup / WSACleanup 收敛成"进程级引用计数"。
//        TcpServer / TcpClient 在构造时 acquire、析构时 release，上层无需关心；
//        引用计数归零才真正 Cleanup，因此重复 stop、重复析构都不会二次 Cleanup。
//
//  线程说明：所有方法内部加锁，可被多个线程并发调用；instance() 为函数内静态对象，
//            C++11 起保证线程安全的一次性初始化。
//
//  注意：本头文件不含任何 Windows 类型，实现细节全部在 .cpp。
// =============================================================================

#include <mutex>

namespace icp::net
{

class WinsockRuntime
{
public:
    static WinsockRuntime& instance();

    /// 引用计数 +1；首次调用执行 WSAStartup(2.2)。失败返回 false（原始码见 lastSystemError）。
    bool acquire();

    /// 引用计数 -1；归零时执行 WSACleanup。已归零时调用为安全空操作。
    void release();

    bool isReady() const;
    int refCount() const;

private:
    WinsockRuntime() = default;
    ~WinsockRuntime() = default;

    WinsockRuntime(const WinsockRuntime&) = delete;
    WinsockRuntime& operator=(const WinsockRuntime&) = delete;

    mutable std::mutex mutex_;
    int refCount_ = 0;
    bool ready_ = false;
};

/// 便捷 RAII：构造时持有一个引用，析构时归还。常用于测试与独立小工具。
class WinsockSession
{
public:
    WinsockSession();
    ~WinsockSession();

    WinsockSession(const WinsockSession&) = delete;
    WinsockSession& operator=(const WinsockSession&) = delete;

    /// acquire 是否成功（未初始化成功时所有 socket 操作都会失败，故提供此判断）。
    bool valid() const noexcept { return acquired_; }

private:
    bool acquired_ = false;
};

}  // namespace icp::net
