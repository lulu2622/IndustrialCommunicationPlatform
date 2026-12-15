
#include <iostream>
#include "TcpServer.h"
#include "TcpClient.h"

int main() {
    int choice;

    while (true) {
        std::cout << "\n";
        std::cout << "==================================" << std::endl;
        std::cout << "    工业设备 TCP 通信模拟系统" << std::endl;
        std::cout << "==================================" << std::endl;
        std::cout << "1. 启动 TCP 服务端" << std::endl;
        std::cout << "2. 启动 TCP 客户端" << std::endl;
        std::cout << "0. 退出系统" << std::endl;
        std::cout << "请选择：";

        std::cin >> choice;
        std::cin.ignore(10000, '\n');

        if (choice == 1) {
            TcpServer server;
            server.start(8888);
        }
        else if (choice == 2) {
            TcpClient client;

            if (client.connectToServer("127.0.0.1", 8888)) {
                client.sendMessages();
            }

            client.disconnect();
        }
        else if (choice == 0) {
            std::cout << "系统已退出。" << std::endl;
            break;
        }
        else {
            std::cout << "输入错误，请重新选择！" << std::endl;
        }
    }

    return 0;
}
