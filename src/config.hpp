// Settings stored as JSON in the user's config folder (passwords are kept there in plain text, file mode 0600 on Linux).
#pragma once
#include "workers.hpp"
#include <string>
#include <vector>

struct CamRef { std::string dev; int ch = 0; bool operator==(const CamRef& o) const { return dev == o.dev && ch == o.ch; } };

// Application preferences edited on the Settings tab. Empty folder = the default one (Videos / Pictures + /xvr-eye-desktop).
struct AppSettings {
    // startup
    bool autoConnect = true;               // false: the live view waits until the user presses Connect
    std::string startStream = "sub";       // sub | main | auto (main for a 1x1 grid, sub otherwise); a maximized tile is always main
    int startTab = 0;                      // 0 live, 1 playback, 2 recorder
    int startGrid = 0;                     // 0 = the grid used last
    // MP4 export
    std::string exportDir;
    bool exportAudio = true, exportFast = true;
    std::string exportName = "{recorder}_{channel}_{date}_{time}";
    std::string exportExists = "suffix";   // suffix | overwrite | ask
    // snapshots
    std::string snapDir;
    std::string snapFormat = "png";        // png | jpg
    int jpgQuality = 90;
    std::string snapName = "{recorder}_{channel}_{datetime}";
    std::string snapExists = "suffix";
    // playback
    int playSpeed = 1;                     // index into 0.5x 1x 2x 5x 11x
    int jumpSec = 10;                      // arrow keys and the -/+ buttons
    std::string playStart = "latest";      // latest | back (a number of minutes before now)
    int playBackMin = 5;
    // alarms
    int alarmFlashSec = 15;
    bool alarmBeep = false;
    std::string theme = "auto";     // auto (follow the system) | dark | light
};

struct Config {
    AppSettings st;
    std::vector<Device> devices;
    std::vector<CamRef> cams;      // the cameras of the view, in grid order
    int grid = 2;                  // tiles per side: 1, 2, 3, 4
    bool tour = false;             // rotate through pages of the grid
    int tourSec = 10;
    bool stretchSub = true;        // show sub streams stretched to 16:9 like the main stream (cameras often send 4:3 sub streams)
    std::string winGeom, winState;  // main window geometry and dock layout (Qt saveGeometry / saveState, base64)
    std::string lang = "auto";     // auto | en | pl
};

std::string configDir();
Config loadConfig(const std::string& dir);
void saveConfig(const Config& c, const std::string& dir);
std::string newId();
