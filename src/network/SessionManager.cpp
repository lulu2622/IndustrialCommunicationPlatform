#include "SessionManager.h"

#include <winsock2.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>

#include "network/FrameHandler.h"


namespace icp::net
{

namespace
{

void emitLog(const LogSink& sink, NetLogLevel level, const std::string& text) noexcept
{
    if (!sink)
    {
        return;
    }
    // 日志实现自己抛异常也不能把网络线程带崩。
    try
    {
        sink(level, text);
    }
    catch (...)
    {
    }
}

std::string describeBufferOverflow(std::size_t incoming, std::size_t room)
{
    return "接收缓冲不足：本次 " + std::to_string(incoming) + " 字节，剩余容量 " +
           std::to_string(room) + " 字节，按 BufferOverflow 关闭连接";
}

}  // namespace

SessionManager::SessionManager(FrameHandler& handler, const TcpServerConfig& config)
    : handler_(handler),
      maxConnections_(config.maxConnections),
      recvChunkBytes_(config.recvChunkBytes),
      maxFramesPerRecv_(config.maxFramesPerRecv),
      recvWait_(config.recvWait),
      logSink_(config.logSink)
{
}

SessionManager::~SessionManager()
{
    requestStopAll();
    joinAll();
}

NetError SessionManager::addConnection(std::shared_ptr<TcpConnection> connection)
{
    if (!connection)
    {
        return NetError::InvalidArgument;
    }

    std::shared_ptr<Slot> slot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (slots_.size() >= maxConnections_)
        {
            rejectedCount_.fetch_add(1, std::memory_order_relaxed);
            return NetError::ConnectionLimit;
        }

        slot = std::make_shared<Slot>();
        slot->connection = std::move(connection);
        slots_.push_back(slot);
        totalAccepted_.fetch_add(1, std::memory_order_relaxed);
    }

    // 线程创建放在锁外：创建线程不算阻塞操作，但保持"锁内无系统调用"的一致纪律。
    try
    {
        slot->worker = std::thread(&SessionManager::runSession, slot, std::ref(handler_), logSink_,
                                   recvChunkBytes_, maxFramesPerRecv_, recvWait_);
    }
    catch (...)
    {
        // 回滚已插入的槽位；连接随 shared_ptr 释放而关闭。
        removeSlot(slot);
        return NetError::SystemError;
    }

    return NetError::Ok;
}

void SessionManager::removeSlot(const std::shared_ptr<Slot>& slot)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::find(slots_.begin(), slots_.end(), slot);
    if (it != slots_.end())
    {
        slots_.erase(it);
    }
}

void SessionManager::reapFinished()
{
    std::vector<std::shared_ptr<Slot>> finishedSlots;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // 手工遍历：只读取 finished 标志并摘出槽位，不做整段 move/erase 组合操作。
        for (std::size_t index = 0; index < slots_.size();)
        {
            const std::shared_ptr<Slot>& slot = slots_[index];
            if (slot && slot->finished.load(std::memory_order_acquire))
            {
                finishedSlots.push_back(slot);
                slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(index));
                continue;
            }
            ++index;
        }
    }

    // join 在锁外完成，避免"持锁 join"死锁。
    for (auto& slot : finishedSlots)
    {
        if (slot->worker.joinable())
        {
            slot->worker.join();
        }
    }
}

void SessionManager::requestStopAll() noexcept
{
    std::vector<std::shared_ptr<Slot>> pending;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending = slots_;
    }

    // 关闭在锁外：shutdown 会打断阻塞中的 recv，让会话线程尽快退出。
    for (auto& slot : pending)
    {
        slot->stopRequested.store(true, std::memory_order_release);
        if (slot->connection)
        {
            slot->connection->close();
        }
    }
}

void SessionManager::joinAll() noexcept
{
    std::vector<std::shared_ptr<Slot>> pending;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending.swap(slots_);
    }

    for (auto& slot : pending)
    {
        if (slot->worker.joinable())
        {
            slot->worker.join();
        }
    }
}

std::size_t SessionManager::activeCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const auto& slot : slots_)
    {
        if (!slot->finished.load(std::memory_order_acquire))
        {
            ++count;
        }
    }
    return count;
}

std::size_t SessionManager::totalAccepted() const
{
    return totalAccepted_.load(std::memory_order_relaxed);
}

std::size_t SessionManager::rejectedCount() const
{
    return rejectedCount_.load(std::memory_order_relaxed);
}

