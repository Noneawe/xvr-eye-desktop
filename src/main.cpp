// XVR Eye Desktop client: multi-recorder live grid, playback with a two-level timeline, alarm list. Read-only towards the recorders.
#include "config.hpp"
#include "export.hpp"
#include "i18n.hpp"
#include "workers.hpp"
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>

namespace fs = std::filesystem;
using Clk = std::chrono::steady_clock;

// ---------------------------------------------------------------- textures
struct Tex {
    GLuint id = 0; int w = 0, h = 0; uint64_t serial = 0;
    void update(const FrameBox& box) {
        uint64_t s; auto img = box.get(s);
        if (!img || s == serial) return;
        serial = s;
        if (!id) { glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); }
        else glBindTexture(GL_TEXTURE_2D, id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        if (img->w != w || img->h != h) { glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img->w, img->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img->px.data()); w = img->w; h = img->h; }
        else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, img->px.data());
        last = img;
    }
    std::shared_ptr<RgbaImage> last;     // for snapshots
    void free() { if (id) glDeleteTextures(1, &id); id = 0; w = h = 0; serial = 0; last.reset(); }
};

// ---------------------------------------------------------------- app state
struct App {
    Config cfg; std::string dir;
    std::map<std::string, std::shared_ptr<DeviceInfo>> info;
    std::map<std::string, std::unique_ptr<AlarmWorker>> alarmW;
    struct LiveSlot { std::unique_ptr<LiveWorker> w; Tex tex; };
    std::map<std::string, LiveSlot> live;
    struct AlarmRow { AlarmEvent e; };
    std::vector<AlarmEvent> alarms;                       // newest last
    std::map<std::string, double> flash;                  // "dev:ch" -> ImGui time of the last alarm start
    int page = 0, maxCam = -1;                            // maxCam: index in cfg.cams shown alone (main stream)
    double tourAt = 0;
    std::string toast; double toastUntil = 0;
    bool wantTabPlayback = false;
    // device editor
    bool editOpen = false; int editIdx = -1; Device edit; char bName[64], bHost[128], bUser[64], bPass[64]; int bPort = 34567;
    // playback
    std::string pbDev; int pbCh = 0; Sec pbDay = 0, pbPending = 0; bool pbPendingSet = false;
    std::shared_ptr<DayMap> pbMap; std::unique_ptr<PlaybackWorker> pbW; Tex pbTex;
    int zoomIdx = 0; Sec zoomStart = 0;                   // zoom window start (recorder clock), spans {off,60,15,5} minutes
    bool scrubbing = false; Sec scrubAt = 0;
    bool recentOpen = false;
    int speedIdx = 1;
    // export dialog
    bool exportOpen = false; char xStart[16] = "", xEnd[16] = "", xPath[512] = ""; bool xAudio = true, xFast = true; std::unique_ptr<ExportJob> xJob; std::string xError;
};
static App A;

static Device* findDev(const std::string& id) { for (auto& d : A.cfg.devices) if (d.id == id) return &d; return nullptr; }
static std::shared_ptr<DeviceInfo> infoOf(const std::string& id) {
    auto& p = A.info[id];
    if (!p) { p = std::make_shared<DeviceInfo>(); if (Device* d = findDev(id)) fetchDeviceInfo(*d, p); }
    return p;
}
static Sec devNow(const std::string& id) { auto it = A.info.find(id); return localNowSec() + (it != A.info.end() ? it->second->clockOffset.load() : 0); }
static void say(const std::string& s) { A.toast = s; A.toastUntil = ImGui::GetTime() + 4; }
static void save() { saveConfig(A.cfg, A.dir); }
static const int kZoom[] = {0, 60, 15, 5};                // minutes shown in the magnified bar
static const int kSpeedLevel[] = {-1, 0, 1, 3, 4};
static const char* kSpeedName[] = {"0.5x", "1x", "2x", "5x", "11x"};

static void startAlarmWorker(const Device& d) { if (!A.alarmW.count(d.id)) A.alarmW[d.id] = std::make_unique<AlarmWorker>(d); }

// ---------------------------------------------------------------- snapshots
static void snapshot(const std::shared_ptr<RgbaImage>& img, const std::string& label) {
    if (!img) return;
    const char* home = std::getenv(
#ifdef _WIN32
        "USERPROFILE"
#else
        "HOME"
#endif
    );
    fs::path dir = fs::path(home ? home : ".") / "Pictures" / "xvr-eye-desktop";
    std::error_code ec; fs::create_directories(dir, ec);
    std::string name = label; for (char& c : name) if (!isalnum(static_cast<unsigned char>(c)) && c != '-') c = '_';
    fs::path p = dir / (name + "_" + fmtDateTime(localNowSec()).substr(0, 19) + ".png");
    std::string s = p.string(); std::replace(s.begin() + static_cast<long>(dir.string().size()), s.end(), ':', '-');
    if (writePng(s, *img)) say(std::string(T("Saved")) + ": " + s); else say("Snapshot failed");
}

// ---------------------------------------------------------------- drawing helpers
static void drawImageFit(ImDrawList* dl, ImVec2 a, ImVec2 b, const Tex& t) {
    dl->AddRectFilled(a, b, IM_COL32(8, 8, 10, 255));
    if (!t.id) return;
    float bw = b.x - a.x, bh = b.y - a.y, s = std::min(bw / t.w, bh / t.h), w = t.w * s, h = t.h * s;
    ImVec2 p0(a.x + (bw - w) / 2, a.y + (bh - h) / 2);
    dl->AddImage(static_cast<ImTextureID>(static_cast<intptr_t>(t.id)), p0, ImVec2(p0.x + w, p0.y + h));
}
static void label(ImDrawList* dl, ImVec2 p, const std::string& s, ImU32 col = IM_COL32(255, 255, 255, 255)) {
    ImVec2 sz = ImGui::CalcTextSize(s.c_str());
    dl->AddRectFilled(ImVec2(p.x - 3, p.y - 1), ImVec2(p.x + sz.x + 3, p.y + sz.y + 1), IM_COL32(0, 0, 0, 160), 3);
    dl->AddText(p, col, s.c_str());
}
static const char* eventName(const std::string& e) {
    if (e.find("Motion") != std::string::npos) return T("Motion");
    if (e.find("Human") != std::string::npos) return T("Human");
    return T("Alarm");
}

// ---------------------------------------------------------------- live view
static std::string liveKey(const CamRef& c, bool mainS) { return c.dev + ":" + std::to_string(c.ch) + (mainS ? ":m" : ":s"); }

static int visibleCount() { return A.maxCam >= 0 ? 1 : A.cfg.grid * A.cfg.grid; }
static int pageCount() { int n = A.cfg.grid * A.cfg.grid; return std::max(1, (static_cast<int>(A.cfg.cams.size()) + n - 1) / n); }

