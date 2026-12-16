#pragma once

// =============================================================================
//  SessionManager.h —— 内部实现：连接槽位表 + 会话线程（P2 / B2-1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.4（每连接一线程）、§1.5（并发安全）
//  B2-1 设计 §3.4、§5、§6
//
//  为什么放在 src/network/：它持有 std::thread 与连接槽位，是实现细节，
//  暴露出去会诱导上层直接操作线程，故不进 include/。
//
//  锁纪律（B4 会按此审查）：
//    · mutex_ 只保护 slots_ 的增删与拷贝，锁内**绝不** join、shutdown、
//      调用 handler、创建线程或做任何阻塞调用；
//    · 停止拆成两步：requestStopAll()（只置标志 + shutdown）与
//      joinAll()（只 join + 清空），中间不持锁；
//    · 会话线程结束时只置 finished=true，不自删、不 join 自己（禁 detach）。
// =============================================================================

#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "network/TcpConnection.h"
#include "network/TcpServer.h"  // 仅用 TcpServerConfig 的字段快照

namespace icp::net
{

class FrameHandler;

class SessionManager
{
public:
    SessionManager(FrameHandler& handler, const TcpServerConfig& config);

    /// 兜底：requestStopAll() + joinAll()（两者幂等）。
    ~SessionManager();

    SessionManager(const SessionManager&) = delete;
    SessionManager& operator=(const SessionManager&) = delete;
    SessionManager(SessionManager&&) = delete;
    SessionManager& operator=(SessionManager&&) = delete;

    /// 接管一条已接受的连接并启动会话线程。
    /// 达到 maxConnections 时**不接管**连接（返回 ConnectionLimit），由调用方负责关闭；
    /// 线程创建失败返回 SystemError，并回滚已插入的槽位。
    NetError addConnection(std::shared_ptr<TcpConnection> connection);

    /// 非阻塞回收：锁内把 finished 的槽位摘出，锁外逐个 join。acceptor 每轮调用。
    void reapFinished();

    /// 停止第 1 步：对全部槽位置 stopRequested 并关闭连接（shutdown）。
    /// 不 join、不阻塞、不持锁做上述操作。
    void requestStopAll() noexcept;

    /// 停止第 2 步：锁内把全部槽位 move 出来并清空，锁外逐个 join。
    void joinAll() noexcept;

    std::size_t activeCount() const;
    std::size_t totalAccepted() const;
    std::size_t rejectedCount() const;

private:
    struct Slot
    {
        std::shared_ptr<TcpConnection> connection;
        std::thread worker;
        std::atomic<bool> finished{false};
        std::atomic<bool> stopRequested{false};
    };

    /// 会话线程主体（静态函数：不依赖 this，避免管理器先于线程销毁）。
    static void runSession(std::shared_ptr<Slot> slot,
                           FrameHandler& handler,
                           LogSink sink,
                           std::size_t recvChunkBytes,
                           std::size_t maxFramesPerRecv,
                           std::chrono::milliseconds recvWait);

    /// 加锁从 slots_ 中删除指定槽位（仅用于线程创建失败的回滚）。
    void removeSlot(const std::shared_ptr<Slot>& slot);

    FrameHandler& handler_;
    const std::size_t maxConnections_;
    const std::size_t recvChunkBytes_;
    const std::size_t maxFramesPerRecv_;
    /// 会话线程 select 等待上限：既是 IO 等待切片，也是停止标志的检测粒度。
    const std::chrono::milliseconds recvWait_;
    const LogSink logSink_;

    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<Slot>> slots_;
    std::atomic<std::size_t> totalAccepted_{0};
    std::atomic<std::size_t> rejectedCount_{0};
};

}  // namespace icp::net
