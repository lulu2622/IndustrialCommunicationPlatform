// =============================================================================
//  test_device.cpp —— P1 第二批：Device 单元测试
// -----------------------------------------------------------------------------
//  覆盖任务书第四步要求的 5 类场景：三种设备创建、属性读取、UnitID 保存、
//  启用/停用、非法参数拒绝；并补充寄存器归属隔离与不可拷贝性断言。
// =========================================================================

#include <catch_amalgamated.hpp>

#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <type_traits>

#include "device/Device.h"

TEST_CASE("Device: 三种设备创建成功且属性正确", "[device][p1]")
{
    SECTION("温度传感器")
    {
        const icp::Device device(1001, "温度传感器-01", icp::DeviceType::TemperatureSensor, 1);
        REQUIRE(device.deviceId() == 1001);
        REQUIRE(device.name() == "温度传感器-01");
        REQUIRE(device.type() == icp::DeviceType::TemperatureSensor);
        REQUIRE(device.unitId() == 1);
    }

    SECTION("压力传感器")
    {
        const icp::Device device(1002, "压力传感器-01", icp::DeviceType::PressureSensor, 2);
        REQUIRE(device.deviceId() == 1002);
        REQUIRE(device.name() == "压力传感器-01");
        REQUIRE(device.type() == icp::DeviceType::PressureSensor);
        REQUIRE(device.unitId() == 2);
    }

    SECTION("湿度传感器")
    {
        const icp::Device device(1003, "湿度传感器-01", icp::DeviceType::HumiditySensor, 3);
        REQUIRE(device.deviceId() == 1003);
        REQUIRE(device.name() == "湿度传感器-01");
        REQUIRE(device.type() == icp::DeviceType::HumiditySensor);
        REQUIRE(device.unitId() == 3);
    }
}

TEST_CASE("Device: 类型可读名称", "[device][p1]")
{
    REQUIRE(std::string(icp::toString(icp::DeviceType::TemperatureSensor)) == "TemperatureSensor");
    REQUIRE(std::string(icp::toString(icp::DeviceType::PressureSensor)) == "PressureSensor");
    REQUIRE(std::string(icp::toString(icp::DeviceType::HumiditySensor)) == "HumiditySensor");
}

TEST_CASE("Device: UnitID 范围校验", "[device][p1]")
{
    SECTION("边界值 1 与 247 可用")
    {
        const icp::Device low(1, "low", icp::DeviceType::TemperatureSensor, 1);
        const icp::Device high(2, "high", icp::DeviceType::PressureSensor, 247);
        REQUIRE(low.unitId() == 1);
        REQUIRE(high.unitId() == 247);
    }

    SECTION("0 与 248 被拒绝")
    {
        REQUIRE_THROWS_AS(icp::Device(1, "zero", icp::DeviceType::TemperatureSensor,
                                      static_cast<std::uint8_t>(0)),
                          std::invalid_argument);
        REQUIRE_THROWS_AS(icp::Device(1, "over", icp::DeviceType::TemperatureSensor,
                                      static_cast<std::uint8_t>(248)),
                          std::invalid_argument);
    }

    SECTION("静态预校验与构造校验结论一致")
    {
        REQUIRE(icp::Device::isValidUnitId(1));
        REQUIRE(icp::Device::isValidUnitId(247));
        REQUIRE_FALSE(icp::Device::isValidUnitId(0));
        REQUIRE_FALSE(icp::Device::isValidUnitId(248));
    }
}

TEST_CASE("Device: deviceId 与名称校验", "[device][p1]")
{
    SECTION("deviceId 必须为正")
    {
        REQUIRE_THROWS_AS(icp::Device(0, "zero", icp::DeviceType::TemperatureSensor, 1),
                          std::invalid_argument);
        REQUIRE_THROWS_AS(icp::Device(-1, "negative", icp::DeviceType::TemperatureSensor, 1),
                          std::invalid_argument);
        REQUIRE(icp::Device::isValidDeviceId(1));
        REQUIRE_FALSE(icp::Device::isValidDeviceId(0));
        REQUIRE_FALSE(icp::Device::isValidDeviceId(-5));
    }

    SECTION("空名称被拒绝，单字符名称可用")
    {
        REQUIRE_THROWS_AS(icp::Device(1, "", icp::DeviceType::TemperatureSensor, 1),
                          std::invalid_argument);

        const icp::Device tiny(1, "T", icp::DeviceType::TemperatureSensor, 1);
        REQUIRE(tiny.name() == "T");
    }
}

