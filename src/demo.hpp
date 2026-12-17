// Demo mode (--demo): no network. Live and playback show a test card instead of video; recorder data is fictitious (assets/demo/details.json).
#pragma once
#include "util.hpp"
#include "video.hpp"
#include <vector>

bool demoMode();
void setDemoMode(bool on);
// A colour-bar / grey-ramp / circle test card (like the ones used to adjust CRT monitors). `text` (digits, ':', '-', 'C', 'H') is drawn in the centre,
// `tick` moves a marker along the bottom so that a live picture can be told from a frozen one.
RgbaImage makeTestCard(int w, int h, const std::string& text, int tick);
std::vector<uint8_t> demoDayMap(int channel, Sec day);      // 1440 values: bit 0 recorded, bit 1 event