static void reconcileLive() {
    std::map<std::string, CamRef> want;
    if (A.maxCam >= 0 && A.maxCam < static_cast<int>(A.cfg.cams.size())) { const CamRef& c = A.cfg.cams[A.maxCam]; want[liveKey(c, true)] = c; }
    else {
        int n = A.cfg.grid * A.cfg.grid;
        for (int i = 0; i < n; i++) { int k = A.page * n + i; if (k < static_cast<int>(A.cfg.cams.size())) want[liveKey(A.cfg.cams[k], false)] = A.cfg.cams[k]; }
    }
    for (auto it = A.live.begin(); it != A.live.end();) {
        if (!want.count(it->first)) { it->second.tex.free(); it = A.live.erase(it); } else ++it;
    }
    for (auto& [key, c] : want) {
        if (A.live.count(key)) continue;
        Device* d = findDev(c.dev); if (!d) continue;
        A.live[key].w = std::make_unique<LiveWorker>(*d, c.ch, key.back() == 'm');
    }
}

static void tile(int idx, ImVec2 size) {
    ImGui::PushID(idx);
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int n = A.cfg.grid * A.cfg.grid;
    int k = A.maxCam >= 0 ? A.maxCam : A.page * n + idx;
    bool has = k < static_cast<int>(A.cfg.cams.size());
    ImGui::InvisibleButton("tile", size);
    bool hovered = ImGui::IsItemHovered();
    if (!has) {
        dl->AddRectFilled(a, b, IM_COL32(20, 22, 26, 255));
        std::string s = T("Drop a camera here"); ImVec2 ts = ImGui::CalcTextSize(s.c_str());
        dl->AddText(ImVec2(a.x + (size.x - ts.x) / 2, a.y + size.y / 2 - ts.y), IM_COL32(120, 125, 135, 255), s.c_str());
    } else {
        const CamRef& c = A.cfg.cams[k];
        auto it = A.live.find(liveKey(c, A.maxCam >= 0));
        Device* d = findDev(c.dev);
        std::string name = (d ? d->name + " / " : "") + (d ? infoOf(c.dev)->name(c.ch) : std::string("?"));
        if (it != A.live.end() && it->second.w) {
            LiveWorker& w = *it->second.w;
            it->second.tex.update(w.frames);
            drawImageFit(dl, a, b, it->second.tex);
            Link l = w.link;
            std::string st;
            if (l == Link::Connecting && w.error.get().empty()) st = T("Connecting...");
            else if (l != Link::Live) st = std::string(T("Offline")) + ": " + w.error.get();
            if (!st.empty()) { ImVec2 ts = ImGui::CalcTextSize(st.c_str()); label(dl, ImVec2(a.x + (size.x - ts.x) / 2, a.y + size.y / 2), st, IM_COL32(255, 200, 120, 255)); }
            if (l == Link::Live && (hovered || A.maxCam >= 0)) {
                char b2[64]; snprintf(b2, sizeof b2, "%dx%d %s %d fps", w.width.load(), w.height.load(), w.hevc ? "H.265" : "H.264", w.fps.load());
                ImVec2 ts = ImGui::CalcTextSize(b2); label(dl, ImVec2(b.x - ts.x - 8, b.y - ts.y - 6), b2, IM_COL32(200, 220, 255, 255));
            }
        } else dl->AddRectFilled(a, b, IM_COL32(8, 8, 10, 255));
        label(dl, ImVec2(a.x + 6, a.y + 5), name);
        auto f = A.flash.find(c.dev + ":" + std::to_string(c.ch));
        if (f != A.flash.end() && ImGui::GetTime() - f->second < 15) {
            bool on = static_cast<int>(ImGui::GetTime() * 3) % 2 == 0;
            dl->AddRect(a, b, on ? IM_COL32(255, 40, 40, 255) : IM_COL32(120, 20, 20, 255), 0, 0, 4);
        }
        if (hovered && ImGui::IsMouseDoubleClicked(0)) A.maxCam = A.maxCam >= 0 ? -1 : k;
        if (ImGui::BeginPopupContextItem("ctx")) {
            if (ImGui::MenuItem(T("Maximize / restore"))) A.maxCam = A.maxCam >= 0 ? -1 : k;
            if (it != A.live.end() && ImGui::MenuItem(T("Snapshot"))) snapshot(it->second.tex.last, (d ? d->name : "cam") + "_" + std::to_string(c.ch + 1));
            if (ImGui::MenuItem(T("Open playback"))) { A.pbDev = c.dev; A.pbCh = c.ch; A.pbDay = dayStart(devNow(c.dev)); A.pbPending = devNow(c.dev) - 120; A.pbPendingSet = true; A.pbW.reset(); A.pbMap.reset(); A.wantTabPlayback = true; }
            if (ImGui::MenuItem(T("Remove from view"))) { A.cfg.cams.erase(A.cfg.cams.begin() + k); A.maxCam = -1; save(); }
            ImGui::EndPopup();
        }
        if (A.maxCam < 0 && ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("CAMSLOT", &k, sizeof k); ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource(); }
    }
    if (A.maxCam < 0 && ImGui::BeginDragDropTarget()) {
        if (auto* p = ImGui::AcceptDragDropPayload("CAMSLOT")) { int from = *static_cast<const int*>(p->Data); if (has && from < static_cast<int>(A.cfg.cams.size())) { std::swap(A.cfg.cams[from], A.cfg.cams[k]); save(); } }
        if (auto* p = ImGui::AcceptDragDropPayload("CAMREF")) {
            CamRef r = *static_cast<const CamRef*>(p->Data);
            auto ex = std::find(A.cfg.cams.begin(), A.cfg.cams.end(), r);
            if (ex != A.cfg.cams.end()) std::swap(*ex, A.cfg.cams[std::min<size_t>(k, A.cfg.cams.size() - 1)]);
            else if (has) A.cfg.cams[k] = r; else A.cfg.cams.push_back(r);
            save();
        }
        ImGui::EndDragDropTarget();
    }
    dl->AddRect(a, b, IM_COL32(50, 54, 62, 255));
    ImGui::PopID();
}

