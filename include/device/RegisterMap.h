#pragma once

// =============================================================================
//  RegisterMap.h —— 单台虚拟设备的寄存器映射
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md 第 2 节（寄存器映射的行为规范）
//
//  结构：每台设备拥有 Holding Register 与 Input Register 各 64 个（偏移 0..63）。
//        寄存器内部一律以 16 位无符号字（uint16_t）存放"原始位模式"：
//        负数用 int16 二进制补码表示，浮点数用 IEEE-754 位模式表示。
//
//  分层：
//    · 原始层 readRaw / writeRaw / readRawBlock —— 只搬运 16 位字，不做任何
//      物理量解释，供后续 Modbus 协议层（P3）直接使用。
//    · 语义层 readInt16 / writeInt16 / readUInt16 / writeUInt16 /
//      readFloat32 / writeFloat32 —— 负责缩放、补码、IEEE-754 与字序转换。
//      物理范围由调用方传入：RegisterMap 不认识设备类型，设备相关的范围
//      常量属于 Device 层（第二批）。
//
//  地址：本模块对外一律使用 0-based 偏移；显示地址 40001+offset /
//        30001+offset 只用于文档、日志与 UI，绝不进入报文（见 §2.1）。
//
//  线程安全：所有 public 方法内部各持一次互斥锁，因此
//    · 本类型不可拷贝、不可移动（这是内含 std::mutex 的必然结果）；
//    · 调用方不得在外部加锁后再调用（会自锁）；
//    · float32 跨两个寄存器的读写都在单次锁内完成，不会出现"只写了一半"的
//      中间状态。
// =============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace icp
{

/// 寄存器区域。Holding 可读可写；Input 只读，写入必须被拒绝。
enum class RegisterArea
{
    Holding,  ///< 保持寄存器：FC03 读，FC06/FC16 写
    Input     ///< 输入寄存器：FC04 读，写请求在协议层映射为异常码 02
};

/// float32 占用连续两个寄存器时的字序。
enum class WordOrder
{
    ABCD,  ///< 高字在前（Modbus 默认）：offset+0 = bits>>16，offset+1 = bits & 0xFFFF
    CDAB   ///< 低字在前：offset+0 = bits & 0xFFFF，offset+1 = bits>>16
};

/// RegisterMap 的统一返回码。
/// 约定：只要寄存器内容被改动（哪怕被 clamp），就返回 Ok，由 WriteResult::clamped
/// 表达"实际写入值 != 请求值"；只有"压根没写进去"才返回非 Ok。
enum class RegError
{
    Ok,              ///< 成功
    OutOfBounds,     ///< 偏移越界：offset 或 offset+count 超出 0..63
    ReadOnlyArea,    ///< 试图写入 Input 区（协议层映射异常码 02）
    InvalidArgument  ///< 入参非法：scale<=0、min>max、count==0、NaN/Inf 等
};

/// 写入结果。上层（P3 协议层）据此把 clamped 映射为异常码 03。
struct WriteResult
{
    RegError error = RegError::Ok;  ///< 是否写入成功
    std::uint16_t raw = 0;          ///< 实际落盘的原始 16 位字（int16/uint16 才有意义）
    bool clamped = false;           ///< true 表示请求值超范围，被 clamp 到边界后写入
    double requested = 0.0;         ///< 调用方请求的物理值
    double applied = 0.0;           ///< 实际生效的物理值（clamp 之后）
};

/// 把枚举转成可读字符串，供日志与 Catch2 断言信息使用。
const char* toString(RegisterArea area) noexcept;
const char* toString(WordOrder order) noexcept;
const char* toString(RegError error) noexcept;

/// 单台设备的寄存器表。值语义容器，内含互斥锁，禁止拷贝与移动。
class RegisterMap
{
public:
    /// 每个区域固定 64 个寄存器，不做动态扩张（§2.3）。
    static constexpr std::size_t kRegisterCount = 64;

    /// 显示地址基数：Holding 从 40001 起，Input 从 30001 起。
    static constexpr int kHoldingDisplayBase = 40001;
    static constexpr int kInputDisplayBase = 30001;

    RegisterMap() noexcept = default;
    ~RegisterMap() = default;

    RegisterMap(const RegisterMap&) = delete;
    RegisterMap& operator=(const RegisterMap&) = delete;
    RegisterMap(RegisterMap&&) = delete;
    RegisterMap& operator=(RegisterMap&&) = delete;

    // -------------------------------------------------------------------------
    //  原始层：直接搬运 16 位字，不做物理量解释（P3 协议层使用）
    // -------------------------------------------------------------------------

    /// 读单个原始寄存器。
    /// @param out 仅在返回 Ok 时被写入。
    RegError readRaw(RegisterArea area, std::size_t offset, std::uint16_t& out) const noexcept;

    /// 批量读连续寄存器（单次加锁，避免读到被并发修改的中间态）。
    /// @param out 由调用方提供的数组，长度至少 count；仅返回 Ok 时被写入。
    /// @note count 超过 64 或 offset+count 越界时返回 OutOfBounds，且不改动 out。
    RegError readRawBlock(RegisterArea area,
                          std::size_t offset,
                          std::size_t count,
                          std::uint16_t* out) const noexcept;

    /// 写单个原始寄存器。Input 区返回 ReadOnlyArea 且不修改内容。
    RegError writeRaw(RegisterArea area, std::size_t offset, std::uint16_t value) noexcept;

    /// 【设备侧专用】写 Input 区原始寄存器。
    /// 用途仅限两处：DeviceManager 初始化预设设备的采值镜像、DeviceSimulator
    /// 刷新采值镜像。**协议层绝不能调用**：Modbus 客户端对 Input 的写请求必须
    /// 走 writeRaw 并拿到 ReadOnlyArea（映射异常码 02）。
    /// 单独开这个口子而不是让 writeRaw 对 Input 放行，是为了让"协议不可写"
    /// 这条规则在类型层面就只有一个入口可被违反，便于代码审查。
    RegError writeInputInternal(std::size_t offset, std::uint16_t value) noexcept;

    // -------------------------------------------------------------------------
    //  语义层：缩放、补码、IEEE-754、字序
    // -------------------------------------------------------------------------

    /// 读 int16 物理量：value = int16(raw) / scale。
    RegError readInt16(RegisterArea area, std::size_t offset, double scale, double& out) const
        noexcept;

    /// 写 int16 物理量：raw = llround(clamp(value, min, max) * scale)。
    /// 超出 [minValue, maxValue] 时 clamp 后写入，result.clamped 置 true。
    /// @param result 非空指针，始终被填充（含 error 与 requested/applied）。
    RegError writeInt16(RegisterArea area,
                        std::size_t offset,
                        double value,
                        double scale,
                        double minValue,
                        double maxValue,
                        WriteResult& result) noexcept;

    /// 【设备侧专用】一次写入 Holding 与 Input 的同一物理量（DeviceSimulator 用）。
    /// 字面值与编码规则同 writeInt16，但两个写操作在**同一次加锁**内完成，
    /// 因此读方要么看到"两处都是旧值"，要么看到"两处都是新值"，
    /// 不会出现 Holding 已更新、镜像还是上一轮的情况。
    RegError writeInt16Mirrored(std::size_t holdingOffset,
                                std::size_t inputOffset,
                                double value,
                                double scale,
                                double minValue,
                                double maxValue,
                                WriteResult& result) noexcept;

    /// 【设备侧 / 校验专用】一次加锁读出 Holding 与 Input 指定偏移的原值。
    /// 为什么需要它：readRaw 每次都独立加锁，两次调用之间可能夹入一次模拟器写入；
    /// 即便写入本身是原子的，两次独立读得到的组合也无法证明"镜像是否一致"。
    /// 任何需要"两区必须相等"的断言/自检，都应该走本接口。
    RegError readRawPair(std::size_t holdingOffset,
                         std::size_t inputOffset,
                         std::uint16_t& holdingValue,
                         std::uint16_t& inputValue) const noexcept;

    /// 读 uint16 原值（用于运行状态等状态字，不做补码解释）。
    RegError readUInt16(RegisterArea area, std::size_t offset, std::uint16_t& out) const noexcept;

    /// 写 uint16 原值，超出 [minValue, maxValue] 时 clamp。
    RegError writeUInt16(RegisterArea area,
                         std::size_t offset,
                         std::uint16_t value,
                         std::uint16_t minValue,
                         std::uint16_t maxValue,
                         WriteResult& result) noexcept;

    /// 读 float32：从 offset 与 offset+1 两个寄存器还原 IEEE-754 位模式。
    /// @note offset+1 必须仍在 0..63 内，否则返回 OutOfBounds。
    RegError readFloat32(RegisterArea area,
                         std::size_t offset,
                         WordOrder order,
                         float& out) const noexcept;

    /// 写 float32：一次写入 offset 与 offset+1，两个字在同一把锁内完成。
    /// 超出 [minValue, maxValue] 时整体 clamp；NaN/Inf 直接拒绝（InvalidArgument）。
    RegError writeFloat32(RegisterArea area,
                          std::size_t offset,
                          float value,
                          WordOrder order,
                          float minValue,
                          float maxValue,
                          WriteResult& result) noexcept;

    // -------------------------------------------------------------------------
    //  辅助
    // -------------------------------------------------------------------------

    /// 取整个区域的只读副本（加锁后在锁外使用，避免长持锁）。
    std::array<std::uint16_t, kRegisterCount> snapshot(RegisterArea area) const noexcept;

    /// 两个区域全部清零（测试与设备重置使用）。
    void reset() noexcept;

    /// 偏移 → 显示地址：Holding 40001+offset，Input 30001+offset。
    /// @return offset 越界（>=64）时返回 -1。
    static int displayAddress(RegisterArea area, std::size_t offset) noexcept;

    /// 显示地址 → 偏移（UI 输入 40001 之类时使用）。
    /// @param offset 仅在返回 true 时被写入。
    static bool offsetFromDisplayAddress(RegisterArea area,
                                         int displayAddress,
                                         std::size_t& offset) noexcept;

private:
    // 无锁版本：仅供已持锁的复合操作内部调用，禁止对外暴露。
    std::uint16_t readRawUnlocked(RegisterArea area, std::size_t offset) const noexcept;
    void writeRawUnlocked(RegisterArea area, std::size_t offset, std::uint16_t value) noexcept;

    mutable std::mutex mutex_;
    std::array<std::uint16_t, kRegisterCount> holding_{};
    std::array<std::uint16_t, kRegisterCount> input_{};
};

}  // namespace icp
