#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "config.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#else
#include <windows.h>
#endif

namespace fs = std::filesystem;

// Settings folder. Installations from before the rename keep using the old "xmeye-desktop" folder when the new one does not exist yet.
static std::string pickDir(const fs::path& base) {
    std::error_code ec; fs::path nu = base / "xvr-eye-desktop", old = base / "xmeye-desktop";
    return (!fs::exists(nu, ec) && fs::exists(old, ec) ? old : nu).string();
}

std::string configDir() {
#ifdef _WIN32
    wchar_t wb[MAX_PATH * 2]; DWORD n = GetEnvironmentVariableW(L"APPDATA", wb, MAX_PATH * 2);
    fs::path base = n > 0 && n < MAX_PATH * 2 ? fs::path(std::wstring(wb, n)) : fs::path(".");
    return pickDir(base);
#else
    if (const char* x = std::getenv("XDG_CONFIG_HOME")) if (*x) return pickDir(fs::path(x));
    const char* h = std::getenv("HOME");
    return pickDir(fs::path(h ? h : ".") / ".config");
#endif
}

std::string newId() {
    static std::mt19937_64 rng{std::random_device{}()};
    char b[20]; snprintf(b, sizeof b, "%08llx", static_cast<unsigned long long>(rng() & 0xffffffffULL)); return b;
}

// Typed readers: a hand-edited or damaged config must never stop the application from starting.
static int jint(const json& j, const char* k, int d) { auto it = j.find(k); if (it == j.end()) return d; if (it->is_number_integer()) return it->get<int>(); if (it->is_string()) { try { return std::stoi(it->get<std::string>()); } catch (...) {} } return d; }
static bool jbool(const json& j, const char* k, bool d) { auto it = j.find(k); if (it != j.end() && it->is_boolean()) return it->get<bool>(); if (it != j.end() && it->is_number_integer()) return it->get<int>() != 0; return d; }
static std::string jstr(const json& j, const char* k, const std::string& d) { auto it = j.find(k); return it != j.end() && it->is_string() ? it->get<std::string>() : d; }

Config loadConfig(const std::string& dir) {
    Config c;
    fs::path file = fs::u8path(dir) / "config.json";
    std::ifstream f(file);
    if (!f) return c;
    json j = json::parse(f, nullptr, false);
    f.close();
    if (!j.is_object()) {                                  // damaged file: keep a copy so that the next save cannot destroy the passwords in it
        std::error_code ec; fs::rename(file, fs::u8path(dir) / "config.json.damaged", ec);
        return c;
    }
    if (j.contains("devices") && j["devices"].is_array()) for (auto& d : j["devices"]) {
        if (!d.is_object()) continue;
        Device x; x.id = jstr(d, "id", newId()); x.name = jstr(d, "name", ""); x.host = jstr(d, "host", ""); x.port = std::max(1, std::min(65535, jint(d, "port", 34567)));
        x.user = jstr(d, "user", "admin"); x.password = jstr(d, "password", "");
        if (!x.host.empty()) c.devices.push_back(x);
    }
    if (j.contains("cams") && j["cams"].is_array()) for (auto& v : j["cams"]) if (v.is_object()) { CamRef r{jstr(v, "dev", ""), jint(v, "ch", 0)}; if (r.ch >= 0 && r.ch < 256) c.cams.push_back(r); }
    c.grid = std::max(1, std::min(4, jint(j, "grid", 2)));
    c.tour = jbool(j, "tour", false); c.tourSec = std::max(3, jint(j, "tourSec", 10)); c.lang = jstr(j, "lang", "auto"); c.stretchSub = jbool(j, "stretchSub", true);
    c.winGeom = jstr(j, "winGeom", ""); c.winState = jstr(j, "winState", "");
    if (j.contains("settings") && j["settings"].is_object()) {
        const json& s = j["settings"]; AppSettings& a = c.st;
        a.autoConnect = jbool(s, "autoConnect", a.autoConnect); a.startStream = jstr(s, "startStream", a.startStream);
        a.startTab = jint(s, "startTab", a.startTab); a.startGrid = std::max(0, std::min(4, jint(s, "startGrid", a.startGrid)));
        a.exportDir = jstr(s, "exportDir", a.exportDir); a.exportAudio = jbool(s, "exportAudio", a.exportAudio); a.exportFast = jbool(s, "exportFast", a.exportFast);
        a.exportName = jstr(s, "exportName", a.exportName); a.exportExists = jstr(s, "exportExists", a.exportExists);
        a.snapDir = jstr(s, "snapDir", a.snapDir); a.snapFormat = jstr(s, "snapFormat", a.snapFormat); a.jpgQuality = std::max(10, std::min(100, jint(s, "jpgQuality", a.jpgQuality)));
        a.snapName = jstr(s, "snapName", a.snapName); a.snapExists = jstr(s, "snapExists", a.snapExists);
        a.playSpeed = std::max(0, std::min(4, jint(s, "playSpeed", a.playSpeed))); a.jumpSec = std::max(1, std::min(600, jint(s, "jumpSec", a.jumpSec)));
        a.playStart = jstr(s, "playStart", a.playStart); a.playBackMin = std::max(1, std::min(1440, jint(s, "playBackMin", a.playBackMin)));
        a.alarmFlashSec = std::max(1, std::min(300, jint(s, "alarmFlashSec", a.alarmFlashSec))); a.alarmBeep = jbool(s, "alarmBeep", a.alarmBeep);
        a.theme = jstr(s, "theme", a.theme); if (a.theme != "dark" && a.theme != "light") a.theme = "auto";
        a.startTab = std::max(0, std::min(2, a.startTab));
    }
    return c;
}

