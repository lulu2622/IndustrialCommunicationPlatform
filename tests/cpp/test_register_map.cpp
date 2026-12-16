// =============================================================================
//  test_register_map.cpp —— P1 第一批：RegisterMap 单元测试
// -----------------------------------------------------------------------------
//  覆盖任务书要求的 12 类场景（Holding 读/写、Input 读/禁写、正常边界、
//  越界、int16 正负数、uint16、float32 两种字序、往返、超范围处理），
//  并按设计基线 §2 补充显示地址换算、双寄存器原子性、非法入参、并发安全。
// =============================================================================

#include <catch_amalgamated.hpp>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <thread>

#include "device/RegisterMap.h"

namespace
{

constexpr std::size_t kFloatDemoOffset = 4;

/// 取出 float 的 IEEE-754 位模式，用于"位级相等"断言。
/// 用位比较而非 ==，是为了抓住 -0.0 与 0.0 这类数值相等但位模式不同的情况。
std::uint32_t floatBits(float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/// 由位模式还原 float（测试构造随机样本用）。
float fromBits(std::uint32_t bits)
{
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

}  // namespace

TEST_CASE("RegisterMap: 初始状态与容量", "[register][p1]")
{
    icp::RegisterMap map;

    SECTION("两个区域都恰好 64 个寄存器且初始为 0")
    {
        REQUIRE(icp::RegisterMap::kRegisterCount == 64);

        const auto holding = map.snapshot(icp::RegisterArea::Holding);
        const auto input = map.snapshot(icp::RegisterArea::Input);
        REQUIRE(holding.size() == 64);
        REQUIRE(input.size() == 64);
        for (std::size_t i = 0; i < icp::RegisterMap::kRegisterCount; ++i)
        {
            CHECK(holding[i] == 0);
            CHECK(input[i] == 0);
        }
    }

    SECTION("偏移 63 是最后一个合法位置")
    {
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 63, 0xBEEF) == icp::RegError::Ok);
        const auto holding = map.snapshot(icp::RegisterArea::Holding);
        REQUIRE(holding[63] == 0xBEEF);
    }
}

TEST_CASE("RegisterMap: Holding 原始读写往返", "[register][p1]")
{
    icp::RegisterMap map;

    SECTION("写入后能读回同一 16 位字")
    {
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 2, 0x1234) == icp::RegError::Ok);

        std::uint16_t value = 0;
        REQUIRE(map.readRaw(icp::RegisterArea::Holding, 2, value) == icp::RegError::Ok);
        REQUIRE(value == 0x1234);
    }

    SECTION("0xFFFF 与 0x0000 边界值不被特殊处理")
    {
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 0, 0xFFFF) == icp::RegError::Ok);
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 1, 0x0000) == icp::RegError::Ok);

        std::uint16_t a = 0;
        std::uint16_t b = 1;
        REQUIRE(map.readRaw(icp::RegisterArea::Holding, 0, a) == icp::RegError::Ok);
        REQUIRE(map.readRaw(icp::RegisterArea::Holding, 1, b) == icp::RegError::Ok);
        REQUIRE(a == 0xFFFF);
        REQUIRE(b == 0x0000);
    }
}

