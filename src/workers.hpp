// Background workers: live view, playback, alarm listener and a recorder info query. Each owns its Session(s) and thread.
#pragma once
#include "net.hpp"
#include "video.hpp"
#include <deque>
#include <functional>
#include <memory>

struct Device {
    std::string id, name, host, user, password;
    int port = 34567;
};

enum class Link { Idle, Connecting, Live, Error };

// Clears the worker's "current session" pointer before the Session it points to is destroyed (declare it right after the Session).
struct CurGuard { std::mutex& m; Session*& cur; ~CurGuard() { std::lock_guard<std::mutex> g(m); cur = nullptr; } };

// Login refusals (wrong password, unknown user, blocked account) must not be retried in a loop: that can lock the account on the recorder.
inline bool isAuthFailure(int ret) { return ret == 203 || ret == 205 || ret == 106 || ret == 104 || ret == 107; }
inline std::string authMessage(int ret) { return ret == 205 ? "Login refused (Ret 205): unknown user, or the account/address is blocked" : "Wrong user name or password (Ret " + std::to_string(ret) + ")"; }

// Destroys a worker on a helper thread: the destructor joins a thread that may sit in a connect that cannot be interrupted for several seconds.
template <class T> void reapAsync(std::unique_ptr<T>& p) { if (!p) return; T* raw = p.release(); std::thread([raw] { delete raw; }).detach(); }

// Latest decoded picture shared between a worker thread and the UI thread.
class FrameBox {
public:
    void set(std::shared_ptr<RgbaImage> p) { std::lock_guard<std::mutex> g(m_); img_ = std::move(p); serial_++; }
    std::shared_ptr<RgbaImage> get(uint64_t& serial) const { std::lock_guard<std::mutex> g(m_); serial = serial_; return img_; }
private:
    mutable std::mutex m_;
    std::shared_ptr<RgbaImage> img_;
    uint64_t serial_ = 0;
};

class StatusText {
public:
    void set(const std::string& s) { std::lock_guard<std::mutex> g(m_); s_ = s; }
    std::string get() const { std::lock_guard<std::mutex> g(m_); return s_; }
private:
    mutable std::mutex m_;
    std::string s_;
};

// ---- live view: one Session per camera and stream, reconnects with a back-off ----
class LiveWorker {
public:
    LiveWorker(const Device& d, int channel, bool mainStream);
    ~LiveWorker();
    FrameBox frames;
    StatusText error;
    std::atomic<Link> link{Link::Connecting};
    std::atomic<int> fps{0};
    std::atomic<int> width{0}, height{0};
    std::atomic<bool> hevc{false};
    std::atomic<bool> paused{false};     // true while the live view is hidden: frames are not decoded
private:
    void run();
    Device dev_; int ch_; bool main_;
    std::atomic<bool> stop_{false};
    std::mutex sm_; Session* cur_ = nullptr;
    std::thread th_;
};

// ---- playback of one channel by time (read only): claim a window, start, pause/continue/locate/speed ----
class PlaybackWorker {
public:
    // The window is [begin, end] of the recorder clock; playback starts at `begin`.
    PlaybackWorker(const Device& d, int channel, Sec begin, Sec end);
    ~PlaybackWorker();
    FrameBox frames;
    StatusText error;
    std::atomic<Link> link{Link::Connecting};
    std::atomic<bool> ended{false};
    void pause();
    void resume();
    void seek(Sec when);                  // locates inside the window; before the window start the stream is reopened
    void setSpeed(int level);             // -4..4 as the protocol (Slow for <= 0, Fast for > 0)
    double rate() const;                  // real speed factor for the position clock
    Sec position() const;                 // estimated recorder-clock position
    bool paused() const { return paused_; }
    bool seeking() const { return seekPending_; }
private:
    void run();
    void resumeAfterError();
    void act(const char* action, int level = 0);
    Device dev_; int ch_; std::atomic<Sec> winBegin_; Sec winEnd_;
    std::atomic<bool> stop_{false}, paused_{false}, seekPending_{false}, restart_{false}, hadFrames_{false};
    std::atomic<Sec> restartTo_{0};
    std::atomic<int> level_{0};
    mutable std::mutex pm_;                // protects the position clock
    double posBase_ = 0; std::chrono::steady_clock::time_point posWall_ = std::chrono::steady_clock::now();
    std::atomic<Sec> target_{0}; std::chrono::steady_clock::time_point seekAt_;
    std::mutex sm_; Session* cur_ = nullptr;
    std::thread th_;
    void setPos(double base) { std::lock_guard<std::mutex> g(pm_); posBase_ = base; posWall_ = std::chrono::steady_clock::now(); }
};

// ---- alarm push listener of one recorder ----
struct AlarmEvent { std::string deviceId; int channel = 0; std::string event, status; Sec time = 0; };

class AlarmWorker {
public:
    explicit AlarmWorker(const Device& d);
    ~AlarmWorker();
    std::vector<AlarmEvent> drain();
    std::atomic<Link> link{Link::Connecting};
private:
    void run();
    Device dev_;
    std::atomic<bool> stop_{false};
    std::mutex sm_; Session* cur_ = nullptr;
    std::mutex qm_; std::vector<AlarmEvent> q_;
    std::thread th_;
};

// ---- recorder info (channel count, names, clock) fetched in the background ----
struct DeviceInfo {
    std::atomic<Link> link{Link::Idle};
    std::atomic<int> channels{0};
    std::atomic<int64_t> clockOffset{0};         // recorder clock minus this PC's clock, seconds
    mutable std::mutex m;
    std::vector<std::string> names;
    std::string error;
    std::string name(int ch) const { std::lock_guard<std::mutex> g(m); return ch >= 0 && ch < static_cast<int>(names.size()) && !names[ch].empty() ? names[ch] : "Ch " + std::to_string(ch + 1); }
    std::string err() const { std::lock_guard<std::mutex> g(m); return error; }
};
void fetchDeviceInfo(const Device& d, std::shared_ptr<DeviceInfo> info);   // runs a detached thread

// ---- day map of one channel (record bitmap), fetched in the background ----
struct DayMap {
    std::atomic<bool> done{false};
    std::vector<uint8_t> minutes;                // 1440 or empty
    std::string error;
    int channel = 0; Sec day = 0; std::string deviceId;
};
void fetchDayMap(const Device& d, int channel, Sec day, std::shared_ptr<DayMap> out);

// ---- read-only snapshot of a recorder's status and settings (for the Recorder tab) ----
struct RecorderDetails {
    std::atomic<bool> done{false};
    mutable std::mutex m;
    std::vector<std::pair<std::string, json>> sections;   // name -> value; failed ones hold {"error": "..."}
    std::string error;
    size_t count() const { std::lock_guard<std::mutex> g(m); return sections.size(); }
    std::vector<std::pair<std::string, json>> snapshot() const { std::lock_guard<std::mutex> g(m); return sections; }
    std::string err() const { std::lock_guard<std::mutex> g(m); return error; }
};
void fetchRecorderDetails(const Device& d, int channels, std::shared_ptr<RecorderDetails> out);

// ---- connection test: reports every step so that the user sees where it fails ----
struct ConnTest {
    struct Step { bool ok; std::string what, detail; };
    std::atomic<bool> done{false};
    mutable std::mutex m;
    std::vector<Step> steps;
    std::vector<Step> snapshot() const { std::lock_guard<std::mutex> g(m); return steps; }
};
void testConnection(const Device& d, std::shared_ptr<ConnTest> out);     // detached thread, read-only queries only
