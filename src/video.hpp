// DVRIP A/V frame parser and an FFmpeg video decoder (H.264 / H.265, Annex-B payload of the frames).
#pragma once
#include "util.hpp"
#include <memory>
#include <string>
#include <vector>

struct StreamFrame {
    uint8_t type = 0;            // 0xFC / 0xFE I-frame, 0xFD P-frame, 0xFA / 0xF9 audio
    std::string data;            // whole frame including its 8/16-byte header
    bool hasTime = false;        // only I-frames carry the (recorder clock) time
    Sec time = 0;
    bool video() const { return type == 0xFC || type == 0xFD || type == 0xFE; }
    bool iframe() const { return type == 0xFC || type == 0xFE; }
    std::string payload() const { return data.substr(type == 0xFD ? 8 : 16); }
};

// Chunks of the byte stream (not frame aligned) in, whole frames out. Garbage is skipped up to the next frame prefix.
class FrameParser {
public:
    void push(const char* p, size_t n) { buf_.append(p, n); }
    bool next(StreamFrame& f);
private:
    std::string buf_;
};

struct RgbaImage {
    int w = 0, h = 0;
    std::vector<uint8_t> px;     // w*h*4
};

class VideoDecoder {
public:
    VideoDecoder(int threads = 1, int maxWidth = 1920);
    ~VideoDecoder();
    // Feeds one video frame. Returns true when a picture came out (in `out`). P-frames before the first I-frame are dropped.
    bool feed(const StreamFrame& f, RgbaImage& out);
    void reset();                // after a seek: wait for the next I-frame
    bool codecIsHevc() const { return hevc_; }
    int srcW() const { return srcW_; }          // size of the decoded picture before scaling (0 until the first picture)
    int srcH() const { return srcH_; }
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
    bool hevc_ = false;
    int srcW_ = 0, srcH_ = 0;
    int threads_, maxW_;
};

bool writePng(const std::string& path, const RgbaImage& img);
