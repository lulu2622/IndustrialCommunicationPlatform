
#include "TcpClient.h"
#include <iostream>
#include <string>
#include <ws2tcpip.h>

#pragma comment(lib, "Ws2_32.lib")

TcpClient::TcpClient()
    : clientSocket(INVALID_SOCKET),
    connected(false) {
}

TcpClient::~TcpClient() {
    disconnect();
}

bool TcpClient::connectToServer(
    const char* ip, int port) {

    WSADATA wsaData;

    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cout << "Winsock 初始化失败！" << std::endl;
        return false;
    }

    clientSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (clientSocket == INVALID_SOCKET) {
        std::cout << "Socket 创建失败！" << std::endl;
        WSACleanup();
        return false;
    }

    sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip, &serverAddr.sin_addr) != 1) {
        std::cout << "IP 地址格式错误！" << std::endl;
        disconnect();
        return false;
    }

    if (connect(clientSocket,
        reinterpret_cast<sockaddr*>(&serverAddr),
        sizeof(serverAddr)) == SOCKET_ERROR) {

        std::cout << "连接服务器失败！" << std::endl;
        disconnect();
        return false;
    }

    connected = true;

    std::cout << "成功连接 TCP 服务端！" << std::endl;

    // 创建接收线程
    receiveThread = std::thread(
        &TcpClient::receiveMessages, this);

    return true;
}

void TcpClient::receiveMessages() {
    char buffer[1024];

    while (connected) {
        int received = recv(
            clientSocket, buffer, sizeof(buffer), 0);

        if (received <= 0) {
            connected = false;
            std::cout << "\n服务端已断开连接！" << std::endl;
            break;
        }

        std::string message(buffer, received);

        std::cout << "\n[服务端消息] " << message;

        if (message.back() != '\n') {
            std::cout << std::endl;
        }

        std::cout << "客户端输入：";
    }
}

void TcpClient::sendMessages() {
    std::string message;

    std::cout << "\n输入发送给服务端的消息（输入 exit 退出）："
        << std::endl;

    while (connected) {
        std::cout << "客户端：";

        if (!std::getline(std::cin, message)) {
            break;
        }

        if (message == "exit") {
            break;
        }

        message += "\n";

        int totalSent = 0;

        while (totalSent < static_cast<int>(message.size())) {
            int sent = send(
                clientSocket,
                message.c_str() + totalSent,
                static_cast<int>(message.size()) - totalSent,
                0);

            if (sent <= 0) {
                connected = false;
                break;
            }

            totalSent += sent;
        }
    }
}

void TcpClient::disconnect() {
    connected = false;

    if (clientSocket != INVALID_SOCKET) {
        shutdown(clientSocket, SD_BOTH);
        closesocket(clientSocket);
        clientSocket = INVALID_SOCKET;
    }

    if (receiveThread.joinable()) {
        receiveThread.join();
    }

    WSACleanup();
}
