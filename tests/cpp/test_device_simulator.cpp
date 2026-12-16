// =============================================================================
//  test_device_simulator.cpp —— P1 第四批：DeviceSimulator 单元测试
// -----------------------------------------------------------------------------
//  覆盖任务书第七步要求：启动、数据更新、范围约束、Input 镜像一致、停止后
//  线程退出、重复停止安全、重复启停不泄漏；并补充"重复 start 不建第二个线程"
//  "stop 不被完整周期阻塞""停用设备不更新""空设备表不崩溃"。
// =============================================================================

#include <catch_amalgamated.hpp>

#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <thread>

#include "device/DeviceSimulator.h"

namespace
{

constexpr double kTemperatureScale = 10.0;
constexpr double kPressureScale = 1000.0;
constexpr double kHumidityScale = 10.0;

void sleepMilliseconds(int milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

/// 读某设备 Holding 偏移 0 的物理值。
/// 设备不存在时返回 NaN，便于断言失败时一眼看出是"设备没了"而不是"值为 0"。
double readValue(icp::DeviceManager& manager, std::uint8_t unitId, double scale)
{
    const auto device = manager.findByUnitId(unitId);
    if (device == nullptr)
    {
        return std::numeric_limits<double>::quiet_NaN();
    }

    double value = 0.0;
    if (device->registers().readInt16(icp::RegisterArea::Holding, 0, scale, value) !=
        icp::RegError::Ok)
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return value;
}

/// Holding 偏移 0 与 Input 偏移 0 的原始字是否完全一致。
/// 必须用 readRawPair 成对读：分两次 readRaw 之间可能夹入一次模拟器写入，
/// 那样读到的组合本身就不代表"某个瞬间的真实状态"，测不出真问题。
bool mirrorConsistent(icp::DeviceManager& manager, std::uint8_t unitId)
{
    const auto device = manager.findByUnitId(unitId);
    if (device == nullptr)
    {
        return false;
    }

    std::uint16_t holding = 0;
    std::uint16_t input = 0;
    if (device->registers().readRawPair(0, 0, holding, input) != icp::RegError::Ok)
    {
        return false;
    }
    return holding == input;
}

void addThreePresets(icp::DeviceManager& manager)
{
    REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::PressureSensor) == icp::AddError::Ok);
    REQUIRE(manager.addPresetDevice(icp::DeviceType::HumiditySensor) == icp::AddError::Ok);
}

}  // namespace

TEST_CASE("DeviceSimulator: 构造参数校验", "[simulator][p1]")
{
    icp::DeviceManager manager;

    SECTION("刷新间隔必须为正")
    {
        REQUIRE_THROWS_AS(icp::DeviceSimulator(manager, std::chrono::milliseconds(0)),
                          std::invalid_argument);
        REQUIRE_THROWS_AS(icp::DeviceSimulator(manager, std::chrono::milliseconds(-5)),
                          std::invalid_argument);
    }

    SECTION("步长必须大于 0")
    {
        REQUIRE_THROWS_AS(icp::DeviceSimulator(manager, std::chrono::milliseconds(20), 0.0, 0.02, 1.0),
                          std::invalid_argument);
        REQUIRE_THROWS_AS(icp::DeviceSimulator(manager, std::chrono::milliseconds(20), 0.5, -0.02, 1.0),
                          std::invalid_argument);
    }

    SECTION("步长不得超过量程半宽")
    {
        // 温度量程 -40..125，半宽 82.5；压力 0..10，半宽 5
        REQUIRE_THROWS_AS(
            icp::DeviceSimulator(manager, std::chrono::milliseconds(20), 100.0, 0.02, 1.0),
            std::invalid_argument);
        REQUIRE_THROWS_AS(
            icp::DeviceSimulator(manager, std::chrono::milliseconds(20), 0.5, 6.0, 1.0),
            std::invalid_argument);
    }
}

TEST_CASE("DeviceSimulator: 默认参数与初始状态", "[simulator][p1]")
{
    icp::DeviceManager manager;
    const icp::DeviceSimulator simulator(manager);

    REQUIRE(simulator.interval().count() == 500);
    REQUIRE(icp::DeviceSimulator::kDefaultInterval.count() == 500);
    REQUIRE_FALSE(simulator.isRunning());
}

TEST_CASE("DeviceSimulator: 运行时数据变化、范围约束与镜像一致", "[simulator][p1]")
{
    icp::DeviceManager manager;
    addThreePresets(manager);

    icp::DeviceSimulator simulator(manager, std::chrono::milliseconds(20));
    simulator.start();
    REQUIRE(simulator.isRunning());

    bool rangeOk = true;
    bool mirrorOk = true;
    bool temperatureChanged = false;

    const double initialTemperature = readValue(manager, 1, kTemperatureScale);

    for (int i = 0; i < 15; ++i)
    {
        sleepMilliseconds(20);

        const double temperature = readValue(manager, 1, kTemperatureScale);
        const double pressure = readValue(manager, 2, kPressureScale);
        const double humidity = readValue(manager, 3, kHumidityScale);

        if (!(temperature >= -40.0 && temperature <= 125.0))
        {
            rangeOk = false;
        }
        if (!(pressure >= 0.0 && pressure <= 10.0))
        {
            rangeOk = false;
        }
        if (!(humidity >= 0.0 && humidity <= 100.0))
        {
            rangeOk = false;
        }

        if (!mirrorConsistent(manager, 1) || !mirrorConsistent(manager, 2) ||
            !mirrorConsistent(manager, 3))
        {
            mirrorOk = false;
        }

        if (temperature != initialTemperature)
        {
            temperatureChanged = true;
        }
    }

    simulator.stop();

    REQUIRE(rangeOk);
    REQUIRE(mirrorOk);
    REQUIRE(temperatureChanged);
}

