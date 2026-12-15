
#include <iostream>
#include "DeviceManager.h"

using namespace std;

void showMenu()
{
    cout << "\n====================================\n";
    cout << "   工业设备多协议通信仿真平台\n";
    cout << "        设备管理系统\n";
    cout << "====================================\n";

    cout << "1. 查看所有设备\n";
    cout << "2. 添加虚拟设备\n";
    cout << "3. 删除设备\n";
    cout << "4. 设置设备上线\n";
    cout << "5. 设置设备离线\n";
    cout << "6. 修改设备模拟数据\n";
    cout << "7. 查看设备数量\n";
    cout << "0. 退出系统\n";

    cout << "请选择操作：";
}

int main()
{
    DeviceManager manager;

    // 初始化模拟工业设备
    manager.addDevice(
        Device(1001, "TemperatureSensor",
            "温度传感器", 25.5, "℃"));

    manager.addDevice(
        Device(1002, "PressureSensor",
            "压力传感器", 1.25, "MPa"));

    manager.addDevice(
        Device(1003, "HumiditySensor",
            "湿度传感器", 60.0, "%"));

    manager.setDeviceStatus(1001, true);
    manager.setDeviceStatus(1002, true);

    int choice;

    while (true)
    {
        showMenu();

        if (!(cin >> choice))
        {
            cout << "输入无效，程序退出。" << endl;
            break;
        }

        if (choice == 0)
        {
            cout << "系统已退出。" << endl;
            break;
        }

        int id;
        double value;

        switch (choice)
        {
        case 1:
            manager.showAllDevices();
            break;

        case 2:
        {
            string name;
            string type;
            string unit;

            cout << "请输入设备编号：";
            cin >> id;

            cout << "请输入设备名称：";
            cin >> name;

            cout << "请输入设备类型：";
            cin >> type;

            cout << "请输入初始数据：";
            cin >> value;

            cout << "请输入数据单位：";
            cin >> unit;

            manager.addDevice(
                Device(id, name, type, value, unit));
            break;
        }

        case 3:
            cout << "请输入要删除的设备编号：";
            cin >> id;
            manager.removeDevice(id);
            break;

        case 4:
            cout << "请输入设备编号：";
            cin >> id;
            manager.setDeviceStatus(id, true);
            break;

        case 5:
            cout << "请输入设备编号：";
            cin >> id;
            manager.setDeviceStatus(id, false);
            break;

        case 6:
            cout << "请输入设备编号：";
            cin >> id;

            cout << "请输入新的设备数据：";
            cin >> value;

            manager.updateDeviceData(id, value);
            break;

        case 7:
            cout << "当前设备总数："
                << manager.getDeviceCount()
                << endl;
            break;

        default:
            cout << "无效操作，请重新输入！" << endl;
            break;
        }
    }

    return 0;
}
