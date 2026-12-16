#include "network/TcpServer.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "SessionManager.h"
#include "network/FrameHandler.h"
#include "network/SocketHandle.h"
#include "network/TcpConnection.h"
#include "network/WinsockRuntime.h"


namespace icp::net
{

namespace
{

/// 单次 recv 的硬上限：配置越界即拒绝启动，避免 size_t → int 的隐患。
constexpr std::size_t kMaxRecvChunkBytes = 8192;

timeval makeTimeval(std::chrono::milliseconds milliseconds) noexcept
{
    timeval value = {};
    value.tv_sec = static_cast<long>(milliseconds.count() / 1000);
    value.tv_usec = static_cast<long>((milliseconds.count() % 1000) * 1000);
    return value;
}

std::string formatPeerAddress(const sockaddr_in& address)
{
    char text[INET_ADDRSTRLEN] = {};
    ::inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
    return std::string(text) + ":" +
           std::to_string(static_cast<unsigned int>(ntohs(address.sin_port)));
}

}  // namespace

struct TcpServer::Impl
{
    Impl(FrameHandler& handler, TcpServerConfig config)
        : handler_(handler),
          config_(std::move(config)),
          winsock_(),
          sessions_(std::make_unique<SessionManager>(handler, config_))
    {
    }

    // ---- 状态与锁 ------------------------------------------------------------

    void setLastError(NetError error)
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        lastError_ = error;
    }

