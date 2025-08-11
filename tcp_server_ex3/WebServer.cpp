#include "WebServer.h"

/* === ctor === */
WebServer::WebServer() { initListen(); }

/* === initListen === */
void WebServer::initListen() {
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != NO_ERROR)
        throw runtime_error("WSAStartup failed");

    listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET)
        throw runtime_error("socket() failed");

    u_long mode = 1;
    ioctlsocket(listenSock, FIONBIO, &mode);


    int yes = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, (char*)&yes, sizeof(yes));

    srv.sin_family = AF_INET;
    srv.sin_addr.s_addr = htonl(INADDR_ANY);
    srv.sin_port = htons(PORT);

    if (bind(listenSock, (SOCKADDR*)&srv, sizeof(srv)) == SOCKET_ERROR) {
        int err = WSAGetLastError();
        cerr << "[ERROR] bind() failed with code: " << err << endl;
        throw runtime_error("bind() failed");
    }

    if (listen(listenSock, 5) == SOCKET_ERROR)
        throw runtime_error("listen() failed");

    addSock(listenSock, LISTEN);
    cout << "WebServer started on port " << PORT << endl;
}


/* === add / remove === */
bool WebServer::addSock(SOCKET s, RecvMode m) {
    unsigned long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);

    for (int i = 0; i < MAX_SOCKETS; ++i) {
        if (socks[i].rcv == EMPTY) {
            cout << "[addSock] Adding socket " << s << " at index " << i
                << " | mode=" << m << endl;

            socks[i].id = s;
            socks[i].rcv = m;
            socks[i].snd = IDLE;
            socks[i].last = time(nullptr);
            socks[i].len = 0;
            ++count;
            return true;
        }
    }

    cout << "[addSock] Failed to add socket " << s << " – max connections reached\n";
    return false;
}



void WebServer::delSock(int i) {
    closesocket(socks[i].id);
    if (socks[i].resp) delete socks[i].resp;
    socks[i] = {};
    --count;
}

/* === accept / recv / send === */
/* -------------------------------------------------
   acceptClient
   – listenerIdx: index of the LISTEN socket
   – return: index of new Sock entry, or -1
   -------------------------------------------------*/
int WebServer::acceptClient(int listenerIdx)
{
    sockaddr_in from;
    int addrLen = sizeof(from);

    SOCKET cli = accept(socks[listenerIdx].id,
        reinterpret_cast<sockaddr*>(&from),
        &addrLen);
    if (cli == INVALID_SOCKET)
    {
        std::cerr << "[ERROR] accept() failed. WSA "
            << WSAGetLastError() << '\n';
        return -1;
    }

    std::cout << "Client "
        << inet_ntoa(from.sin_addr) << ':'
        << ntohs(from.sin_port)
        << " connected. Socket " << cli << '\n';

    /* add the new socket to the pool */
    if (!addSock(cli, RECEIVE))
    {
        std::cerr << "Too many connections – rejecting\n";
        closesocket(cli);
        return -1;
    }

    /* locate the slot we just filled */
    for (int i = 0; i < MAX_SOCKETS; ++i)
        if (socks[i].id == cli)
            return i;

    return -1;      // should never happen
}



void WebServer::recvData(int idx)
{
    int l = socks[idx].len;
    int r = recv(socks[idx].id, &socks[idx].buf[l], BUFFER_SIZE - l - 1, 0);

    if (r == 0) {                    // client closed politely
        delSock(idx);
        return;
    }
    if (r == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK)   // no data yet – try later
            return;
        delSock(idx);                // real error
        return;
    }

    /* we read something */
    socks[idx].buf[l + r] = '\0';
    socks[idx].len += r;
    socks[idx].last = time(nullptr);

    /* full HTTP request arrived? look for empty line */
    if (strstr(socks[idx].buf, "\r\n\r\n") != nullptr)
        socks[idx].snd = PREPARE;    // ready to build response
}

void WebServer::prepResp(int idx)
{
    Sock& sk = socks[idx];

    HttpRequest req;
    req.parse(sk.buf);                 // may set error code

    /* build the response */
    sk.resp = new HttpResponse(req);

    /* remove only what we really consumed */
    const char* endOfHeaders = strstr(sk.buf, "\r\n\r\n");
    int consumed = endOfHeaders ? (int)(endOfHeaders - sk.buf) + 4 : sk.len;

    if (consumed < sk.len)
        memmove(sk.buf, sk.buf + consumed, sk.len - consumed);

    sk.len -= consumed;
    sk.buf[sk.len] = '\0';
    sk.snd = SEND;
}

void WebServer::sendData(int idx) {
    string out = socks[idx].resp->extract();
    int sent = send(socks[idx].id, out.c_str(), (int)out.size(), 0);
    if (sent == SOCKET_ERROR) { delSock(idx); return; }

    cout << "Sent " << sent << " bytes, status " << socks[idx].resp->statusCode() << endl;
    delete socks[idx].resp; socks[idx].resp = nullptr;
    socks[idx].snd = (socks[idx].len > 0) ? PREPARE : IDLE;
}

/* === main loop === */
void WebServer::run()
{
    fd_set rSet, wSet;

    while (true)
    {
        /* ---------- 1. build fd sets ---------- */
        FD_ZERO(&rSet);
        FD_ZERO(&wSet);
        int maxFd = 0;

        for (int i = 0; i < MAX_SOCKETS; ++i)
        {
            if (socks[i].rcv == LISTEN || socks[i].rcv == RECEIVE)
            {
                FD_SET(socks[i].id, &rSet);
                maxFd = max(maxFd, (int)socks[i].id);
            }
            if (socks[i].snd != IDLE)
            {
                FD_SET(socks[i].id, &wSet);
                maxFd = max(maxFd, (int)socks[i].id);
            }
        }

        /* ---------- 2. wait (1-sec tick) ---------- */
        timeval tv{ 1, 0 };
        int n = select(maxFd + 1, &rSet, &wSet, nullptr, &tv);
        if (n <= 0)                       // timeout or benign error
            continue;

        /* ---------- 3. read-ready sockets ---------- */
        for (int i = 0; i < MAX_SOCKETS && n; ++i)
        {
            if (!FD_ISSET(socks[i].id, &rSet))
                continue;

            if (socks[i].rcv == LISTEN)
            {
                int newIdx = acceptClient(i);   // returns index or -1
                if (newIdx >= 0)                // first recv immediately
                    recvData(newIdx);
            }
            else
            {
                recvData(i);
            }
            --n;
        }

        /* ---------- 4. write-ready sockets ---------- */
        for (int i = 0; i < MAX_SOCKETS && n; ++i)
        {
            if (socks[i].snd == IDLE || !FD_ISSET(socks[i].id, &wSet))
                continue;

            if (socks[i].snd == PREPARE)
                prepResp(i);
            else
                sendData(i);
            --n;
        }

        /* ---------- 5. idle-timeout (120 s) ---------- */
        time_t now = time(nullptr);
        for (int i = 1; i < MAX_SOCKETS; ++i)
            if (socks[i].rcv != EMPTY && now - socks[i].last >= 120)
                delSock(i);
    }
}



