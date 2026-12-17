#include "model.hpp"
#include <chrono>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>

Model& model() { static Model m; return m; }

void Model::dropAlarm(const std::string& id) { auto it = alarmW.find(id); if (it == alarmW.end()) return; std::unique_ptr<AlarmWorker> w = std::move(it->second); alarmW.erase(it); reapAsync(w); }

void Model::retryFailedInfo() {
    int64_t now = static_cast<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    for (auto& d : cfg.devices) {
        auto it = info.find(d.id); if (it == info.end() || it->second->link != Link::Error) continue;
        std::string e = it->second->err();
        if (e.find("Ret 203") != std::string::npos || e.find("Ret 205") != std::string::npos || e.find("Ret 106") != std::string::npos) continue;   // a wrong password is not retried
        int64_t& last = infoTry[d.id]; if (now - last < 15) continue;
        last = now; fetchDeviceInfo(d, it->second);
    }
}

Device* Model::findDev(const std::string& id) { for (auto& d : cfg.devices) if (d.id == id) return &d; return nullptr; }

std::shared_ptr<DeviceInfo> Model::infoOf(const std::string& id) {
    auto& p = info[id];
    if (!p) { p = std::make_shared<DeviceInfo>(); if (Device* d = findDev(id)) fetchDeviceInfo(*d, p); }
    return p;
}

Sec Model::devNow(const std::string& id) { auto it = info.find(id); return localNowSec() + (it != info.end() ? it->second->clockOffset.load() : 0); }

void Model::startAlarm(const Device& d) { if (!alarmW.count(d.id)) alarmW[d.id] = std::make_unique<AlarmWorker>(d); }

QString Model::camName(const std::string& dev, int ch) {
    Device* d = findDev(dev);
    return (d ? qs(d->name) + " / " : QString()) + (d ? qs(infoOf(dev)->name(ch)) : QStringLiteral("?"));
}

QString userDir(const char* sub) {
    QString base = QStandardPaths::writableLocation(QString(sub) == "Videos" ? QStandardPaths::MoviesLocation : QStandardPaths::PicturesLocation);
    if (base.isEmpty()) base = QDir::homePath() + "/" + sub;
    QString d = base + "/xvr-eye-desktop"; QDir().mkpath(d); return d;
}
QIcon flagIcon(const std::string& tag) {
    QString t = QString::fromStdString(tag);
    if (t.isEmpty() || t == "auto" || t == "es-419") t = "globe";
    return QIcon(":/flags/" + t + ".png");
}

QString safeName(QString s) { return s.replace(QRegularExpression("[^A-Za-z0-9_-]"), "_"); }

static QString folderOr(const std::string& custom, const char* def) {
    if (!custom.empty()) { QString d = qs(custom); QDir().mkpath(d); return d; }
    return userDir(def);
}
QString exportFolder() { return folderOr(model().cfg.st.exportDir, "Videos"); }
QString snapFolder() { return folderOr(model().cfg.st.snapDir, "Pictures"); }

QString expandName(const QString& tpl, const QMap<QString, QString>& tokens) {
    QString s = tpl.isEmpty() ? QStringLiteral("{recorder}_{channel}_{datetime}") : tpl;
    for (auto it = tokens.begin(); it != tokens.end(); ++it) s.replace("{" + it.key() + "}", it.value());
    s.replace(QRegularExpression("[\\\\/:*?\"<>|\\x00-\\x1f]"), "_");        // path separators of both systems, reserved characters, control characters
    s = s.trimmed(); while (s.endsWith('.') || s.endsWith(' ')) s.chop(1);
    if (s.size() > 120) s.truncate(120);
    static const QStringList reserved = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    if (reserved.contains(s.section('.', 0, 0).toUpper())) s.prepend('_');
    if (s.isEmpty() || s.trimmed().isEmpty()) return QStringLiteral("clip");
    return s;
}

QString resolveTarget(QWidget* parent, const QString& path, const std::string& policy) {
    QFileInfo fi(path); if (!fi.exists() || policy == "overwrite") return path;
    auto numbered = [&] { for (int n = 2; n < 10000; n++) { QString p = fi.path() + "/" + fi.completeBaseName() + "_" + QString::number(n) + (fi.suffix().isEmpty() ? QString() : "." + fi.suffix()); if (!QFileInfo::exists(p)) return p; } return path; };
    if (policy == "ask") {
        QMessageBox box(QMessageBox::Question, tq("File exists"), tq("The file already exists") + ":\n" + path, QMessageBox::NoButton, parent);
        auto* ow = box.addButton(tq("Overwrite"), QMessageBox::DestructiveRole); auto* num = box.addButton(tq("Add a number"), QMessageBox::AcceptRole); box.addButton(tq("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == ow) return path;
        if (box.clickedButton() == num) return numbered();
        return QString();
    }
    return numbered();
}

QString saveSnapshot(const QImage& img, const QString& recorder, const QString& channel, int chNo, Sec when, QWidget* parent) {
    if (img.isNull()) return QString();
    const AppSettings& st = model().cfg.st;
    QDateTime dt(QDate(fromSec(when).y, fromSec(when).mo, fromSec(when).d), QTime(fromSec(when).h, fromSec(when).mi, fromSec(when).s));
    QMap<QString, QString> t{{"recorder", recorder}, {"channel", channel}, {"ch", QString::number(chNo)}, {"date", dt.toString("yyyy-MM-dd")}, {"time", dt.toString("HH-mm-ss")}, {"datetime", dt.toString("yyyyMMdd_HHmmss")}};
    bool jpg = st.snapFormat == "jpg";
    QString path = resolveTarget(parent, snapFolder() + "/" + expandName(qs(st.snapName), t) + (jpg ? ".jpg" : ".png"), st.snapExists);
    if (path.isEmpty()) return QString();
    return img.save(path, jpg ? "JPG" : "PNG", jpg ? st.jpgQuality : -1) ? path : QString();
}
