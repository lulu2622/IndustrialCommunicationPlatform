// =============================================================================
//  test_device_manager.cpp —— P1 第三批：DeviceManager 单元测试
// -----------------------------------------------------------------------------
//  覆盖任务书第六步要求：三台预设设备默认值、UnitID/DeviceID 唯一性、非法
//  UnitID、显式增删、查询与快照，以及 8 线程 × 每线程 10 万次并发读写。
// =============================================================================

#include <catch_amalgamated.hpp>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "device/DeviceManager.h"

namespace
{

std::uint32_t floatBits(float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/// 构造设备时把 UnitID 收敛到 std::uint8_t 类型，
/// 避免 int 字面量直接进 make_shared 模板触发 C4244 窄化警告。
std::shared_ptr<icp::Device> makeDevice(int deviceId,
                                        const std::string& name,
                                        icp::DeviceType type,
                                        std::uint8_t unitId)
{
    return std::make_shared<icp::Device>(deviceId, name, type, unitId);
}

}  // namespace

TEST_CASE("DeviceManager: 空管理器初始状态", "[device-manager][p1]")
{
    icp::DeviceManager manager;

    REQUIRE(manager.getDeviceCount() == 0);
    REQUIRE(manager.getAllDevicesSnapshot().empty());
    REQUIRE(manager.findByUnitId(1) == nullptr);
    REQUIRE(manager.findByDeviceId(1001) == nullptr);
    REQUIRE_FALSE(manager.removeDevice(1));
    REQUIRE_FALSE(manager.removeDeviceByDeviceId(1001));
}

TEST_CASE("DeviceManager: 三种预设设备创建", "[device-manager][p1]")
{
    icp::DeviceManager manager;

    REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::PressureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::HumiditySensor) == icp::AddError::Ok);
    REQUIRE(manager.getDeviceCount() == 3);

    SECTION("UnitID 固定为 1 / 2 / 3")
    {
        REQUIRE(icp::DeviceManager::presetUnitId(icp::DeviceType::TemperatureSensor) == 1);
        REQUIRE(icp::DeviceManager::presetUnitId(icp::DeviceType::PressureSensor) == 2);
        REQUIRE(icp::DeviceManager::presetUnitId(icp::DeviceType::HumiditySensor) == 3);

        const auto temperature = manager.findByUnitId(1);
        const auto pressure = manager.findByUnitId(2);
        const auto humidity = manager.findByUnitId(3);
        REQUIRE(temperature != nullptr);
        REQUIRE(pressure != nullptr);
        REQUIRE(humidity != nullptr);
        REQUIRE(temperature->unitId() == 1);
        REQUIRE(pressure->unitId() == 2);
        REQUIRE(humidity->unitId() == 3);
    }

    SECTION("类型、名称、DeviceID 正确")
    {
        const auto temperature = manager.findByUnitId(1);
        REQUIRE(temperature->type() == icp::DeviceType::TemperatureSensor);
        REQUIRE(temperature->name() == "温度传感器-01");
        REQUIRE(temperature->deviceId() == 1001);

        const auto pressure = manager.findByUnitId(2);
        REQUIRE(pressure->type() == icp::DeviceType::PressureSensor);
        REQUIRE(pressure->name() == "压力传感器-01");
        REQUIRE(pressure->deviceId() == 1002);

        const auto humidity = manager.findByUnitId(3);
        REQUIRE(humidity->type() == icp::DeviceType::HumiditySensor);
        REQUIRE(humidity->name() == "湿度传感器-01");
        REQUIRE(humidity->deviceId() == 1003);

        REQUIRE(manager.findByDeviceId(1001) == temperature);
    }
}

