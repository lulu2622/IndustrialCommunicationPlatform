#pragma once

// =============================================================================
//  SocketHandle.h —— 原生 socket 的唯一所有者（P2 / B1）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §7（Socket 泄漏对策）、P2 方案 §5
//
//  职责：只做"所有权 + 关闭"这一件事。不 accept、不 recv、不 send，避免语义混杂。
//
//  为什么"细节类型"也放在 include/：
//    · 它内部用 std::uintptr_t 保存原生 SOCKET，**头文件不含任何 Windows 类型**，
//      带进上层或 Qt 翻译单元也安全；
//    · 但它是实现细节：上层（icp_service / icp_gui）不应直接用原始句柄构造它，
//      只有 icp_net 内部与测试会这么做。
//
//  所有权约定（用户 2026-12-16 批准）：
//    · move-only，禁止拷贝：不允许两个 SocketHandle 指向同一个原生 socket；
//    · 关闭只发生一次：closesocket 只在本类的 closeCurrent() 一处出现，
//      析构与移动赋值都走它，不存在第二个关闭点；
//    · shutdownBoth() 只"打断阻塞 IO"，不关闭句柄、幂等，可被其它线程并发调用；
//    · release() 交出所有权并把自身置为无效，仅用于必须迁移所有权的场景。
// =============================================================================

#include <cstdint>

namespace icp::net
{

class SocketHandle
{
public:
    /// 与 INVALID_SOCKET 对应的数值（避免在头文件里引入 Winsock 常量）。
    static constexpr std::uintptr_t kInvalidSocket = ~static_cast<std::uintptr_t>(0);

    SocketHandle() noexcept = default;

    /// 接管一个原生 socket 的所有权。传入 kInvalidSocket 等同于默认构造。
    explicit SocketHandle(std::uintptr_t nativeSocket) noexcept;

    /// 若仍持有有效句柄则关闭：这是整个工程**唯一**的关闭实现（内部一处 closesocket）。
    ~SocketHandle();

    SocketHandle(const SocketHandle&) = delete;
    SocketHandle& operator=(const SocketHandle&) = delete;

    /// 移动构造/赋值：所有权转移，源对象变为无效。
    SocketHandle(SocketHandle&& other) noexcept;
    SocketHandle& operator=(SocketHandle&& other) noexcept;

    bool valid() const noexcept { return raw_ != kInvalidSocket; }
    explicit operator bool() const noexcept { return valid(); }

    /// 原生句柄的数值形式；仅在 icp_net 内部转回 SOCKET 使用。
    std::uintptr_t get() const noexcept { return raw_; }

    /// 中断两个方向的阻塞读写（幂等）；不关闭句柄。
    /// 注意（B2 实测）：Windows 上 shutdown(SD_BOTH) 不会唤醒**已阻塞**的 recv，
    /// 会话线程靠 SO_RCVTIMEO 轮询停止标志退出；本方法对阻塞中的 send 有效。
    void shutdownBoth() noexcept;

    /// 交出所有权：返回原生句柄并将自身置为无效（此后析构不再关闭它）。
    std::uintptr_t release() noexcept;

private:
    /// 关闭当前持有的句柄并置为无效（幂等）。全工程唯一的 closesocket 出现在它的函数体内。
    void closeCurrent() noexcept;

    std::uintptr_t raw_ = kInvalidSocket;
};

}  // namespace icp::net
