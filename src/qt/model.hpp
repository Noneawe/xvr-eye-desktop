// Application state shared by the Qt widgets: configuration, per-recorder info and alarm listeners.
#pragma once
#include "config.hpp"
#include "i18n.hpp"
#include "demo.hpp"
#include <QIcon>
#include <QImage>
#include <QMap>
#include <QString>
#include <QWidget>
#include <map>
#include <memory>

inline QString tq(const char* en) { return QString::fromUtf8(T(en)); }
inline QString qs(const std::string& s) { return QString::fromUtf8(s.data(), static_cast<int>(s.size())); }
inline std::string ss(const QString& s) { return s.toUtf8().toStdString(); }

struct Model {
    Config cfg;
    std::string dir;
    std::map<std::string, std::shared_ptr<DeviceInfo>> info;
    std::map<std::string, std::unique_ptr<AlarmWorker>> alarmW;

    Device* findDev(const std::string& id);
    std::shared_ptr<DeviceInfo> infoOf(const std::string& id);        // starts the background query on first use
    Sec devNow(const std::string& id);                                // the recorder's clock
    void save() { if (!demoMode()) saveConfig(cfg, dir); }      // the demo recorder must never reach a real configuration file
    void startAlarm(const Device& d);
    void dropAlarm(const std::string& id);                           // stops the listener without blocking the UI thread
    void retryFailedInfo();                                           // re-queries recorders whose info failed (not on a wrong password), with a back-off
    std::map<std::string, int64_t> infoTry;
    QString camName(const std::string& dev, int ch);                  // "Recorder / Channel"
};
Model& model();
QString userDir(const char* sub);                                     // ~/Pictures/xvr-eye-desktop etc. (USERPROFILE on Windows), created on demand
QIcon flagIcon(const std::string& tag);   // flag of a language tag from languages(); a globe for "auto" and Latin American Spanish
QString safeName(QString s);                                          // file-name safe text
QString exportFolder(); QString snapFolder();                         // from the settings, or the defaults
QString expandName(const QString& tpl, const QMap<QString, QString>& tokens);   // {recorder} {channel} {ch} {date} {time} {datetime}
QString resolveTarget(QWidget* parent, const QString& path, const std::string& policy);   // applies "suffix | overwrite | ask"; empty = cancelled
QString saveSnapshot(const QImage& img, const QString& recorder, const QString& channel, int chNo, Sec when, QWidget* parent = nullptr);   // returns the file, empty on failure                                          // file-name safe text
