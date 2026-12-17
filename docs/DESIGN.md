# Design notes

- **Why C++ / Dear ImGui / SDL2 / FFmpeg:** one native binary on Linux and Windows without a Qt installation; ImGui draws the custom timeline and tile grid directly; FFmpeg decodes H.264/H.265.
- **Protocol:** ported from the Python reference (`xmeye_dvrip.py`, verified on a real NVR): plain login (`DVRIP-Web`, MD5 "sofia" hash), `OPMonitor` live (Claim 1413, Start 1410, data 1412), `OPPlayBack` by time (Claim 1424 and control 1420 with the channel in header byte 12, data 1422), `OPFileQuery` day map (1444/1445), `OPTimeQuery`, `DeviceInformation` (channel count), `AVEnc.VideoWidget` (channel names), alarm push (1500/1504).
- **Threads:** one thread and one Session per live tile / playback / alarm listener (a Session allows one Claim). The UI thread only draws and copies the latest frame (`FrameBox`). Workers reconnect with a back-off.
- **Playback seek:** `Locate` inside the claimed window (window = from the start time to the end of the day); a seek before the window start reopens the stream from there. After a seek, frames are dropped until an I-frame near the target arrives. The position is the last I-frame time plus the wall-clock time at the current speed.
- **Times:** recorder-clock times are naive seconds (no zone). The recorder clock offset is read once per recorder.
- **Not done on purpose:** anything that writes to the recorder (config, time, accounts, talk).