static void liveTab() {
    int n = A.cfg.grid;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T("Grid")); ImGui::SameLine();
    for (int g = 1; g <= 4; g++) {
        char l[8]; snprintf(l, sizeof l, "%dx%d", g, g);
        ImGui::SameLine(); bool sel = A.cfg.grid == g;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button(l)) { A.cfg.grid = g; A.page = 0; A.maxCam = -1; save(); }
        if (sel) ImGui::PopStyleColor();
    }
    ImGui::SameLine(0, 24);
    if (ImGui::Checkbox(T("Tour"), &A.cfg.tour)) { save(); A.tourAt = ImGui::GetTime(); }
    int pages = pageCount();
    if (pages > 1 && A.maxCam < 0) {
        ImGui::SameLine(0, 24);
        if (ImGui::Button("<")) A.page = (A.page + pages - 1) % pages;
        ImGui::SameLine(); ImGui::Text("%s %d/%d", T("Page"), A.page + 1, pages); ImGui::SameLine();
        if (ImGui::Button(">")) A.page = (A.page + 1) % pages;
    }
    if (A.maxCam >= 0) { ImGui::SameLine(0, 24); if (ImGui::Button(T("Maximize / restore"))) A.maxCam = -1; ImGui::SameLine(); ImGui::TextDisabled("%s", T("Main stream (HD)")); }
    if (A.page >= pages) A.page = 0;
    if (A.cfg.tour && pages > 1 && A.maxCam < 0 && ImGui::GetTime() - A.tourAt > A.cfg.tourSec) { A.page = (A.page + 1) % pages; A.tourAt = ImGui::GetTime(); }
    reconcileLive();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (A.cfg.devices.empty()) { ImGui::TextDisabled("%s", T("No recorders. Use Recorders > Add recorder.")); return; }
    int cols = A.maxCam >= 0 ? 1 : n, rows = cols;
    float gap = 3; ImVec2 ts((avail.x - gap * (cols - 1)) / cols, (avail.y - gap * (rows - 1)) / rows);
    ImVec2 origin = ImGui::GetCursorPos();
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) {
        ImGui::SetCursorPos(ImVec2(origin.x + c * (ts.x + gap), origin.y + r * (ts.y + gap)));
        tile(r * cols + c, ts);
    }
}

// ---------------------------------------------------------------- playback
static const std::vector<uint8_t>& dayMinutes() { static std::vector<uint8_t> none; return A.pbMap && A.pbMap->done ? A.pbMap->minutes : none; }
static bool isEventStart(const std::vector<uint8_t>& m, int i) { if (!(m[i] & 2)) return false; for (int k = std::max(0, i - 3); k < i; k++) if (m[k] & 2) return false; return true; }

static void pbOpen(Sec at, bool restartWorker = true) {
    Device* d = findDev(A.pbDev); if (!d) return;
    if (restartWorker) A.pbW.reset();
    A.pbMap = std::make_shared<DayMap>(); fetchDayMap(*d, A.pbCh, A.pbDay, A.pbMap);
    A.pbPending = at; A.pbPendingSet = at != 0;
    A.pbTex.free();
}
static void pbGoto(Sec t) {     // jump to a time, changing the day when needed
    Sec day = dayStart(t);
    if (day != A.pbDay || !A.pbMap) { A.pbDay = day; pbOpen(t); return; }
    if (A.pbW) A.pbW->seek(t);
    else { A.pbPending = t; A.pbPendingSet = true; }
}
static Sec pbPos() { return A.pbW ? A.pbW->position() : (A.pbPendingSet ? A.pbPending : A.pbDay); }

static void pbStartIfReady() {
    if (A.pbW || !A.pbMap || !A.pbMap->done) return;
    Device* d = findDev(A.pbDev); if (!d) return;
    const auto& m = A.pbMap->minutes;
    Sec at = 0;
    if (A.pbPendingSet) at = A.pbPending;
    else {
        int last = -1; for (int i = 1439; i >= 0; i--) if (m.size() == 1440 && m[i]) { last = i; break; }
        if (last < 0) return;
        int first = 0; for (int i = 0; i < 1440; i++) if (m[i]) { first = i; break; }
        at = A.pbDay + std::max(first, last - 5) * 60;
    }
    Sec now = devNow(A.pbDev);
    at = std::max(A.pbDay, std::min(at, std::min(A.pbDay + 86399, now)));
    A.pbPendingSet = false;
    A.pbW = std::make_unique<PlaybackWorker>(*d, A.pbCh, at, A.pbDay + 86399);
    A.speedIdx = 1;
}

static void timeBar(const char* id, Sec t0, Sec span, Sec pos, bool scrubMode, ImVec2 size, bool dayBar, int tickMin, Sec* clicked, Sec* hoverT, Sec zs = 0, Sec zspan = 0) {
    ImVec2 a = ImGui::GetCursorScreenPos(); ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, size);
    float w = size.x, barH = size.y * 0.45f;
    auto X = [&](double s) { return a.x + static_cast<float>((s - t0) / static_cast<double>(span)) * w; };
    dl->AddRectFilled(a, ImVec2(a.x + w, a.y + barH), IM_COL32(58, 65, 76, 255), 5);
    const auto& m = dayMinutes();
    Sec day = A.pbDay;
    if (m.size() == 1440) {
        int i0 = static_cast<int>(std::max<Sec>(0, (t0 - day) / 60)), i1 = static_cast<int>(std::min<Sec>(1440, (t0 + span - day + 59) / 60));
        for (int pass = 0; pass < 2; pass++) {
            int i = i0;
            while (i < i1) {
                bool on = pass == 0 ? m[i] != 0 : (m[i] & 2) != 0;
                if (!on) { i++; continue; }
                int e = i; while (e < i1 && (pass == 0 ? m[e] != 0 : (m[e] & 2) != 0)) e++;
                float x0 = X(day + i * 60.0), x1 = std::max(X(day + e * 60.0), x0 + 2);
                if (pass == 0) dl->AddRectFilled(ImVec2(x0, a.y), ImVec2(x1, a.y + barH), IM_COL32(91, 157, 255, 255));
                else dl->AddRectFilled(ImVec2(x0, a.y - 3), ImVec2(x1, a.y + barH + 3), IM_COL32(255, 152, 0, 255));
                i = e;
            }
        }
    }
    for (Sec t = (t0 + tickMin * 60 - 1) / (tickMin * 60) * (tickMin * 60); t <= t0 + span; t += tickMin * 60) {
        float x = X(static_cast<double>(t));
        dl->AddLine(ImVec2(x, a.y + barH), ImVec2(x, a.y + barH + 5), IM_COL32(120, 128, 140, 255));
        char l[8]; Civil c = fromSec(t); if (dayBar) snprintf(l, sizeof l, "%02d", c.h); else snprintf(l, sizeof l, "%02d:%02d", c.h, c.mi);
        ImVec2 ts = ImGui::CalcTextSize(l); dl->AddText(ImVec2(std::min(std::max(x - ts.x / 2, a.x), a.x + w - ts.x), a.y + barH + 6), IM_COL32(184, 190, 200, 255), l);
    }
    if (zspan > 0) dl->AddRect(ImVec2(X(static_cast<double>(zs)), a.y - 5), ImVec2(std::max(X(static_cast<double>(zs + zspan)), X(static_cast<double>(zs)) + 4), a.y + barH + 5), IM_COL32(255, 255, 255, 255), 0, 0, 2);
    auto mark = [&](Sec t, ImU32 col) { if (t < t0 || t > t0 + span) return; float x = X(static_cast<double>(t)); dl->AddLine(ImVec2(x, a.y - 5), ImVec2(x, a.y + barH + 5), col, 3); };
    mark(pos, IM_COL32(255, 255, 255, 255));
    if (scrubMode) mark(A.scrubAt, IM_COL32(255, 213, 79, 255));
    if (ImGui::IsItemHovered()) {
        float f = (ImGui::GetIO().MousePos.x - a.x) / w; *hoverT = t0 + static_cast<Sec>(std::lround(std::max(0.f, std::min(1.f, f)) * span));
    }
    bool active = ImGui::IsItemActive();
    if (active) { float f = (ImGui::GetIO().MousePos.x - a.x) / w; A.scrubAt = t0 + static_cast<Sec>(std::lround(std::max(0.f, std::min(1.f, f)) * span)); A.scrubbing = true; }
    if (A.scrubbing && ImGui::IsItemDeactivated()) { *clicked = A.scrubAt; A.scrubbing = false; }
}

