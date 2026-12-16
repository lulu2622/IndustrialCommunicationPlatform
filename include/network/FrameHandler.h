#pragma once

// =============================================================================
//  FrameHandler.h —— P2 与 P3 的切帧接缝（P2 / B2-1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.3（数据流第一步"每连接接收缓冲区"）、§0.2 B6
//
//  职责：P2 只负责"把字节收进缓冲"，"从缓冲切出完整帧 + 解析协议"由本接口注入。
//        P3 会用 MbapFrameExtractor 实现它，P2 阶段由测试内的假切帧器实现。
//
//  【调用线程】tryExtractFrame / onFrame / onConnected / onDisconnected 全部在
//              该连接的会话线程内串行调用，同一连接无需再加锁；跨连接共享状态
//              由实现方自行保证线程安全。
//
//  【生命周期契约】（用户 2026-12-16 批准，B2-1 起生效）
//    1. 回调只收到 TcpConnection&，**不转移所有权**，handler 不得保存该引用；
//    2. handler 不得长期保存帧数据引用（frame 只在下一次调用前有效）；
//    3. 连接销毁发生在会话线程退出并 join 之后，handler 不参与销毁；
//    4. 回调内**禁止**调用 TcpServer::stop()，禁止销毁 TcpServer
//       （会在会话线程上 join 当前线程，形成自锁）；
//    5. 回调**禁止抛出异常**；会话线程会兜底 catch，但逃逸异常会以
//       NetError::SystemError 关闭该连接；
//    6. 回调内不要做长时间阻塞，会拖慢该连接的收发与停止；
//    7. 暂不支持 handler 长期持有连接；P4 出现"服务端主动推送"需求时再单独设计。
//
//  【切帧契约】tryExtractFrame 返回 true 时**必须**从 buffer 中移除至少 1 字节；
//              违反会被判为 NetError::HandlerContractViolation 并关闭该连接。
// =============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "network/NetError.h"

namespace icp::net
{

class TcpConnection;

class FrameHandler
{
public:
    virtual ~FrameHandler() = default;

    /// 从 buffer 头部尝试取出一个完整帧放进 frame（取走的字节必须从 buffer 移除）。
    /// 返回 true 表示已取出一帧，会话线程会立刻再调用一次；
    /// 返回 false 表示数据不足（半包），会话线程回去继续 recv。
    /// 契约：返回 true 时必须消费数据；不得抛异常；不得修改未成帧的尾部数据。
    virtual bool tryExtractFrame(std::vector<std::uint8_t>& buffer,
                                 std::vector<std::uint8_t>& frame) = 0;

    /// 收到一个完整帧。P3 在这里解析 MBAP/PDU 并调用 connection.send() 回包。
    virtual void onFrame(TcpConnection& connection,
                         const std::vector<std::uint8_t>& frame) = 0;

    virtual void onConnected(TcpConnection& connection) { (void)connection; }

    /// 连接断开通知。reason 说明断开原因（ClosedByPeer / Reset / Shutdown /
    /// BufferOverflow / HandlerContractViolation / SystemError）。
    virtual void onDisconnected(TcpConnection& connection, NetError reason)
    {
        (void)connection;
        (void)reason;
    }

    /// 单连接接收缓冲上限；会话线程在**追加新数据之前**按此判断余量，
    /// 一旦放不下立即按 BufferOverflow 关闭连接（不会先写入再丢弃）。
    virtual std::size_t maxBufferedBytes() const { return 4096; }
};

}  // namespace icp::net
