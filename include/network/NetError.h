#pragma once

// =============================================================================
//  NetError.h —— 网络层错误分类（P2 / B1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.2、§7；P2 方案 §4.1
//
//  约定：
//    · 网络层一律"返回码 + 不抛异常"（与 P1 的 RegError 口径一致）；
//    · 本头文件**不得**引入任何 Windows / Winsock 头，只把系统错误码当作 int；
//    · 原始错误码由 lastSystemError() 暴露，供日志与验收断言（如 WSAECONNRESET）；
//    · describeSystemError() 负责把码翻译成 UTF-8 可读文本（内部走 FormatMessageW）。
//
//  线程说明：lastSystemError() 为 thread_local，每个线程各自记录自己最近一次错误。
// =============================================================================

#include <cstdint>
#include <string>

namespace icp::net
{

/// 网络层错误分类。
enum class NetError : std::uint8_t
{
    Ok = 0,             ///< 成功
    WouldBlock,         ///< 本次无进展（非阻塞/发送缓冲满）
    TimedOut,           ///< 超时（connect / recv / send 的等待上限）
    ClosedByPeer,       ///< 对端正常关闭（recv 返回 0）
    Reset,              ///< 对端异常重置（WSAECONNRESET，验收 2.4 断言点）
    Shutdown,           ///< 本地已 shutdown（停止流程导致，非故障）
    NotConnected,       ///< 句柄无效或连接已关闭
    BufferOverflow,     ///< 接收缓冲超过 FrameHandler 声明的上限
    ConnectionLimit,    ///< 超过 maxConnections，已拒绝
    InvalidArgument,    ///< 参数非法（空指针、长度溢出等）
    NotRunning,         ///< 服务端/客户端未处于运行态
    AlreadyRunning,     ///< 重复启动
    SystemError,        ///< 其它 Winsock 错误，原始码见 lastSystemError()
    HandlerContractViolation  ///< 切帧器返回 true 却没有消费缓冲（违反 FrameHandler 契约）
};

/// 错误码的可读名称（固定字符串，供日志与测试断言使用）。
const char* toString(NetError error) noexcept;

/// 本线程最近一次 Winsock 错误码；0 表示未记录。返回值是 int，不暴露 SOCKET 类型。
int lastSystemError() noexcept;

/// 清空本线程的错误记录（测试在断言前调用，避免受前一个用例影响）。
void clearLastSystemError() noexcept;

/// 把系统/Winsock 错误码翻译成 UTF-8 文本；无法翻译时返回"系统错误码 N"。
std::string describeSystemError(int code);

namespace detail
{

/// 内部使用：记录本线程最近一次系统错误码。上层不直接调用。
void recordSystemError(int code) noexcept;

}  // namespace detail

}  // namespace icp::net