static std::string homeDir() {
    const char* h = std::getenv(
#ifdef _WIN32
        "USERPROFILE"
#else
        "HOME"
#endif
    );
    return h ? h : ".";
}

static bool parseHms(const char* t, int& out) { int h, m, sec = 0; if (sscanf(t, "%d:%d:%d", &h, &m, &sec) < 2 || h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 59) return false; out = h * 3600 + m * 60 + sec; return true; }

static void openExport(Sec pos, const std::string& devName) {
    Sec b = std::max(A.pbDay, pos);
    snprintf(A.xStart, sizeof A.xStart, "%s", fmtTime(b).c_str());
    snprintf(A.xEnd, sizeof A.xEnd, "%s", fmtTime(std::min(A.pbDay + 86399, b + 60)).c_str());
    std::string name = devName + "_ch" + std::to_string(A.pbCh + 1) + "_" + fmtDate(A.pbDay) + "_" + fmtTime(b);
    for (char& c : name) if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = (c == ':' ? '-' : '_');
    snprintf(A.xPath, sizeof A.xPath, "%s", (fs::path(homeDir()) / "Videos" / "xvr-eye-desktop" / (name + ".mp4")).string().c_str());
    A.xError.clear(); A.exportOpen = true;
}

static void exportDialog() {
    if (A.exportOpen) { ImGui::OpenPopup("###export"); A.exportOpen = false; }
    ImGui::SetNextWindowSize(ImVec2(560 * ImGui::GetFontSize() / 17.f, 0));
    if (!ImGui::BeginPopupModal((std::string(T("Export clip...")) + "###export").c_str(), nullptr, ImGuiWindowFlags_NoResize)) return;
    bool running = A.xJob && A.xJob->state == ExportJob::State::Running;
    ImGui::Text("%s: %s", T("Recording"), fmtDate(A.pbDay).c_str());
    ImGui::BeginDisabled(running);
    ImGui::SetNextItemWidth(120); ImGui::InputText(T("From (HH:MM:SS)"), A.xStart, sizeof A.xStart);
    ImGui::SetNextItemWidth(120); ImGui::InputText(T("To (HH:MM:SS)"), A.xEnd, sizeof A.xEnd);
    ImGui::Checkbox(T("Include audio"), &A.xAudio);
    ImGui::Checkbox(T("Fast transfer (faster than real time when the link allows)"), &A.xFast);
    ImGui::SetNextItemWidth(-1); ImGui::InputText("##path", A.xPath, sizeof A.xPath);
    ImGui::EndDisabled();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); ImGui::TextWrapped("%s", T("The video is copied without re-encoding; the cut starts at the keyframe before the start time.")); ImGui::PopStyleColor();
    if (A.xJob) {
        auto st = A.xJob->state.load();
        if (st == ExportJob::State::Running) ImGui::ProgressBar(static_cast<float>(A.xJob->progress), ImVec2(-1, 0));
        else if (st == ExportJob::State::Done) ImGui::TextColored(ImVec4(.4f, .9f, .5f, 1), "%s: %s (%s)", T("Saved"), A.xJob->path().c_str(), A.xJob->message.get().c_str());
        else if (st == ExportJob::State::Failed) ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "%s", A.xJob->message.get().c_str());
        else ImGui::TextDisabled("%s", T("Cancelled"));
    }
    if (!A.xError.empty()) ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "%s", A.xError.c_str());
    if (!running) {
        if (ImGui::Button(T("Export"), ImVec2(130, 0))) {
            int b, e; Device* d = findDev(A.pbDev);
            if (!d) A.xError = "No recorder";
            else if (!parseHms(A.xStart, b) || !parseHms(A.xEnd, e)) A.xError = T("Use HH:MM:SS");
            else if (e - b < 10) A.xError = T("The clip must be at least 10 seconds long");
            else if (e - b > 4 * 3600) A.xError = T("The clip can be at most 4 hours long");
            else { A.xError.clear(); A.xJob = std::make_unique<ExportJob>(*d, A.pbCh, A.pbDay + b, A.pbDay + e, A.xPath, A.xAudio, A.xFast ? 4 : 0); }
        }
        ImGui::SameLine(); if (ImGui::Button(T("Close"), ImVec2(130, 0))) ImGui::CloseCurrentPopup();
    } else if (ImGui::Button(T("Cancel"), ImVec2(130, 0))) A.xJob->cancel();
    ImGui::EndPopup();
}

