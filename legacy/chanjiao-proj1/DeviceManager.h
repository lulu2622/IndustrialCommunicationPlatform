
#ifndef DEVICEMANAGER_H
#define DEVICEMANAGER_H

#include "Device.h"
#include <vector>

class DeviceManager
{
private:
    std::vector<Device> devices;

public:
    // 添加设备
    bool addDevice(const Device& device);

    // 删除设备
    bool removeDevice(int id);

    // 显示所有设备
    void showAllDevices() const;

    // 修改设备状态
    bool setDeviceStatus(int id, bool online);

    // 修改设备数据
    bool updateDeviceData(int id, double value);

    // 根据编号查找设备
    Device* findDevice(int id);

    // 获取设备数量
    int getDeviceCount() const;
};

#endif