TEST_CASE("Device: 启用与停用", "[device][p1]")
{
    icp::Device device(7, "switch", icp::DeviceType::HumiditySensor, 3);

    SECTION("默认启用")
    {
        REQUIRE(device.isEnabled());
    }

    SECTION("可以停用再启用")
    {
        device.setEnabled(false);
        REQUIRE_FALSE(device.isEnabled());

        device.setEnabled(true);
        REQUIRE(device.isEnabled());
    }

    SECTION("重复设置同一状态是幂等的")
    {
        device.setEnabled(true);
        device.setEnabled(true);
        REQUIRE(device.isEnabled());

        device.setEnabled(false);
        device.setEnabled(false);
        REQUIRE_FALSE(device.isEnabled());
    }
}

TEST_CASE("Device: 每台设备拥有独立寄存器空间", "[device][p1]")
{
    icp::Device first(1, "first", icp::DeviceType::TemperatureSensor, 1);
    icp::Device second(2, "second", icp::DeviceType::PressureSensor, 2);

    SECTION("构造后寄存器全零")
    {
        const auto snapshot = first.registers().snapshot(icp::RegisterArea::Holding);
        for (std::size_t i = 0; i < icp::RegisterMap::kRegisterCount; ++i)
        {
            REQUIRE(snapshot[i] == 0);
        }
    }

    SECTION("写入一台设备不影响另一台")
    {
        icp::WriteResult result;
        REQUIRE(first.registers().writeInt16(icp::RegisterArea::Holding, 0, 25.0, 10.0, -40.0, 125.0,
                                             result) == icp::RegError::Ok);
        REQUIRE(result.raw == 0x00FA);

        std::uint16_t other = 0xFFFF;
        REQUIRE(second.registers().readRaw(icp::RegisterArea::Holding, 0, other) ==
                icp::RegError::Ok);
        REQUIRE(other == 0);
    }

    SECTION("通过 const 引用也能读，但不能写")
    {
        const icp::Device& readonly = first;
        std::uint16_t value = 0;
        REQUIRE(readonly.registers().readRaw(icp::RegisterArea::Holding, 0, value) ==
                icp::RegError::Ok);
        REQUIRE(value == 0);
    }
}

TEST_CASE("Device: 不可拷贝也不可移动", "[device][p1]")
{
    // 这不是"风格偏好"：Device 内含 std::atomic 与 RegisterMap（后者含 std::mutex），
    // 拷贝语义上不可能正确。锁定这一点，防止以后有人为了"方便"给它加拷贝构造，
    // 从而把同一份寄存器表复制成两份、或把 mutex 状态复制出去。
    STATIC_REQUIRE_FALSE(std::is_copy_constructible<icp::Device>::value);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable<icp::Device>::value);
    STATIC_REQUIRE_FALSE(std::is_move_constructible<icp::Device>::value);
    STATIC_REQUIRE_FALSE(std::is_move_assignable<icp::Device>::value);
}

TEST_CASE("Device: 多线程访问同一设备不产生错误", "[device][p1][concurrency]")
{
    icp::Device device(1, "concurrent", icp::DeviceType::TemperatureSensor, 1);
    std::atomic<bool> failed{false};

    // 写线程：在量程内反复写偏移 0。
    std::thread writer(
        [&device, &failed]()
        {
            icp::WriteResult result;
            for (int i = 0; i < 2000; ++i)
            {
                const double value = -40.0 + static_cast<double>(i % 166);
                if (device.registers().writeInt16(icp::RegisterArea::Holding, 0, value, 10.0, -40.0,
                                                  125.0, result) != icp::RegError::Ok)
                {
                    failed.store(true);
                }
            }
        });

    // 写线程 2：并发写另一个偏移，验证不同寄存器的写入互不覆盖。
    std::thread writer2(
        [&device, &failed]()
        {
            icp::WriteResult result;
            for (int i = 0; i < 2000; ++i)
            {
                if (device.registers().writeUInt16(icp::RegisterArea::Holding, 3,
                                                   static_cast<std::uint16_t>(i % 2), 0, 1,
                                                   result) != icp::RegError::Ok)
                {
                    failed.store(true);
                }
            }
        });

    // 读线程：读到的值必须始终落在量程内。
    std::thread reader(
        [&device, &failed]()
        {
            for (int i = 0; i < 2000; ++i)
            {
                double value = 0.0;
                if (device.registers().readInt16(icp::RegisterArea::Holding, 0, 10.0, value) !=
                    icp::RegError::Ok)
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

    writer.join();
    writer2.join();
    reader.join();

    REQUIRE_FALSE(failed.load());

    std::uint16_t state = 0xFFFF;
    REQUIRE(device.registers().readRaw(icp::RegisterArea::Holding, 3, state) == icp::RegError::Ok);
    REQUIRE(state <= 1);
}