TEST_CASE("RegisterMap: Input 区可读但禁止写入", "[register][p1]")
{
    icp::RegisterMap map;

    SECTION("原始层写入被拒绝且原内容不被修改")
    {
        const auto before = map.snapshot(icp::RegisterArea::Input);
        REQUIRE(before[0] == 0);

        REQUIRE(map.writeRaw(icp::RegisterArea::Input, 0, 0x00FA) == icp::RegError::ReadOnlyArea);

        const auto after = map.snapshot(icp::RegisterArea::Input);
        REQUIRE(after[0] == 0);
    }

    SECTION("语义层三种写入同样被拒绝")
    {
        icp::WriteResult intResult;
        REQUIRE(map.writeInt16(icp::RegisterArea::Input, 0, 25.0, 10.0, -40.0, 125.0, intResult) ==
                icp::RegError::ReadOnlyArea);
        REQUIRE_FALSE(intResult.clamped);

        icp::WriteResult uintResult;
        REQUIRE(map.writeUInt16(icp::RegisterArea::Input, 3, 0, 0, 1, uintResult) ==
                icp::RegError::ReadOnlyArea);

        icp::WriteResult floatResult;
        REQUIRE(map.writeFloat32(icp::RegisterArea::Input, kFloatDemoOffset, 25.0f,
                                 icp::WordOrder::ABCD, -40.0f, 125.0f, floatResult) ==
                icp::RegError::ReadOnlyArea);
    }

    SECTION("Input 区读取正常")
    {
        std::uint16_t value = 0xFFFF;
        REQUIRE(map.readRaw(icp::RegisterArea::Input, 0, value) == icp::RegError::Ok);
        REQUIRE(value == 0);
    }

    SECTION("设备侧内部接口可写 Input，协议侧入口仍然拒绝")
    {
        REQUIRE(map.writeInputInternal(0, 0x00FA) == icp::RegError::Ok);

        std::uint16_t value = 0;
        REQUIRE(map.readRaw(icp::RegisterArea::Input, 0, value) == icp::RegError::Ok);
        REQUIRE(value == 0x00FA);

        // 同一个位置换协议侧入口写，必须仍然被拒绝、内容不变
        REQUIRE(map.writeRaw(icp::RegisterArea::Input, 0, 0x0000) == icp::RegError::ReadOnlyArea);
        REQUIRE(map.readRaw(icp::RegisterArea::Input, 0, value) == icp::RegError::Ok);
        REQUIRE(value == 0x00FA);

        REQUIRE(map.writeInputInternal(64, 1) == icp::RegError::OutOfBounds);
    }
}

TEST_CASE("RegisterMap: 偏移越界被拒绝", "[register][p1]")
{
    icp::RegisterMap map;

    SECTION("单个寄存器越界")
    {
        std::uint16_t value = 0;
        REQUIRE(map.readRaw(icp::RegisterArea::Holding, 64, value) == icp::RegError::OutOfBounds);
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 64, 1) == icp::RegError::OutOfBounds);

        icp::WriteResult result;
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 64, 25.0, 10.0, -40.0, 125.0, result) ==
                icp::RegError::OutOfBounds);
    }

    SECTION("批量读越界时一个字节都不写出")
    {
        std::uint16_t buffer[4] = {0xAAAA, 0xAAAA, 0xAAAA, 0xAAAA};
        REQUIRE(map.readRawBlock(icp::RegisterArea::Holding, 62, 3, buffer) ==
                icp::RegError::OutOfBounds);
        REQUIRE(buffer[0] == 0xAAAA);
        REQUIRE(buffer[1] == 0xAAAA);
        REQUIRE(buffer[2] == 0xAAAA);
    }

    SECTION("count 为 0 或空指针视为非法入参")
    {
        std::uint16_t buffer[1] = {0};
        REQUIRE(map.readRawBlock(icp::RegisterArea::Holding, 0, 0, buffer) ==
                icp::RegError::InvalidArgument);
        REQUIRE(map.readRawBlock(icp::RegisterArea::Holding, 0, 1, nullptr) ==
                icp::RegError::InvalidArgument);
    }
}

TEST_CASE("RegisterMap: 批量读在单次加锁内完成", "[register][p1]")
{
    icp::RegisterMap map;
    REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 0, 0x00FA) == icp::RegError::Ok);
    REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 1, 0x0320) == icp::RegError::Ok);
    REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 2, 0xFFF6) == icp::RegError::Ok);

    std::uint16_t buffer[3] = {0, 0, 0};
    REQUIRE(map.readRawBlock(icp::RegisterArea::Holding, 0, 3, buffer) == icp::RegError::Ok);
    REQUIRE(buffer[0] == 0x00FA);
    REQUIRE(buffer[1] == 0x0320);
    REQUIRE(buffer[2] == 0xFFF6);
}

TEST_CASE("RegisterMap: int16 正数编码", "[register][p1]")
{
    icp::RegisterMap map;
    icp::WriteResult result;

    // 温度量程 -40.0 ~ 125.0，缩放 10：25.0℃ → 250 → 0x00FA
    REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, 25.0, 10.0, -40.0, 125.0, result) ==
            icp::RegError::Ok);
    REQUIRE(result.raw == 0x00FA);
    REQUIRE_FALSE(result.clamped);
    REQUIRE(result.applied == Catch::Approx(25.0));

    double readBack = 0.0;
    REQUIRE(map.readInt16(icp::RegisterArea::Holding, 0, 10.0, readBack) == icp::RegError::Ok);
    REQUIRE(readBack == Catch::Approx(25.0));
}