TEST_CASE("DeviceManager: 预设设备默认寄存器值", "[device-manager][p1]")
{
    icp::DeviceManager manager;

    SECTION("温度传感器：25.0℃ / 80.0 / -10.0 / 运行 / float32 25.0")
    {
        REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);
        const auto device = manager.findByUnitId(1);
        const auto holding = device->registers().snapshot(icp::RegisterArea::Holding);
        const auto input = device->registers().snapshot(icp::RegisterArea::Input);

        REQUIRE(holding[0] == 0x00FA);  // 250 → 25.0℃，缩放 10
        REQUIRE(holding[1] == 0x0320);  // 800 → 80.0
        REQUIRE(holding[2] == 0xFF9C);  // -100 → -10.0（补码）
        REQUIRE(holding[3] == 1);       // 运行状态
        REQUIRE(holding[4] == 0x41C8);  // float32 25.0f 高字（ABCD）
        REQUIRE(holding[5] == 0x0000);  // 低字
        REQUIRE(input[0] == 0x00FA);    // 采值镜像与当前值位模式一致

        // 独立验证 float32 整体解码，而不是只看两个字
        float readBack = 0.0f;
        REQUIRE(device->registers().readFloat32(icp::RegisterArea::Holding, 4, icp::WordOrder::ABCD,
                                                readBack) == icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(25.0f));
        REQUIRE(floatBits(readBack) == 0x41C80000u);
    }

    SECTION("压力传感器：1.250MPa / 8.000 / 0.000 / 运行 / float32 1.25")
    {
        REQUIRE(manager.addPresetDevice(icp::DeviceType::PressureSensor) == icp::AddError::Ok);
        const auto device = manager.findByUnitId(2);
        const auto holding = device->registers().snapshot(icp::RegisterArea::Holding);
        const auto input = device->registers().snapshot(icp::RegisterArea::Input);

        REQUIRE(holding[0] == 0x04E2);  // 1250 → 1.250MPa，缩放 1000
        REQUIRE(holding[1] == 0x1F40);  // 8000 → 8.000
        REQUIRE(holding[2] == 0x0000);  // 0 → 0.000
        REQUIRE(holding[3] == 1);
        REQUIRE(holding[4] == 0x3FA0);  // float32 1.25f 高字
        REQUIRE(holding[5] == 0x0000);
        REQUIRE(input[0] == 0x04E2);

        double readBack = 0.0;
        REQUIRE(device->registers().readInt16(icp::RegisterArea::Holding, 0, 1000.0, readBack) ==
                icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(1.250).margin(1e-12));
    }

    SECTION("湿度传感器：60.0%RH / 90.0 / 30.0 / 运行 / float32 60.0")
    {
        REQUIRE(manager.addPresetDevice(icp::DeviceType::HumiditySensor) == icp::AddError::Ok);
        const auto device = manager.findByUnitId(3);
        const auto holding = device->registers().snapshot(icp::RegisterArea::Holding);
        const auto input = device->registers().snapshot(icp::RegisterArea::Input);

        REQUIRE(holding[0] == 0x0258);  // 600 → 60.0%RH，缩放 10
        REQUIRE(holding[1] == 0x0384);  // 900 → 90.0
        REQUIRE(holding[2] == 0x012C);  // 300 → 30.0
        REQUIRE(holding[3] == 1);
        REQUIRE(holding[4] == 0x4270);  // float32 60.0f 高字
        REQUIRE(holding[5] == 0x0000);
        REQUIRE(input[0] == 0x0258);

        float readBack = 0.0f;
        REQUIRE(device->registers().readFloat32(icp::RegisterArea::Holding, 4, icp::WordOrder::ABCD,
                                                readBack) == icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(60.0f));
    }
}

TEST_CASE("DeviceManager: UnitID 唯一性", "[device-manager][p1]")
{
    icp::DeviceManager manager;

    SECTION("同类型预设重复创建被拒绝")
    {
        REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);
        REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) ==
                icp::AddError::DuplicateUnitId);
        REQUIRE(manager.getDeviceCount() == 1);
    }

    SECTION("显式添加重复 UnitID 被拒绝，且设备不被接管")
    {
        const auto first =
            makeDevice(200, "first", icp::DeviceType::TemperatureSensor, 10);
        REQUIRE(manager.addDevice(first) == icp::AddError::Ok);

        const auto second =
            makeDevice(201, "second", icp::DeviceType::PressureSensor, 10);
        REQUIRE(manager.addDevice(second) == icp::AddError::DuplicateUnitId);
        // 失败时所有权仍归调用方：指针有效，且管理器里没有它
        REQUIRE(second != nullptr);
        REQUIRE(manager.getDeviceCount() == 1);
        REQUIRE(manager.findByDeviceId(201) == nullptr);
    }
}

TEST_CASE("DeviceManager: DeviceID 唯一性", "[device-manager][p1]")
{
    icp::DeviceManager manager;

    const auto first =
        makeDevice(300, "first", icp::DeviceType::TemperatureSensor, 11);
    REQUIRE(manager.addDevice(first) == icp::AddError::Ok);

    const auto second =
        makeDevice(300, "second", icp::DeviceType::PressureSensor, 12);
    REQUIRE(manager.addDevice(second) == icp::AddError::DuplicateDeviceId);
    REQUIRE(manager.getDeviceCount() == 1);
}

