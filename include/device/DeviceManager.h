#pragma once

// =============================================================================
//  DeviceManager.h —— 虚拟设备管理器
// -----------------------------------------------------------------------------
//  设计基线：docs/design-v1.md §1.5（并发安全约定）
//
//  职责：持有所有 Device 的唯一所有权，提供增删查与只读快照；不碰报文、
//        不碰 socket、不碰 UI。
//
//  并发模型（锁只有一把，且只保护容器）：
//    · mutex_ 保护 devices_ 与 nextPresetDeviceId_，**绝不在持锁期间操作设备
//      寄存器**；
//    · 查询类接口在锁内只做"找到 + 拷出 shared_ptr"，随即解锁返回，调用方拿到
//      的 shared_ptr 可安全使用到析构；
//    · 设备寄存器的并发安全由 RegisterMap 内部锁保证（见 Device.h 的三层模型），
//      本类不再额外加锁，避免出现"管理器锁 → 设备锁"的嵌套锁序。
//
//  删除语义（必须明确，因为返回的是 shared_ptr 而非值）：
//    · removeDevice 之后，管理器里不再可见（findByUnitId 返回 nullptr），
//      但该对象仍会存活，直到最后一个持有者释放它；
//    · 因此"删掉的设备还能被读到旧值"属于预期行为，不是悬空指针。
//      shared_ptr 解决的是生命周期，不解决读写原子性——后者是 RegisterMap 的职责。
// =============================================================================

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "device/Device.h"

namespace icp
{

/// 添加设备的失败原因。Ok 表示已成功接管所有权。
enum class AddError
{
    Ok,
    NullDevice,          ///< 传入空 shared_ptr
    DuplicateUnitId,     ///< UnitID 已被占用
    DuplicateDeviceId,   ///< DeviceID 已被占用
    UnitIdReserved,      ///< 1..3 保留给预设设备，显式添加不得占用
    SetupFailed          ///< 预设设备默认寄存器写入失败（理论上不会发生）
};

const char* toString(AddError error) noexcept;

/// 设备的只读值快照。UI、日志、列表展示一律用它，避免把 Device 暴露出去。
struct DeviceSnapshot
{
    int deviceId = 0;
    std::string name;
    DeviceType type = DeviceType::TemperatureSensor;
    std::uint8_t unitId = 0;
    bool enabled = false;
};

/// 所有虚拟设备的容器。不可拷贝/不可移动（内含 mutex）。
class DeviceManager
{
public:
    /// 预设设备保留的 UnitID 区间上限（1..3 归预设，显式添加从 4 起）。
    static constexpr std::uint8_t kPresetUnitIdMax = 3;

    DeviceManager() = default;
    ~DeviceManager() = default;

    DeviceManager(const DeviceManager&) = delete;
    DeviceManager& operator=(const DeviceManager&) = delete;
    DeviceManager(DeviceManager&&) = delete;
    DeviceManager& operator=(DeviceManager&&) = delete;

    // -------------------------------------------------------------------------
    //  添加
    // -------------------------------------------------------------------------

    /// 添加一台由调用方构造好的设备，接管其所有权。
    /// 规则：UnitID 必须落在 4..247（1..3 保留给预设），UnitID 与 DeviceID
    ///       均不得与已有设备重复。失败时设备仍归调用方所有，不会被接管。
    AddError addDevice(std::shared_ptr<Device> device);

    /// 创建并添加一台预设设备，同时注入默认寄存器值（见 docs/design-v1.md §2）。
    /// UnitID 固定：温度 1、压力 2、湿度 3；DeviceID 由管理器自增分配（从 1001 起）。
    /// 同一类型重复创建会因 UnitID 冲突返回 DuplicateUnitId。
    AddError addPresetDevice(DeviceType type);

    // -------------------------------------------------------------------------
    //  删除
    // -------------------------------------------------------------------------

    /// 按 UnitID 删除。返回是否真的删掉了一台。
    /// 注意：调用方此前通过 findByUnitId 拿到的 shared_ptr 仍然有效（见文件头注释）。
    bool removeDevice(std::uint8_t unitId);

    /// 按 DeviceID 删除。
    bool removeDeviceByDeviceId(int deviceId);

    // -------------------------------------------------------------------------
    //  查询
    // -------------------------------------------------------------------------

    /// 按 UnitID 查询。返回 nullptr 表示不存在（或已被删除）。
    /// 设备数量级为个位数，线性查找足够；若将来设备数上百再考虑加第二索引。
    std::shared_ptr<Device> findByUnitId(std::uint8_t unitId) const;

    /// 按 DeviceID 查询。返回 nullptr 表示不存在。
    std::shared_ptr<Device> findByDeviceId(int deviceId) const;

    /// 全部设备的只读快照，按 DeviceID 升序。返回的是值副本，与后续变更无关。
    std::vector<DeviceSnapshot> getAllDevicesSnapshot() const;

    /// 当前设备数量。
    std::size_t getDeviceCount() const;

    /// 预设设备类型对应的固定 UnitID（温度 1 / 压力 2 / 湿度 3）。
    static std::uint8_t presetUnitId(DeviceType type) noexcept;

private:
    /// 插入路径的公共实现（不加锁，由调用方持锁）。
    AddError insertUnlocked(std::shared_ptr<Device> device);

    /// 不加锁的 UnitID 查找（由调用方持锁）。
    std::shared_ptr<Device> findByUnitIdUnlocked(std::uint8_t unitId) const;

    mutable std::mutex mutex_;
    std::map<int, std::shared_ptr<Device>> devices_;
    int nextPresetDeviceId_ = 1001;
};

}  // namespace icp