TEST_CASE("RegisterMap: int16 负数二进制补码", "[register][p1]")
{
    icp::RegisterMap map;
    icp::WriteResult result;

    // 设计基线 §2.2 的样例值：-25.3℃ → raw = -253 → 0xFF03
    REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, -25.3, 10.0, -40.0, 125.0, result) ==
            icp::RegError::Ok);
    REQUIRE(result.raw == 0xFF03);
    REQUIRE_FALSE(result.clamped);
    REQUIRE(result.applied == Catch::Approx(-25.3).margin(1e-9));

    double readBack = 0.0;
    REQUIRE(map.readInt16(icp::RegisterArea::Holding, 0, 10.0, readBack) == icp::RegError::Ok);
    REQUIRE(readBack == Catch::Approx(-25.3).margin(1e-9));

    // 量程下边界：-40.0℃ → raw = -400 → 0xFE70
    REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 1, -40.0, 10.0, -40.0, 125.0, result) ==
            icp::RegError::Ok);
    REQUIRE(result.raw == 0xFE70);
    REQUIRE_FALSE(result.clamped);
}

TEST_CASE("RegisterMap: int16 全范围边界编解码", "[register][p1]")
{
    // 设计基线 v1.1（§2.2 修订）要求：按二进制补码位模式编解码，
    // 不得依赖"超范围 uint16_t → int16_t 强制转换"这一实现定义行为。
    // 本用例把 int16 的极值单独钉死，再做一遍全范围往返扫描。
    icp::RegisterMap map;
    icp::WriteResult result;

    SECTION("编码边界：-32768 → 0x8000 / -1 → 0xFFFF / 32767 → 0x7FFF")
    {
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 10, -32768.0, 1.0, -32768.0, 32767.0, result) ==
                icp::RegError::Ok);
        REQUIRE(result.raw == 0x8000);
        REQUIRE_FALSE(result.clamped);
        REQUIRE(result.applied == Catch::Approx(-32768.0));

        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 11, -1.0, 1.0, -32768.0, 32767.0, result) ==
                icp::RegError::Ok);
        REQUIRE(result.raw == 0xFFFF);
        REQUIRE_FALSE(result.clamped);

        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 12, 32767.0, 1.0, -32768.0, 32767.0, result) ==
                icp::RegError::Ok);
        REQUIRE(result.raw == 0x7FFF);
        REQUIRE_FALSE(result.clamped);
        REQUIRE(result.applied == Catch::Approx(32767.0));
    }

    SECTION("解码边界：0x8000 → -32768 / 0xFFFF → -1 / 0x7FFF → 32767")
    {
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 20, static_cast<std::uint16_t>(0x8000u)) ==
                icp::RegError::Ok);
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 21, static_cast<std::uint16_t>(0xFFFFu)) ==
                icp::RegError::Ok);
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 22, static_cast<std::uint16_t>(0x7FFFu)) ==
                icp::RegError::Ok);

        double value = 0.0;
        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 20, 1.0, value) == icp::RegError::Ok);
        REQUIRE(value == Catch::Approx(-32768.0));

        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 21, 1.0, value) == icp::RegError::Ok);
        REQUIRE(value == Catch::Approx(-1.0));

        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 22, 1.0, value) == icp::RegError::Ok);
        REQUIRE(value == Catch::Approx(32767.0));
    }

    SECTION("全范围扫描：-32768..32767 逐个编码再解码，值全部无损")
    {
        // 不做 65536 次断言（会让断言计数失去意义），改为累计失败次数，
        // 失败时由 CAPTURE 给出首个出错的原始值。
        long long firstBadRaw = 0;
        int badCount = 0;

        for (int raw = -32768; raw <= 32767; ++raw)
        {
            const double expected = static_cast<double>(raw);

            if (map.writeInt16(icp::RegisterArea::Holding, 30, expected, 1.0, -32768.0, 32767.0, result) !=
                    icp::RegError::Ok ||
                result.clamped)
            {
                if (badCount == 0)
                {
                    firstBadRaw = raw;
                }
                ++badCount;
                continue;
            }

            double readBack = 0.0;
            if (map.readInt16(icp::RegisterArea::Holding, 30, 1.0, readBack) != icp::RegError::Ok ||
                readBack != expected)
            {
                if (badCount == 0)
                {
                    firstBadRaw = raw;
                }
                ++badCount;
            }
        }

        CAPTURE(badCount, firstBadRaw);
        REQUIRE(badCount == 0);
    }
}

