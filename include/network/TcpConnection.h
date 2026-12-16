#pragma once

// =============================================================================
//  TcpConnection.h —— 单条已接受的 TCP 连接（P2 / B1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §0.2 B6、§7；P2 方案 §3/§4.4
//
//  职责：连接门面。持有 socket 的唯一所有权（通过 SocketHandle 移动构造接管），
//        提供全量发送、幂等关闭、对端地址与收发计数。
//  不做：建线程、recv（recv 归 SessionManager 的会话线程）、任何协议解析。
//
//  所有权（用户 2026-12-16 批准）：
//    · 构造时必须移动传入 SocketHandle，构造后由本对象独占，禁止外部再持有同一句柄；
//    · 句柄关闭只发生一次：由 SocketHandle 内部唯一一处 closesocket 负责；
//      close() 只做 shutdown(SD_BOTH)，用于叫醒阻塞中的 recv，不关闭句柄。
//
//  线程说明：
//    · send() 可被多个线程并发调用（内部用发送互斥串行化，保证字节顺序）；
//    · close() 幂等，可与 send() 并发调用；
//    · recv 由会话线程独占（B2 接入），本类不提供 recv。
// =============================================================================

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "network/NetError.h"
#include "network/SocketHandle.h"

namespace icp::net
{

class SessionManager;

/// 连接编号由 TcpServer 分配（进程内递增），仅用于日志与测试定位。
class TcpConnection
{
public:
    /// 接管 socket 所有权。句柄无效时抛 std::invalid_argument（属编程错误，不是运行错误）。
    TcpConnection(std::uint64_t id, SocketHandle socket, std::string peerAddress);

    ~TcpConnection();

    TcpConnection(const TcpConnection&) = delete;
    TcpConnection& operator=(const TcpConnection&) = delete;
    TcpConnection(TcpConnection&&) = delete;
    TcpConnection& operator=(TcpConnection&&) = delete;

    std::uint64_t id() const noexcept { return id_; }

    /// "127.0.0.1:54321" 形式，供日志使用（不返回 sockaddr 等 Windows 类型）。
    std::string peerAddress() const;

    bool isOpen() const noexcept { return open_.load(std::memory_order_acquire); }

    /// 全量发送：内部循环直到 size 字节全部写出，或遇到不可恢复错误。
    /// 返回 Ok 表示全部写入；其它返回值见 NetError。
    /// 对端关闭/复位/超时/本地已关闭都会返回对应错误，不会抛异常。
    NetError send(const std::uint8_t* data, std::size_t size);
    NetError send(const std::vector<std::uint8_t>& data);

    /// 幂等关闭：置 open=false 并 shutdown(SD_BOTH)。
    /// 注意（B2 实测）：shutdown 不会唤醒已阻塞的 recv，会话线程另靠 SO_RCVTIMEO
    /// 轮询停止标志退出；本方法主要用于打断阻塞中的 send。
    /// 不关闭句柄（句柄由 SocketHandle 析构关闭一次），也不 join 线程。
    void close() noexcept;

    std::size_t bytesReceived() const noexcept { return bytesReceived_.load(std::memory_order_relaxed); }
    std::size_t bytesSent() const noexcept { return bytesSent_.load(std::memory_order_relaxed); }

private:
    friend class SessionManager;

    /// 会话线程收到数据后累加计数（B2 使用）。
    void noteReceivedBytes(std::size_t count) noexcept;

    /// 会话线程 recv 用；返回原生句柄数值。
    std::uintptr_t nativeSocket() const noexcept;

    std::uint64_t id_;
    std::string peerAddress_;
    SocketHandle socket_;
    mutable std::mutex sendMutex_;
    std::atomic<bool> open_{true};
    std::atomic<std::size_t> bytesReceived_{0};
    std::atomic<std::size_t> bytesSent_{0};
};

}  // namespace icp::net
