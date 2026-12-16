// =============================================================================
//  DeviceManager.cpp —— 设备容器的增删查与预设工厂
// -----------------------------------------------------------------------------
//  锁纪律：所有 public 方法进锁后只做容器操作；applyPresetDefaults 虽然操作
//  寄存器，但发生在设备尚未入容器之前（此时没有第二个线程可能持有它），
//  因此不会形成"管理器锁 → 寄存器锁"的常规嵌套。
// =============================================================================

#include "device/DeviceManager.h"

#include <string>
#include <utility>

namespace icp
{
namespace
{

/// 预设设备的业务参数。
/// 这些是"设备类型知识"（量程、缩放、默认值），因此只存在于本文件：
/// RegisterMap 只认识 16 位字与缩放系数，不认识温度/压力/湿度。
struct PresetProfile
{
    std::uint8_t unitId;
    const char* name;
    double scale;
    double minValue;
    double maxValue;
    double currentValue;
    double highAlarm;
    double lowAlarm;
};

// 数值来源：docs/design-v1.md §2.4 / §2.5 / §2.6 的"默认数据"，不得自行改动。
constexpr PresetProfile kTemperatureProfile{1,  "温度传感器-01", 10.0,    -40.0, 125.0, 25.0,  80.0,
                                             -10.0};
constexpr PresetProfile kPressureProfile{2, "压力传感器-01", 1000.0, 0.0, 10.0, 1.250, 8.000, 0.000};
constexpr PresetProfile kHumidityProfile{3, "湿度传感器-01", 10.0, 0.0, 100.0, 60.0, 90.0, 30.0};

const PresetProfile& profileFor(DeviceType type) noexcept
{
    switch (type)
    {
        case DeviceType::TemperatureSensor:
            return kTemperatureProfile;
        case DeviceType::PressureSensor:
            return kPressureProfile;
        case DeviceType::HumiditySensor:
            return kHumidityProfile;
    }
    return kTemperatureProfile;
}

/// 把默认值写入一台新设备的 Holding 0..5 与 Input 0。
/// 全部走 RegisterMap 的语义层，因此缩放、补码、字序都由同一套编码产生，
/// 不存在"文档写 25.0 而实际存成别的数"的可能。
/// @return false 表示某一步写入失败（预设值全部在量程内，正常不会发生）
bool applyPresetDefaults(RegisterMap& registers, const PresetProfile& profile)
{
    WriteResult result;

    // 偏移 0..2：当前值、上限报警、下限报警（int16 定点）
    if (registers.writeInt16(RegisterArea::Holding, 0, profile.currentValue, profile.scale,
                             profile.minValue, profile.maxValue, result) != RegError::Ok)
    {
        return false;
    }
    if (registers.writeInt16(RegisterArea::Holding, 1, profile.highAlarm, profile.scale,
                             profile.minValue, profile.maxValue, result) != RegError::Ok)
    {
        return false;
    }
    if (registers.writeInt16(RegisterArea::Holding, 2, profile.lowAlarm, profile.scale,
                             profile.minValue, profile.maxValue, result) != RegError::Ok)
    {
        return false;
    }

    // 偏移 3：运行状态 = 1（运行）
    if (registers.writeUInt16(RegisterArea::Holding, 3, 1, 0, 1, result) != RegError::Ok)
    {
        return false;
    }

    // 偏移 4..5：float32 演示值。必须整体按 ABCD 编码，不能拆成两个独立物理量。
    const float current = static_cast<float>(profile.currentValue);
    const float minFloat = static_cast<float>(profile.minValue);
    const float maxFloat = static_cast<float>(profile.maxValue);
    if (registers.writeFloat32(RegisterArea::Holding, 4, current, WordOrder::ABCD, minFloat, maxFloat,
                               result) != RegError::Ok)
    {
        return false;
    }

    // Input 偏移 0：采值镜像。直接复制 Holding 0 的原始字，
    // 保证镜像与当前值在位模式层面完全一致（而不是再走一遍换算）。
    std::uint16_t mirror = 0;
    if (registers.readRaw(RegisterArea::Holding, 0, mirror) != RegError::Ok)
    {
        return false;
    }
    if (registers.writeInputInternal(0, mirror) != RegError::Ok)
    {
        return false;
    }

    return true;
}

}  // namespace

const char* toString(AddError error) noexcept
{
    switch (error)
    {
        case AddError::Ok:
            return "Ok";
        case AddError::NullDevice:
            return "NullDevice";
        case AddError::DuplicateUnitId:
            return "DuplicateUnitId";
        case AddError::DuplicateDeviceId:
            return "DuplicateDeviceId";
        case AddError::UnitIdReserved:
            return "UnitIdReserved";
        case AddError::SetupFailed:
            return "SetupFailed";
    }
    return "Unknown";
}

std::uint8_t DeviceManager::presetUnitId(DeviceType type) noexcept
{
    return profileFor(type).unitId;
}

AddError DeviceManager::addDevice(std::shared_ptr<Device> device)
{
    if (device == nullptr)
    {
        return AddError::NullDevice;
    }
    // 1..3 是预设设备的固定地址，显式添加不得占用，否则预设永远无法创建。
    if (device->unitId() <= kPresetUnitIdMax)
    {
        return AddError::UnitIdReserved;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    return insertUnlocked(std::move(device));
}

AddError DeviceManager::addPresetDevice(DeviceType type)
{
    const PresetProfile& profile = profileFor(type);

    std::lock_guard<std::mutex> lock(mutex_);

    if (findByUnitIdUnlocked(profile.unitId) != nullptr)
    {
        return AddError::DuplicateUnitId;
    }

    // DeviceID 自增分配，跳过已被显式占用的编号。
    int deviceId = nextPresetDeviceId_;
    while (devices_.count(deviceId) != 0)
    {
        ++deviceId;
    }

    auto device = std::make_shared<Device>(deviceId, std::string(profile.name), type, profile.unitId);
    if (!applyPresetDefaults(device->registers(), profile))
    {
        return AddError::SetupFailed;
    }

    devices_.emplace(deviceId, std::move(device));
    nextPresetDeviceId_ = deviceId + 1;
    return AddError::Ok;
}

bool DeviceManager::removeDevice(std::uint8_t unitId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = devices_.begin(); it != devices_.end(); ++it)
    {
        if (it->second->unitId() == unitId)
        {
            devices_.erase(it);
            return true;
        }
    }
    return false;
}

bool DeviceManager::removeDeviceByDeviceId(int deviceId)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return devices_.erase(deviceId) != 0;
}

