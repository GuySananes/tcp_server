#pragma once
#include "HttpCore.h"

enum RecvMode { EMPTY = 0, LISTEN, RECEIVE };
enum SendMode { IDLE = 0, PREPARE, SEND };

/* --- WebServer --- */
class WebServer {
public:
    WebServer();          // ctor – initWinsock+listen
    void run();           // select-loop

private:
    struct Sock {
        SOCKET id = 0;
        RecvMode rcv = EMPTY;
        SendMode snd = IDLE;
        time_t   last = 0;
        HttpResponse* resp = nullptr;
        char     buf[BUFFER_SIZE]{};
        int      len = 0;
    };

    /* winsock */
    WSAData     wsa{};
    SOCKET      listenSock{};
    sockaddr_in srv{};

    /* state */
    Sock        socks[MAX_SOCKETS]{};
    int         count = 0;

    /* helpers */
    void initListen();
    bool addSock(SOCKET id, RecvMode m);
    void delSock(int idx);
    int acceptClient(int idx);
    void recvData(int idx);
    void prepResp(int idx);
    void sendData(int idx);
};
