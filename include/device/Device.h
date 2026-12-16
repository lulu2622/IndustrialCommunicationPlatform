#pragma once

// =============================================================================
//  Device.h —— 一台工业虚拟设备的实体
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.1 / §2（设备拥有独立寄存器空间）
//
//  职责边界：
//    · 只描述"这台设备是什么"（身份、类型、UnitID、启用状态）与"它的寄存器"；
//    · 不负责创建/销毁/查找（那是 DeviceManager 的职责，第 3 批）；
//    · 不负责产生数据（那是 DeviceSimulator 的职责，第 4 批）；
//    · 不含任何网络、Qt、控制台输出代码 —— icp_core 必须能被毫秒级单测。
//
//  线程安全模型（三层，第 3 批 DeviceManager 必须沿用，不得再加第四层锁）：
//    1. 不可变元数据：deviceId / name / type / unitId 构造后即为 const，
//       只读访问无需同步；
//    2. 启用状态：std::atomic<bool>，无锁读写，不会与其它成员产生锁序问题；
//    3. 寄存器：全部经由 RegisterMap 内部的互斥锁，任何线程都只能通过
//       registers() 拿到引用，不存在绕过锁的访问路径。
//    结论：Device 自身不需要、也不应该再持有一把锁。持有 shared_ptr 只解决
//    "对象还活着"，不解决"寄存器读写是否原子"——后者由 RegisterMap 保证。
// =============================================================================

#include <atomic>
#include <cstdint>
#include <string>

#include "device/RegisterMap.h"

namespace icp
{

/// 设备类型。用 enum class 而非中文字符串分支：编译期可穷举、
/// 拼错即编译失败、日志里再用 toString() 转可读名称。
enum class DeviceType
{
    TemperatureSensor,  ///< 温度传感器（预设 UnitID = 1）
    PressureSensor,     ///< 压力传感器（预设 UnitID = 2）
    HumiditySensor      ///< 湿度传感器（预设 UnitID = 3）
};

/// 类型转可读名称，供日志与断言信息使用（"TemperatureSensor" 等）。
const char* toString(DeviceType type) noexcept;

/// 单台虚拟设备。内含 RegisterMap 与 std::atomic，因此不可拷贝、不可移动；
/// 需要共享生命周期时由 DeviceManager 以 shared_ptr 持有（第 3 批）。
class Device
{
public:
    /// UnitID 合法范围（Modbus 从站地址 1..247，248..255 为保留值）。
    static constexpr std::uint8_t kMinUnitId = 1;
    static constexpr std::uint8_t kMaxUnitId = 247;

    /// 构造一台设备。参数非法时抛 std::invalid_argument：
    ///   · deviceId <= 0
    ///   · unitId 不在 1..247
    ///   · name 为空
    /// 选择抛异常而非错误码：构造失败无法用返回值表达，而 Device 又不可移动，
    /// 无法用 std::optional<Device> 承载失败结果。
    /// @param deviceId 设备编号，全局唯一（唯一性由 DeviceManager 校验）
    /// @param name     设备名称，不可为空
    /// @param type     设备类型
    /// @param unitId   Modbus 从站地址，1..247
    Device(int deviceId, std::string name, DeviceType type, std::uint8_t unitId);

    ~Device() = default;

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    Device(Device&&) = delete;
    Device& operator=(Device&&) = delete;

    /// 设备编号（构造后不变）。
    int deviceId() const noexcept;

    /// 设备名称（构造后不变）。
    const std::string& name() const noexcept;

    /// 设备类型（构造后不变）。
    DeviceType type() const noexcept;

    /// Modbus 从站地址（构造后不变）。
    std::uint8_t unitId() const noexcept;

    /// 设备是否启用。默认 true；用 atomic 读写，任意线程可安全调用。
    /// 注意：此开关是"管理层"概念，与寄存器偏移 3 的"运行状态"字是两回事，
    /// P1 阶段刻意不同步，P4 再定停用设备如何响应报文。
    bool isEnabled() const noexcept;

    /// 设置启用状态。任意线程可安全调用。
    void setEnabled(bool enabled) noexcept;

    /// 读写本设备的寄存器（非 const 版本）。
    /// 返回的引用生命周期与 Device 对象相同；寄存器读写的线程安全由
    /// RegisterMap 内部锁保证，调用方无需、也不得在外部再加锁。
    RegisterMap& registers() noexcept;

    /// 只读访问本设备的寄存器。
    const RegisterMap& registers() const noexcept;

    /// UnitID 是否在 1..247 内（供 DeviceManager 做入参预校验）。
    static bool isValidUnitId(std::uint8_t unitId) noexcept;

    /// deviceId 是否为正整数。
    static bool isValidDeviceId(int deviceId) noexcept;

private:
    const int deviceId_;
    const std::string name_;
    const DeviceType type_;
    const std::uint8_t unitId_;
    std::atomic<bool> enabled_;
    RegisterMap registers_;
};

}  // namespace icp
