#include "export.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
}

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// Frames are spooled to a temporary file in arrival order, then muxed in a second pass once the frame rate is known.
struct Rec { uint8_t type; bool hasTime; Sec time; uint64_t off; uint32_t len; };
struct Spool {
    std::ofstream out;                // written while receiving
    std::ifstream in;                 // read back for the mux pass
    uint64_t size = 0;
    std::vector<Rec> recs;
    long nVideo = 0, nAudio = 0;
    long firstI = -1;                 // video index of the first I-frame (always 0: the spool starts at an I-frame)
    Sec firstTime = 0, lastTime = 0; long lastIdx = 0;     // first I-frame time; the I-frame that ended the window
    std::vector<std::pair<long, Sec>> anchors;            // (video index, time) of every I-frame, for the frame rate
};

static const int kRates[] = {4000, 8000, 11025, 16000, 20000, 22050, 32000, 44100, 48000};
static int retOfJson(const json& r) { if (!r.contains("Ret")) return -1; return r["Ret"].is_string() ? std::atoi(r["Ret"].get<std::string>().c_str()) : r["Ret"].get<int>(); }
static int16_t alaw(uint8_t a) { a ^= 0x55; int t = (a & 0x0F) << 4, seg = (a & 0x70) >> 4; t = seg == 0 ? t + 8 : (t + 0x108) << (seg - 1); return static_cast<int16_t>((a & 0x80) ? t : -t); }
static int16_t ulaw(uint8_t u) { u = ~u; int t = (((u & 0x0F) << 3) + 0x84) << ((u & 0x70) >> 4); return static_cast<int16_t>((u & 0x80) ? 0x84 - t : t - 0x84); }

ExportJob::ExportJob(const Device& d, int channel, Sec begin, Sec end, const std::string& path, bool audio, int fastLevel)
    : dev_(d), ch_(channel), begin_(begin), end_(end), path_(path), audio_(audio), fast_(fastLevel) { th_ = std::thread([this] { run(); }); }

ExportJob::~ExportJob() { cancel(); if (th_.joinable()) th_.join(); }
void ExportJob::cancel() { cancel_ = true; std::lock_guard<std::mutex> g(sm_); if (cur_) cur_->close(); }

