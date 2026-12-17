// Small helpers shared by all modules: JSON alias, civil time <-> seconds, MD5 (for the DVRIP "sofia" password hash).
#pragma once
#include <string>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

// Local "device time" values are naive date-times (the recorder's clock, no zone). They are kept as seconds since 1970-01-01 00:00:00 "as if UTC",
// so arithmetic is plain and independent of the PC's time zone.
using Sec = int64_t;

inline int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}
inline Sec toSec(int y, int mo, int d, int h, int mi, int s) { return daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s; }
struct Civil { int y, mo, d, h, mi, s; };
inline Civil fromSec(Sec t) {
    int64_t z = (t >= 0 ? t : t - 86399) / 86400;
    int sod = static_cast<int>(t - z * 86400);
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    return {y + (m <= 2), static_cast<int>(m), static_cast<int>(d), sod / 3600, sod % 3600 / 60, sod % 60};
}
inline Sec dayStart(Sec t) { return t - ((t % 86400) + 86400) % 86400; }
inline std::string fmtDateTime(Sec t) { Civil c = fromSec(t); char b[32]; snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d", c.y, c.mo, c.d, c.h, c.mi, c.s); return b; }
inline std::string fmtDate(Sec t) { Civil c = fromSec(t); char b[16]; snprintf(b, sizeof b, "%04d-%02d-%02d", c.y, c.mo, c.d); return b; }
inline std::string fmtTime(Sec t) { Civil c = fromSec(t); char b[16]; snprintf(b, sizeof b, "%02d:%02d:%02d", c.h, c.mi, c.s); return b; }
inline bool parseDateTime(const std::string& s, Sec& out) {
    int y, mo, d, h, mi, sec;
    if (sscanf(s.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &sec) != 6) return false;
    out = toSec(y, mo, d, h, mi, sec); return true;
}
// This PC's local wall clock as a naive Sec (same convention).
inline Sec localNowSec() { time_t t = time(nullptr); struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    return toSec(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec); }

std::string md5Raw(const std::string& data);          // 16 raw bytes
std::string sofiaHash(const std::string& password);   // DVRIP password hash (8 chars)