TEST_CASE("RegisterMap: uint16 状态字编码与 clamp", "[register][p1]")
{
    icp::RegisterMap map;
    icp::WriteResult result;

    SECTION("0/1 在范围内原样落盘")
    {
        REQUIRE(map.writeUInt16(icp::RegisterArea::Holding, 3, 1, 0, 1, result) == icp::RegError::Ok);
        REQUIRE(result.raw == 1);
        REQUIRE_FALSE(result.clamped);

        std::uint16_t state = 0xFFFF;
        REQUIRE(map.readUInt16(icp::RegisterArea::Holding, 3, state) == icp::RegError::Ok);
        REQUIRE(state == 1);
    }

    SECTION("超出 0..1 被 clamp 到 1 并标记")
    {
        REQUIRE(map.writeUInt16(icp::RegisterArea::Holding, 3, 7, 0, 1, result) == icp::RegError::Ok);
        REQUIRE(result.raw == 1);
        REQUIRE(result.clamped);
        REQUIRE(result.requested == Catch::Approx(7.0));
        REQUIRE(result.applied == Catch::Approx(1.0));
    }

    SECTION("min > max 视为非法入参")
    {
        REQUIRE(map.writeUInt16(icp::RegisterArea::Holding, 3, 1, 2, 1, result) ==
                icp::RegError::InvalidArgument);
    }
}

TEST_CASE("RegisterMap: 超范围物理值 clamp 且可被识别", "[register][p1]")
{
    icp::RegisterMap map;
    icp::WriteResult result;

    SECTION("温度 200℃ 被压到上限 125.0")
    {
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, 200.0, 10.0, -40.0, 125.0, result) ==
                icp::RegError::Ok);
        REQUIRE(result.clamped);
        REQUIRE(result.raw == 1250);
        REQUIRE(result.applied == Catch::Approx(125.0));
        REQUIRE(result.requested == Catch::Approx(200.0));

        double readBack = 0.0;
        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 0, 10.0, readBack) == icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(125.0));
    }

    SECTION("温度 -100℃ 被压到下限 -40.0，且不发生 int16 溢出")
    {
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, -100.0, 10.0, -40.0, 125.0, result) ==
                icp::RegError::Ok);
        REQUIRE(result.clamped);
        REQUIRE(result.raw == 0xFE70);
        REQUIRE(result.applied == Catch::Approx(-40.0));
    }

    SECTION("压力 1.250 MPa 精确到 0.001")
    {
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, 1.250, 1000.0, 0.0, 10.0, result) ==
                icp::RegError::Ok);
        REQUIRE(result.raw == 1250);
        REQUIRE_FALSE(result.clamped);

        double readBack = 0.0;
        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 0, 1000.0, readBack) == icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(1.250).margin(1e-12));
    }
}

TEST_CASE("RegisterMap: 非法入参被拒绝", "[register][p1]")
{
    icp::RegisterMap map;
    icp::WriteResult result;

    SECTION("scale <= 0")
    {
        double readBack = 0.0;
        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 0, 0.0, readBack) ==
                icp::RegError::InvalidArgument);
        REQUIRE(map.readInt16(icp::RegisterArea::Holding, 0, -10.0, readBack) ==
                icp::RegError::InvalidArgument);

        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, 25.0, -1.0, -40.0, 125.0, result) ==
                icp::RegError::InvalidArgument);
    }

    SECTION("min > max")
    {
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0, 25.0, 10.0, 125.0, -40.0, result) ==
                icp::RegError::InvalidArgument);

        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, 25.0f,
                                 icp::WordOrder::ABCD, 125.0f, -40.0f, result) ==
                icp::RegError::InvalidArgument);
    }

    SECTION("NaN 与 Inf 被拒绝，且不落盘")
    {
        REQUIRE(map.writeInt16(icp::RegisterArea::Holding, 0,
                               std::numeric_limits<double>::quiet_NaN(), 10.0, -40.0, 125.0, result) ==
                icp::RegError::InvalidArgument);

        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset,
                                 std::numeric_limits<float>::infinity(), icp::WordOrder::ABCD, -40.0f,
                                 125.0f, result) == icp::RegError::InvalidArgument);

        std::uint16_t raw = 0xFFFF;
        REQUIRE(map.readRaw(icp::RegisterArea::Holding, 0, raw) == icp::RegError::Ok);
        REQUIRE(raw == 0);
    }
}