void ExportJob::run() {
    std::string spoolPath = path_ + ".part";
    Spool sp;
    try {
        std::error_code ec; fs::create_directories(fs::u8path(path_).parent_path(), ec);
                sp.out.open(fs::u8path(spoolPath), std::ios::binary | std::ios::trunc);
        if (!sp.out) throw std::runtime_error("cannot write " + spoolPath);
        Session s(dev_.host, dev_.port, dev_.user, dev_.password, 8, 10);
        CurGuard cg{sm_, cur_};
        { std::lock_guard<std::mutex> g(sm_); cur_ = &s; if (cancel_) s.close(); }
        static const char* kDummy = "/idea0/2015-10-20/001/00.00.00-00.00.09[H][@bff][0].h264";
        auto pb = [&](int msg, const char* action, int level = 0) {
            json par = {{"PlayMode", "ByTime"}, {"FileName", kDummy}, {"Channel", ch_}, {"StreamType", 0}, {"Value", std::abs(level)}, {"TransMode", "TCP"}};
            s.send(msg, {{"Name", "OPPlayBack"}, {"SessionID", s.sidStr()}, {"OPPlayBack", {
                {"Action", action}, {"Parameter", par}, {"StartTime", fmtDateTime(begin_)}, {"EndTime", fmtDateTime(end_)}}}}, ch_);
        };
        pb(MSG_PLAY_CLAIM, "Claim");
        json r = s.recvJson();
        if (retOfJson(r) != 100) throw DvripError(retOfJson(r), "claim");
        pb(MSG_PLAY_START, "Start");
        if (fast_ > 0) pb(MSG_PLAY_START, "Fast", fast_);
        FrameParser parser; StreamFrame f; bool started = false, stop = false;
        auto lastData = Clock::now();
        while (!stop && !cancel_) {
            int msg; std::string body;
            if (!s.recv(msg, body, 1)) { if (Clock::now() - lastData > std::chrono::seconds(started ? 20 : 30)) throw std::runtime_error("no data from the recorder"); continue; }
            lastData = Clock::now();
            if (body.empty()) break;                                   // end of the window
            if (msg != MSG_PLAY_DATA) continue;
            parser.push(body.data(), body.size());
            while (parser.next(f)) {
                if (f.iframe() && f.hasTime) {
                    if (f.time >= end_) { sp.lastTime = f.time; sp.lastIdx = sp.nVideo; sp.anchors.push_back({sp.nVideo, f.time}); stop = true; break; }
                    progress = std::min(1.0, std::max(0.0, static_cast<double>(f.time - begin_) / std::max<Sec>(1, end_ - begin_)));
                }
                if (!started) { if (!f.iframe()) continue; started = true; sp.firstTime = f.hasTime ? f.time : begin_; }
                if (f.type == 0xFA && !audio_) continue;
                if (f.type != 0xFA && !f.video()) continue;
                if (f.iframe() && f.hasTime) { sp.lastTime = f.time; sp.lastIdx = sp.nVideo; sp.anchors.push_back({sp.nVideo, f.time}); }
                Rec rc{f.type, f.hasTime, f.time, sp.size, static_cast<uint32_t>(f.data.size())};
                if (f.type == 0xFA) { if (f.data.size() < 8) continue; sp.nAudio++; } else sp.nVideo++;
                for (size_t o = 0; o < f.data.size() && sp.out; o += 16384) sp.out.write(f.data.data() + o, static_cast<std::streamsize>(std::min<size_t>(16384, f.data.size() - o)));
                sp.size += f.data.size();
                if (!sp.out) throw std::runtime_error("write error on the temporary file (disk full?)");
                sp.recs.push_back(rc);
            }
        }
        { std::lock_guard<std::mutex> g(sm_); cur_ = nullptr; }
        if (cancel_) { state = State::Cancelled; sp.out.close(); fs::remove(fs::u8path(spoolPath), ec); return; }
        if (sp.nVideo < 2) throw std::runtime_error("the recorder returned no video for this window");
        try { pb(MSG_PLAY_START, "Stop"); } catch (...) {}
        s.close();
        progress = 1.0;
        sp.out.flush(); if (!sp.out) throw std::runtime_error("write error on the temporary file (disk full?)");
        sp.out.close();
        sp.in.open(fs::u8path(spoolPath), std::ios::binary);
        if (!sp.in) throw std::runtime_error("cannot read back " + spoolPath);
        if (!mux(spoolPath, sp)) throw std::runtime_error(message.get());
        sp.in.close(); fs::remove(fs::u8path(spoolPath), ec);
        state = State::Done;
    } catch (const std::exception& e) {
        if (cancel_) { state = State::Cancelled; }
        else { message.set(e.what()); state = State::Failed; }
        sp.out.close(); sp.in.close();
        std::error_code ec; fs::remove(fs::u8path(spoolPath), ec); fs::remove(fs::u8path(path_ + ".writing"), ec);   // an existing file at path_ is never touched on failure
    }
}

