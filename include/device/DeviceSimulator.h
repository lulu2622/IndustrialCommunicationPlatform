#pragma once

// =============================================================================
//  DeviceSimulator.h —— 设备数据模拟器（单后台线程，定时刷新）
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.4（模拟线程：每 500ms 刷新并同步镜像）
//
//  职责：周期性地把每台启用设备的"当前值"做受限随机游走，并同步写入
//        Holding 偏移 0 与 Input 偏移 0（两处由 RegisterMap 在同一把锁内更新）。
//        不碰 socket、不碰 Qt、不碰控制台输出。
//
//  线程模型：
//    · 只有 1 个工作线程，由 start() 创建、stop() 唤醒并 join；
//    · 禁止 detach：线程生命周期与对象绑定，析构函数内部调用 stop()；
//    · 等待用 condition_variable 的 wait_for，stop() 置位后立即唤醒，
//      不会被一个完整刷新周期（默认 500ms）拖住；
//    · start()/stop() 均可重复调用：重复 start 不会创建第二个线程，
//      重复 stop 是空操作，stop 之后可以再次 start。
//
//  随机性：本对象持有独立的 std::mt19937，与其他模拟器实例互不干扰；
//          每台设备每一步在 [-step, +step] 内取均匀随机增量，
//          碰到量程边界则按镜像反射回量程内（保持数值连续），最后再 clamp 兜底。
// =============================================================================

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <random>
#include <thread>

#include "device/DeviceManager.h"

namespace icp
{

/// 定时刷新设备数据的后台模拟器。不可拷贝/不可移动（内含线程与 mutex）。
class DeviceSimulator
{
public:
    /// 默认刷新周期：500ms（设计要求）。
    static constexpr std::chrono::milliseconds kDefaultInterval{500};

    /// 构造。
    /// @param manager          设备来源；模拟器只通过它取设备，不持有它的所有权
    /// @param interval         刷新周期，必须为正（<=0 抛 std::invalid_argument）
    /// @param temperatureStep  温度单步最大增量（℃，默认 ±0.5）
    /// @param pressureStep     压力单步最大增量（MPa，默认 ±0.02）
    /// @param humidityStep     湿度单步最大增量（%RH，默认 ±1.0）
    /// 步长校验：必须 > 0 且不超过对应量程的半宽，否则抛 std::invalid_argument。
    explicit DeviceSimulator(DeviceManager& manager,
                             std::chrono::milliseconds interval = kDefaultInterval,
                             double temperatureStep = 0.5,
                             double pressureStep = 0.02,
                             double humidityStep = 1.0);

    /// 停止并 join 工作线程（幂等）。
    ~DeviceSimulator();

    DeviceSimulator(const DeviceSimulator&) = delete;
    DeviceSimulator& operator=(const DeviceSimulator&) = delete;
    DeviceSimulator(DeviceSimulator&&) = delete;
    DeviceSimulator& operator=(DeviceSimulator&&) = delete;

    /// 启动后台线程。已在运行时为空操作（不会创建第二个线程）。
    void start();

    /// 请求停止并等待线程退出。可重复调用；返回前保证线程已 join。
    void stop() noexcept;

    /// 是否正在运行。
    bool isRunning() const;

    /// 当前刷新周期。
    std::chrono::milliseconds interval() const noexcept;

private:
    /// 线程入口。先刷新一轮，再等待下一个周期（等待期间可被 stop 立即唤醒）。
    void run();

    /// 遍历所有启用设备，各推进一步。
    void updateAllDevices();

    /// 对单台设备执行一步受限随机游走，并同步 Holding/Input 偏移 0。
    void updateOne(Device& device);

    /// 取该类型对应的单步步长。
    double stepFor(DeviceType type) const noexcept;

    DeviceManager& manager_;
    std::chrono::milliseconds interval_;
    double temperatureStep_;
    double pressureStep_;
    double humidityStep_;

    std::mt19937 rng_;
    std::thread worker_;

    mutable std::mutex mutex_;       ///< 保护 stopRequested_ / running_ / worker_
    std::condition_variable wakeUp_; ///< 用于"下一周期"等待与"立即停止"唤醒
    bool stopRequested_ = false;
    bool running_ = false;
};

}  // namespace icp
