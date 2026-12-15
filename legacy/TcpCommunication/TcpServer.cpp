
#include "TcpServer.h"
#include <iostream>
#include <string>
#include <ws2tcpip.h>

#pragma comment(lib, "Ws2_32.lib")

TcpServer::TcpServer()
    : serverSocket(INVALID_SOCKET),
    clientSocket(INVALID_SOCKET),
    running(false),
    clientConnected(false) {
}

TcpServer::~TcpServer() {
    stop();
}

bool TcpServer::start(int port) {
    WSADATA wsaData;

    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cout << "Winsock 初始化失败！" << std::endl;
        return false;
    }

    serverSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (serverSocket == INVALID_SOCKET) {
        std::cout << "Socket 创建失败！" << std::endl;
        WSACleanup();
        return false;
    }

    sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);
    serverAddr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(serverSocket,
        reinterpret_cast<sockaddr*>(&serverAddr),
        sizeof(serverAddr)) == SOCKET_ERROR) {

        std::cout << "端口绑定失败！" << std::endl;
        closesocket(serverSocket);
        serverSocket = INVALID_SOCKET;
        WSACleanup();
        return false;
    }

    if (listen(serverSocket, SOMAXCONN) == SOCKET_ERROR) {
        std::cout << "监听失败！" << std::endl;
        closesocket(serverSocket);
        serverSocket = INVALID_SOCKET;
        WSACleanup();
        return false;
    }

    running = true;

    std::cout << "\nTCP 服务端启动成功！" << std::endl;
    std::cout << "监听端口：" << port << std::endl;
    std::cout << "等待客户端连接...\n" << std::endl;

    clientSocket = accept(serverSocket, nullptr, nullptr);

    if (clientSocket == INVALID_SOCKET) {
        std::cout << "客户端连接失败！" << std::endl;
        stop();
        return false;
    }

    clientConnected = true;

    std::cout << "客户端连接成功！" << std::endl;
    std::cout << "现在可以进行双向通信。\n" << std::endl;

    // 创建接收线程
    receiveThread = std::thread(
        &TcpServer::receiveMessages, this);

    // 当前线程负责发送消息
    sendMessages();

    stop();

    return true;
}

void TcpServer::receiveMessages() {
    char buffer[1024];

    while (running && clientConnected) {
        int received = recv(
            clientSocket, buffer, sizeof(buffer), 0);

        if (received <= 0) {
            clientConnected = false;
            std::cout << "\n客户端已断开连接！" << std::endl;
            break;
        }

        std::string message(buffer, received);

        std::cout << "\n[客户端消息] " << message;

        if (message.back() != '\n') {
            std::cout << std::endl;
        }

        std::cout << "服务端输入：";
    }
}

void TcpServer::sendMessages() {
    std::string message;

    std::cout << "输入发送给客户端的消息（输入 exit 退出）："
        << std::endl;

    while (running && clientConnected) {
        std::cout << "服务端：";

        if (!std::getline(std::cin, message)) {
            break;
        }

        if (message == "exit") {
            break;
        }

        message += "\n";

        std::lock_guard<std::mutex> lock(socketMutex);

        if (!clientConnected) {
            break;
        }

        int totalSent = 0;

        while (totalSent < static_cast<int>(message.size())) {
            int sent = send(
                clientSocket,
                message.c_str() + totalSent,
                static_cast<int>(message.size()) - totalSent,
                0);

            if (sent <= 0) {
                clientConnected = false;
                break;
            }

            totalSent += sent;
        }
    }
}

void TcpServer::stop() {
    running = false;
    clientConnected = false;

    if (clientSocket != INVALID_SOCKET) {
        shutdown(clientSocket, SD_BOTH);
        closesocket(clientSocket);
        clientSocket = INVALID_SOCKET;
    }

    if (serverSocket != INVALID_SOCKET) {
        closesocket(serverSocket);
        serverSocket = INVALID_SOCKET;
    }

    if (receiveThread.joinable()) {
        receiveThread.join();
    }

    WSACleanup();
}
