#include "net.hpp"
#include <chrono>
#include <cstring>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using socklen_t = int;
#define CLOSESOCK closesocket
#define SHUT_BOTH SD_BOTH
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSESOCK ::close
#define SHUT_BOTH SHUT_RDWR
#endif

namespace {
struct WsaInit { WsaInit() {
#ifdef _WIN32
    WSADATA d; WSAStartup(MAKEWORD(2, 2), &d);
#endif
} } wsaInit;

void putLE(uint8_t* p, uint32_t v, int n) { for (int i = 0; i < n; i++) p[i] = static_cast<uint8_t>(v >> (8 * i)); }
uint32_t getLE(const uint8_t* p, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= static_cast<uint32_t>(p[i]) << (8 * i); return v; }
constexpr int HDR = 20;

// wait until readable; false = timeout
bool waitReadable(intptr_t s, int ms) {
    fd_set fds; FD_ZERO(&fds); FD_SET(s, &fds);
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    return select(static_cast<int>(s) + 1, &fds, nullptr, nullptr, &tv) > 0;
}
int retOf(const json& r) {
    if (!r.contains("Ret")) return -1;
    if (r["Ret"].is_string()) return std::atoi(r["Ret"].get<std::string>().c_str());
    return r["Ret"].get<int>();
}
}

Session::Session(const std::string& host, int port, const std::string& user, const std::string& password, int timeoutSec, int keepaliveSec) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) throw std::runtime_error("cannot resolve " + host);
    int s = -1;
    for (addrinfo* a = res; a; a = a->ai_next) {
        s = static_cast<int>(socket(a->ai_family, a->ai_socktype, a->ai_protocol));
        if (s < 0) continue;
        // connect with timeout: non-blocking connect + select
#ifdef _WIN32
        u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
#else
        int fl = fcntl(s, F_GETFL, 0); fcntl(s, F_SETFL, fl | O_NONBLOCK);
#endif
        int r = connect(s, a->ai_addr, static_cast<socklen_t>(a->ai_addrlen));
        bool ok = (r == 0);
        if (!ok) {
            fd_set w; FD_ZERO(&w); FD_SET(s, &w); timeval tv{timeoutSec, 0};
            if (select(s + 1, nullptr, &w, nullptr, &tv) > 0) { int err = 0; socklen_t l = sizeof err; getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &l); ok = (err == 0); }
        }
        if (ok) {
#ifdef _WIN32
            u_long b = 0; ioctlsocket(s, FIONBIO, &b);
#else
            fcntl(s, F_SETFL, fl);
#endif
            break;
        }
        CLOSESOCK(s); s = -1;
    }
    freeaddrinfo(res);
    if (s < 0) throw std::runtime_error("cannot connect to " + host + ":" + std::to_string(port));
    lastRx_ = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    int one = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
    sock_ = s;
    try {
        send(MSG_LOGIN, {{"EncryptType", "MD5"}, {"LoginType", "DVRIP-Web"}, {"PassWord", sofiaHash(password)}, {"UserName", user}});
        json r = recvJson(timeoutSec);
        int ret = retOf(r);
        if (ret != 100) throw DvripError(ret, "login");
        sid_ = static_cast<uint32_t>(std::stoul(r.value("SessionID", "0x0"), nullptr, 16));
    } catch (...) { close(); closeFd(); throw; }
    if (keepaliveSec > 0) {
        keep_ = std::thread([this, keepaliveSec] {
            int waited = 0;
            while (!closed_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                waited += 200;
                if (waited < keepaliveSec * 1000) continue;
                waited = 0;
                try { send(MSG_KEEPALIVE, {{"Name", "KeepAlive"}, {"SessionID", sidStr()}}); } catch (...) { return; }
            }
        });
    }
}

Session::~Session() { close(); if (keep_.joinable()) keep_.join(); closeFd(); }

int64_t Session::idleMs() const {
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    return now - lastRx_.load();
}

// The descriptor is only released by the owner (after the reader stopped), so close() from another thread cannot let the number be reused by a new socket.
void Session::closeFd() { if (sock_ >= 0) { CLOSESOCK(static_cast<int>(sock_)); sock_ = -1; } }

void Session::close() {
    bool exp = false;
    if (!closed_.compare_exchange_strong(exp, true)) return;
    if (sock_ >= 0) shutdown(static_cast<int>(sock_), SHUT_BOTH);
}

std::string Session::sidStr() const { char b[16]; snprintf(b, sizeof b, "0x%08X", sid_); return b; }

void Session::send(int msg, const json& payload, int channel) {
    if (closed_) throw std::runtime_error("session closed");
    std::string body = payload.dump() + "\n";
    body.push_back('\0');
    std::vector<uint8_t> pkt(HDR + body.size());
    pkt[0] = 0xFF; pkt[1] = 0;
    std::lock_guard<std::mutex> g(sendLock_);
    putLE(&pkt[4], sid_, 4); putLE(&pkt[8], seq_++, 4);
    pkt[12] = static_cast<uint8_t>(channel); pkt[13] = 0;
    putLE(&pkt[14], static_cast<uint32_t>(msg), 2); putLE(&pkt[16], static_cast<uint32_t>(body.size()), 4);
    memcpy(&pkt[HDR], body.data(), body.size());
    size_t off = 0;
    while (off < pkt.size()) {
        int n = static_cast<int>(::send(static_cast<int>(sock_), reinterpret_cast<const char*>(&pkt[off]), static_cast<int>(pkt.size() - off), 0));
        if (n <= 0) throw std::runtime_error("send failed");
        off += n;
    }
}

