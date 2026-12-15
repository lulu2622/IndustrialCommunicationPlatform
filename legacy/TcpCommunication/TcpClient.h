
#ifndef TCP_CLIENT_H
#define TCP_CLIENT_H

#include <winsock2.h>
#include <thread>
#include <atomic>

class TcpClient {
public:
    TcpClient();
    ~TcpClient();

    bool connectToServer(const char* ip, int port);

    void sendMessages();
    void disconnect();

private:
    SOCKET clientSocket;
    std::atomic<bool> connected;
    std::thread receiveThread;

    void receiveMessages();
};

#endif