void saveConfig(const Config& c, const std::string& dir) {
    json j; j["devices"] = json::array(); j["cams"] = json::array();
    for (auto& d : c.devices) j["devices"].push_back({{"id", d.id}, {"name", d.name}, {"host", d.host}, {"port", d.port}, {"user", d.user}, {"password", d.password}});
    for (auto& v : c.cams) j["cams"].push_back({{"dev", v.dev}, {"ch", v.ch}});
    j["grid"] = c.grid; j["tour"] = c.tour; j["tourSec"] = c.tourSec; j["lang"] = c.lang; j["stretchSub"] = c.stretchSub; j["winGeom"] = c.winGeom; j["winState"] = c.winState;
    { const AppSettings& a = c.st; j["settings"] = {{"autoConnect", a.autoConnect}, {"startStream", a.startStream}, {"startTab", a.startTab}, {"startGrid", a.startGrid},
        {"exportDir", a.exportDir}, {"exportAudio", a.exportAudio}, {"exportFast", a.exportFast}, {"exportName", a.exportName}, {"exportExists", a.exportExists},
        {"snapDir", a.snapDir}, {"snapFormat", a.snapFormat}, {"jpgQuality", a.jpgQuality}, {"snapName", a.snapName}, {"snapExists", a.snapExists},
        {"playSpeed", a.playSpeed}, {"jumpSec", a.jumpSec}, {"playStart", a.playStart}, {"playBackMin", a.playBackMin}, {"alarmFlashSec", a.alarmFlashSec}, {"alarmBeep", a.alarmBeep}, {"theme", a.theme}}; }
    std::error_code ec; fs::create_directories(fs::u8path(dir), ec);
    fs::path p = fs::u8path(dir) / "config.json", tmp = fs::u8path(dir) / "config.json.tmp";
    std::string text = j.dump(2);
#ifndef _WIN32
    // created private from the start: the file holds recorder passwords
    { int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600); if (fd < 0) return; ssize_t n = ::write(fd, text.data(), text.size()); bool ok = n == static_cast<ssize_t>(text.size()) && ::fsync(fd) == 0; ::close(fd); if (!ok) { fs::remove(tmp, ec); return; } }
#else
    { std::ofstream f(tmp, std::ios::binary | std::ios::trunc); f << text; f.flush(); if (!f) { f.close(); fs::remove(tmp, ec); return; } }
#endif
    fs::rename(tmp, p, ec);          // on failure the previous config.json stays untouched
    if (ec) fs::remove(tmp, ec);
}
