// =============================================================================
//  DeviceSimulator.cpp —— 受限随机游走与可中断的定时刷新
// -----------------------------------------------------------------------------
//  关键点：
//    1. 等待用 wait_for + 谓词，stop 置位后立即返回，不会被 500ms 周期拖住；
//    2. 工作线程 join 由 stop() 负责，析构里兜底再调用一次，绝不 detach；
//    3. "主值 + 镜像"一次写完，靠 RegisterMap::writeInt16Mirrored 保证一致。
// =============================================================================

#include "device/DeviceSimulator.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>

namespace icp
{
namespace
{

/// 模拟时需要的物理参数（与 docs/design-v1.md §2.4–2.6 一致）。
struct SimProfile
{
    double scale;
    double minValue;
    double maxValue;
};

constexpr SimProfile kTemperatureSim{10.0, -40.0, 125.0};
constexpr SimProfile kPressureSim{1000.0, 0.0, 10.0};
constexpr SimProfile kHumiditySim{10.0, 0.0, 100.0};

const SimProfile& simProfileFor(DeviceType type) noexcept
{
    switch (type)
    {
        case DeviceType::TemperatureSensor:
            return kTemperatureSim;
        case DeviceType::PressureSensor:
            return kPressureSim;
        case DeviceType::HumiditySensor:
            return kHumiditySim;
    }
    return kTemperatureSim;
}

/// 刷新周期必须为正。用 !(interval > 0) 的等价写法是为了顺带挡掉异常值。
std::chrono::milliseconds validateInterval(std::chrono::milliseconds interval)
{
    if (interval.count() <= 0)
    {
        throw std::invalid_argument("DeviceSimulator: 刷新间隔必须为正数（单位毫秒）");
    }
    return interval;
}

/// 步长必须 > 0，且不超过量程半宽（否则一次就跨过整个量程，反射会失效）。
double validateStep(double step, const SimProfile& profile, const char* name)
{
    const double halfRange = (profile.maxValue - profile.minValue) / 2.0;
    if (!(step > 0.0) || step > halfRange)
    {
        throw std::invalid_argument(std::string("DeviceSimulator: ") + name +
                                    " 步长必须大于 0 且不超过量程半宽");
    }
    return step;
}

}  // namespace

DeviceSimulator::DeviceSimulator(DeviceManager& manager,
                                 std::chrono::milliseconds interval,
                                 double temperatureStep,
                                 double pressureStep,
                                 double humidityStep)
    : manager_(manager),
      interval_(validateInterval(interval)),
      temperatureStep_(validateStep(temperatureStep, kTemperatureSim, "温度")),
      pressureStep_(validateStep(pressureStep, kPressureSim, "压力")),
      humidityStep_(validateStep(humidityStep, kHumiditySim, "湿度"))
{
    // rng_ 由成员默认初始化持有（std::random_device 播种），每个模拟器实例
    // 各自独立，互不干扰随机序列。
}

DeviceSimulator::~DeviceSimulator()
{
    // 兜底：即使调用方忘记 stop，也不会因为 std::thread 析构时仍 joinable 而
    // 触发 std::terminate。stop 是幂等的，重复调用安全。
    stop();
}

void DeviceSimulator::start()
{
    std::thread stale;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (running_)
        {
            // 重复 start：不创建第二个线程
            return;
        }
        // 防御性处理：正常情况下 stop 已经 join 过，不会走到这里。
        if (worker_.joinable())
        {
            stale = std::move(worker_);
        }

        stopRequested_ = false;
        running_ = true;
        worker_ = std::thread(&DeviceSimulator::run, this);
    }

    if (stale.joinable())
    {
        stale.join();
    }
}

void DeviceSimulator::stop() noexcept
{
    std::thread toJoin;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_)
        {
            // 重复 stop：空操作；也覆盖"从未 start 过"的情况
            return;
        }
        stopRequested_ = true;
        running_ = false;
        if (worker_.joinable())
        {
            toJoin = std::move(worker_);
        }
    }

    // 必须在释放互斥锁之后再唤醒并 join：线程被唤醒后要重新拿锁才能退出循环。
    wakeUp_.notify_all();

    if (toJoin.joinable())
    {
        try
        {
            toJoin.join();
        }
        catch (...)
        {
            // stop 声明为 noexcept，且此处 join 的对象已确认 joinable，
            // 实际上不会抛出；保留兜底以维持 noexcept 契约。
        }
    }
}

bool DeviceSimulator::isRunning() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return running_;
}

std::chrono::milliseconds DeviceSimulator::interval() const noexcept
{
    return interval_;
}

void DeviceSimulator::run()
{
    std::unique_lock<std::mutex> lock(mutex_);

    while (!stopRequested_)
    {
        // 刷新时不能持本类锁：设备访问走 RegisterMap 自己的锁，
        // 这里持锁会与 stop() 争用，导致停止被整轮刷新阻塞。
        lock.unlock();
        updateAllDevices();
        lock.lock();

        // 谓词保证：即使 notify 发生在进入等待之前，也会立刻看到 stopRequested_。
        wakeUp_.wait_for(lock, interval_, [this]() { return stopRequested_; });
    }
}

void DeviceSimulator::updateAllDevices()
{
    // 用快照遍历，避免长时间持有 DeviceManager 的锁。
    const auto snapshots = manager_.getAllDevicesSnapshot();

    for (const auto& snapshot : snapshots)
    {
        if (!snapshot.enabled)
        {
            // 停用的设备不产生数据变化（停用语义的管理层定义见 Device.h）
            continue;
        }

        const auto device = manager_.findByUnitId(snapshot.unitId);
        if (device == nullptr)
        {
            // 快照与查询之间设备被删：跳过即可，shared_ptr 保证不会悬空
            continue;
        }

        updateOne(*device);
    }
}

void DeviceSimulator::updateOne(Device& device)
{
    const SimProfile& profile = simProfileFor(device.type());
    const double step = stepFor(device.type());

    double current = 0.0;
    if (device.registers().readInt16(RegisterArea::Holding, 0, profile.scale, current) !=
        RegError::Ok)
    {
        return;
    }

    std::uniform_real_distribution<double> distribution(-step, step);
    double next = current + distribution(rng_);

    // 碰到边界就镜像反射回量程内：数值连续，不会突然跳回另一侧。
    if (next > profile.maxValue)
    {
        next = 2.0 * profile.maxValue - next;
    }
    else if (next < profile.minValue)
    {
        next = 2.0 * profile.minValue - next;
    }

    // 反射之后再做一次兜底 clamp：防止浮点误差把值留在边界外一个 ulp。
    next = std::clamp(next, profile.minValue, profile.maxValue);

    WriteResult result;
    device.registers().writeInt16Mirrored(0, 0, next, profile.scale, profile.minValue, profile.maxValue,
                                          result);
}

double DeviceSimulator::stepFor(DeviceType type) const noexcept
{
    switch (type)
    {
        case DeviceType::TemperatureSensor:
            return temperatureStep_;
        case DeviceType::PressureSensor:
            return pressureStep_;
        case DeviceType::HumiditySensor:
            return humidityStep_;
    }
    return temperatureStep_;
}

}  // namespace icp
