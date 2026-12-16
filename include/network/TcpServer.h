#pragma once

// =============================================================================
//  TcpServer.h —— TCP 服务端门面（P2 / B2-1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.2、§1.4（线程模型）、§6.2（P2 验收）、§7
//  P2 方案 §4.5；B2-1 设计 §3.3 与 §4
//
//  职责：
//    · bind / listen / 起 acceptor 线程（select + acceptWait 超时轮询 + 停止标志）；
//    · 把接受的连接交给 SessionManager（槽位表 + 每连接一个会话线程）；
//    · 生命周期编排：start() 非阻塞返回，stop() 幂等且严格按固定顺序收尾。
//  不做：任何协议解析（FrameHandler 接缝交给 P3）、设备管理、Qt、数据库。
//
//  线程与锁（详见 B2-1 设计 §6）：
//    · lifecycleMutex_ 串行化 start()/stop() 的编排，**不覆盖状态读取**；
//    · stateMutex_ 只保护 state_ / acceptFailed_ / lastError_ 的短暂读写，
//      绝不覆盖 join、accept、select；
//    · isRunning() / state() 只做一次短锁读取，stop() 执行期间也能立即返回；
//    · SessionManager 的锁只护槽位表，join/shutdown/handler 调用一律在锁外。
//
//  生命周期契约：
//    · FrameHandler 必须以引用形式比本对象活得更久；回调内禁止调用 stop()；
//    · 连接不逃出服务端：stop() 先停 acceptor、再关闭全部连接、最后 join 全部会话；
//    · Winsock 引用由本对象独占持有（构造时 acquire、析构时 release），
//      由于连接不逃逸，release 时不存在"活着的外部连接"。
// =============================================================================

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "network/NetError.h"

namespace icp::net
{

class FrameHandler;

enum class NetLogLevel
{
    Debug,
    Info,
    Warn,
    Error
};

/// 日志接缝：P4 之前默认空实现（静默）；可能被多线程调用，实现方必须线程安全；
/// 实现方负责"锁内不做磁盘 IO"，本类只负责注入。
using LogSink = std::function<void(NetLogLevel, const std::string&)>;

struct TcpServerConfig
{
    std::uint16_t port = 1502;                  ///< 0 表示由系统分配（测试用动态端口）
    std::string bindAddress = "0.0.0.0";        ///< 只支持 IPv4 点分形式
    int backlog = 16;
    bool reuseAddress = true;                   ///< SO_REUSEADDR（修基线 I3）
    bool noDelay = true;                        ///< TCP_NODELAY（修基线 I14）
    std::size_t recvChunkBytes = 4096;          ///< 单次 recv 上限，合法区间 1..8192
    std::size_t maxConnections = 32;
    std::size_t maxFramesPerRecv = 1024;        ///< 单轮最多切帧数，防止切帧器长期占用线程
    std::chrono::milliseconds acceptWait{100};  ///< acceptor 的 select 超时（检测间隔）
    /// 会话线程的单次 recv 等待（SO_RCVTIMEO）。
    /// Windows 上 shutdown(SD_BOTH) 不足以唤醒已阻塞的 recv（实测），
    /// 因此会话线程靠"recv 超时 + 重查停止标志"退出，而不是靠 shutdown 打断请求。
    std::chrono::milliseconds recvWait{100};
    std::chrono::seconds sendTimeout{1};        ///< 落到已接受 socket 的 SO_SNDTIMEO
    LogSink logSink;                            ///< 为空则静默
};

enum class ServerState
{
    Idle,       ///< 未运行（初始态、停止完成后）
    Running,    ///< 正在接受连接
    Stopping    ///< 正在执行 stop()（isRunning() 已为 false）
};

class TcpServer
{
public:
    /// handler 必须比 server 活得久（只保存引用，不接管所有权）。
    /// 构造时即向 WinsockRuntime 申请一个引用；若 acquire 失败，start() 返回 SystemError。
    explicit TcpServer(FrameHandler& handler, TcpServerConfig config = {});

    /// 内部 stop()：停止 acceptor、关闭全部连接、join 全部会话、释放 Winsock 引用。
    ~TcpServer();

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;
    TcpServer(TcpServer&&) = delete;
    TcpServer& operator=(TcpServer&&) = delete;

    /// 非阻塞启动：bind + listen + 起 acceptor 线程后立即返回。
    /// 已在运行/正在停止返回 AlreadyRunning；配置非法返回 InvalidArgument。
    /// 失败时状态保持 Idle，不会留下半启动状态。
    /// （"< 100ms" 是测试阈值，不是实时性承诺。）
    NetError start();

    /// 幂等停止，固定顺序：
    ///   置停标志 → join acceptor → 关监听 socket → shutdown 全部连接 →
    ///   join 全部会话线程 → 关回 Idle。
    /// 全程持 lifecycleMutex_；"< 3s" 是测试阈值。
    /// 【禁止】在 FrameHandler 回调内调用（会 join 当前会话线程）。
    void stop() noexcept;

    /// 只读状态，短锁；stop() 进行期间不会被阻塞。
    bool isRunning() const noexcept;
    ServerState state() const noexcept;

    /// 最近一次启动/接受失败的原因（Ok 表示无错误）。
    NetError lastError() const noexcept;

    /// 实际绑定端口（config.port==0 时为系统分配的端口）。
    std::uint16_t boundPort() const noexcept;

    /// 当前活跃连接数（已结束但尚未回收的槽位不计入）。
    std::size_t connectionCount() const;

    /// 累计接受数（含已断开）。
    std::size_t totalAccepted() const;

    /// 因 maxConnections 被拒的数量。
    std::size_t rejectedCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace icp::net
