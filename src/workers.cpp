#include "workers.hpp"
#include "demo.hpp"
#include <chrono>
#include <cmath>

using Clock = std::chrono::steady_clock;
static const char* kStreams[] = {"Extra1", "Main"};

static void sleepUnless(const std::atomic<bool>& stop, int ms) {
    for (int i = 0; i < ms / 100 && !stop; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
}
static int retOfJson(const json& r) { if (!r.contains("Ret")) return -1; return r["Ret"].is_string() ? std::atoi(r["Ret"].get<std::string>().c_str()) : r["Ret"].get<int>(); }

// ================= LiveWorker =================
LiveWorker::LiveWorker(const Device& d, int channel, bool mainStream) : dev_(d), ch_(channel), main_(mainStream) { th_ = std::thread([this] { run(); }); }
LiveWorker::~LiveWorker() {
    stop_ = true;
    { std::lock_guard<std::mutex> g(sm_); if (cur_) cur_->close(); }
    if (th_.joinable()) th_.join();
}

// ---- demo mode: no network, a test card instead of video ----
extern const char* const kDemoDetails;
static void sleepStep(const std::atomic<bool>& stop, int ms) { for (int t = 0; t < ms && !stop; t += 20) std::this_thread::sleep_for(std::chrono::milliseconds(20)); }

void LiveWorker::run() {
    if (demoMode()) {
        int cw = main_ ? 960 : 480, chh = main_ ? 540 : 270;
        auto base = makeTestCard(cw, chh, "CH " + std::to_string(ch_ + 1), 0);
        width = cw; height = chh; hevc = true; fps = 5; link = Link::Live;
        for (int tick = 0; !stop_; tick++) {
            if (!paused) {
                auto img = std::make_shared<RgbaImage>(base); int bx0 = static_cast<int>(cw * 0.12), bx1 = static_cast<int>(cw * 0.88), mw = std::max(6, cw / 40), mx = bx0 + (tick * (cw / 60 + 1)) % std::max(1, bx1 - bx0 - mw);
                for (int y = static_cast<int>(chh * 0.86); y < static_cast<int>(chh * 0.90); y++) for (int x = bx0; x < bx1; x++) { uint8_t* p = &img->px[(static_cast<size_t>(y) * cw + x) * 4]; bool in = x >= mx && x < mx + mw; p[0] = in ? 255 : 40; p[1] = in ? 176 : 40; p[2] = in ? 32 : 40; }
                frames.set(img);
            }
            sleepStep(stop_, 200);
        }
        return;
    }
    int backoff = 2;
    while (!stop_) {
        try {
            link = Link::Connecting;
            Session s(dev_.host, dev_.port, dev_.user, dev_.password, 8, 10);
            CurGuard cg{sm_, cur_};
            { std::lock_guard<std::mutex> g(sm_); cur_ = &s; if (stop_) s.close(); }
            json par = {{"Channel", ch_}, {"CombinMode", "NONE"}, {"StreamType", kStreams[main_ ? 1 : 0]}, {"TransMode", "TCP"}};
            auto mon = [&](int msg, const char* action) { s.send(msg, {{"Name", "OPMonitor"}, {"SessionID", s.sidStr()}, {"OPMonitor", {{"Action", action}, {"Parameter", par}}}}); };
            mon(MSG_MON_CLAIM, "Claim");
            json r = s.recvJson();
            if (retOfJson(r) != 100) throw DvripError(retOfJson(r), "claim");
            mon(MSG_MON_START, "Start");
            FrameParser parser; VideoDecoder dec(1, main_ ? 1920 : 960);
            StreamFrame f; RgbaImage img;
            auto t0 = Clock::now(); int cnt = 0; bool any = false, resync = false;
            while (!stop_) {
                int msg; std::string body;
                if (!s.recv(msg, body, 10)) throw std::runtime_error("no data for 10 s");
                if (msg != MSG_MON_DATA || body.empty()) continue;
                parser.push(body.data(), body.size());
                while (parser.next(f)) {
                    if (!f.video()) continue;
                    if (paused) { resync = true; continue; }          // hidden: do not decode; wait for the next I-frame when shown again
                    if (resync) { if (!f.iframe()) continue; resync = false; dec.reset(); }
                    if (dec.feed(f, img)) {
                        width = img.w; height = img.h; hevc = dec.codecIsHevc();
                        frames.set(std::make_shared<RgbaImage>(std::move(img))); img = RgbaImage();
                        if (!any) { any = true; link = Link::Live; backoff = 2; error.set(""); }
                        cnt++;
                    }
                }
                auto now = Clock::now();
                if (now - t0 >= std::chrono::seconds(2)) { fps = static_cast<int>(std::lround(cnt / std::chrono::duration<double>(now - t0).count())); cnt = 0; t0 = now; }
            }
            try { mon(MSG_MON_START, "Stop"); } catch (...) {}
        } catch (const DvripError& e) {
            if (stop_) break;
            link = Link::Error;
            if (isAuthFailure(e.ret)) { error.set(authMessage(e.ret)); fps = 0; return; }      // do not hammer the recorder with a wrong password
            error.set(e.what());
        } catch (const std::exception& e) {
            if (stop_) break;
            link = Link::Error; error.set(e.what());
        }
        fps = 0;
        sleepUnless(stop_, backoff * 1000);
        backoff = std::min(backoff * 2, 15);
    }
}

// ================= PlaybackWorker =================
static const char* kDummy = "/idea0/2015-10-20/001/00.00.00-00.00.09[H][@bff][0].h264";

PlaybackWorker::PlaybackWorker(const Device& d, int channel, Sec begin, Sec end) : dev_(d), ch_(channel), winBegin_(begin), winEnd_(end) {
    posBase_ = static_cast<double>(begin);
    th_ = std::thread([this] { run(); });
}
PlaybackWorker::~PlaybackWorker() {
    stop_ = true;
    { std::lock_guard<std::mutex> g(sm_); if (cur_) cur_->close(); }
    if (th_.joinable()) th_.join();
}

double PlaybackWorker::rate() const {
    switch (level_) { case -4: return 0.2; case -3: return 0.25; case -2: return 0.33; case -1: return 0.5; case 0: return 1.0; case 1: return 2.0; case 2: return 3.3; case 3: return 5.1; default: return 11.0; }
}
Sec PlaybackWorker::position() const {
    std::lock_guard<std::mutex> g(pm_);
    if (paused_ || seekPending_) return static_cast<Sec>(posBase_);
    return static_cast<Sec>(posBase_ + std::chrono::duration<double>(Clock::now() - posWall_).count() * rate());
}

void PlaybackWorker::act(const char* action, int level) {
    std::lock_guard<std::mutex> g(sm_);
    if (!cur_) return;
    json par = {{"PlayMode", "ByTime"}, {"FileName", kDummy}, {"Channel", ch_}, {"StreamType", 0}, {"Value", std::abs(level)}, {"TransMode", "TCP"}};
    Sec b = std::string(action) == "Locate" ? target_.load() : winBegin_.load();
    try {
        cur_->send(MSG_PLAY_START, {{"Name", "OPPlayBack"}, {"SessionID", cur_->sidStr()}, {"OPPlayBack", {
            {"Action", action}, {"Parameter", par}, {"StartTime", fmtDateTime(b)}, {"EndTime", fmtDateTime(winEnd_)}}}}, ch_);
    } catch (...) {}
}

void PlaybackWorker::pause() { if (paused_) return; setPos(static_cast<double>(position())); paused_ = true; act("Pause"); }
void PlaybackWorker::resume() { if (!paused_) return; paused_ = false; setPos(posBase_); act("Continue"); }
void PlaybackWorker::setSpeed(int level) {
    level = std::max(-4, std::min(4, level));
    setPos(static_cast<double>(position())); level_ = level;
    act(level > 0 ? "Fast" : "Slow", level);
}
void PlaybackWorker::seek(Sec when) {
    when = std::max(dayStart(winEnd_), std::min(when, winEnd_ - 1));
    target_ = when; setPos(static_cast<double>(when)); seekAt_ = Clock::now(); seekPending_ = true; paused_ = false;
    if (when >= winBegin_) act("Locate");          // Locate inside the claimed window (StartTime = target_)
    else { restartTo_ = when; restart_ = true; }   // earlier than the window start: reopen the stream from there
}

void PlaybackWorker::run() {
    if (demoMode()) {
        link = Link::Live; int tick = 0;
        while (!stop_) {
            if (restart_) { restart_ = false; winBegin_ = restartTo_.load(); setPos(static_cast<double>(restartTo_.load())); }
            if (seekPending_) { sleepStep(stop_, 250); seekPending_ = false; }
            Sec p = position(); if (p >= winEnd_) { ended = true; }
            Civil cv = fromSec(p); char t[16]; snprintf(t, sizeof t, "%02d:%02d:%02d", cv.h, cv.mi, cv.s);
            frames.set(std::make_shared<RgbaImage>(makeTestCard(960, 540, t, tick++)));
            sleepStep(stop_, 300);
        }
        return;
    }
    while (!stop_) {
        try {
            link = Link::Connecting; ended = false;
            Session s(dev_.host, dev_.port, dev_.user, dev_.password, 8, 10);
            CurGuard cg{sm_, cur_};
            { std::lock_guard<std::mutex> g(sm_); cur_ = &s; if (stop_) s.close(); }
            json par = {{"PlayMode", "ByTime"}, {"FileName", kDummy}, {"Channel", ch_}, {"StreamType", 0}, {"Value", 0}, {"TransMode", "TCP"}};
            auto pb = [&](int msg, const char* action, Sec begin) {
                s.send(msg, {{"Name", "OPPlayBack"}, {"SessionID", s.sidStr()}, {"OPPlayBack", {
                    {"Action", action}, {"Parameter", par}, {"StartTime", fmtDateTime(begin)}, {"EndTime", fmtDateTime(winEnd_)}}}}, ch_);
            };
            pb(MSG_PLAY_CLAIM, "Claim", winBegin_);
            json r = s.recvJson();
            if (retOfJson(r) != 100) throw DvripError(retOfJson(r), "claim");
            pb(MSG_PLAY_START, "Start", winBegin_);
            seekPending_ = true; target_ = winBegin_.load(); seekAt_ = Clock::now(); level_ = 0; paused_ = false;
            FrameParser parser; VideoDecoder dec(2, 1920);
            StreamFrame f; RgbaImage img; bool any = false;
            auto lastData = Clock::now();
            while (!stop_ && !restart_) {
                int msg; std::string body;
                if (!s.recv(msg, body, 1)) {
                    if (paused_ || ended) { lastData = Clock::now(); continue; }
                    // a stalled link must surface also after the first picture (the position clock would keep running over a frozen image)
                    if (Clock::now() - lastData > std::chrono::seconds(any ? 20 : 15) && !(any && position() >= winEnd_ - 5)) throw std::runtime_error("no data from the recorder for 20 s");
                    continue;
                }
                lastData = Clock::now();
                if (body.empty()) { ended = true; continue; }
                if (msg != MSG_PLAY_DATA) continue;
                parser.push(body.data(), body.size());
                while (parser.next(f)) {
                    if (!f.video()) continue;
                    if (seekPending_) {                       // after (re)start / locate wait for the restarted stream's I-frame
                        bool near = f.iframe() && f.hasTime && std::llabs(f.time - target_) <= 30;
                        bool late = f.iframe() && Clock::now() - seekAt_ > std::chrono::seconds(4);
                        if (!(near || late)) continue;
                        dec.reset();
                        seekPending_ = false; setPos(static_cast<double>(f.hasTime ? f.time : target_.load()));
                    } else if (f.iframe() && f.hasTime) {
                        double expect = static_cast<double>(position());
                        if (std::fabs(expect - static_cast<double>(f.time)) > 2.0) setPos(static_cast<double>(f.time));   // follow the recorder clock
                    }
                    if (dec.feed(f, img)) {
                        frames.set(std::make_shared<RgbaImage>(std::move(img))); img = RgbaImage();
                        if (!any) { any = true; hadFrames_ = true; link = Link::Live; error.set(""); }
                    }
                }
            }
            if (restart_ && !stop_) {                         // reopen from an earlier time (a seek before the window start)
                try { pb(MSG_PLAY_START, "Stop", winBegin_); } catch (...) {}
                winBegin_ = restartTo_.load(); restart_ = false; posBase_ = static_cast<double>(winBegin_.load()); paused_ = false;
                { std::lock_guard<std::mutex> g(sm_); cur_ = nullptr; }
                continue;
            }
            try { pb(MSG_PLAY_START, "Stop", winBegin_); } catch (...) {}
        } catch (const DvripError& e) {
            if (stop_) break;
            link = Link::Error;
            if (isAuthFailure(e.ret)) { error.set(authMessage(e.ret)); return; }
            error.set(e.what());
            resumeAfterError(); sleepUnless(stop_, 3000);
        } catch (const std::exception& e) {
            if (stop_) break;
            link = Link::Error; error.set(e.what());
            resumeAfterError(); sleepUnless(stop_, 3000);
        }
    }
}

// After a dropped link the stream is claimed again at the position reached, not at the start of the original window.
void PlaybackWorker::resumeAfterError() {
    if (!hadFrames_) return;
    Sec p = std::max(dayStart(winEnd_), std::min(position(), winEnd_ - 1));
    winBegin_ = p; setPos(static_cast<double>(p));
}

// ================= AlarmWorker =================
AlarmWorker::AlarmWorker(const Device& d) : dev_(d) { th_ = std::thread([this] { run(); }); }
AlarmWorker::~AlarmWorker() {
    stop_ = true;
    { std::lock_guard<std::mutex> g(sm_); if (cur_) cur_->close(); }
    if (th_.joinable()) th_.join();
}
std::vector<AlarmEvent> AlarmWorker::drain() { std::lock_guard<std::mutex> g(qm_); std::vector<AlarmEvent> o; o.swap(q_); return o; }

void AlarmWorker::run() {
    if (demoMode()) {
        link = Link::Live;
        struct Ev { int at; int ch; const char* ev; const char* st; };
        static const Ev evs[] = {{1500, 1, "VideoMotion", "Start"}, {3000, 4, "HumanDetect", "Start"}, {9000, 1, "VideoMotion", "Stop"}, {12000, 4, "HumanDetect", "Stop"}};
        for (const Ev& e : evs) {
            sleepStep(stop_, e.at - 0); if (stop_) return;
            AlarmEvent a; a.deviceId = dev_.id; a.channel = e.ch; a.event = e.ev; a.status = e.st; a.time = localNowSec();
            std::lock_guard<std::mutex> g(qm_); q_.push_back(a);
        }
        while (!stop_) sleepStep(stop_, 200);
        return;
    }
    int backoff = 3;
    while (!stop_) {
        try {
            link = Link::Connecting;
            Session s(dev_.host, dev_.port, dev_.user, dev_.password, 8, 10);
            CurGuard cg{sm_, cur_};
            { std::lock_guard<std::mutex> g(sm_); cur_ = &s; if (stop_) s.close(); }
            s.send(MSG_ALARM_SET, {{"Name", ""}, {"SessionID", s.sidStr()}});
            json r = s.recvJson();
            if (retOfJson(r) != 100) throw DvripError(retOfJson(r), "alarm subscribe");
            link = Link::Live; backoff = 3;
            while (!stop_) {
                int msg; std::string body;
                if (!s.recv(msg, body, 2)) { if (s.idleMs() > 45000) throw std::runtime_error("no sign of life from the recorder for 45 s"); continue; }
                if (msg != MSG_ALARM_INFO) continue;
                while (!body.empty() && (body.back() == '\0' || body.back() == '\n')) body.pop_back();
                json j = json::parse(body, nullptr, false);
                if (!j.is_object() || !j.contains("AlarmInfo")) continue;
                const json& i = j["AlarmInfo"];
                AlarmEvent e; e.deviceId = dev_.id;
                try {
                    auto ch = i.find("Channel"); if (ch == i.end()) continue;
                    e.channel = ch->is_string() ? std::stoi(ch->get<std::string>()) : ch->get<int>();
                    if (e.channel < 0 || e.channel > 255) continue;
                    auto ev = i.find("Event"), stt = i.find("Status"), tm = i.find("StartTime");
                    e.event = ev != i.end() && ev->is_string() ? ev->get<std::string>() : ""; e.status = stt != i.end() && stt->is_string() ? stt->get<std::string>() : "";
                    if (tm == i.end() || !tm->is_string() || !parseDateTime(tm->get<std::string>(), e.time)) continue;
                } catch (...) { continue; }
                std::lock_guard<std::mutex> g(qm_); q_.push_back(e);
            }
        } catch (const DvripError& e) {
            if (stop_) break;
            link = Link::Error;
            if (isAuthFailure(e.ret)) return;                  // wrong password: stop instead of retrying until the account is blocked
        } catch (const std::exception&) {
            if (stop_) break;
            link = Link::Error;
        }
        sleepUnless(stop_, backoff * 1000);
        backoff = std::min(backoff * 2, 30);
    }
}

// ================= one-off queries =================
void fetchDeviceInfo(const Device& d, std::shared_ptr<DeviceInfo> info) {
    if (demoMode()) {
        { std::lock_guard<std::mutex> g(info->m); info->names.clear(); for (int i = 1; i <= 10; i++) info->names.push_back("Camera " + std::to_string(i)); info->error.clear(); }
        info->clockOffset = 0; info->channels = 10; info->link = Link::Live; return;
    }
    info->link = Link::Connecting;
    std::thread([d, info] {
        try {
            Session s(d.host, d.port, d.user, d.password, 8, 0);
            json di = s.deviceInformation();
            int n = di.contains("RecordState") ? static_cast<int>(di["RecordState"].size()) : 0;
            std::vector<std::string> names;
            try { json vw = s.config("AVEnc.VideoWidget"); for (auto& e : vw) names.push_back(e.value("ChannelTitle", json::object()).value("Name", "")); } catch (...) {}
            try { info->clockOffset = s.deviceTime() - localNowSec(); } catch (...) {}
            { std::lock_guard<std::mutex> g(info->m); info->names = names; info->error.clear(); }
            info->channels = n > 0 ? n : static_cast<int>(names.size());
            info->link = Link::Live;
        } catch (const std::exception& e) {
            { std::lock_guard<std::mutex> g(info->m); info->error = e.what(); }
            info->link = Link::Error;
        }
    }).detach();
}

void fetchDayMap(const Device& d, int channel, Sec day, std::shared_ptr<DayMap> out) {
    out->channel = channel; out->day = day; out->deviceId = d.id;
    if (demoMode()) { out->minutes = demoDayMap(channel, day); out->done = true; return; }
    std::thread([d, channel, day, out] {
        try { Session s(d.host, d.port, d.user, d.password, 8, 0); out->minutes = s.recordBitmap(channel, day); }
        catch (const DvripError& e) { if (e.ret != 119) out->error = e.what(); }
        catch (const std::exception& e) { out->error = e.what(); }
        out->done = true;
    }).detach();
}

void fetchRecorderDetails(const Device& d, int channels, std::shared_ptr<RecorderDetails> out) {
    if (demoMode()) {
        std::thread([out] {
            json all = json::parse(kDemoDetails, nullptr, false);
            if (all.is_array()) for (auto& kv : all) { std::this_thread::sleep_for(std::chrono::milliseconds(15)); std::lock_guard<std::mutex> g(out->m); out->sections.emplace_back(kv[0].get<std::string>(), kv[1]); }
            out->done = true;
        }).detach();
        return;
    }
    std::thread([d, channels, out] {
        try {
            Session s(d.host, d.port, d.user, d.password, 8, 0);
            auto add = [&](const std::string& name, const std::function<json()>& get) {
                json v;
                try { v = get(); } catch (const DvripError& e) { v = {{"error", e.ret == 607 ? "not available on this recorder (Ret 607)" : e.what()}}; }
                catch (const std::exception& e) { v = {{"error", e.what()}}; if (s.closed()) throw; }
                std::lock_guard<std::mutex> g(out->m); out->sections.emplace_back(name, v);
            };
            int nch = channels;
            add("DeviceInformation", [&] { json di = s.deviceInformation(); if (nch <= 0 && di.contains("RecordState")) nch = static_cast<int>(di["RecordState"].size()); return di; });
            add("SystemInfo", [&] { return s.systemQuery("SystemInfo"); });
            add("StorageInfo", [&] { return s.systemQuery("StorageInfo"); });
            add("Users", [&] {                                  // credential hashes are removed right here and never stored
                json u = s.listQuery(1472, "Users");
                for (auto& e : u) if (e.is_object()) for (const char* f : {"Password", "PasswordV2", "Deraup", "NoMD5"}) e.erase(f);
                return u; });
            add("Groups", [&] { return s.listQuery(1474, "Groups"); });
            add("RecorderTime", [&] { Sec t = s.deviceTime(); return json{{"RecorderClock", fmtDateTime(t)}, {"DifferenceToThisPC_s", t - localNowSec()}}; });
            for (const char* n : {"General.General", "General.Location", "NetWork.NetCommon", "NetWork.NetDHCP", "NetWork.NetDNS", "NetWork.NetNTP", "NetWork.ChnStatus", "NetWork.RemoteDeviceV3", "Record", "Storage"})
                add(n, [&] { return s.config(n); });
            for (int c = 0; c < nch; c++) add("NetUse.DigitalEncode.[" + std::to_string(c) + "]", [&] { return s.config("NetUse.DigitalEncode.[" + std::to_string(c) + "]"); });
        } catch (const std::exception& e) { std::lock_guard<std::mutex> g(out->m); out->error = e.what(); }
        out->done = true;
    }).detach();
}

void testConnection(const Device& d, std::shared_ptr<ConnTest> out) {
    if (demoMode()) {
        std::thread([out] {
            for (const char* s : {"Connect and log in", "Read device information", "Read recorder clock"}) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250)); std::lock_guard<std::mutex> g(out->m);
                out->steps.push_back({true, s, std::string(s) == "Connect and log in" ? "demo mode, 0 ms" : std::string(s) == "Read device information" ? "10 channels" : "demo clock"});
            }
            out->done = true;
        }).detach();
        return;
    }
    std::thread([d, out] {
        auto add = [&](bool ok, const std::string& what, const std::string& detail) { std::lock_guard<std::mutex> g(out->m); out->steps.push_back({ok, what, detail}); };
        auto t0 = std::chrono::steady_clock::now();
        try {
            Session s(d.host, d.port, d.user, d.password, 8, 0);
            int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
            add(true, "Connect and log in", std::to_string(ms) + " ms");
            try { json di = s.deviceInformation(); int n = di.contains("RecordState") ? static_cast<int>(di["RecordState"].size()) : 0;
                  add(true, "Read device information", std::to_string(n) + " channels, firmware " + di.value("Version", "?")); }
            catch (const std::exception& e) { add(false, "Read device information", e.what()); }
            try { Sec t = s.deviceTime(); add(true, "Read recorder clock", fmtDateTime(t) + " (" + std::to_string(t - localNowSec()) + " s vs this computer)"); }
            catch (const std::exception& e) { add(false, "Read recorder clock", e.what()); }
        } catch (const DvripError& e) {
            std::string hint;
            switch (e.ret) {
            case 203: case 106: hint = "Wrong user name or password."; break;
            case 205: hint = "Login refused: the user may not exist, or the account or this address is blocked."; break;
            case 104: hint = "This user is already logged in and the recorder does not allow a second session."; break;
            case 107: hint = "This user has no permission to log in this way."; break;
            default: hint = "The recorder refused the login (see the code)."; }
            add(true, "Connect", "port " + std::to_string(d.port) + " is open");
            add(false, "Log in", std::string(e.what()) + ". " + hint);
        } catch (const std::exception& e) {
            std::string w = e.what(), hint;
            if (w.find("cannot resolve") != std::string::npos) hint = "The address cannot be resolved: check the host name or IP address.";
            else if (w.find("cannot connect") != std::string::npos) hint = "The connection was refused or nobody answered within 8 s: check the address, the port (usually 34567), the network and that the recorder is on.";
            else hint = "The recorder closed the connection or did not answer.";
            add(false, "Connect", w + ". " + hint);
        }
        out->done = true;
    }).detach();
}