TEST_CASE("DeviceSimulator: 重复 start、重复 stop、停止后重启", "[simulator][p1]")
{
    icp::DeviceManager manager;
    addThreePresets(manager);

    icp::DeviceSimulator simulator(manager, std::chrono::milliseconds(20));

    SECTION("重复 start 不会创建第二个线程")
    {
        simulator.start();
        simulator.start();
        REQUIRE(simulator.isRunning());

        // 只 stop 一次就应完全停下；若有第二个线程在跑，isRunning 仍为 true
        simulator.stop();
        REQUIRE_FALSE(simulator.isRunning());
        REQUIRE_FALSE(simulator.isRunning());
    }

    SECTION("重复 stop 是空操作")
    {
        simulator.start();
        simulator.stop();
        simulator.stop();
        simulator.stop();
        REQUIRE_FALSE(simulator.isRunning());
    }

    SECTION("停止后可以重新启动，并且数据继续变化")
    {
        simulator.start();
        sleepMilliseconds(60);
        simulator.stop();
        REQUIRE_FALSE(simulator.isRunning());

        const double afterFirstRun = readValue(manager, 1, kTemperatureScale);

        simulator.start();
        REQUIRE(simulator.isRunning());

        // 不能只比"重启后某一个点"是否等于"重启前那一个点"：
        // 随机游走几轮后回到原值是正常事件，会让断言随机失败。
        // 这里改成连续采样，只要出现过一次不同值就说明线程确实在刷新。
        bool changedAfterRestart = false;
        for (int i = 0; i < 10; ++i)
        {
            sleepMilliseconds(20);
            if (readValue(manager, 1, kTemperatureScale) != afterFirstRun)
            {
                changedAfterRestart = true;
            }
        }

        simulator.stop();
        REQUIRE(changedAfterRestart);
    }

    SECTION("从未 start 时 stop 也是安全的")
    {
        simulator.stop();
        REQUIRE_FALSE(simulator.isRunning());
    }
}

TEST_CASE("DeviceSimulator: stop 不被完整刷新周期阻塞", "[simulator][p1]")
{
    icp::DeviceManager manager;
    addThreePresets(manager);

    // 使用默认 500ms 周期：若 stop 依赖周期结束，这里会等接近 500ms
    icp::DeviceSimulator simulator(manager);
    simulator.start();
    sleepMilliseconds(10);

    const auto begin = std::chrono::steady_clock::now();
    simulator.stop();
    const auto elapsed = std::chrono::steady_clock::now() - begin;

    const auto elapsedMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
    REQUIRE(elapsedMilliseconds.count() < 200);
}

TEST_CASE("DeviceSimulator: 停用设备不产生数据变化", "[simulator][p1]")
{
    icp::DeviceManager manager;
    REQUIRE(manager.addPresetDevice(icp::DeviceType::TemperatureSensor) == icp::AddError::Ok);

    const auto device = manager.findByUnitId(1);
    REQUIRE(device != nullptr);
    device->setEnabled(false);

    const double before = readValue(manager, 1, kTemperatureScale);
    REQUIRE(before == Catch::Approx(25.0));

    icp::DeviceSimulator simulator(manager, std::chrono::milliseconds(20));
    simulator.start();
    sleepMilliseconds(100);
    simulator.stop();

    const double after = readValue(manager, 1, kTemperatureScale);
    REQUIRE(after == Catch::Approx(before).margin(0.0));
}

TEST_CASE("DeviceSimulator: 设备表为空时运行不崩溃", "[simulator][p1]")
{
    icp::DeviceManager manager;
    icp::DeviceSimulator simulator(manager, std::chrono::milliseconds(20));

    simulator.start();
    REQUIRE(simulator.isRunning());

    sleepMilliseconds(50);

    simulator.stop();
    REQUIRE_FALSE(simulator.isRunning());
    REQUIRE(manager.getDeviceCount() == 0);
}

TEST_CASE("DeviceSimulator: 析构函数会停止仍在运行的线程", "[simulator][p1]")
{
    icp::DeviceManager manager;
    addThreePresets(manager);

    {
        icp::DeviceSimulator simulator(manager, std::chrono::milliseconds(20));
        simulator.start();
        sleepMilliseconds(50);
        // 故意不调用 stop，让析构函数兜底；若忘记 join 会触发 std::terminate，
        // 测试进程直接崩溃 —— 这正是本用例要防的回归。
    }

    // 能走到这里说明线程已正常回收，且数据仍可安全读取
    REQUIRE(readValue(manager, 1, kTemperatureScale) >= -40.0);
}
