#pragma
#ifndef DEVICE_H
#define DEVICE_H

#include <string>

class Device
{
private:
    int deviceId;
    std::string deviceName;
    std::string deviceType;

    bool online;

    double dataValue;
    std::string dataUnit;

public:
    Device(int id,
        const std::string& name,
        const std::string& type,
        double value,
        const std::string& unit);

    int getDeviceId() const;
    std::string getDeviceName() const;
    std::string getDeviceType() const;

    bool isOnline() const;

    double getDataValue() const;
    std::string getDataUnit() const;

    void setOnline(bool status);
    void setDataValue(double value);

    void showInfo() const;
};

#endif