TEST_CASE("RegisterMap: float32 ABCD 字序布局", "[register][p1][float]")
{
    icp::RegisterMap map;

    // 先确认样本本身的位模式，避免把测试建立在"记忆中的 IEEE-754 数值"上。
    REQUIRE(floatBits(25.0f) == 0x41C80000u);

    icp::WriteResult result;
    REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, 25.0f,
                             icp::WordOrder::ABCD, -40.0f, 125.0f, result) == icp::RegError::Ok);
    REQUIRE_FALSE(result.clamped);

    const auto holding = map.snapshot(icp::RegisterArea::Holding);
    // ABCD：偏移 4 是高字，偏移 5 是低字
    REQUIRE(holding[kFloatDemoOffset] == 0x41C8);
    REQUIRE(holding[kFloatDemoOffset + 1] == 0x0000);

    float readBack = 0.0f;
    REQUIRE(map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, icp::WordOrder::ABCD,
                            readBack) == icp::RegError::Ok);
    REQUIRE(floatBits(readBack) == 0x41C80000u);
}

TEST_CASE("RegisterMap: float32 CDAB 字序布局", "[register][p1][float]")
{
    icp::RegisterMap map;

    // 用低字非零的样本（1.1f），才能区分"字序搞反"和"两个字恰好都是 0"。
    const float sample = 1.1f;
    const std::uint32_t sampleBits = floatBits(sample);
    REQUIRE(sampleBits == 0x3F8CCCCDu);

    icp::WriteResult result;
    REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, sample,
                             icp::WordOrder::CDAB, -40.0f, 125.0f, result) == icp::RegError::Ok);

    const auto holding = map.snapshot(icp::RegisterArea::Holding);
    // CDAB：偏移 4 是低字，偏移 5 是高字
    REQUIRE(holding[kFloatDemoOffset] == 0xCCCD);
    REQUIRE(holding[kFloatDemoOffset + 1] == 0x3F8C);

    float readBack = 0.0f;
    REQUIRE(map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, icp::WordOrder::CDAB,
                            readBack) == icp::RegError::Ok);
    REQUIRE(floatBits(readBack) == sampleBits);

    // 同一份数据用错误的字序解读，必然不等（证明两种字序确实是两套映射）
    float wrongOrder = 0.0f;
    const auto wrongErr = map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset,
                                          icp::WordOrder::ABCD, wrongOrder);
    if (wrongErr == icp::RegError::Ok)
    {
        REQUIRE_FALSE(floatBits(wrongOrder) == sampleBits);
    }
}

TEST_CASE("RegisterMap: float32 ABCD 1000 组随机往返", "[register][p1][float]")
{
    icp::RegisterMap map;
    std::mt19937 rng(0x5EED1234u);

    const float lowest = std::numeric_limits<float>::lowest();
    const float highest = std::numeric_limits<float>::max();

    std::size_t tested = 0;
    std::size_t attempts = 0;
    while (tested < 1000 && attempts < 5000)
    {
        ++attempts;

        const std::uint32_t bits = static_cast<std::uint32_t>(rng());
        const float value = fromBits(bits);
        // NaN / Inf 按约定被拒绝，不属于"可往返"的取值范围，跳过。
        if (!std::isfinite(value))
        {
            continue;
        }

        icp::WriteResult result;
        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, value,
                                 icp::WordOrder::ABCD, lowest, highest, result) == icp::RegError::Ok);
        REQUIRE_FALSE(result.clamped);

        float readBack = 0.0f;
        REQUIRE(map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, icp::WordOrder::ABCD,
                                readBack) == icp::RegError::Ok);
        REQUIRE(floatBits(readBack) == bits);

        ++tested;
    }

    REQUIRE(tested == 1000);
}