TEST_CASE("DeviceManager: 1..3 保留给预设设备", "[device-manager][p1]")
{
    icp::DeviceManager manager;

    const auto reserved =
        makeDevice(400, "reserved", icp::DeviceType::TemperatureSensor, 1);
    REQUIRE(manager.addDevice(reserved) == icp::AddError::UnitIdReserved);
    // 未被接管，调用方仍持有
    REQUIRE(reserved != nullptr);

    // 空指针单独判错
    REQUIRE(manager.addDevice(nullptr) == icp::AddError::NullDevice);

    // 边界：UnitID = 4 是显式添加的起始值
    const auto boundary =
        makeDevice(401, "boundary", icp::DeviceType::HumiditySensor, 4);
    REQUIRE(manager.addDevice(boundary) == icp::AddError::Ok);
    REQUIRE(manager.getDeviceCount() == 1);
}

TEST_CASE("DeviceManager: 显式添加与删除设备", "[device-manager][p1]")
{
    icp::DeviceManager manager;
    const auto device =
        makeDevice(500, "custom", icp::DeviceType::PressureSensor, 20);

    REQUIRE(manager.addDevice(device) == icp::AddError::Ok);
    REQUIRE(manager.getDeviceCount() == 1);
    REQUIRE(manager.findByUnitId(20) == device);

    SECTION("按 UnitID 删除")
    {
        REQUIRE(manager.removeDevice(20));
        REQUIRE(manager.getDeviceCount() == 0);
        REQUIRE(manager.findByUnitId(20) == nullptr);
        REQUIRE_FALSE(manager.removeDevice(20));  // 再删一次返回 false
    }

    SECTION("按 DeviceID 删除")
    {
        REQUIRE(manager.removeDeviceByDeviceId(500));
        REQUIRE(manager.getDeviceCount() == 0);
        REQUIRE(manager.findByDeviceId(500) == nullptr);
        REQUIRE_FALSE(manager.removeDeviceByDeviceId(500));
    }

    SECTION("删除不存在的设备返回 false")
    {
        REQUIRE_FALSE(manager.removeDevice(99));
        REQUIRE_FALSE(manager.removeDeviceByDeviceId(999));
        REQUIRE(manager.getDeviceCount() == 1);
    }
}

TEST_CASE("DeviceManager: 查询与快照", "[device-manager][p1]")
{
    icp::DeviceManager manager;
    REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::PressureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::HumiditySensor) == icp::AddError::Ok);

    SECTION("快照按 DeviceID 升序且内容正确")
    {
        const auto snapshot = manager.getAllDevicesSnapshot();
        REQUIRE(snapshot.size() == 3);
        REQUIRE(snapshot[0].deviceId == 1001);
        REQUIRE(snapshot[1].deviceId == 1002);
        REQUIRE(snapshot[2].deviceId == 1003);
        REQUIRE(snapshot[0].type == icp::DeviceType::TemperatureSensor);
        REQUIRE(snapshot[0].unitId == 1);
        REQUIRE(snapshot[0].name == "温度传感器-01");
        REQUIRE(snapshot[0].enabled);
    }

    SECTION("快照是值副本，不随后续变更而变")
    {
        const auto before = manager.getAllDevicesSnapshot();
        const auto device = manager.findByUnitId(1);
        device->setEnabled(false);

        const auto after = manager.getAllDevicesSnapshot();
        REQUIRE(before[0].enabled);
        REQUIRE_FALSE(after[0].enabled);
    }

    SECTION("按 UnitID / DeviceID 查询结果一致")
    {
        const auto byUnit = manager.findByUnitId(2);
        const auto byId = manager.findByDeviceId(1002);
        REQUIRE(byUnit != nullptr);
        REQUIRE(byUnit == byId);
        REQUIRE(byUnit->type() == icp::DeviceType::PressureSensor);
    }
}

