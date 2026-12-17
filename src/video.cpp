#include "video.hpp"
#include <cstring>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

static uint32_t le(const std::string& s, size_t o, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= static_cast<uint32_t>(static_cast<uint8_t>(s[o + i])) << (8 * i); return v; }

bool FrameParser::next(StreamFrame& f) {
    for (;;) {
        // find a frame prefix 00 00 01 Fx
        size_t i = 0;
        for (; i + 4 <= buf_.size(); i++) {
            if (buf_[i] == 0 && buf_[i + 1] == 0 && buf_[i + 2] == 1) {
                uint8_t t = static_cast<uint8_t>(buf_[i + 3]);
                if (t == 0xFC || t == 0xFD || t == 0xFE || t == 0xFA || t == 0xF9) break;
            }
        }
        if (i > 0) { if (i + 4 > buf_.size()) { buf_.erase(0, buf_.size() >= 3 ? buf_.size() - 3 : 0); return false; } buf_.erase(0, i); }
        if (buf_.size() < 8) return false;
        uint8_t t = static_cast<uint8_t>(buf_[3]);
        size_t n;
        if (t == 0xFC || t == 0xFE) { if (buf_.size() < 16) return false; n = le(buf_, 12, 4) + 16; }
        else if (t == 0xFD) n = le(buf_, 4, 4) + 8;
        else n = le(buf_, 6, 2) + 8;
        if (n > (32u << 20)) { buf_.erase(0, 4); continue; }          // implausible: resync
        if (buf_.size() < n) return false;
        f.type = t; f.data.assign(buf_, 0, n); f.hasTime = false;
        if (t == 0xFC || t == 0xFE) {
            uint32_t v = le(buf_, 8, 4);
            f.time = toSec(static_cast<int>(v >> 26) + 2000, (v >> 22) & 15, (v >> 17) & 31, (v >> 12) & 31, (v >> 6) & 63, v & 63);
            f.hasTime = true;
        }
        buf_.erase(0, n);
        return true;
    }
}

struct VideoDecoder::Impl {
    AVCodecContext* ctx = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* pkt = av_packet_alloc();
    SwsContext* sws = nullptr;
    int swsW = 0, swsH = 0, swsFmt = -1, outW = 0, outH = 0;
    ~Impl() { close(); av_frame_free(&frame); av_packet_free(&pkt); }
    void close() { if (ctx) avcodec_free_context(&ctx); if (sws) { sws_freeContext(sws); sws = nullptr; } }
};

VideoDecoder::VideoDecoder(int threads, int maxWidth) : d_(new Impl), threads_(threads), maxW_(maxWidth) {}
VideoDecoder::~VideoDecoder() = default;
void VideoDecoder::reset() { if (d_->ctx) avcodec_flush_buffers(d_->ctx); }

bool VideoDecoder::feed(const StreamFrame& f, RgbaImage& out) {
    if (!f.video()) return false;
    std::string pl = f.payload();
    if (f.iframe()) {
        size_t i = pl.find(std::string("\0\0\1", 3));
        bool hevc = i != std::string::npos && i + 3 < pl.size() && ((static_cast<uint8_t>(pl[i + 3]) >> 1) & 0x3F) == 32;
        if (!d_->ctx || hevc != hevc_) {
            d_->close(); hevc_ = hevc;
            const AVCodec* c = avcodec_find_decoder(hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
            if (!c) return false;
            d_->ctx = avcodec_alloc_context3(c);
            d_->ctx->thread_count = threads_;
            d_->ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
            d_->ctx->flags2 |= AV_CODEC_FLAG2_FAST;
            if (avcodec_open2(d_->ctx, c, nullptr) < 0) { d_->close(); return false; }
        }
    }
    if (!d_->ctx) return false;                                    // no I-frame yet
    if (av_new_packet(d_->pkt, static_cast<int>(pl.size())) < 0) return false;
    memcpy(d_->pkt->data, pl.data(), pl.size());
    int r = avcodec_send_packet(d_->ctx, d_->pkt);
    av_packet_unref(d_->pkt);
    if (r < 0) return false;
    bool got = false;
    while (avcodec_receive_frame(d_->ctx, d_->frame) >= 0) {
        AVFrame* fr = d_->frame;
        int w = fr->width, h = fr->height; srcW_ = w; srcH_ = h;
        if (w > maxW_) { h = h * maxW_ / w & ~1; w = maxW_; }
        if (!d_->sws || d_->swsW != fr->width || d_->swsH != fr->height || d_->swsFmt != fr->format || d_->outW != w || d_->outH != h) {
            if (d_->sws) sws_freeContext(d_->sws);
            d_->sws = sws_getContext(fr->width, fr->height, static_cast<AVPixelFormat>(fr->format), w, h, AV_PIX_FMT_RGBA, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
            d_->swsW = fr->width; d_->swsH = fr->height; d_->swsFmt = fr->format; d_->outW = w; d_->outH = h;
        }
        if (!d_->sws) continue;
        out.w = w; out.h = h; out.px.resize(static_cast<size_t>(w) * h * 4);
        uint8_t* dst[1] = {out.px.data()}; int ls[1] = {w * 4};
        sws_scale(d_->sws, fr->data, fr->linesize, 0, fr->height, dst, ls);
        got = true;
    }
    return got;
}

bool writePng(const std::string& path, const RgbaImage& img) {
    return img.w > 0 && stbi_write_png(path.c_str(), img.w, img.h, 4, img.px.data(), img.w * 4) != 0;
}