std::shared_ptr<Device> DeviceManager::findByUnitId(std::uint8_t unitId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return findByUnitIdUnlocked(unitId);
}

std::shared_ptr<Device> DeviceManager::findByDeviceId(int deviceId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = devices_.find(deviceId);
    if (it == devices_.end())
    {
        return nullptr;
    }
    return it->second;
}

std::vector<DeviceSnapshot> DeviceManager::getAllDevicesSnapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<DeviceSnapshot> result;
    result.reserve(devices_.size());
    // std::map 按 DeviceID 升序遍历，因此快照天然有序，UI 不必再排一次。
    for (const auto& entry : devices_)
    {
        const Device& device = *entry.second;
        result.push_back(DeviceSnapshot{device.deviceId(), device.name(), device.type(),
                                        device.unitId(), device.isEnabled()});
    }
    return result;
}

std::size_t DeviceManager::getDeviceCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return devices_.size();
}

// -----------------------------------------------------------------------------
//  内部（调用方持锁）
// -----------------------------------------------------------------------------

AddError DeviceManager::insertUnlocked(std::shared_ptr<Device> device)
{
    if (findByUnitIdUnlocked(device->unitId()) != nullptr)
    {
        return AddError::DuplicateUnitId;
    }

    const int deviceId = device->deviceId();
    if (devices_.count(deviceId) != 0)
    {
        return AddError::DuplicateDeviceId;
    }

    devices_.emplace(deviceId, std::move(device));
    return AddError::Ok;
}

std::shared_ptr<Device> DeviceManager::findByUnitIdUnlocked(std::uint8_t unitId) const
{
    for (const auto& entry : devices_)
    {
        if (entry.second->unitId() == unitId)
        {
            return entry.second;
        }
    }
    return nullptr;
}

}  // namespace icp