static void playbackTab() {
    ImGui::AlignTextToFramePadding();
    // recorder + channel
    std::string curName = A.pbDev.empty() ? "-" : (findDev(A.pbDev) ? findDev(A.pbDev)->name : "-");
    ImGui::SetNextItemWidth(180);
    if (ImGui::BeginCombo("##rec", curName.c_str())) {
        for (auto& d : A.cfg.devices) if (ImGui::Selectable(d.name.c_str(), d.id == A.pbDev)) { A.pbDev = d.id; A.pbCh = 0; A.pbDay = dayStart(devNow(d.id)); A.pbW.reset(); pbOpen(0); }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    Device* dev = findDev(A.pbDev);
    int chs = dev ? infoOf(A.pbDev)->channels.load() : 0;
    ImGui::SetNextItemWidth(160);
    if (ImGui::BeginCombo("##ch", dev ? infoOf(A.pbDev)->name(A.pbCh).c_str() : "-")) {
        for (int c = 0; c < chs; c++) if (ImGui::Selectable(infoOf(A.pbDev)->name(c).c_str(), c == A.pbCh)) { A.pbCh = c; A.pbW.reset(); pbOpen(0); }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Previous day"))) { A.pbDay -= 86400; A.pbW.reset(); pbOpen(0); }
    ImGui::SameLine(); ImGui::Text("%s", fmtDate(A.pbDay).c_str()); ImGui::SameLine();
    Sec nowDev = dev ? devNow(A.pbDev) : localNowSec();
    ImGui::BeginDisabled(A.pbDay + 86400 > nowDev);
    if (ImGui::Button(T("Next day"))) { A.pbDay += 86400; A.pbW.reset(); pbOpen(0); }
    ImGui::EndDisabled();
    if (dev) { ImGui::SameLine(0, 20); ImGui::TextDisabled("%s: %s", T("Recorder clock"), fmtDateTime(nowDev).c_str()); }

    if (!dev) { ImGui::TextDisabled("%s", T("No recorders. Use Recorders > Add recorder.")); return; }
    if (!A.pbMap) pbOpen(0);
    pbStartIfReady();

    // video
    float ctlH = (kZoom[A.zoomIdx] ? 205.f : 150.f) * (ImGui::GetFontSize() / 17.f);
    ImVec2 avail = ImGui::GetContentRegionAvail();
    ImVec2 vs(avail.x, std::max(120.f, avail.y - ctlH));
    ImVec2 a = ImGui::GetCursorScreenPos(); ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::Dummy(vs);
    if (A.pbW) A.pbTex.update(A.pbW->frames);
    drawImageFit(dl, a, ImVec2(a.x + vs.x, a.y + vs.y), A.pbTex);
    std::string status;
    if (A.pbMap && !A.pbMap->done) status = T("Loading...");
    else if (A.pbMap && !A.pbMap->error.empty()) status = A.pbMap->error;
    else if (dayMinutes().empty()) status = T("No recordings on this day");
    else if (A.pbW) {
        if (A.pbW->link == Link::Error) status = std::string(T("Offline")) + ": " + A.pbW->error.get();
        else if (A.pbW->seeking() || A.pbW->link == Link::Connecting) status = T("Seeking...");
        else if (A.pbW->ended) status = T("End of recording");
    }
    if (!status.empty()) { ImVec2 ts = ImGui::CalcTextSize(status.c_str()); label(dl, ImVec2(a.x + (vs.x - ts.x) / 2, a.y + vs.y / 2), status, IM_COL32(255, 220, 150, 255)); }
    label(dl, ImVec2(a.x + 6, a.y + 5), curName + " / " + infoOf(A.pbDev)->name(A.pbCh) + "  " + fmtDateTime(pbPos()));

    // timeline
    Sec pos = pbPos();
    Sec clicked = -1, hoverT = -1;
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::Text("%s", fmtTime(pos).c_str());
    if (A.scrubbing) { ImGui::SameLine(w - 220); ImGui::TextColored(ImVec4(1, .84f, .31f, 1), "%s %s", T("Go to"), fmtTime(A.scrubAt).c_str()); }
    Sec zspan = kZoom[A.zoomIdx] * 60;
    if (zspan) { ImGui::SameLine(); ImGui::TextColored(ImVec4(.61f, .76f, 1, 1), "   %s - %s", fmtTime(A.zoomStart).substr(0, 5).c_str(), fmtTime(A.zoomStart + zspan).substr(0, 5).c_str()); }
    ImGui::Dummy(ImVec2(0, 2));
    timeBar("day", A.pbDay, 86400, pos, A.scrubbing, ImVec2(w, 44), true, 180, &clicked, &hoverT, A.zoomStart, zspan);
    bool overDay = hoverT >= 0;
    Sec hoverZ = -1;
    if (zspan) {
        ImGui::Dummy(ImVec2(0, 4));
        if (pos < A.zoomStart || pos >= A.zoomStart + zspan) { if (!A.scrubbing) A.zoomStart = std::max(A.pbDay, std::min(pos - zspan / 2, A.pbDay + 86400 - zspan)); }
        timeBar("zoom", A.zoomStart, zspan, pos, A.scrubbing, ImVec2(w, 44), false, kZoom[A.zoomIdx] >= 60 ? 10 : (kZoom[A.zoomIdx] >= 15 ? 5 : 1), &clicked, &hoverZ);
    }
    // wheel on the timeline: zoom around the mouse position
    Sec around = hoverZ >= 0 ? hoverZ : (overDay ? hoverT : -1);
    float wheel = ImGui::GetIO().MouseWheel;
    if (wheel != 0 && around >= 0 && !A.scrubbing) {
        int ni = std::max(0, std::min(3, A.zoomIdx + (wheel > 0 ? 1 : -1)));
        if (ni != A.zoomIdx) { A.zoomIdx = ni; Sec sp = kZoom[ni] * 60; if (sp) A.zoomStart = std::max(A.pbDay, std::min(around - sp / 2, A.pbDay + 86400 - sp)); }
    }
    if (clicked >= 0) pbGoto(clicked);

    // controls
    auto prevRec = [&]() -> Sec { const auto& m = dayMinutes(); if (m.size() != 1440) return -1; int cur = static_cast<int>((pos - A.pbDay) / 60) - 1; for (int i = std::min(cur, 1439); i >= 0; i--) if (m[i] && (i == 0 || !m[i - 1])) return A.pbDay + i * 60; return -1; };
    auto nextRec = [&]() -> Sec { const auto& m = dayMinutes(); if (m.size() != 1440) return -1; int cur = static_cast<int>((pos - A.pbDay) / 60); for (int i = std::max(cur + 1, 0); i < 1440; i++) if (m[i] && (i == 0 || !m[i - 1])) return A.pbDay + i * 60; return -1; };
    auto nextEv = [&]() -> Sec { const auto& m = dayMinutes(); if (m.size() != 1440) return -1; int cur = static_cast<int>((pos - A.pbDay) / 60); for (int i = std::max(cur + 1, 0); i < 1440; i++) if (isEventStart(m, i)) return A.pbDay + i * 60; return -1; };
    auto prevEv = [&]() -> Sec { const auto& m = dayMinutes(); if (m.size() != 1440) return -1; int cur = static_cast<int>((pos - A.pbDay) / 60) - ((pos - A.pbDay) % 60 < 20 ? 1 : 0); for (int i = std::min(cur, 1439); i >= 0; i--) if (isEventStart(m, i)) return A.pbDay + i * 60; return -1; };
    Sec pr = prevRec(), nr = nextRec(), pe = prevEv(), ne = nextEv();
    bool have = A.pbW != nullptr;
    auto btn = [&](const char* l, bool en) { ImGui::BeginDisabled(!en); bool r = ImGui::Button(l); ImGui::EndDisabled(); return r; };
    if (btn("|<", pr >= 0)) pbGoto(pr);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Previous recording"));
    ImGui::SameLine(); if (btn("-10s", have)) pbGoto(pos - 10);
    ImGui::SameLine(); bool paused = have && A.pbW->paused();
    if (btn(paused ? T("Play") : T("Pause"), have)) { if (paused) A.pbW->resume(); else A.pbW->pause(); }
    ImGui::SameLine(); if (btn("+10s", have)) pbGoto(pos + 10);
    ImGui::SameLine(); if (btn(">|", nr >= 0)) pbGoto(nr);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Next recording"));
    ImGui::SameLine(0, 20); ImGui::TextUnformatted(T("Speed")); ImGui::SameLine(); ImGui::SetNextItemWidth(80);
    if (ImGui::BeginCombo("##speed", kSpeedName[A.speedIdx])) {
        for (int i = 0; i < 5; i++) if (ImGui::Selectable(kSpeedName[i], i == A.speedIdx)) { A.speedIdx = i; if (have) A.pbW->setSpeed(kSpeedLevel[i]); }
        ImGui::EndCombo();
    }
    ImGui::SameLine(0, 20); if (btn(T("Previous event"), pe >= 0)) pbGoto(pe);
    ImGui::SameLine(); if (btn(T("Next event"), ne >= 0)) pbGoto(ne);
    ImGui::SameLine(0, 20);
    if (ImGui::Button(A.recentOpen ? (std::string(T("Recent")) + " ^").c_str() : (std::string(T("Recent")) + " v").c_str())) A.recentOpen = !A.recentOpen;
    if (A.recentOpen) for (int m : {1, 2, 5, 10}) { ImGui::SameLine(); char l[32]; snprintf(l, sizeof l, "%d %s", m, T("min ago")); if (ImGui::Button(l)) { pbGoto(nowDev - m * 60); A.recentOpen = false; } }
    ImGui::SameLine(0, 20);
    if (btn(T("Zoom in"), A.zoomIdx < 3)) { A.zoomIdx++; Sec sp = kZoom[A.zoomIdx] * 60; A.zoomStart = std::max(A.pbDay, std::min(pos - sp / 2, A.pbDay + 86400 - sp)); }
    ImGui::SameLine(); if (btn(T("Zoom out"), A.zoomIdx > 0)) { A.zoomIdx--; Sec sp = kZoom[A.zoomIdx] * 60; if (sp) A.zoomStart = std::max(A.pbDay, std::min(pos - sp / 2, A.pbDay + 86400 - sp)); }
    // legend
    if (btn(T("Snapshot"), A.pbTex.id != 0)) snapshot(A.pbTex.last, curName + "_" + std::to_string(A.pbCh + 1) + "_pb");
    ImGui::SameLine(); if (btn(T("Export clip..."), A.pbMap != nullptr)) openExport(std::max<Sec>(A.pbDay, pos - 5), curName);
    ImGui::SameLine(0, 20); ImGui::TextColored(ImVec4(.36f, .62f, 1, 1), "%s", T("Recording")); ImGui::SameLine(); ImGui::TextColored(ImVec4(1, .6f, 0, 1), "%s", T("Event (motion)"));
    ImGui::SameLine(0, 24); ImGui::TextDisabled("%s", T("Space: pause · Left/Right: 10 s (Shift: 1 min) · N/P: event · wheel: zoom"));

    // keyboard
    if (!ImGui::GetIO().WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        bool shift = ImGui::GetIO().KeyShift;
        if (have && ImGui::IsKeyPressed(ImGuiKey_Space, false)) { if (paused) A.pbW->resume(); else A.pbW->pause(); }
        if (have && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) pbGoto(pos - (shift ? 60 : 10));
        if (have && ImGui::IsKeyPressed(ImGuiKey_RightArrow)) pbGoto(pos + (shift ? 60 : 10));
        if (ImGui::IsKeyPressed(ImGuiKey_N, false) && ne >= 0) pbGoto(ne);
        if (ImGui::IsKeyPressed(ImGuiKey_P, false) && pe >= 0) pbGoto(pe);
        if (ImGui::IsKeyPressed(ImGuiKey_Z, false) && A.zoomIdx < 3) { A.zoomIdx++; Sec sp = kZoom[A.zoomIdx] * 60; A.zoomStart = std::max(A.pbDay, std::min(pos - sp / 2, A.pbDay + 86400 - sp)); }
        if (ImGui::IsKeyPressed(ImGuiKey_X, false) && A.zoomIdx > 0) { A.zoomIdx--; Sec sp = kZoom[A.zoomIdx] * 60; if (sp) A.zoomStart = std::max(A.pbDay, std::min(pos - sp / 2, A.pbDay + 86400 - sp)); }
    }
}

// ---------------------------------------------------------------- panels
static void deviceEditor() {
    if (A.editOpen) { ImGui::OpenPopup("recorder"); A.editOpen = false; }
    if (ImGui::BeginPopupModal("recorder", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText(T("Name"), A.bName, sizeof A.bName);
        ImGui::InputText(T("Address"), A.bHost, sizeof A.bHost);
        ImGui::InputInt(T("Port"), &A.bPort, 0);
        ImGui::InputText(T("User"), A.bUser, sizeof A.bUser);
        ImGui::InputText(T("Password"), A.bPass, sizeof A.bPass, ImGuiInputTextFlags_Password);
        if (ImGui::Button(T("Save"), ImVec2(120, 0)) && A.bHost[0]) {
            Device d = A.edit; d.name = A.bName[0] ? A.bName : A.bHost; d.host = A.bHost; d.port = A.bPort; d.user = A.bUser; d.password = A.bPass;
            if (A.editIdx >= 0) { A.cfg.devices[A.editIdx] = d; A.alarmW.erase(d.id); A.info.erase(d.id); } else { d.id = newId(); A.cfg.devices.push_back(d); }
            startAlarmWorker(d); infoOf(d.id); save(); ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(); if (ImGui::Button(T("Cancel"), ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
static void openEditor(int idx) {
    A.editIdx = idx; A.edit = idx >= 0 ? A.cfg.devices[idx] : Device{};
    snprintf(A.bName, sizeof A.bName, "%s", A.edit.name.c_str()); snprintf(A.bHost, sizeof A.bHost, "%s", A.edit.host.c_str());
    snprintf(A.bUser, sizeof A.bUser, "%s", idx >= 0 ? A.edit.user.c_str() : "admin"); snprintf(A.bPass, sizeof A.bPass, "%s", A.edit.password.c_str());
    A.bPort = A.edit.port; A.editOpen = true;
}

static void recorderPanel() {
    ImGui::TextUnformatted(T("Recorders")); ImGui::SameLine(); if (ImGui::SmallButton("+")) openEditor(-1);
    ImGui::Separator();
    for (size_t i = 0; i < A.cfg.devices.size(); i++) {
        Device& d = A.cfg.devices[i];
        auto inf = infoOf(d.id);
        ImVec4 col = inf->link == Link::Live ? ImVec4(.3f, .85f, .4f, 1) : inf->link == Link::Error ? ImVec4(.95f, .3f, .3f, 1) : ImVec4(.8f, .7f, .3f, 1);
        ImGui::PushID(static_cast<int>(i));
        bool open = ImGui::TreeNodeEx("##node", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap, "%s", "");
        ImGui::SameLine(); { ImVec2 p = ImGui::GetCursorScreenPos(); float r = ImGui::GetTextLineHeight() * 0.3f; ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r + 1, p.y + ImGui::GetTextLineHeight() / 2), r, ImGui::GetColorU32(col)); ImGui::Dummy(ImVec2(r * 2 + 6, 0)); }
        ImGui::SameLine(0, 0); ImGui::TextUnformatted(d.name.c_str());
        if (ImGui::BeginPopupContextItem("rctx")) {
            if (ImGui::MenuItem(T("Add all channels to view"))) { for (int c = 0; c < inf->channels; c++) { CamRef r{d.id, c}; if (std::find(A.cfg.cams.begin(), A.cfg.cams.end(), r) == A.cfg.cams.end()) A.cfg.cams.push_back(r); } save(); }
            if (ImGui::MenuItem(T("Open playback"))) { A.pbDev = d.id; A.pbCh = 0; A.pbDay = dayStart(devNow(d.id)); A.pbW.reset(); pbOpen(0); A.wantTabPlayback = true; }
            if (ImGui::MenuItem(T("Refresh"))) { A.info.erase(d.id); infoOf(d.id); }
            if (ImGui::MenuItem(T("Edit..."))) openEditor(static_cast<int>(i));
            if (ImGui::MenuItem(T("Remove"))) {
                std::string id = d.id; A.alarmW.erase(id); A.info.erase(id);
                A.cfg.cams.erase(std::remove_if(A.cfg.cams.begin(), A.cfg.cams.end(), [&](const CamRef& c) { return c.dev == id; }), A.cfg.cams.end());
                A.live.clear(); A.cfg.devices.erase(A.cfg.devices.begin() + i); save(); ImGui::EndPopup(); if (open) ImGui::TreePop(); ImGui::PopID(); break;
            }
            ImGui::EndPopup();
        }
        if (open) {
            if (inf->link == Link::Error) ImGui::TextColored(ImVec4(.95f, .4f, .4f, 1), "%s", inf->err().c_str());
            for (int c = 0; c < inf->channels; c++) {
                ImGui::PushID(c);
                CamRef r{d.id, c};
                bool inView = std::find(A.cfg.cams.begin(), A.cfg.cams.end(), r) != A.cfg.cams.end();
                if (inView) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.55f, .8f, 1, 1));
                bool clickedCh = ImGui::Selectable(inf->name(c).c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
                if (inView) ImGui::PopStyleColor();
                if (clickedCh && ImGui::IsMouseDoubleClicked(0)) {
                    auto it = std::find(A.cfg.cams.begin(), A.cfg.cams.end(), r);
                    if (it == A.cfg.cams.end()) { A.cfg.cams.push_back(r); it = A.cfg.cams.end() - 1; save(); }
                    A.page = static_cast<int>(it - A.cfg.cams.begin()) / (A.cfg.grid * A.cfg.grid); A.maxCam = -1;
                }
                if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("CAMREF", &r, sizeof r); ImGui::Text("%s", inf->name(c).c_str()); ImGui::EndDragDropSource(); }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (A.cfg.devices.empty()) ImGui::TextDisabled("%s", T("No recorders. Use Recorders > Add recorder."));
}

static void alarmPanel() {
    ImGui::TextUnformatted(T("Alarms")); ImGui::Separator();
    if (A.alarms.empty()) { ImGui::TextDisabled("%s", T("No alarms yet")); return; }
    ImGui::TextDisabled("%s", T("Double-click: open playback"));
    for (int i = static_cast<int>(A.alarms.size()) - 1; i >= 0; i--) {
        const AlarmEvent& e = A.alarms[i];
        Device* d = findDev(e.deviceId); if (!d) continue;
        ImGui::PushID(i);
        char l[160]; snprintf(l, sizeof l, "%s  %s / %s  %s %s", fmtTime(e.time).c_str(), d->name.c_str(), infoOf(d->id)->name(e.channel).c_str(), eventName(e.event), e.status == "Stop" ? "(-)" : "");
        if (e.status == "Stop") ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.6f, .6f, .6f, 1));
        if (ImGui::Selectable(l, false, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0)) {
            A.pbDev = d->id; A.pbCh = e.channel; A.pbDay = dayStart(e.time); A.pbW.reset(); pbOpen(e.time - 5); A.wantTabPlayback = true;
        }
        if (e.status == "Stop") ImGui::PopStyleColor();
        ImGui::PopID();
    }
}

static void pollAlarms() {
    for (auto& [id, w] : A.alarmW) for (auto& e : w->drain()) {
        A.alarms.push_back(e);
        if (e.status != "Stop") A.flash[id + ":" + std::to_string(e.channel)] = ImGui::GetTime();
        if (A.alarms.size() > 300) A.alarms.erase(A.alarms.begin());
    }
}

// ---------------------------------------------------------------- main
int main(int argc, char** argv) {
    double showExport = -1; std::string exportSpec, exportFile; bool exportNoAudio = false; int exportFast = 0; std::string seekSpec; int zoomArg = 0; std::string shotPath, cfgDir = configDir(), pbAt; double shotAfter = 10; int pbCh = 0; bool openPb = false; float scale = 0; int forceGrid = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto val = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--screenshot") shotPath = val(); else if (a == "--after") shotAfter = atof(val().c_str());
        else if (a == "--config-dir") cfgDir = val(); else if (a == "--scale") scale = static_cast<float>(atof(val().c_str()));
        else if (a == "--export") { exportSpec = val(); exportFile = val(); } else if (a == "--show-export") showExport = atof(val().c_str()); else if (a == "--fast") exportFast = atoi(val().c_str()); else if (a == "--noaudio") exportNoAudio = true;
        else if (a == "--zoom") zoomArg = atoi(val().c_str()); else if (a == "--seek") seekSpec = val();
        else if (a == "--grid") forceGrid = atoi(val().c_str());
        else if (a == "--playback-at") { pbAt = val(); openPb = true; } else if (a == "--playback-ch") pbCh = atoi(val().c_str()) - 1;
        else if (a == "--help") { printf("xvr-eye-desktop [--config-dir DIR] [--scale F] [--grid N] [--screenshot FILE --after SECONDS] [--playback-at 'YYYY-MM-DD HH:MM:SS' --playback-ch N]\n"); return 0; }
    }
    if (!exportSpec.empty()) {                          // headless test hook: --export "YYYY-MM-DD HH:MM:SS+SECONDS" FILE [fast] [noaudio]
        Config c = loadConfig(cfgDir); if (c.devices.empty()) return 2;
        size_t pl = exportSpec.rfind('+'); Sec b; if (!parseDateTime(exportSpec.substr(0, pl), b)) return 2;
        ExportJob job(c.devices[0], pbCh, b, b + atoi(exportSpec.substr(pl + 1).c_str()), exportFile, !exportNoAudio, exportFast);
        auto t1 = Clk::now();
        while (job.state == ExportJob::State::Running) { std::this_thread::sleep_for(std::chrono::milliseconds(500)); fprintf(stderr, "\r%3.0f%%", job.progress * 100); }
        fprintf(stderr, "\nstate=%d %s %.1fs\n", static_cast<int>(job.state.load()), job.message.get().c_str(), std::chrono::duration<double>(Clk::now() - t1).count());
        return job.state == ExportJob::State::Done ? 0 : 1;
    }
    A.dir = cfgDir; A.cfg = loadConfig(cfgDir); setLanguage(A.cfg.lang, "", {"en", "pl"});   // the ImGui font atlas covers Latin only
    if (forceGrid) A.cfg.grid = std::max(1, std::min(4, forceGrid));
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* win = SDL_CreateWindow("XVR Eye Desktop", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1500, 900, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    SDL_GLContext gl = SDL_GL_CreateContext(win);
    SDL_GL_MakeCurrent(win, gl); SDL_GL_SetSwapInterval(1);
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; io.IniFilename = nullptr;
    ImGui::StyleColorsDark();
    if (scale <= 0) { float ddpi = 96; SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr); scale = std::max(1.f, std::min(2.5f, ddpi / 96.f)); }
    ImGui::GetStyle().ScaleAllSizes(scale); ImGui::GetStyle().FrameRounding = 4; ImGui::GetStyle().WindowRounding = 0;
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2000, 0x206F, 0x25CF, 0x25CF, 0};
    const char* fonts[] = {"C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf"};
    bool fontOk = false;
    for (const char* f : fonts) if (fs::exists(f)) { io.Fonts->AddFontFromFileTTF(f, 17.f * scale, nullptr, ranges); fontOk = true; break; }
    if (!fontOk) { ImFontConfig c; c.SizePixels = 17.f * scale; io.Fonts->AddFontDefault(&c); }
    ImGui_ImplSDL2_InitForOpenGL(win, gl); ImGui_ImplOpenGL3_Init("#version 130");

    for (auto& d : A.cfg.devices) { startAlarmWorker(d); infoOf(d.id); }
    if (A.cfg.cams.empty() && !A.cfg.devices.empty()) A.wantTabPlayback = false;
    if (openPb && !A.cfg.devices.empty()) {
        Sec t; if (parseDateTime(pbAt, t)) { A.pbDev = A.cfg.devices[0].id; A.pbCh = pbCh; A.pbDay = dayStart(t); pbOpen(t); A.wantTabPlayback = true; }
    }
    A.zoomIdx = std::max(0, std::min(3, zoomArg));
    auto t0 = Clk::now(); bool seekDone = false; bool run = true; bool autoFill = true; int tabForce = 0;
    while (run) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) { ImGui_ImplSDL2_ProcessEvent(&ev); if (ev.type == SDL_QUIT) run = false; }
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplSDL2_NewFrame(); ImGui::NewFrame();
        pollAlarms();
        if (showExport >= 0 && std::chrono::duration<double>(Clk::now() - t0).count() > showExport) { showExport = -1; if (Device* dv = findDev(A.pbDev)) openExport(pbPos() - 5, dv->name); }
        if (!seekSpec.empty() && !seekDone) {              // test hook: "YYYY-MM-DD HH:MM:SS@SECONDS" seeks after that many seconds
            size_t at = seekSpec.find('@'); double when = atof(seekSpec.substr(at + 1).c_str()); Sec tt;
            if (std::chrono::duration<double>(Clk::now() - t0).count() > when && parseDateTime(seekSpec.substr(0, at), tt)) { pbGoto(tt); seekDone = true; }
        }
        // first start: fill the view with the channels of the first recorder once its channel count is known
        if (autoFill && A.cfg.cams.empty() && !A.cfg.devices.empty()) {
            auto inf = infoOf(A.cfg.devices[0].id);
            if (inf->link == Link::Live) { for (int c = 0; c < inf->channels; c++) A.cfg.cams.push_back({A.cfg.devices[0].id, c}); save(); autoFill = false; }
        }
        ImVec2 ds = io.DisplaySize; float menuH = 0;
        if (ImGui::BeginMainMenuBar()) {
            menuH = ImGui::GetWindowSize().y;
            if (ImGui::BeginMenu(T("Recorders"))) { if (ImGui::MenuItem(T("Add recorder..."))) openEditor(-1); ImGui::Separator(); if (ImGui::MenuItem(T("Quit"))) run = false; ImGui::EndMenu(); }
            if (ImGui::BeginMenu(T("View"))) {
                if (ImGui::BeginMenu(T("Language"))) {
                    for (auto [k, l] : {std::pair<const char*, const char*>{"auto", "Automatic"}, {"en", "English"}, {"pl", "Polski"}}) if (ImGui::MenuItem(T(l), nullptr, A.cfg.lang == k)) { A.cfg.lang = k; setLanguage(k, "", {"en", "pl"}); save(); }
                    ImGui::EndMenu();
                }
                ImGui::SetNextItemWidth(100); if (ImGui::InputInt(T("Tour interval (s)"), &A.cfg.tourSec)) { A.cfg.tourSec = std::max(3, A.cfg.tourSec); save(); }
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        float lw = 260 * scale, rw = 340 * scale, sh = ImGui::GetFrameHeight() + 6;
        ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::SetNextWindowPos(ImVec2(0, menuH)); ImGui::SetNextWindowSize(ImVec2(lw, ds.y - menuH - sh));
        ImGui::Begin("##left", nullptr, fl); recorderPanel(); ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(ds.x - rw, menuH)); ImGui::SetNextWindowSize(ImVec2(rw, ds.y - menuH - sh));
        ImGui::Begin("##right", nullptr, fl); alarmPanel(); ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(lw, menuH)); ImGui::SetNextWindowSize(ImVec2(ds.x - lw - rw, ds.y - menuH - sh));
        ImGui::Begin("##main", nullptr, fl);
        if (ImGui::BeginTabBar("tabs")) {
            if (ImGui::BeginTabItem(T("Live"), nullptr, (A.wantTabPlayback ? 0 : (tabForce == 1 ? ImGuiTabItemFlags_SetSelected : 0)))) { liveTab(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem(T("Playback"), nullptr, A.wantTabPlayback ? ImGuiTabItemFlags_SetSelected : 0)) { A.wantTabPlayback = false; playbackTab(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(0, ds.y - sh)); ImGui::SetNextWindowSize(ImVec2(ds.x, sh));
        ImGui::Begin("##status", nullptr, fl | ImGuiWindowFlags_NoScrollbar);
        int on = 0; for (auto& [id, w] : A.alarmW) on += w->link == Link::Live;
        ImGui::Text("%d/%d %s", on, static_cast<int>(A.cfg.devices.size()), T("Recorders"));
        if (!A.toast.empty() && ImGui::GetTime() < A.toastUntil) { ImGui::SameLine(0, 30); ImGui::TextUnformatted(A.toast.c_str()); }
        ImGui::End();
        deviceEditor(); exportDialog();
        ImGui::Render();
        int dw, dh; SDL_GL_GetDrawableSize(win, &dw, &dh);
        glViewport(0, 0, dw, dh); glClearColor(.07f, .07f, .08f, 1); glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!shotPath.empty() && std::chrono::duration<double>(Clk::now() - t0).count() > shotAfter) {
            RgbaImage im; im.w = dw; im.h = dh; im.px.resize(static_cast<size_t>(dw) * dh * 4);
            glReadPixels(0, 0, dw, dh, GL_RGBA, GL_UNSIGNED_BYTE, im.px.data());
            for (int y = 0; y < dh / 2; y++) std::swap_ranges(im.px.begin() + static_cast<long>(y) * dw * 4, im.px.begin() + static_cast<long>(y + 1) * dw * 4, im.px.begin() + static_cast<long>(dh - 1 - y) * dw * 4);
            for (size_t i = 3; i < im.px.size(); i += 4) im.px[i] = 255;
            writePng(shotPath, im); run = false;
        }
        SDL_GL_SwapWindow(win);
    }
    A.pbW.reset(); A.live.clear(); A.alarmW.clear();
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplSDL2_Shutdown(); ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(win); SDL_Quit();
    return 0;
}