    NetError lastErrorSnapshot() const
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        return lastError_;
    }

    ServerState stateSnapshot() const
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        return state_;
    }

    bool beginRunning()
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (state_ != ServerState::Idle)
        {
            lastError_ = NetError::AlreadyRunning;
            return false;
        }
        state_ = ServerState::Running;
        acceptFailed_.store(false);
        lastError_ = NetError::Ok;
        return true;
    }

    bool configValid() const
    {
        return config_.recvChunkBytes >= 1 && config_.recvChunkBytes <= kMaxRecvChunkBytes &&
               config_.maxConnections > 0 && config_.maxFramesPerRecv > 0 && config_.backlog > 0 &&
               config_.recvWait > std::chrono::milliseconds::zero() &&
               config_.recvWait <= std::chrono::seconds(60);
    }

    // ---- 日志 ----------------------------------------------------------------

    void log(NetLogLevel level, const std::string& text) const noexcept
    {
        if (!config_.logSink)
        {
            return;
        }
        try
        {
            config_.logSink(level, text);
        }
        catch (...)
        {
        }
    }

    // ---- 监听 ----------------------------------------------------------------

    bool openListener()
    {
        if (config_.bindAddress.empty())
        {
            setLastError(NetError::InvalidArgument);
            return false;
        }

        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_port = htons(config_.port);
        if (::inet_pton(AF_INET, config_.bindAddress.c_str(), &address.sin_addr) != 1)
        {
            setLastError(NetError::InvalidArgument);
            return false;
        }

        const SOCKET raw = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (raw == INVALID_SOCKET)
        {
            failWithSystemError("socket() 失败", ::WSAGetLastError());
            return false;
        }
        // 立即交给 RAII 接管：后续任何失败分支都不需要手动关闭。
        listener_ = SocketHandle(static_cast<std::uintptr_t>(raw));

        if (config_.reuseAddress)
        {
            BOOL reuse = TRUE;
            ::setsockopt(raw, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse),
                         static_cast<int>(sizeof(reuse)));
        }

        if (::bind(raw, reinterpret_cast<const sockaddr*>(&address),
                   static_cast<int>(sizeof(address))) != 0)
        {
            failWithSystemError("bind() 失败", ::WSAGetLastError());
            return false;
        }

        if (::listen(raw, config_.backlog) != 0)
        {
            failWithSystemError("listen() 失败", ::WSAGetLastError());
            return false;
        }

        sockaddr_in boundAddress = {};
        int boundLength = static_cast<int>(sizeof(boundAddress));
        if (::getsockname(raw, reinterpret_cast<sockaddr*>(&boundAddress), &boundLength) != 0)
        {
            failWithSystemError("getsockname() 失败", ::WSAGetLastError());
            return false;
        }

        boundPort_.store(static_cast<std::uint16_t>(ntohs(boundAddress.sin_port)));
        return true;
    }

    void failWithSystemError(const std::string& what, int code)
    {
        detail::recordSystemError(code);
        setLastError(NetError::SystemError);
        log(NetLogLevel::Error, what + "：" + describeSystemError(code));
    }

    void configureAcceptedSocket(SOCKET socketHandle) const
    {
        if (config_.noDelay)
        {
            BOOL noDelay = TRUE;
            ::setsockopt(socketHandle, IPPROTO_TCP, TCP_NODELAY,
                         reinterpret_cast<const char*>(&noDelay), static_cast<int>(sizeof(noDelay)));
        }

        timeval sendTimeout =
            makeTimeval(std::chrono::duration_cast<std::chrono::milliseconds>(config_.sendTimeout));
        ::setsockopt(socketHandle, SOL_SOCKET, SO_SNDTIMEO,
                     reinterpret_cast<const char*>(&sendTimeout),
                     static_cast<int>(sizeof(sendTimeout)));

        // 接收侧不用 SO_RCVTIMEO：B2 实测它不会打断已阻塞的 recv，
        // shutdown(SD_BOTH) 同样不会。会话线程改用 select + recvWait 超时轮询停止标志。
    }

    // ---- acceptor ------------------------------------------------------------

    void acceptorLoop() noexcept
    {
        try
        {
            while (!acceptStop_.load(std::memory_order_acquire))
            {
                const SOCKET listenSocket = static_cast<SOCKET>(listener_.get());
                if (listenSocket == static_cast<SOCKET>(INVALID_SOCKET))
                {
                    break;
                }

                fd_set readSet;
                FD_ZERO(&readSet);
                FD_SET(listenSocket, &readSet);
                timeval wait = makeTimeval(config_.acceptWait);

                const int rc = ::select(0, &readSet, nullptr, nullptr, &wait);
                if (rc > 0)
                {
                    acceptOnce(listenSocket);
                    sessions_->reapFinished();
                }
                else if (rc == 0)
                {
                    // 100ms 心跳：既检查停止标志，也回收已结束的会话线程。
                    sessions_->reapFinished();
                }
                else
                {
                    const int code = ::WSAGetLastError();
                    if (acceptStop_.load(std::memory_order_acquire))
                    {
                        break;
                    }
                    if (code == WSAEINTR)
                    {
                        continue;
                    }
                    detail::recordSystemError(code);
                    acceptFailed_.store(true);
                    setLastError(NetError::SystemError);
                    log(NetLogLevel::Error, "select() 失败：" + describeSystemError(code));
                    break;
                }
            }
        }
        catch (...)
        {
            // 兜底：acceptor 线程不允许异常逃逸（否则会 terminate 整个进程）。
            acceptFailed_.store(true);
            setLastError(NetError::SystemError);
        }
    }

    void acceptOnce(SOCKET listenSocket) noexcept
    {
        sockaddr_in peer = {};
        int peerLength = static_cast<int>(sizeof(peer));
        const SOCKET accepted =
            ::accept(listenSocket, reinterpret_cast<sockaddr*>(&peer), &peerLength);
        if (accepted == INVALID_SOCKET)
        {
            const int code = ::WSAGetLastError();
            if (acceptStop_.load(std::memory_order_acquire))
            {
                return;
            }
            detail::recordSystemError(code);
            log(NetLogLevel::Warn, "accept() 失败：" + describeSystemError(code));
            return;
        }

        configureAcceptedSocket(accepted);

        try
        {
            // 句柄先交给 RAII：构造或接管连接对象失败时也会被关闭，不产生裸 closesocket。
            SocketHandle handle(static_cast<std::uintptr_t>(accepted));
            auto connection = std::make_shared<TcpConnection>(
                nextConnectionId_.fetch_add(1), std::move(handle), formatPeerAddress(peer));

            const NetError error = sessions_->addConnection(std::move(connection));
            if (error == NetError::ConnectionLimit)
            {
                log(NetLogLevel::Warn,
                    "连接数达到上限 (" + std::to_string(config_.maxConnections) + ")，已拒绝新连接");
            }
            else if (error != NetError::Ok)
            {
                log(NetLogLevel::Warn, std::string("接管连接失败：") + toString(error));
            }
        }
        catch (...)
        {
            log(NetLogLevel::Error, "构造连接对象失败（内存不足？），已丢弃该连接");
        }
    }

    // ---- 数据 ----------------------------------------------------------------

    FrameHandler& handler_;
    TcpServerConfig config_;
    WinsockSession winsock_;
    std::unique_ptr<SessionManager> sessions_;

    SocketHandle listener_;
    std::thread acceptorThread_;

    std::mutex lifecycleMutex_;
    mutable std::mutex stateMutex_;
    ServerState state_ = ServerState::Idle;
    NetError lastError_ = NetError::Ok;

    std::atomic<bool> acceptStop_{false};
    std::atomic<bool> acceptFailed_{false};
    std::atomic<std::uint16_t> boundPort_{0};
    std::atomic<std::uint64_t> nextConnectionId_{1};
};

