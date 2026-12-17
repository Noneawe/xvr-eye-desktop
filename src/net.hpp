// DVRIP client (plain login), ported from the project's verified Python implementation (xmeye_dvrip.py). Read-only operations only.
#pragma once
#include "util.hpp"
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

struct DvripError : std::runtime_error {
    int ret;
    DvripError(int r, const std::string& what) : std::runtime_error(what + " (Ret " + std::to_string(r) + ")"), ret(r) {}
};

enum : int {
    MSG_LOGIN = 1000, MSG_KEEPALIVE = 1006, MSG_KEEPALIVE_REPLY = 1007, MSG_MON_START = 1410, MSG_MON_DATA = 1412, MSG_MON_CLAIM = 1413,
    MSG_PLAY_START = 1420, MSG_PLAY_DATA = 1422, MSG_PLAY_CLAIM = 1424, MSG_CONFIG = 1042, MSG_TIME_QUERY = 1452, MSG_SEARCH_BY_TIME = 1444,
    MSG_ALARM_SET = 1500, MSG_ALARM_INFO = 1504, MSG_DEVICE_INFO = 2088,
};

class Session {
public:
    Session(const std::string& host, int port, const std::string& user, const std::string& password, int timeoutSec = 8, int keepaliveSec = 10);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    void send(int msg, const json& payload, int channel = 0);
    // Reads one message (keepalive replies are skipped). Returns false when the receive timeout expired (no data), throws on a closed link.
    bool recv(int& msg, std::string& body, int timeoutSec = 10);
    json recvJson(int timeoutSec = 10);
    void close();                          // thread-safe; unblocks a reader in another thread
    bool closed() const { return closed_; }
    int64_t idleMs() const;                // milliseconds since the last byte (any message, keepalive replies included) arrived
    std::string sidStr() const;

    // read-only queries
    json config(const std::string& name);
    json deviceInformation();
    json listQuery(int msg, const std::string& key);   // 1472 Users, 1474 Groups (empty-name request); Users contain credential hashes: callers must strip them
    json systemQuery(const std::string& name);       // 1020: SystemInfo, StorageInfo (read-only status)
    Sec deviceTime();
    // The recorder's own per-minute day map: 1440 values (bit0 recorded, bit1 motion). Empty when nothing is recorded that day.
    std::vector<uint8_t> recordBitmap(int channel, Sec day);

private:
    bool exact(void* buf, size_t n, int timeoutSec);
    intptr_t sock_ = -1;
    uint32_t sid_ = 0, seq_ = 0;
    std::mutex sendLock_;
    std::atomic<bool> closed_{false};
    std::atomic<int64_t> lastRx_{0};
    void closeFd();
    std::thread keep_;
};
