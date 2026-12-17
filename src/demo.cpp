#include "demo.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

static std::atomic<bool> g_demo{false};
bool demoMode() { return g_demo; }
void setDemoMode(bool on) { g_demo = on; }

namespace {
// 5x7 glyphs, one row per entry, bit 4 = leftmost pixel
struct Glyph { char c; uint8_t rows[7]; };
const Glyph kFont[] = {
    {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}}, {'2', {14, 17, 1, 2, 4, 8, 31}}, {'3', {30, 1, 1, 14, 1, 1, 30}},
    {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 30, 1, 1, 17, 14}}, {'6', {6, 8, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}},
    {'8', {14, 17, 17, 14, 17, 17, 14}}, {'9', {14, 17, 17, 15, 1, 2, 12}}, {':', {0, 4, 4, 0, 4, 4, 0}}, {'-', {0, 0, 0, 31, 0, 0, 0}},
    {'C', {14, 17, 16, 16, 16, 17, 14}}, {'H', {17, 17, 17, 31, 17, 17, 17}}, {' ', {0, 0, 0, 0, 0, 0, 0}},
};
const Glyph* glyph(char c) { for (auto& g : kFont) if (g.c == c) return &g; return &kFont[14]; }

inline void put(RgbaImage& im, int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (x < 0 || y < 0 || x >= im.w || y >= im.h) return;
    uint8_t* p = &im.px[(static_cast<size_t>(y) * im.w + x) * 4]; p[0] = r; p[1] = g; p[2] = b; p[3] = 255;
}
void rect(RgbaImage& im, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) put(im, x, y, r, g, b); }
}  // namespace

RgbaImage makeTestCard(int w, int h, const std::string& text, int tick) {
    RgbaImage im; im.w = w; im.h = h; im.px.assign(static_cast<size_t>(w) * h * 4, 255);
    const int line = std::max(1, w / 640);
    // background: mid grey with a white 16 x 9 grid
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        bool gl = (x % (w / 16) < line) || (y % (h / 9) < line);
        uint8_t v = gl ? 235 : 118; put(im, x, y, v, v, v);
    }
    // outer frame and corner squares
    rect(im, 0, 0, w, line * 3, 235, 235, 235); rect(im, 0, h - line * 3, w, h, 235, 235, 235); rect(im, 0, 0, line * 3, h, 235, 235, 235); rect(im, w - line * 3, 0, w, h, 235, 235, 235);
    int cs = h / 12; rect(im, line * 3, line * 3, line * 3 + cs, line * 3 + cs, 20, 20, 20); rect(im, w - line * 3 - cs, line * 3, w - line * 3, line * 3 + cs, 235, 235, 235);
    rect(im, line * 3, h - line * 3 - cs, line * 3 + cs, h - line * 3, 235, 235, 235); rect(im, w - line * 3 - cs, h - line * 3 - cs, w - line * 3, h - line * 3, 20, 20, 20);
    // colour bars (white yellow cyan green magenta red blue black)
    static const uint8_t bars[8][3] = {{235, 235, 235}, {235, 235, 16}, {16, 235, 235}, {16, 235, 16}, {235, 16, 235}, {235, 16, 16}, {16, 16, 235}, {16, 16, 16}};
    int bx0 = static_cast<int>(w * 0.12), bx1 = static_cast<int>(w * 0.88), by0 = static_cast<int>(h * 0.10), by1 = static_cast<int>(h * 0.38);
    for (int i = 0; i < 8; i++) rect(im, bx0 + (bx1 - bx0) * i / 8, by0, bx0 + (bx1 - bx0) * (i + 1) / 8, by1, bars[i][0], bars[i][1], bars[i][2]);
    // grey steps and a smooth ramp
    int gy0 = static_cast<int>(h * 0.62), gy1 = static_cast<int>(h * 0.72);
    for (int i = 0; i < 11; i++) { uint8_t v = static_cast<uint8_t>(16 + (235 - 16) * i / 10); rect(im, bx0 + (bx1 - bx0) * i / 11, gy0, bx0 + (bx1 - bx0) * (i + 1) / 11, gy1, v, v, v); }
    int ry0 = static_cast<int>(h * 0.74), ry1 = static_cast<int>(h * 0.80);
    for (int x = bx0; x < bx1; x++) { uint8_t v = static_cast<uint8_t>(16 + (235 - 16) * (x - bx0) / std::max(1, bx1 - bx0)); rect(im, x, ry0, x + 1, ry1, v, v, v); }
    // circle with cross-hair in the centre
    double cx = w / 2.0, cy = h * 0.50, rad = h * 0.115;
    for (int y = static_cast<int>(cy - rad - 3); y <= static_cast<int>(cy + rad + 3); y++) for (int x = static_cast<int>(cx - rad - 3); x <= static_cast<int>(cx + rad + 3); x++) {
        double d = std::hypot(x - cx, y - cy);
        if (d <= rad - line * 2) put(im, x, y, 24, 24, 28); else if (d <= rad) put(im, x, y, 235, 235, 235);
    }
    // text in the circle
    int sc = std::max(2, h / 100), tw = static_cast<int>(text.size()) * 6 * sc - sc, tx = static_cast<int>(cx - tw / 2.0), ty = static_cast<int>(cy - 3.5 * sc);
    for (size_t i = 0; i < text.size(); i++) {
        const Glyph* g = glyph(text[i]);
        for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (g->rows[r] & (1 << (4 - c))) rect(im, tx + static_cast<int>(i) * 6 * sc + c * sc, ty + r * sc, tx + static_cast<int>(i) * 6 * sc + (c + 1) * sc, ty + (r + 1) * sc, 235, 235, 235);
    }
    // moving marker
    int mw = std::max(6, w / 40), span = bx1 - bx0 - mw, mx = bx0 + (tick * (w / 60 + 1)) % std::max(1, span);
    rect(im, bx0, static_cast<int>(h * 0.86), bx1, static_cast<int>(h * 0.90), 40, 40, 40); rect(im, mx, static_cast<int>(h * 0.86), mx + mw, static_cast<int>(h * 0.90), 255, 176, 32);
    return im;
}

std::vector<uint8_t> demoDayMap(int channel, Sec day) {
    std::vector<uint8_t> m(1440, 0);
    Sec now = localNowSec(); int last = dayStart(now) == dayStart(day) ? static_cast<int>((now - dayStart(now)) / 60) : 1439;
    for (int i = 0; i <= last && i < 1440; i++) m[i] = 1;
    for (int i = 190 + channel * 3; i < 230 + channel * 3 && i < 1440; i++) m[i] = 0;                    // a gap in the recording
    static const int ev[] = {251, 252, 253, 330, 331, 402, 462, 463, 464, 515, 543, 544, 600, 601, 602, 640, 641};
    for (int e : ev) { int i = e + channel * 7; if (i <= last && i < 1440 && m[i]) m[i] = 3; }
    return m;
}