bool ExportJob::mux(const std::string&, Spool& sp) {
    auto fail = [&](const std::string& m) { message.set(m); return false; };
    // frame rate from the time of the first I-frame and the I-frame that ended the window (1 s resolution)
    auto readRec = [&](const Rec& r, std::string& out) { out.resize(r.len); sp.in.clear(); sp.in.seekg(static_cast<std::streamoff>(r.off)); sp.in.read(out.data(), r.len); return static_cast<bool>(sp.in); };
    // first video frame -> codec, size
    std::string first; const Rec* fr = nullptr;
    for (auto& r : sp.recs) if (r.type == 0xFC || r.type == 0xFE) { fr = &r; break; }
    if (!fr) return fail("no I-frame in " + std::to_string(sp.recs.size()) + " records");
    if (!readRec(*fr, first)) return fail("cannot read back the temporary file");
    StreamFrame sf; sf.type = fr->type; sf.data = first;
    std::string extra = sf.payload();
    size_t i0 = extra.find(std::string("\0\0\1", 3));
    bool hevc = i0 != std::string::npos && i0 + 3 < extra.size() && ((static_cast<uint8_t>(extra[i0 + 3]) >> 1) & 0x3F) == 32;
    VideoDecoder dec(1, 1 << 14); RgbaImage img;
    for (auto& r : sp.recs) {
        if (!(r.type == 0xFC || r.type == 0xFD || r.type == 0xFE)) continue;
        std::string d; readRec(r, d); StreamFrame x; x.type = r.type; x.data = d;
        if (dec.feed(x, img) || dec.srcW() > 0) break;
    }
    if (dec.srcW() <= 0) return fail("cannot decode the video (size unknown)");

    const std::string tmpOut = path_ + ".writing";      // the clip is written here and renamed over path_ only when complete
    AVFormatContext* oc = nullptr;
    if (avformat_alloc_output_context2(&oc, nullptr, "mp4", tmpOut.c_str()) < 0 || !oc) return fail("cannot create the MP4 muxer");
    struct Guard { AVFormatContext*& oc; AVCodecContext*& ac; ~Guard() { if (ac) avcodec_free_context(&ac); if (oc) { if (oc->pb) avio_closep(&oc->pb); avformat_free_context(oc); } } };
    AVCodecContext* ac = nullptr;
    Guard guard{oc, ac};
    AVStream* vs = avformat_new_stream(oc, nullptr);
    if (!vs) return fail("cannot create the video stream");
    vs->time_base = AVRational{1, 90000};
    AVCodecParameters* vp = vs->codecpar;
    vp->codec_type = AVMEDIA_TYPE_VIDEO; vp->codec_id = hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
    vp->width = dec.srcW(); vp->height = dec.srcH();
    vp->extradata = static_cast<uint8_t*>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    memcpy(vp->extradata, extra.data(), extra.size()); vp->extradata_size = static_cast<int>(extra.size());

    // audio (G.711 -> AAC mono, same sample rate)
    AVStream* as = nullptr; int audioRate = 0; bool alawCodec = true;
    if (audio_ && sp.nAudio > 0) {
        std::string a;
        for (auto& r : sp.recs) if (r.type == 0xFA) { readRec(r, a); break; }
        int code = static_cast<uint8_t>(a[4]), idx = static_cast<uint8_t>(a[5]);
        if ((code == 14 || code == 10) && idx >= 1 && idx <= 9 && kRates[idx - 1] >= 8000) { audioRate = kRates[idx - 1]; alawCodec = code == 14; }
    }
    if (audioRate) {
        const AVCodec* enc = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (enc) {
            ac = avcodec_alloc_context3(enc);
            ac->sample_fmt = AV_SAMPLE_FMT_FLTP; ac->sample_rate = audioRate; ac->bit_rate = 48000;
            av_channel_layout_default(&ac->ch_layout, 1);
            ac->time_base = AVRational{1, audioRate};
            if (oc->oformat->flags & AVFMT_GLOBALHEADER) ac->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            if (avcodec_open2(ac, enc, nullptr) == 0) {
                as = avformat_new_stream(oc, nullptr);
                if (as) { avcodec_parameters_from_context(as->codecpar, ac); as->time_base = AVRational{1, audioRate}; }
            } else avcodec_free_context(&ac);
        }
    }
    hasAudio = as != nullptr;

    // Presentation time of every video frame (seconds from the first frame). P-frames carry no time, so:
    //  - with audio the audio samples are the clock: frames are placed where they sit between audio frames in the stream (capture order);
    //  - otherwise the I-frame times (recorder clock, 1 s resolution) are anchors and P-frames are spread evenly between them.
    std::vector<double> vsec; vsec.reserve(sp.nVideo);
    if (as) {
        double a = 0; size_t i = 0;
        while (i < sp.recs.size()) {
            if (sp.recs[i].type == 0xFA) { a += (sp.recs[i].len - 8) / static_cast<double>(audioRate); i++; continue; }
            size_t j = i; while (j < sp.recs.size() && sp.recs[j].type != 0xFA) j++;
            double step = j < sp.recs.size() ? (sp.recs[j].len - 8) / static_cast<double>(audioRate) : 0.04;
            for (size_t k = i; k < j; k++) vsec.push_back(a + step * static_cast<double>(k - i) / static_cast<double>(j - i));
            i = j;
        }
        // video frames arrive in bursts between audio frames: keep the audio time only at I-frames (and the last frame) and spread the frames between them evenly
        std::vector<long> keys; long vidx = 0;
        for (auto& r : sp.recs) { if (r.type == 0xFA) continue; if (r.type == 0xFC || r.type == 0xFE) keys.push_back(vidx); vidx++; }
        if (keys.empty() || keys.front() != 0) keys.insert(keys.begin(), 0);
        if (keys.back() != sp.nVideo - 1) keys.push_back(sp.nVideo - 1);
        std::vector<double> raw = vsec;
        for (size_t k = 0; k + 1 < keys.size(); k++) {
            long i0 = keys[k], i1 = keys[k + 1];
            for (long v = i0; v < i1; v++) vsec[v] = raw[i0] + (raw[i1] - raw[i0]) * static_cast<double>(v - i0) / static_cast<double>(i1 - i0);
        }
    } else {
        const auto& an = sp.anchors;
        double fpsFallback = 25.0;
        if (an.size() >= 2 && an.back().second - an.front().second >= 5 && an.back().first > an.front().first) fpsFallback = static_cast<double>(an.back().first - an.front().first) / static_cast<double>(an.back().second - an.front().second);
        fpsFallback = std::max(1.0, std::min(60.0, fpsFallback));
        double tailRate = fpsFallback;       // frames after the last I-frame: rate of the last full GOP
        if (an.size() >= 2) {
            long df = an.back().first - an[an.size() - 2].first; Sec dt = an.back().second - an[an.size() - 2].second;
            if (df >= 5 && dt >= 1) tailRate = std::max(1.0, std::min(60.0, static_cast<double>(df) / static_cast<double>(dt)));
        }
        for (long v = 0; v < sp.nVideo; v++) {
            size_t k = 0; while (k + 1 < an.size() && an[k + 1].first <= v) k++;
            if (an.size() >= 2 && k + 1 < an.size() && an[k + 1].first > an[k].first)
                vsec.push_back(static_cast<double>(an[k].second - sp.firstTime) + static_cast<double>(v - an[k].first) / static_cast<double>(an[k + 1].first - an[k].first) * static_cast<double>(an[k + 1].second - an[k].second));
            else vsec.push_back(static_cast<double>(an.empty() ? 0 : an[k].second - sp.firstTime) + static_cast<double>(v - (an.empty() ? 0 : an[k].first)) / tailRate);
        }
    }
    for (size_t v = 1; v < vsec.size(); v++) if (vsec[v] < vsec[v - 1] + 0.004) vsec[v] = vsec[v - 1] + 0.004;     // strictly increasing
    double fps = vsec.size() > 1 && vsec.back() > 0 ? static_cast<double>(vsec.size() - 1) / vsec.back() : 25.0;
    vs->avg_frame_rate = av_d2q(fps, 1000);
    if (!(oc->oformat->flags & AVFMT_NOFILE) && avio_open(&oc->pb, tmpOut.c_str(), AVIO_FLAG_WRITE) < 0) return fail("cannot write " + path_);
    AVDictionary* opts = nullptr; av_dict_set(&opts, "movflags", "+faststart", 0);
    if (avformat_write_header(oc, &opts) < 0) { av_dict_free(&opts); return fail("cannot write the MP4 header"); }
    av_dict_free(&opts);

    AVPacket* pkt = av_packet_alloc();
    std::vector<float> pend;                      // audio samples waiting for a full AAC frame
    int64_t aPts = 0; bool werr = false;
    auto writeAudioFrames = [&](bool flush) {
        if (!ac || !as) return;
        AVFrame* fr2 = av_frame_alloc();
        while (static_cast<int>(pend.size()) >= ac->frame_size || (flush && !pend.empty())) {
            int n = std::min<int>(ac->frame_size, static_cast<int>(pend.size()));
            fr2->nb_samples = ac->frame_size; fr2->format = AV_SAMPLE_FMT_FLTP; fr2->sample_rate = audioRate;
            av_channel_layout_default(&fr2->ch_layout, 1);
            if (av_frame_get_buffer(fr2, 0) < 0) break;
            float* dst = reinterpret_cast<float*>(fr2->data[0]);
            for (int i = 0; i < ac->frame_size; i++) dst[i] = i < n ? pend[i] : 0.f;
            fr2->pts = aPts; aPts += ac->frame_size;
            pend.erase(pend.begin(), pend.begin() + n);
            if (avcodec_send_frame(ac, fr2) >= 0) while (avcodec_receive_packet(ac, pkt) >= 0) { av_packet_rescale_ts(pkt, AVRational{1, audioRate}, as->time_base); pkt->stream_index = as->index; if (av_interleaved_write_frame(oc, pkt) < 0) werr = true; }
            av_frame_unref(fr2);
        }
        if (flush && avcodec_send_frame(ac, nullptr) >= 0) while (avcodec_receive_packet(ac, pkt) >= 0) { av_packet_rescale_ts(pkt, AVRational{1, audioRate}, as->time_base); pkt->stream_index = as->index; if (av_interleaved_write_frame(oc, pkt) < 0) werr = true; }
        av_frame_free(&fr2);
    };

    long vi = 0; int64_t lastDts = -1; std::string d;
    for (auto& r : sp.recs) {
        if (cancel_) { av_packet_free(&pkt); return fail("cancelled"); }
        if (werr) break;
        if (!readRec(r, d)) break;
        if (r.type == 0xFA) {
            if (!as) continue;
            for (size_t i = 8; i < d.size(); i++) { uint8_t b = static_cast<uint8_t>(d[i]); pend.push_back((alawCodec ? alaw(b) : ulaw(b)) / 32768.f); }
            writeAudioFrames(false);
            continue;
        }
        StreamFrame x; x.type = r.type; x.data = d;
        std::string pl = x.payload();
        if (av_new_packet(pkt, static_cast<int>(pl.size())) < 0) break;
        memcpy(pkt->data, pl.data(), pl.size());
        pkt->pts = pkt->dts = static_cast<int64_t>(std::llround(vsec[vi] * 90000.0));
        pkt->duration = vi + 1 < static_cast<long>(vsec.size()) ? static_cast<int64_t>(std::llround((vsec[vi + 1] - vsec[vi]) * 90000.0)) : static_cast<int64_t>(std::llround(90000.0 / fps));
        if (x.iframe()) pkt->flags |= AV_PKT_FLAG_KEY;
        pkt->stream_index = vs->index;
        vi++;
        if (vi > 0 && pkt->pts <= lastDts) pkt->pts = pkt->dts = lastDts + 1;
        lastDts = pkt->dts;
        if (av_interleaved_write_frame(oc, pkt) < 0) { av_packet_free(&pkt); return fail("write error (disk full?)"); }
    }
    writeAudioFrames(true);
    av_packet_free(&pkt);
    if (werr) return fail("write error (disk full?)");
    if (av_write_trailer(oc) < 0) return fail("write error while finishing the file (disk full?)");
    if (oc->pb) { avio_flush(oc->pb); if (oc->pb->error < 0) return fail("write error while finishing the file (disk full?)"); }
    if (oc->pb && avio_closep(&oc->pb) < 0) return fail("write error while closing the file (disk full?)");
    { std::error_code rec; fs::rename(fs::u8path(tmpOut), fs::u8path(path_), rec); if (rec) return fail("cannot move the finished file into place: " + rec.message()); }
    char buf[160]; snprintf(buf, sizeof buf, "%ld frames, %.1f fps, %s", sp.nVideo, fps, as ? "with audio" : (audio_ && sp.nAudio == 0 ? "no audio in the recording" : "no audio"));
    message.set(buf);
    return true;
}
