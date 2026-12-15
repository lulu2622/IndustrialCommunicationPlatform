
#include "DeviceManager.h"
#include <iostream>

bool DeviceManager::addDevice(const Device& device)
{
    // 检查设备编号是否重复
    if (findDevice(device.getDeviceId()) != nullptr)
    {
        std::cout << "设备编号已存在！" << std::endl;
        return false;
    }

    devices.push_back(device);

    std::cout << "设备添加成功！" << std::endl;
    return true;
}

bool DeviceManager::removeDevice(int id)
{
    for (auto it = devices.begin(); it != devices.end(); ++it)
    {
        if (it->getDeviceId() == id)
        {
            devices.erase(it);
            std::cout << "设备删除成功！" << std::endl;
            return true;
        }
    }

    std::cout << "未找到该设备！" << std::endl;
    return false;
}

void DeviceManager::showAllDevices() const
{
    if (devices.empty())
    {
        std::cout << "当前没有设备！" << std::endl;
        return;
    }

    std::cout << "\n========== 设备列表 ==========\n";

    for (const auto& device : devices)
    {
        device.showInfo();
        std::cout << "------------------------------\n";
    }
}

bool DeviceManager::setDeviceStatus(int id, bool online)
{
    Device* device = findDevice(id);

    if (device == nullptr)
    {
        std::cout << "未找到该设备！" << std::endl;
        return false;
    }

    device->setOnline(online);

    std::cout << "设备状态修改成功！" << std::endl;
    return true;
}

bool DeviceManager::updateDeviceData(int id, double value)
{
    Device* device = findDevice(id);

    if (device == nullptr)
    {
        std::cout << "未找到该设备！" << std::endl;
        return false;
    }

    device->setDataValue(value);

    std::cout << "设备数据更新成功！" << std::endl;
    return true;
}

Device* DeviceManager::findDevice(int id)
{
    for (auto& device : devices)
    {
        if (device.getDeviceId() == id)
        {
            return &device;
        }
    }

    return nullptr;
}

int DeviceManager::getDeviceCount() const
{
    return static_cast<int>(devices.size());
}
