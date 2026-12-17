// XVR Eye Desktop (Qt 6 front end). Same network/decoder/export core as the ImGui build; only the interface differs.
#include "../export.hpp"
#include "dialogs.hpp"
#include "mainwindow.hpp"
#include "theme.hpp"
#include "../demo.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QComboBox>
#include <QIcon>
#include <QLocale>
#include <QTimer>
#include <cstdio>

int main(int argc, char** argv) {
    std::string cfgDir = configDir(), exportSpec, exportFile, seekSpec, pbAt; bool noAudio = false, testConn = false, showAdd = false, langPopup = false; int recPage = -1, tabArg = -1, fast = 0, pbCh = 0, grid = 0, zoom = 0; double shotAfter = 10, showExport = -1; std::string shot, dumpDetails; bool demo = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i]; auto val = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--config-dir") cfgDir = val(); else if (a == "--grid") grid = atoi(val().c_str()); else if (a == "--zoom") zoom = atoi(val().c_str());
        else if (a == "--screenshot") shot = val(); else if (a == "--after") shotAfter = atof(val().c_str());
        else if (a == "--export") { exportSpec = val(); exportFile = val(); } else if (a == "--fast") fast = atoi(val().c_str()); else if (a == "--noaudio") noAudio = true; else if (a == "--test-connection") testConn = true;
        else if (a == "--playback-at") pbAt = val(); else if (a == "--playback-ch") pbCh = atoi(val().c_str()) - 1; else if (a == "--seek") seekSpec = val();
        else if (a == "--rec-page") recPage = atoi(val().c_str()); else if (a == "--tab") tabArg = atoi(val().c_str()); else if (a == "--show-add") showAdd = true; else if (a == "--lang-popup") langPopup = true; else if (a == "--show-export") showExport = atof(val().c_str());
        else if (a == "--demo") demo = true; else if (a == "--dump-details") dumpDetails = val(); else if (a == "--help") { printf("xvr-eye-desktop-qt [--config-dir DIR] [--grid N] [--screenshot FILE --after S] [--playback-at 'YYYY-MM-DD HH:MM:SS' --playback-ch N] [--zoom N]\n  [--export 'YYYY-MM-DD HH:MM:SS+SECONDS' FILE [--fast 4] [--noaudio]]\n"); return 0; }
    }
    if (testConn) {                                    // headless: run the connection test of every configured recorder
        Config c = loadConfig(cfgDir);
        for (auto& d : c.devices) {
            auto t = std::make_shared<ConnTest>(); testConnection(d, t);
            while (!t->done) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            for (auto& s : t->snapshot()) printf("%s %s: %s\n", s.ok ? "OK  " : "FAIL", s.what.c_str(), s.detail.c_str());
        }
        return 0;
    }
    if (!dumpDetails.empty()) {                        // headless: read-only snapshot of the first recorder as JSON (used to build the sanitised demo data)
        Config c = loadConfig(cfgDir); if (c.devices.empty()) return 2;
        auto det = std::make_shared<RecorderDetails>(); fetchRecorderDetails(c.devices[0], 0, det);
        while (!det->done) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        json out = json::array(); for (auto& kv : det->snapshot()) out.push_back({kv.first, kv.second});
        FILE* f = fopen(dumpDetails.c_str(), "wb"); if (!f) return 2; std::string t = out.dump(1); fwrite(t.data(), 1, t.size(), f); fclose(f);
        return 0;
    }
    if (!exportSpec.empty()) {                         // headless export, no window
        Config c = loadConfig(cfgDir); if (c.devices.empty()) return 2;
        size_t pl = exportSpec.rfind('+'); Sec b; if (!parseDateTime(exportSpec.substr(0, pl), b)) return 2;
        ExportJob job(c.devices[0], pbCh, b, b + atoi(exportSpec.substr(pl + 1).c_str()), exportFile, !noAudio, fast);
        while (job.state == ExportJob::State::Running) std::this_thread::sleep_for(std::chrono::milliseconds(300));
        fprintf(stderr, "state=%d %s\n", static_cast<int>(job.state.load()), job.message.get().c_str());
        return job.state == ExportJob::State::Done ? 0 : 1;
    }
    QApplication app(argc, argv);
    QApplication::setApplicationName("XVR Eye Desktop");
    QApplication::setDesktopFileName("xvr-eye-desktop-qt");          // lets Wayland/X11 shells match the window to the launcher entry and its icon
    { QIcon ic; for (int s : {16, 24, 32, 48, 64, 128, 256, 512}) ic.addFile(QString(":/icons/icon-%1.png").arg(s), QSize(s, s)); QApplication::setWindowIcon(ic); }
    if (demo) setDemoMode(true);
    model().dir = cfgDir; model().cfg = loadConfig(cfgDir);
    if (demo) {                                          // fictitious recorder, never contacted; the camera list starts empty so that the first 4 channels get filled
        model().cfg.devices = {Device{"demo", "Demo NVR", "192.0.2.10", "admin", "", 34567}};
        model().cfg.cams.clear();
    } setLanguage(model().cfg.lang, QLocale::system().name().toStdString());
    if (!grid && model().cfg.st.startGrid > 0) grid = model().cfg.st.startGrid;
    if (grid) model().cfg.grid = std::max(1, std::min(4, grid));
    applyTheme(app, model().cfg.st.theme);
    MainWindow w; w.show();
    if (!pbAt.empty() && !model().cfg.devices.empty()) { Sec t; if (parseDateTime(pbAt, t)) w.openPlayback(model().cfg.devices[0].id, pbCh, t); }
    if (tabArg >= 0) { w.tabs()->setCurrentIndex(tabArg); if (tabArg == 2 && !model().cfg.devices.empty()) w.recorder()->select(model().cfg.devices[0].id); }
    if (recPage >= 0) { if (tabArg == 3) w.settings()->setPage(recPage); else w.recorder()->setPage(recPage); }
    if (zoom) w.playback()->setZoom(zoom);
    if (!seekSpec.empty()) {
        size_t at = seekSpec.find('@'); Sec t; double when = atof(seekSpec.substr(at + 1).c_str());
        if (parseDateTime(seekSpec.substr(0, at), t) && !model().cfg.devices.empty()) QTimer::singleShot(static_cast<int>(when * 1000), [&w, t] { w.playback()->open(model().cfg.devices[0].id, 0, t); });
    }
    if (langPopup) QTimer::singleShot(800, [&w] { for (auto* c : w.findChildren<QComboBox*>()) if (c->findData("pl") >= 0) { c->showPopup(); break; } });
    if (showAdd) QTimer::singleShot(500, [&w] { w.addRecorder(); });
    if (showExport >= 0) QTimer::singleShot(static_cast<int>(showExport * 1000), [&w] { w.playback()->openExportDialog(); });
    if (!shot.empty()) QTimer::singleShot(static_cast<int>(shotAfter * 1000), [&] {
        QWidget* top = QApplication::activePopupWidget() ? QApplication::activePopupWidget() : QApplication::activeModalWidget() ? QApplication::activeModalWidget() : static_cast<QWidget*>(&w);
        top->grab().save(QString::fromStdString(shot)); QApplication::quit(); });
    int rc = app.exec();
    return rc;                                          // worker threads are detached and end with the process
}
