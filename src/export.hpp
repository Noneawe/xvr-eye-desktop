// Export of a recorded time window to an MP4 file: the video is copied (no re-encoding), G.711 audio is encoded to AAC.
#pragma once
#include "workers.hpp"

class ExportJob {
public:
    enum class State { Running, Done, Failed, Cancelled };
    // [begin, end] in recorder time. fastLevel 0 = real time, 1..4 = the recorder's Fast playback (faster than real time when its link allows).
    ExportJob(const Device& d, int channel, Sec begin, Sec end, const std::string& path, bool audio, int fastLevel);
    ~ExportJob();
    void cancel();
    std::atomic<State> state{State::Running};
    std::atomic<double> progress{0};
    StatusText message;                       // error text, or a summary when done
    std::atomic<bool> hasAudio{false};
    std::string path() const { return path_; }
private:
    void run();
    bool mux(const std::string& spool, struct Spool& sp);
    Device dev_; int ch_; Sec begin_, end_; std::string path_; bool audio_; int fast_;
    std::atomic<bool> cancel_{false};
    std::mutex sm_; Session* cur_ = nullptr;
    std::thread th_;
};