void SessionManager::runSession(std::shared_ptr<Slot> slot, FrameHandler& handler, LogSink sink,
                                std::size_t recvChunkBytes, std::size_t maxFramesPerRecv,
                                std::chrono::milliseconds recvWait)
{
    TcpConnection& connection = *slot->connection;
    const SOCKET native = static_cast<SOCKET>(connection.nativeSocket());

    NetError reason = NetError::Ok;

    // 单轮切帧配额；配置为 0 时按 1 处理，否则"每轮都达上限"会变成空转。
    const std::size_t frameQuota = maxFramesPerRecv == 0 ? 1 : maxFramesPerRecv;

    // ---- 会话主体 ------------------------------------------------------------
    // 任何未预期异常（包括 handler 在 maxBufferedBytes 里抛出的异常、vector 扩容失败）
    // 都必须在这里被吸收：std::thread 里逃逸的异常会直接 std::terminate 整个进程。
    auto sessionBody = [&]() {
        std::vector<std::uint8_t> buffer;
        std::vector<std::uint8_t> chunk(recvChunkBytes);
        std::vector<std::uint8_t> frame;

        // 每轮重读上限：handler 可能按连接状态调整，因此必须每次都重新求值，
        // 且求值本身也在异常保护内（handler 抛异常只关闭当前连接）。
        auto resolveMaxBuffered = [&](std::size_t& out) -> bool {
            try
            {
                out = handler.maxBufferedBytes();
            }
            catch (...)
            {
                emitLog(sink, NetLogLevel::Error,
                        "FrameHandler::maxBufferedBytes 抛出异常，关闭该连接");
                reason = NetError::SystemError;
                return false;
            }

            if (out == 0)
            {
                out = 1;  // 0 视为"不允许缓冲"，第一块数据即触发溢出
            }
            return true;
        };

        // 会话开始处就取一次上限，失败直接收尾。
        std::size_t maxBuffered = 0;
        if (!resolveMaxBuffered(maxBuffered))
        {
            return;
        }

        try
        {
            handler.onConnected(connection);
        }
        catch (...)
        {
            emitLog(sink, NetLogLevel::Error, "FrameHandler::onConnected 抛出异常，关闭该连接");
            reason = NetError::SystemError;
            return;
        }

        // 切帧结果：Done=缓冲里已无完整帧；LimitReached=本轮配额用完但可能还有帧；
        // Failed=reason 已置，应立即收尾。
        enum class Drain
        {
            Done,
            LimitReached,
            Failed
        };

        auto drainFrames = [&]() -> Drain {
            std::size_t framesThisBatch = 0;
            for (;;)
            {
                // 配额在**取帧之前**判断：避免"取了帧却不处理"，把数据留在 frame 里丢掉。
                if (framesThisBatch >= frameQuota)
                {
                    return Drain::LimitReached;
                }

                const std::size_t sizeBefore = buffer.size();
                bool extracted = false;
                try
                {
                    extracted = handler.tryExtractFrame(buffer, frame);
                }
                catch (...)
                {
                    emitLog(sink, NetLogLevel::Error,
                            "FrameHandler::tryExtractFrame 抛出异常，关闭该连接");
                    reason = NetError::SystemError;
                    return Drain::Failed;
                }

                if (!extracted)
                {
                    return Drain::Done;
                }

                // 契约：返回 true 必须至少消费 1 字节，否则会无限循环。
                if (buffer.size() >= sizeBefore)
                {
                    emitLog(sink, NetLogLevel::Error,
                            "FrameHandler::tryExtractFrame 返回 true 但未消费数据，违反切帧契约");
                    reason = NetError::HandlerContractViolation;
                    return Drain::Failed;
                }

                ++framesThisBatch;
                try
                {
                    handler.onFrame(connection, frame);
                }
                catch (...)
                {
                    emitLog(sink, NetLogLevel::Error, "FrameHandler::onFrame 抛出异常，关闭该连接");
                    reason = NetError::SystemError;
                    return Drain::Failed;
                }
            }
        };

        // 缓冲区里可能还留着完整帧：达到单轮配额后不丢弃，下一轮**先切帧、再等新数据**，
        // 否则客户端不再发送时这些帧会永久滞留。
        bool framesPending = false;

        while (reason == NetError::Ok)
        {
            if (slot->stopRequested.load(std::memory_order_acquire))
            {
                reason = NetError::Shutdown;
                return;
            }

            if (framesPending)
            {
                framesPending = false;
                const Drain result = drainFrames();
                if (result == Drain::Failed)
                {
                    return;
                }
                if (result == Drain::LimitReached)
                {
                    framesPending = true;  // 还有配额之外的数据，下一轮继续切
                    continue;              // 不进入 select，避免无新数据时帧滞留
                }

                // Done：缓冲里只剩半包，交给下面的 select 等新数据。
                if (buffer.size() > maxBuffered)
                {
                    emitLog(sink, NetLogLevel::Error,
                            "接收缓冲超过上限 (" + std::to_string(maxBuffered) + ")，关闭连接");
                    reason = NetError::BufferOverflow;
                    return;
                }
                if (!resolveMaxBuffered(maxBuffered))
                {
                    return;
                }
            }

            // 先 select 等可读（最多 recvWait），再 recv。
            // 不直接用阻塞 recv + shutdown 打断：B2 实测 shutdown(SD_BOTH) 与 SO_RCVTIMEO
            // 都不能可靠唤醒已阻塞的 recv，所以用"超时轮询 + 循环顶部检查停止标志"。
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(native, &readSet);

            timeval wait = {};
            wait.tv_sec = static_cast<long>(recvWait.count() / 1000);
            wait.tv_usec = static_cast<long>((recvWait.count() % 1000) * 1000);

            const int ready = ::select(0, &readSet, nullptr, nullptr, &wait);
            if (ready == 0)
            {
                continue;  // 本次无数据：回到循环顶部重查 stopRequested
            }
            if (ready < 0)
            {
                const int code = ::WSAGetLastError();
                if (slot->stopRequested.load(std::memory_order_acquire) || code == WSAEINTR)
                {
                    continue;
                }
                detail::recordSystemError(code);
                emitLog(sink, NetLogLevel::Warn, "select(conn) 失败：" + describeSystemError(code));
                reason = NetError::SystemError;
                return;
            }

            const int rc = ::recv(native, reinterpret_cast<char*>(chunk.data()),
                                  static_cast<int>(chunk.size()), 0);

            if (rc == 0)
            {
                reason = NetError::ClosedByPeer;
                return;
            }

            if (rc < 0)
            {
                const int code = ::WSAGetLastError();
                detail::recordSystemError(code);

                switch (code)
                {
                case WSAEWOULDBLOCK:
                case WSAETIMEDOUT:
                case WSAEINTR:
                    continue;

                case WSAECONNRESET:
                case WSAECONNABORTED:
                case WSAENOTCONN:
                    reason = slot->stopRequested.load(std::memory_order_acquire) ? NetError::Shutdown
                                                                                : NetError::Reset;
                    return;

                case WSAESHUTDOWN:
                    reason = NetError::Shutdown;
                    return;

                default:
                    emitLog(sink, NetLogLevel::Warn, "recv 失败：" + describeSystemError(code));
                    reason = slot->stopRequested.load(std::memory_order_acquire)
                                 ? NetError::Shutdown
                                 : NetError::SystemError;
                    return;
                }
            }

            const std::size_t received = static_cast<std::size_t>(rc);
            connection.noteReceivedBytes(received);

            if (!resolveMaxBuffered(maxBuffered))
            {
                return;
            }

            // ① 追加前先判余量（减法形式，避免 size + received 溢出）。
            if (buffer.size() > maxBuffered)
            {
                emitLog(sink, NetLogLevel::Error,
                        "接收缓冲已超过上限 (" + std::to_string(maxBuffered) + ")，关闭连接");
                reason = NetError::BufferOverflow;
                return;
            }
            const std::size_t room = maxBuffered - buffer.size();
            if (received > room)
            {
                emitLog(sink, NetLogLevel::Error, describeBufferOverflow(received, room));
                reason = NetError::BufferOverflow;
                return;
            }

            buffer.insert(buffer.end(), chunk.begin(),
                          std::next(chunk.begin(), static_cast<std::ptrdiff_t>(received)));

            // ② 切帧（每轮最多 frameQuota 帧；未切完的部分留到下一轮继续）。
            const Drain result = drainFrames();
            if (result == Drain::Failed)
            {
                return;
            }
            framesPending = (result == Drain::LimitReached);

            // ③ 本轮结束再判一次，防止切帧器留下刚好超限的数据。
            if (buffer.size() > maxBuffered)
            {
                emitLog(sink, NetLogLevel::Error,
                        "接收缓冲超过上限 (" + std::to_string(maxBuffered) + ")，关闭连接");
                reason = NetError::BufferOverflow;
                return;
            }
        }
    };

    try
    {
        sessionBody();
    }
    catch (...)
    {
        // 兜底：绝不允许异常逃出会话线程（std::thread 里逃逸会 std::terminate）。
        emitLog(sink, NetLogLevel::Error, "会话线程捕获未预期异常，强制关闭该连接");
        reason = NetError::SystemError;
    }

    try
    {
        handler.onDisconnected(connection, reason);
    }
    catch (...)
    {
        emitLog(sink, NetLogLevel::Error, "FrameHandler::onDisconnected 抛出异常");
    }

    connection.close();
    slot->finished.store(true, std::memory_order_release);
}

}  // namespace icp::net
