// =============================================================================
//  RegisterMap.cpp —— 寄存器映射实现
// -----------------------------------------------------------------------------
//  编码规则严格对齐 docs/design-v1.md §2.2：
//    · 16 位字一律当作原始位模式存放，int16 用补码、float32 用 IEEE-754；
//    · 物理值换算 raw = llround(clamp(value) * scale)；
//    · float32 位模式一律用 std::memcpy 搬运，不做指针类型双关；
//    · 越界一律在写入前判定，绝不依赖整型溢出"自然截断"。
// =============================================================================

#include "device/RegisterMap.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace icp
{
namespace
{

/// int16 可表示的原始值边界，单独命名以避免魔法数字散落各处。
constexpr long long kInt16RawMin = -32768;
constexpr long long kInt16RawMax = 32767;

/// 把 16 位原始位模式解释成有符号 int16（补码）。
/// 不使用 static_cast<int16_t>(uint16_t) 直接转换：当值超出 int16 可表示范围时
/// 该转换在标准里属"实现定义"，这里用减法显式算出补码，行为完全确定。
std::int16_t toInt16(std::uint16_t raw) noexcept
{
    if (raw <= 0x7FFFu)
    {
        return static_cast<std::int16_t>(raw);
    }
    return static_cast<std::int16_t>(static_cast<std::int32_t>(raw) - 0x10000);
}

/// 把 int16 编码成 16 位原始位模式（toInt16 的逆运算）。
std::uint16_t toRaw(std::int16_t value) noexcept
{
    if (value >= 0)
    {
        return static_cast<std::uint16_t>(value);
    }
    return static_cast<std::uint16_t>(static_cast<std::int32_t>(value) + 0x10000);
}

/// int16 编码结果：既要位模式，也要"是否被 clamp"的痕迹。
struct Int16Encoding
{
    std::uint16_t word;
    long long raw;
    bool clamped;
};

/// 物理值 → int16 原始字。writeInt16 与 writeInt16Mirrored 共用同一套编码，
/// 保证"单写"和"双区同写"两条路径不可能产生不同的位模式。
Int16Encoding encodeInt16(double value, double scale, double minValue, double maxValue)
{
    // 第一步：物理值 clamp 到设备量程。
    const double target = std::clamp(value, minValue, maxValue);
    bool clamped = (target != value);

    // 第二步：换算成原始值。不用"超出 int16 就让它溢出"的办法，
    // 而是先在 double 域判断边界，再决定 llround 还是取边界值。
    const double scaled = target * scale;
    long long raw = 0;
    if (scaled < static_cast<double>(kInt16RawMin))
    {
        raw = kInt16RawMin;
        clamped = true;
    }
    else if (scaled > static_cast<double>(kInt16RawMax))
    {
        raw = kInt16RawMax;
        clamped = true;
    }
    else
    {
        raw = std::llround(scaled);
    }

    const std::int16_t signedRaw = static_cast<std::int16_t>(raw);
    return Int16Encoding{toRaw(signedRaw), raw, clamped};
}

/// 编译期守住"float 恰好 32 位"这个 memcpy 的前提。
static_assert(sizeof(float) == sizeof(std::uint32_t), "IEEE-754 float32 必须是 4 字节");

}  // namespace

const char* toString(RegisterArea area) noexcept
{
    switch (area)
    {
        case RegisterArea::Holding:
            return "Holding";
        case RegisterArea::Input:
            return "Input";
    }
    return "Unknown";
}

const char* toString(WordOrder order) noexcept
{
    switch (order)
    {
        case WordOrder::ABCD:
            return "ABCD";
        case WordOrder::CDAB:
            return "CDAB";
    }
    return "Unknown";
}

const char* toString(RegError error) noexcept
{
    switch (error)
    {
        case RegError::Ok:
            return "Ok";
        case RegError::OutOfBounds:
            return "OutOfBounds";
        case RegError::ReadOnlyArea:
            return "ReadOnlyArea";
        case RegError::InvalidArgument:
            return "InvalidArgument";
    }
    return "Unknown";
}

// -----------------------------------------------------------------------------
//  内部无锁访问器
// -----------------------------------------------------------------------------

std::uint16_t RegisterMap::readRawUnlocked(RegisterArea area, std::size_t offset) const noexcept
{
    return (area == RegisterArea::Holding) ? holding_[offset] : input_[offset];
}

void RegisterMap::writeRawUnlocked(RegisterArea area,
                                   std::size_t offset,
                                   std::uint16_t value) noexcept
{
    if (area == RegisterArea::Holding)
    {
        holding_[offset] = value;
    }
    else
    {
        input_[offset] = value;
    }
}

// -----------------------------------------------------------------------------
//  原始层
// -----------------------------------------------------------------------------

RegError RegisterMap::readRaw(RegisterArea area,
                              std::size_t offset,
                              std::uint16_t& out) const noexcept
{
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    out = readRawUnlocked(area, offset);
    return RegError::Ok;
}

RegError RegisterMap::readRawBlock(RegisterArea area,
                                   std::size_t offset,
                                   std::size_t count,
                                   std::uint16_t* out) const noexcept
{
    if (out == nullptr || count == 0)
    {
        return RegError::InvalidArgument;
    }
    // 先整体校验边界再拷贝：避免"读了前一半才发现越界"的半成品输出。
    if (offset >= kRegisterCount || count > kRegisterCount - offset)
    {
        return RegError::OutOfBounds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (std::size_t i = 0; i < count; ++i)
    {
        out[i] = readRawUnlocked(area, offset + i);
    }
    return RegError::Ok;
}

RegError RegisterMap::writeRaw(RegisterArea area,
                               std::size_t offset,
                               std::uint16_t value) noexcept
{
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }
    // Input 区只读：写请求在这里就被拒，协议层据此映射异常码 02。
    if (area == RegisterArea::Input)
    {
        return RegError::ReadOnlyArea;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    writeRawUnlocked(area, offset, value);
    return RegError::Ok;
}

RegError RegisterMap::writeInputInternal(std::size_t offset, std::uint16_t value) noexcept
{
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    input_[offset] = value;
    return RegError::Ok;
}

// -----------------------------------------------------------------------------
//  语义层：int16
// -----------------------------------------------------------------------------

RegError RegisterMap::readInt16(RegisterArea area,
                                std::size_t offset,
                                double scale,
                                double& out) const noexcept
{
    if (scale <= 0.0)
    {
        return RegError::InvalidArgument;
    }
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const std::int16_t raw = toInt16(readRawUnlocked(area, offset));
    out = static_cast<double>(raw) / scale;
    return RegError::Ok;
}

RegError RegisterMap::writeInt16(RegisterArea area,
                                 std::size_t offset,
                                 double value,
                                 double scale,
                                 double minValue,
                                 double maxValue,
                                 WriteResult& result) noexcept
{
    result = WriteResult{};

    if (scale <= 0.0 || minValue > maxValue || !std::isfinite(value))
    {
        return RegError::InvalidArgument;
    }
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }
    if (area == RegisterArea::Input)
    {
        return RegError::ReadOnlyArea;
    }

    const Int16Encoding encoded = encodeInt16(value, scale, minValue, maxValue);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        writeRawUnlocked(area, offset, encoded.word);
    }

    result.error = RegError::Ok;
    result.raw = encoded.word;
    result.clamped = encoded.clamped;
    result.requested = value;
    result.applied = static_cast<double>(encoded.raw) / scale;
    return RegError::Ok;
}