TEST_CASE("RegisterMap: float32 CDAB 1000 组随机往返", "[register][p1][float]")
{
    icp::RegisterMap map;
    std::mt19937 rng(0xCDAB0001u);

    const float lowest = std::numeric_limits<float>::lowest();
    const float highest = std::numeric_limits<float>::max();

    std::size_t tested = 0;
    std::size_t attempts = 0;
    while (tested < 1000 && attempts < 5000)
    {
        ++attempts;

        const std::uint32_t bits = static_cast<std::uint32_t>(rng());
        const float value = fromBits(bits);
        if (!std::isfinite(value))
        {
            continue;
        }

        icp::WriteResult result;
        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, value,
                                 icp::WordOrder::CDAB, lowest, highest, result) == icp::RegError::Ok);

        float readBack = 0.0f;
        REQUIRE(map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, icp::WordOrder::CDAB,
                                readBack) == icp::RegError::Ok);
        REQUIRE(floatBits(readBack) == bits);

        ++tested;
    }

    REQUIRE(tested == 1000);
}

TEST_CASE("RegisterMap: float32 双寄存器边界", "[register][p1][float]")
{
    icp::RegisterMap map;
    icp::WriteResult result;

    SECTION("偏移 63 无法容纳两个寄存器")
    {
        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, 63, 25.0f, icp::WordOrder::ABCD,
                                 -40.0f, 125.0f, result) == icp::RegError::OutOfBounds);

        float readBack = 0.0f;
        REQUIRE(map.readFloat32(icp::RegisterArea::Holding, 63, icp::WordOrder::ABCD, readBack) ==
                icp::RegError::OutOfBounds);
    }

    SECTION("偏移 62 是最后一个可容纳 float32 的位置")
    {
        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, 62, 25.0f, icp::WordOrder::ABCD,
                                 -40.0f, 125.0f, result) == icp::RegError::Ok);

        const auto holding = map.snapshot(icp::RegisterArea::Holding);
        REQUIRE(holding[62] == 0x41C8);
        REQUIRE(holding[63] == 0x0000);
    }

    SECTION("两个寄存器作为一个整体被 clamp")
    {
        REQUIRE(map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, 200.0f,
                                 icp::WordOrder::ABCD, -40.0f, 125.0f, result) == icp::RegError::Ok);
        REQUIRE(result.clamped);

        float readBack = 0.0f;
        REQUIRE(map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset, icp::WordOrder::ABCD,
                                readBack) == icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(125.0f));
    }
}

TEST_CASE("RegisterMap: 显示地址与偏移双向换算", "[register][p1]")
{
    SECTION("偏移 → 显示地址")
    {
        REQUIRE(icp::RegisterMap::displayAddress(icp::RegisterArea::Holding, 0) == 40001);
        REQUIRE(icp::RegisterMap::displayAddress(icp::RegisterArea::Holding, 63) == 40064);
        REQUIRE(icp::RegisterMap::displayAddress(icp::RegisterArea::Input, 0) == 30001);
        REQUIRE(icp::RegisterMap::displayAddress(icp::RegisterArea::Input, 63) == 30064);
        REQUIRE(icp::RegisterMap::displayAddress(icp::RegisterArea::Holding, 64) == -1);
    }

    SECTION("显示地址 → 偏移")
    {
        std::size_t offset = 999;
        REQUIRE(icp::RegisterMap::offsetFromDisplayAddress(icp::RegisterArea::Holding, 40001, offset));
        REQUIRE(offset == 0);
        REQUIRE(icp::RegisterMap::offsetFromDisplayAddress(icp::RegisterArea::Holding, 40064, offset));
        REQUIRE(offset == 63);
        REQUIRE(icp::RegisterMap::offsetFromDisplayAddress(icp::RegisterArea::Input, 30001, offset));
        REQUIRE(offset == 0);
    }

    SECTION("跨区与越界的显示地址被拒绝")
    {
        std::size_t offset = 999;
        // 40000 小于 Holding 基数
        REQUIRE_FALSE(
            icp::RegisterMap::offsetFromDisplayAddress(icp::RegisterArea::Holding, 40000, offset));
        // 40065 超出 Holding 上限
        REQUIRE_FALSE(
            icp::RegisterMap::offsetFromDisplayAddress(icp::RegisterArea::Holding, 40065, offset));
        // 30001 是 Input 地址，不能当成 Holding 解释
        REQUIRE_FALSE(
            icp::RegisterMap::offsetFromDisplayAddress(icp::RegisterArea::Holding, 30001, offset));
        REQUIRE(offset == 999);
    }
}

