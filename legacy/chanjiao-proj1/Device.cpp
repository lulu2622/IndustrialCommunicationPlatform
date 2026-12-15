
#include "Device.h"
#include <iostream>
#include <iomanip>

Device::Device(int id,
    const std::string& name,
    const std::string& type,
    double value,
    const std::string& unit)
{
    deviceId = id;
    deviceName = name;
    deviceType = type;
    dataValue = value;
    dataUnit = unit;
    online = false;
}

int Device::getDeviceId() const
{
    return deviceId;
}

std::string Device::getDeviceName() const
{
    return deviceName;
}

std::string Device::getDeviceType() const
{
    return deviceType;
}

bool Device::isOnline() const
{
    return online;
}

double Device::getDataValue() const
{
    return dataValue;
}

std::string Device::getDataUnit() const
{
    return dataUnit;
}

void Device::setOnline(bool status)
{
    online = status;
}

void Device::setDataValue(double value)
{
    dataValue = value;
}

void Device::showInfo() const
{
    std::cout << "设备编号：" << deviceId << std::endl;
    std::cout << "设备名称：" << deviceName << std::endl;
    std::cout << "设备类型：" << deviceType << std::endl;

    std::cout << "设备状态："
        << (online ? "在线" : "离线")
        << std::endl;

    std::cout << "设备数据："
        << std::fixed << std::setprecision(2)
        << dataValue << " "
        << dataUnit << std::endl;
}