RegError RegisterMap::writeInt16Mirrored(std::size_t holdingOffset,
                                         std::size_t inputOffset,
                                         double value,
                                         double scale,
                                         double minValue,
                                         double maxValue,
                                         WriteResult& result) noexcept
{
    result = WriteResult{};

    if (scale <= 0.0 || minValue > maxValue || !std::isfinite(value))
    {
        return RegError::InvalidArgument;
    }
    if (holdingOffset >= kRegisterCount || inputOffset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    const Int16Encoding encoded = encodeInt16(value, scale, minValue, maxValue);

    {
        // 两个区域在同一个临界区内写完：不存在"主值已变、镜像还是旧值"的时间窗。
        std::lock_guard<std::mutex> lock(mutex_);
        holding_[holdingOffset] = encoded.word;
        input_[inputOffset] = encoded.word;
    }

    result.error = RegError::Ok;
    result.raw = encoded.word;
    result.clamped = encoded.clamped;
    result.requested = value;
    result.applied = static_cast<double>(encoded.raw) / scale;
    return RegError::Ok;
}

RegError RegisterMap::readRawPair(std::size_t holdingOffset,
                                  std::size_t inputOffset,
                                  std::uint16_t& holdingValue,
                                  std::uint16_t& inputValue) const noexcept
{
    if (holdingOffset >= kRegisterCount || inputOffset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    // 两次读必须在同一个临界区内完成，否则中间夹入一次模拟器写入，
    // 得到的是"旧主值 + 新镜像"这种物理上不可能成立的组合。
    std::lock_guard<std::mutex> lock(mutex_);
    holdingValue = holding_[holdingOffset];
    inputValue = input_[inputOffset];
    return RegError::Ok;
}

// -----------------------------------------------------------------------------
//  语义层：uint16
// -----------------------------------------------------------------------------

RegError RegisterMap::readUInt16(RegisterArea area,
                                 std::size_t offset,
                                 std::uint16_t& out) const noexcept
{
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    out = readRawUnlocked(area, offset);
    return RegError::Ok;
}

RegError RegisterMap::writeUInt16(RegisterArea area,
                                  std::size_t offset,
                                  std::uint16_t value,
                                  std::uint16_t minValue,
                                  std::uint16_t maxValue,
                                  WriteResult& result) noexcept
{
    result = WriteResult{};

    if (minValue > maxValue)
    {
        return RegError::InvalidArgument;
    }
    if (offset >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }
    if (area == RegisterArea::Input)
    {
        return RegError::ReadOnlyArea;
    }

    const std::uint16_t target = std::clamp(value, minValue, maxValue);
    const bool clamped = (target != value);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        writeRawUnlocked(area, offset, target);
    }

    result.error = RegError::Ok;
    result.raw = target;
    result.clamped = clamped;
    result.requested = static_cast<double>(value);
    result.applied = static_cast<double>(target);
    return RegError::Ok;
}

// -----------------------------------------------------------------------------
//  语义层：float32（占连续两个寄存器，两个字必须在同一把锁内读写）
// -----------------------------------------------------------------------------

RegError RegisterMap::readFloat32(RegisterArea area,
                                  std::size_t offset,
                                  WordOrder order,
                                  float& out) const noexcept
{
    // offset 必须能容纳两个字：offset+1 也要在 0..63 内。
    if (offset >= kRegisterCount || offset + 1 >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint16_t word0 = readRawUnlocked(area, offset);
    const std::uint16_t word1 = readRawUnlocked(area, offset + 1);

    std::uint32_t bits = 0;
    if (order == WordOrder::ABCD)
    {
        // word0 是高字，word1 是低字。
        bits = (static_cast<std::uint32_t>(word0) << 16) | static_cast<std::uint32_t>(word1);
    }
    else
    {
        // CDAB：word0 是低字，word1 是高字。
        bits = (static_cast<std::uint32_t>(word1) << 16) | static_cast<std::uint32_t>(word0);
    }

    std::memcpy(&out, &bits, sizeof(out));
    return RegError::Ok;
}

RegError RegisterMap::writeFloat32(RegisterArea area,
                                   std::size_t offset,
                                   float value,
                                   WordOrder order,
                                   float minValue,
                                   float maxValue,
                                   WriteResult& result) noexcept
{
    result = WriteResult{};

    if (minValue > maxValue || !std::isfinite(value))
    {
        return RegError::InvalidArgument;
    }
    if (offset >= kRegisterCount || offset + 1 >= kRegisterCount)
    {
        return RegError::OutOfBounds;
    }
    if (area == RegisterArea::Input)
    {
        return RegError::ReadOnlyArea;
    }

    // 整体 clamp：float32 的两个寄存器是一个 32 位量，不按单个寄存器分别校验。
    const float target = std::clamp(value, minValue, maxValue);
    const bool clamped = (target != value);

    std::uint32_t bits = 0;
    std::memcpy(&bits, &target, sizeof(bits));

    std::uint16_t word0 = 0;
    std::uint16_t word1 = 0;
    if (order == WordOrder::ABCD)
    {
        word0 = static_cast<std::uint16_t>(bits >> 16);
        word1 = static_cast<std::uint16_t>(bits & 0xFFFFu);
    }
    else
    {
        word0 = static_cast<std::uint16_t>(bits & 0xFFFFu);
        word1 = static_cast<std::uint16_t>(bits >> 16);
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        // 两个字在同一次加锁内落盘：读方要么看到旧值对，要么看到新值对。
        writeRawUnlocked(area, offset, word0);
        writeRawUnlocked(area, offset + 1, word1);
    }

    result.error = RegError::Ok;
    result.raw = word0;
    result.clamped = clamped;
    result.requested = static_cast<double>(value);
    result.applied = static_cast<double>(target);
    return RegError::Ok;
}

// -----------------------------------------------------------------------------
//  辅助
// -----------------------------------------------------------------------------

std::array<std::uint16_t, RegisterMap::kRegisterCount> RegisterMap::snapshot(
    RegisterArea area) const noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    return (area == RegisterArea::Holding) ? holding_ : input_;
}

void RegisterMap::reset() noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    holding_.fill(0);
    input_.fill(0);
}

int RegisterMap::displayAddress(RegisterArea area, std::size_t offset) noexcept
{
    if (offset >= kRegisterCount)
    {
        return -1;
    }
    const int base = (area == RegisterArea::Holding) ? kHoldingDisplayBase : kInputDisplayBase;
    return base + static_cast<int>(offset);
}

bool RegisterMap::offsetFromDisplayAddress(RegisterArea area,
                                           int displayAddress,
                                           std::size_t& offset) noexcept
{
    const int base = (area == RegisterArea::Holding) ? kHoldingDisplayBase : kInputDisplayBase;
    const int limit = base + static_cast<int>(kRegisterCount);
    if (displayAddress < base || displayAddress >= limit)
    {
        return false;
    }
    offset = static_cast<std::size_t>(displayAddress - base);
    return true;
}

}  // namespace icp