TEST_CASE("RegisterMap: 快照独立性、reset 与实例隔离", "[register][p1]")
{
    SECTION("快照是副本，不随后续写入变化")
    {
        icp::RegisterMap map;
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 0, 0x00FA) == icp::RegError::Ok);

        const auto snap = map.snapshot(icp::RegisterArea::Holding);
        REQUIRE(snap[0] == 0x00FA);

        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 0, 0x0000) == icp::RegError::Ok);
        REQUIRE(snap[0] == 0x00FA);
    }

    SECTION("reset 清空两个区域")
    {
        icp::RegisterMap map;
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 5, 0xFFFF) == icp::RegError::Ok);
        REQUIRE(map.writeRaw(icp::RegisterArea::Holding, 63, 0x1234) == icp::RegError::Ok);

        map.reset();

        const auto holding = map.snapshot(icp::RegisterArea::Holding);
        const auto input = map.snapshot(icp::RegisterArea::Input);
        for (std::size_t i = 0; i < icp::RegisterMap::kRegisterCount; ++i)
        {
            CHECK(holding[i] == 0);
            CHECK(input[i] == 0);
        }
    }

    SECTION("两个实例的寄存器互不串用")
    {
        icp::RegisterMap first;
        icp::RegisterMap second;

        REQUIRE(first.writeRaw(icp::RegisterArea::Holding, 0, 0x1111) == icp::RegError::Ok);
        REQUIRE(second.writeRaw(icp::RegisterArea::Holding, 0, 0x2222) == icp::RegError::Ok);

        std::uint16_t a = 0;
        std::uint16_t b = 0;
        REQUIRE(first.readRaw(icp::RegisterArea::Holding, 0, a) == icp::RegError::Ok);
        REQUIRE(second.readRaw(icp::RegisterArea::Holding, 0, b) == icp::RegError::Ok);
        REQUIRE(a == 0x1111);
        REQUIRE(b == 0x2222);
    }
}

TEST_CASE("RegisterMap: 并发读写不产生越界值或半更新", "[register][p1][concurrency]")
{
    icp::RegisterMap map;
    std::atomic<bool> failed{false};

    // 写线程：在温度量程内反复写 int16，并反复写 float32 双寄存器。
    std::thread writer(
        [&map, &failed]()
        {
            icp::WriteResult result;
            for (int i = 0; i < 4000; ++i)
            {
                const double value = -40.0 + static_cast<double>(i % 166);  // -40 .. 125
                if (map.writeInt16(icp::RegisterArea::Holding, 0, value, 10.0, -40.0, 125.0, result) !=
                    icp::RegError::Ok)
                {
                    failed.store(true);
                }
            }
            for (int i = 0; i < 2000; ++i)
            {
                if (map.writeFloat32(icp::RegisterArea::Holding, kFloatDemoOffset,
                                     25.0f + static_cast<float>(i % 10), icp::WordOrder::ABCD, -40.0f,
                                     125.0f, result) != icp::RegError::Ok)
                {
                    failed.store(true);
                }
            }
        });

    // 读线程 1：int16 必须始终落在量程内（单个 16 位字不会被撕裂）。
    std::thread readerInt16(
        [&map, &failed]()
        {
            for (int i = 0; i < 4000; ++i)
            {
                double value = 0.0;
                if (map.readInt16(icp::RegisterArea::Holding, 0, 10.0, value) != icp::RegError::Ok)
                {
                    failed.store(true);
                    continue;
                }
                if (value < -40.0 || value > 125.0)
                {
                    failed.store(true);
                }
            }
        });

    // 读线程 2：float32 要么是完整旧值，要么是完整新值，绝不会是拼凑出的位模式。
    std::thread readerFloat32(
        [&map, &failed]()
        {
            for (int i = 0; i < 2000; ++i)
            {
                float value = 0.0f;
                if (map.readFloat32(icp::RegisterArea::Holding, kFloatDemoOffset,
                                    icp::WordOrder::ABCD, value) != icp::RegError::Ok)
                {
                    failed.store(true);
                    continue;
                }
                if (!std::isfinite(value) || value < -40.0f || value > 125.0f)
                {
                    failed.store(true);
                }
            }
        });

    writer.join();
    readerInt16.join();
    readerFloat32.join();

    REQUIRE_FALSE(failed.load());
}