bool Session::exact(void* buf, size_t n, int timeoutSec) {
    auto* p = static_cast<uint8_t*>(buf); size_t got = 0;
    while (got < n) {
        if (closed_) throw std::runtime_error("session closed");
        if (!waitReadable(sock_, timeoutSec * 1000)) { if (got == 0) return false; throw std::runtime_error("timeout inside a message"); }
        int r = static_cast<int>(::recv(static_cast<int>(sock_), reinterpret_cast<char*>(p + got), static_cast<int>(n - got), 0));
        if (r <= 0) throw std::runtime_error("closed by device");
        got += r;
        lastRx_ = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    return true;
}

bool Session::recv(int& msg, std::string& body, int timeoutSec) {
    for (;;) {
        uint8_t h[HDR];
        if (!exact(h, HDR, timeoutSec)) return false;
        msg = static_cast<int>(getLE(h + 14, 2));
        uint32_t n = getLE(h + 16, 4);
        if (n > (64u << 20)) throw std::runtime_error("implausible message length");
        body.assign(n, '\0');
        if (n && !exact(body.data(), n, timeoutSec)) throw std::runtime_error("timeout inside a message");
        if (msg != MSG_KEEPALIVE_REPLY) return true;
    }
}

json Session::recvJson(int timeoutSec) {
    int m; std::string b;
    if (!recv(m, b, timeoutSec)) throw std::runtime_error("no reply from the recorder");
    while (!b.empty() && (b.back() == '\0' || b.back() == '\n')) b.pop_back();
    if (b.empty()) return json::object();
    return json::parse(b, nullptr, false);
}

json Session::config(const std::string& name) {
    send(MSG_CONFIG, {{"Name", name}, {"SessionID", sidStr()}});
    json r = recvJson();
    if (retOf(r) != 100) throw DvripError(retOf(r), name);
    return r.value(name, json());
}

json Session::deviceInformation() {
    send(MSG_DEVICE_INFO, {{"Name", "DeviceInformation"}, {"SessionID", sidStr()}});
    json r = recvJson();
    if (retOf(r) != 100) throw DvripError(retOf(r), "DeviceInformation");
    return r.value("DeviceInformation", json::object());
}

json Session::listQuery(int msg, const std::string& key) {
    send(msg, {{"Name", ""}, {"SessionID", sidStr()}});
    json r = recvJson();
    if (retOf(r) != 100) throw DvripError(retOf(r), key);
    return r.value(key, json::array());
}

json Session::systemQuery(const std::string& name) {
    send(1020, {{"Name", name}, {"SessionID", sidStr()}});
    json r = recvJson();
    if (retOf(r) != 100) throw DvripError(retOf(r), name);
    return r.value(name, json());
}

Sec Session::deviceTime() {
    send(MSG_TIME_QUERY, {{"Name", "OPTimeQuery"}, {"SessionID", sidStr()}});
    json r = recvJson();
    if (retOf(r) != 100) throw DvripError(retOf(r), "OPTimeQuery");
    Sec t; if (!parseDateTime(r.value("OPTimeQuery", ""), t)) throw std::runtime_error("bad OPTimeQuery"); return t;
}

std::vector<uint8_t> Session::recordBitmap(int channel, Sec day) {
    Sec d0 = dayStart(day), d1 = d0 + 86399;
    send(MSG_SEARCH_BY_TIME, {{"Name", "OPFileQuery"}, {"SessionID", sidStr()}, {"OPFileQuery", {
        {"BeginTime", fmtDateTime(d0)}, {"EndTime", fmtDateTime(d1)}, {"HighChannel", 0}, {"LowChannel", channel >= 0 && channel < 32 ? (1u << channel) : 0u},
        {"HighStreamType", "0x00000000"}, {"LowStreamType", "0x00000000"}, {"Sync", 0}, {"Type", "h264"}, {"Event", "*"}}}});
    int m; std::string b;
    if (!recv(m, b, 10)) throw std::runtime_error("no reply from the recorder");
    if (!b.empty() && b[0] == '{') {                                // a JSON error reply (a binary record count of 123 also starts with '{', so it must parse as an object with Ret)
        std::string t = b; while (!t.empty() && (t.back() == '\0' || t.back() == '\n')) t.pop_back();
        json j = json::parse(t, nullptr, false);
        if (j.is_object() && j.contains("Ret")) throw DvripError(retOf(j), "search by time");
    }
    if (b.size() < 4) return {};                                   // nothing recorded in the window
    uint32_t n = getLE(reinterpret_cast<const uint8_t*>(b.data()), 4);
    for (uint32_t i = 0; i < n; i++) {
        size_t o = 4 + static_cast<size_t>(i) * 724;
        if (o + 724 > b.size()) break;
        if (getLE(reinterpret_cast<const uint8_t*>(b.data()) + o, 4) != static_cast<uint32_t>(channel)) continue;
        std::vector<uint8_t> out(1440);
        for (int k = 0; k < 720; k++) { uint8_t v = static_cast<uint8_t>(b[o + 4 + k]); out[k * 2] = v & 15; out[k * 2 + 1] = v >> 4; }
        return out;
    }
    return {};
}