// =============================================================================
//  TcpServer 门面实现
// =============================================================================

TcpServer::TcpServer(FrameHandler& handler, TcpServerConfig config)
    : impl_(std::make_unique<Impl>(handler, std::move(config)))
{
}

TcpServer::~TcpServer()
{
    // 先停线程与连接；Impl 析构时才释放 Winsock 引用，顺序由成员声明顺序保证。
    stop();
}

NetError TcpServer::start()
{
    Impl* const self = impl_.get();
    std::lock_guard<std::mutex> lifecycleLock(self->lifecycleMutex_);

    {
        std::lock_guard<std::mutex> stateLock(self->stateMutex_);
        if (self->state_ != ServerState::Idle)
        {
            self->lastError_ = NetError::AlreadyRunning;
            return NetError::AlreadyRunning;
        }
    }

    if (!self->winsock_.valid())
    {
        self->setLastError(NetError::SystemError);
        return NetError::SystemError;
    }

    if (!self->configValid())
    {
        self->setLastError(NetError::InvalidArgument);
        self->log(NetLogLevel::Error,
                  "配置非法：recvChunkBytes 需在 1..8192，backlog/maxConnections/maxFramesPerRecv 需 > 0");
        return NetError::InvalidArgument;
    }

    if (!self->openListener())
    {
        // 失败时立刻关掉可能已创建的监听句柄，不把半成品留给下一次 start()。
        self->listener_ = SocketHandle{};
        return self->lastErrorSnapshot();
    }

    if (!self->beginRunning())
    {
        self->listener_ = SocketHandle{};
        return NetError::AlreadyRunning;
    }

    try
    {
        self->acceptorThread_ = std::thread([self]() { self->acceptorLoop(); });
    }
    catch (...)
    {
        // 回滚成一个干净的 Idle：不留下半启动状态。
        self->listener_ = SocketHandle{};
        {
            std::lock_guard<std::mutex> stateLock(self->stateMutex_);
            self->state_ = ServerState::Idle;
            self->lastError_ = NetError::SystemError;
        }
        return NetError::SystemError;
    }

    return NetError::Ok;
}

void TcpServer::stop() noexcept
{
    Impl* const self = impl_.get();
    std::unique_lock<std::mutex> lifecycleLock(self->lifecycleMutex_);

    {
        std::lock_guard<std::mutex> stateLock(self->stateMutex_);
        if (self->state_ == ServerState::Idle)
        {
            return;
        }
        self->state_ = ServerState::Stopping;
    }

    // 1. 通知 acceptor 退出（select 最多再等一个 acceptWait 周期，不做通知手段）
    self->acceptStop_.store(true, std::memory_order_release);

    // 2. 等 acceptor 线程真正结束（禁止 detach）
    if (self->acceptorThread_.joinable())
    {
        self->acceptorThread_.join();
    }

    // 3. 关闭监听句柄：此后不会再有新连接
    self->listener_ = SocketHandle{};

    // 4. 通知全部会话退出（置标志 + shutdown，不 join，不持锁）
    self->sessions_->requestStopAll();

    // 5. 最后 join 全部会话线程
    self->sessions_->joinAll();

    // 6. 回到 Idle；把已 join 的线程对象置空，避免二次 join
    {
        std::lock_guard<std::mutex> stateLock(self->stateMutex_);
        self->state_ = ServerState::Idle;
        self->acceptStop_.store(false, std::memory_order_release);
        self->acceptorThread_ = std::thread{};
    }
}

bool TcpServer::isRunning() const noexcept
{
    return impl_->stateSnapshot() == ServerState::Running && !impl_->acceptFailed_.load();
}

ServerState TcpServer::state() const noexcept
{
    return impl_->stateSnapshot();
}

NetError TcpServer::lastError() const noexcept
{
    return impl_->lastErrorSnapshot();
}

std::uint16_t TcpServer::boundPort() const noexcept
{
    return impl_->boundPort_.load();
}

std::size_t TcpServer::connectionCount() const
{
    return impl_->sessions_->activeCount();
}

std::size_t TcpServer::totalAccepted() const
{
    return impl_->sessions_->totalAccepted();
}

std::size_t TcpServer::rejectedCount() const
{
    return impl_->sessions_->rejectedCount();
}

}  // namespace icp::net