TEST_CASE("DeviceManager: 删除后已持有的 shared_ptr 仍然有效", "[device-manager][p1]")
{
    icp::DeviceManager manager;
    REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);

    auto held = manager.findByUnitId(1);
    REQUIRE(held != nullptr);

    REQUIRE(manager.removeDevice(1));
    REQUIRE(manager.getDeviceCount() == 0);
    REQUIRE(manager.findByUnitId(1) == nullptr);

    // 对象未析构：仍可通过原有 shared_ptr 访问，读数与删除前一致
    REQUIRE(held->unitId() == 1);
    double value = 0.0;
    REQUIRE(held->registers().readInt16(icp::RegisterArea::Holding, 0, 10.0, value) ==
            icp::RegError::Ok);
    REQUIRE(value == Catch::Approx(25.0));
    REQUIRE(held.use_count() == 1);

    held.reset();
    REQUIRE(manager.getDeviceCount() == 0);
}

TEST_CASE("DeviceManager: 预设设备寄存器可经 RegisterMap 正常读写", "[device-manager][p1]")
{
    icp::DeviceManager manager;
    REQUIRE(manager.addPresetDevice(icp::DeviceType::HumiditySensor) == icp::AddError::Ok);

    const auto device = manager.findByUnitId(3);
    icp::WriteResult result;

    SECTION("写当前湿度后能读回同一物理值")
    {
        REQUIRE(device->registers().writeInt16(icp::RegisterArea::Holding, 0, 65.5, 10.0, 0.0, 100.0,
                                               result) == icp::RegError::Ok);
        REQUIRE(result.raw == 0x028F);  // 655

        double readBack = 0.0;
        REQUIRE(device->registers().readInt16(icp::RegisterArea::Holding, 0, 10.0, readBack) ==
                icp::RegError::Ok);
        REQUIRE(readBack == Catch::Approx(65.5).margin(1e-9));
    }

    SECTION("超量程写入被 clamp 并标记")
    {
        REQUIRE(device->registers().writeInt16(icp::RegisterArea::Holding, 0, 150.0, 10.0, 0.0, 100.0,
                                               result) == icp::RegError::Ok);
        REQUIRE(result.clamped);
        REQUIRE(result.applied == Catch::Approx(100.0));
    }

    SECTION("Input 区仍然拒绝协议侧写入")
    {
        REQUIRE(device->registers().writeRaw(icp::RegisterArea::Input, 0, 0xFFFF) ==
                icp::RegError::ReadOnlyArea);
    }
}

TEST_CASE("DeviceManager: 8 线程 × 10 万次并发读写", "[device-manager][p1][concurrency]")
{
    icp::DeviceManager manager;
    REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::PressureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::HumiditySensor) == icp::AddError::Ok);

    constexpr int kThreadCount = 8;
    constexpr int kIterations = 100000;

    std::atomic<bool> failed{false};
    std::vector<std::thread> workers;
    workers.reserve(kThreadCount);

    for (int t = 0; t < kThreadCount; ++t)
    {
        workers.emplace_back(
            [&manager, &failed, t]()
            {
                for (int i = 0; i < kIterations; ++i)
                {
                    const std::uint8_t unitId = static_cast<std::uint8_t>(1 + (t + i) % 3);
                    const auto device = manager.findByUnitId(unitId);
                    if (device == nullptr)
                    {
                        failed.store(true);
                        return;
                    }

                    // 按设备类型选正确的缩放与量程，否则压力/湿度会被误判超界
                    double scale = 10.0;
                    double low = -40.0;
                    double high = 125.0;
                    if (unitId == 2)
                    {
                        scale = 1000.0;
                        low = 0.0;
                        high = 10.0;
                    }
                    else if (unitId == 3)
                    {
                        scale = 10.0;
                        low = 0.0;
                        high = 100.0;
                    }

                    if ((i % 2) == 0)
                    {
                        const int steps = static_cast<int>(high - low) + 1;
                        const double value = low + static_cast<double>((t * 97 + i) % steps);
                        icp::WriteResult result;
                        if (device->registers().writeInt16(icp::RegisterArea::Holding, 0, value, scale,
                                                           low, high,
                                                           result) != icp::RegError::Ok)
                        {
                            failed.store(true);
                        }
                    }
                    else
                    {
                        double value = 0.0;
                        if (device->registers().readInt16(icp::RegisterArea::Holding, 0, scale,
                                                           value) != icp::RegError::Ok)
                        {
                            failed.store(true);
                            continue;
                        }
                        if (value < low - 1e-9 || value > high + 1e-9)
                        {
                            failed.store(true);
                        }
                    }
                }
            });
    }

    for (auto& worker : workers)
    {
        worker.join();
    }

    REQUIRE_FALSE(failed.load());
    REQUIRE(manager.getDeviceCount() == 3);
}
