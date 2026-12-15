
#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include <winsock2.h>
#include <atomic>
#include <thread>
#include <mutex>

class TcpServer {
public:
    TcpServer();
    ~TcpServer();

    bool start(int port);
    void stop();

private:
    SOCKET serverSocket;
    SOCKET clientSocket;

    std::atomic<bool> running;
    std::atomic<bool> clientConnected;

    std::thread receiveThread;
    std::mutex socketMutex;

    void receiveMessages();
    void sendMessages();
};

#endif
