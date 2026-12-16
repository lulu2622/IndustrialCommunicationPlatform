// =============================================================================
//  Device.cpp —— 设备实体的构造校验与访问器实现
// -----------------------------------------------------------------------------
//  所有入参校验都放在构造函数的成员初始化列表里（通过匿名命名空间的
//  validate* 函数），这样校验在成员构造之前发生：
//  非法参数不会先构造出一个"半成品"对象再抛异常。
// =============================================================================

#include "device/Device.h"

#include <stdexcept>
#include <utility>

namespace icp
{
namespace
{

/// 校验设备编号：必须为正整数。
int validateDeviceId(int deviceId)
{
    if (deviceId <= 0)
    {
        throw std::invalid_argument("Device: deviceId 必须为正整数");
    }
    return deviceId;
}

/// 校验设备名称：不可为空（不裁剪空白字符，避免静默改变调用方数据）。
std::string validateName(std::string name)
{
    if (name.empty())
    {
        throw std::invalid_argument("Device: 设备名称不能为空");
    }
    return name;
}

/// 校验 UnitID：Modbus 从站地址只允许 1..247。
std::uint8_t validateUnitId(std::uint8_t unitId)
{
    if (unitId < Device::kMinUnitId || unitId > Device::kMaxUnitId)
    {
        throw std::invalid_argument("Device: unitId 必须在 1..247 之间");
    }
    return unitId;
}

}  // namespace

const char* toString(DeviceType type) noexcept
{
    switch (type)
    {
        case DeviceType::TemperatureSensor:
            return "TemperatureSensor";
        case DeviceType::PressureSensor:
            return "PressureSensor";
        case DeviceType::HumiditySensor:
            return "HumiditySensor";
    }
    return "Unknown";
}

Device::Device(int deviceId, std::string name, DeviceType type, std::uint8_t unitId)
    : deviceId_(validateDeviceId(deviceId)),
      name_(validateName(std::move(name))),
      type_(type),
      unitId_(validateUnitId(unitId)),
      enabled_(true)
{
    // registers_ 默认构造：两个区域 64 个寄存器全为 0。
    // 业务默认值（25.0℃ / 1.250MPa / 60.0%RH 等）不在这里写死：
    // 那属于"设备预设"，由 DeviceManager 的工厂在第 3 批统一注入，
    // 避免 Device 反过来认识设备类型对应的量程与初始值。
}

int Device::deviceId() const noexcept
{
    return deviceId_;
}

const std::string& Device::name() const noexcept
{
    return name_;
}

DeviceType Device::type() const noexcept
{
    return type_;
}

std::uint8_t Device::unitId() const noexcept
{
    return unitId_;
}

bool Device::isEnabled() const noexcept
{
    return enabled_.load(std::memory_order_acquire);
}

void Device::setEnabled(bool enabled) noexcept
{
    enabled_.store(enabled, std::memory_order_release);
}

RegisterMap& Device::registers() noexcept
{
    return registers_;
}

const RegisterMap& Device::registers() const noexcept
{
    return registers_;
}

bool Device::isValidUnitId(std::uint8_t unitId) noexcept
{
    return unitId >= kMinUnitId && unitId <= kMaxUnitId;
}

bool Device::isValidDeviceId(int deviceId) noexcept
{
    return deviceId > 0;
}

}  // namespace icp
