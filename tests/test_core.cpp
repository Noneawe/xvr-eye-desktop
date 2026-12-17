// Unit tests of the protocol-independent core: time helpers, password hash, frame parser. Run: ctest --test-dir build
#include "i18n.hpp"
#include "util.hpp"
#include "video.hpp"
#include <cstdio>
#include <cstdlib>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static std::string le32(uint32_t v) { std::string s(4, 0); for (int i = 0; i < 4; i++) s[i] = static_cast<char>(v >> (8 * i)); return s; }

int main() {
    // time conversion round trip (reference: Python datetime)
    Sec t = toSec(2026, 12, 16, 20, 44, 8);
    CHECK(t == 1797453848);
    Civil c = fromSec(t); CHECK(c.y == 2026 && c.mo == 12 && c.d == 16 && c.h == 20 && c.mi == 44 && c.s == 8);
    CHECK(fmtDateTime(t) == "2026-12-16 20:44:08");
    CHECK(dayStart(t) == toSec(2026, 12, 16, 0, 0, 0));
    CHECK(dayStart(toSec(2026, 12, 16, 0, 0, 0) - 1) == toSec(2026, 12, 15, 0, 0, 0));
    Sec p; CHECK(parseDateTime("2024-02-29 23:59:59", p) && fmtDateTime(p) == "2024-02-29 23:59:59");
    CHECK(!parseDateTime("garbage", p));

    // DVRIP password hash (reference values from xmeye_dvrip.sofia_hash)
    CHECK(sofiaHash("test123") == "LsVI4asl");
    CHECK(sofiaHash("") == "tlJwpbo6");
    CHECK(sofiaHash("admin") == "6QNMIQGe");

    // frame parser: an I-frame with time, a P-frame, an audio frame, split into odd chunks, with leading garbage
    std::string iframe = std::string("\0\0\1\xFC", 4) + std::string(4, 0);
    uint32_t tv = (26u << 26) | (12u << 22) | (16u << 17) | (20u << 12) | (44u << 6) | 8u;      // 2026-12-16 20:44:08
    iframe += le32(tv) + le32(5) + "ABCDE";
    std::string pframe = std::string("\0\0\1\xFD", 4) + le32(3) + "xyz";
    std::string audio = std::string("\0\0\1\xFA", 4) + std::string("\x0E\x02", 2) + std::string("\x02\x00", 2) + "ab";
    std::string stream = "garbage" + iframe + pframe + audio;
    FrameParser fp; StreamFrame f; int n = 0; bool sawTime = false;
    for (size_t i = 0; i < stream.size(); i += 5) {
        fp.push(stream.data() + i, std::min<size_t>(5, stream.size() - i));
        while (fp.next(f)) {
            n++;
            if (f.type == 0xFC) { CHECK(f.hasTime && f.time == t); CHECK(f.payload() == "ABCDE"); sawTime = true; }
            if (f.type == 0xFD) CHECK(f.payload() == "xyz" && !f.hasTime);
            if (f.type == 0xFA) CHECK(!f.video());
        }
    }
    CHECK(n == 3 && sawTime);
    // translations: tables, locale detection, fallbacks
    setLanguage("de"); CHECK(std::string(T("Playback")) == "Wiedergabe"); CHECK(activeLanguage() == "de");
    setLanguage("auto", "pl_PL.UTF-8"); CHECK(activeLanguage() == "pl");
    setLanguage("auto", "no_NO"); CHECK(activeLanguage() == "nb");
    setLanguage("auto", "es_MX.UTF-8"); CHECK(activeLanguage() == "es-419" && std::string(T("Playback")) == "Reproducción");
    setLanguage("auto", "xx_YY"); CHECK(activeLanguage() == "en" && std::string(T("Playback")) == "Playback");
    setLanguage("ja", "", {"en", "pl"}); CHECK(activeLanguage() == "en");         // a front end with a limited font
    setLanguage("fr"); CHECK(std::string(T("a string that is not in the table")) == "a string that is not in the table");
    for (int i = 0; i < kI18nTableCount; i++) for (int k = 0; k < kI18nKeyCount; k++) if (!kI18nTables[i].tr[k][0]) { printf("empty translation %s #%d\n", kI18nTables[i].tag, k + 1); fails++; }
    if (fails == 0) printf("all tests passed\n");
    return fails ? 1 : 0;
}
