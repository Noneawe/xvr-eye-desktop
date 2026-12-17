#include "recorderview.hpp"
#include "theme.hpp"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
// ---- secrets: never shown, copied or saved ----
bool secretKey(const std::string& k) {
    std::string l; for (char c : k) l += static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (l == "pid" || l == "devid" || l == "deviceid") return true;
    if (l == "name" || l == "chnname" || l == "channeltitle") return false;
    if (l == "key" || l == "email" || l == "account" || l == "login" || l == "secret") return true;
    for (const char* s : {"password", "passwd", "pwd", "token", "serial", "mac", "uuid", "username", "sessionid", "cloud", "secret", "apikey"}) if (l.find(s) != std::string::npos && l.find("machine") == std::string::npos) return true;
    return false;
}
json masked(const json& j, const std::string& key = std::string()) {
    if (j.is_object()) { json o = json::object(); for (auto it = j.begin(); it != j.end(); ++it) o[it.key()] = masked(it.value(), it.key()); return o; }
    if (j.is_array()) { json a = json::array(); for (auto& e : j) a.push_back(masked(e, key)); return a; }
    if (!key.empty() && secretKey(key) && !j.is_null()) return "********";
    return j;
}
QString scalar(const json& j) {
    if (j.is_string()) return qs(j.get<std::string>());
    if (j.is_boolean()) return j.get<bool>() ? tq("Yes") : tq("No");
    if (j.is_null()) return QString::fromUtf8("—");
    return qs(j.dump());
}
void fill(QTreeWidgetItem* parent, const json& j) {
    auto child = [&](const QString& k, const json& v) {
        auto* it = new QTreeWidgetItem(parent, QStringList{k, (v.is_object() || v.is_array()) ? QString() : scalar(v)});
        if (v.is_object() || v.is_array()) fill(it, v);
    };
    if (j.is_object()) for (auto it = j.begin(); it != j.end(); ++it) child(qs(it.key()), it.value());
    else if (j.is_array()) { int i = 0; for (auto& e : j) child(QString("[%1]").arg(i++), e); }
}

// ---- helpers for reading values ----
json at(const json& j, const char* ptr) { try { return j.at(json::json_pointer(ptr)); } catch (...) { return json(); } }
QString txt(const json& j, const char* ptr) { json v = at(j, ptr); return v.is_null() ? QString::fromUtf8("—") : scalar(v); }
long long hexOrNum(const json& v) {
    if (v.is_null()) return 0; if (v.is_number()) return v.get<long long>(); if (v.is_string()) return strtoll(v.get<std::string>().c_str(), nullptr, 0); return 0; }
QString sizeMb(long long mb) { return mb >= 1024 * 1024 ? QString::number(mb / 1048576.0, 'f', 2) + " TB" : QString::number(mb / 1024.0, 'f', 1) + " GB"; }
QString onOff(const json& v) { return v.is_null() ? QString::fromUtf8("—") : (v.is_boolean() ? v.get<bool>() : (v.is_number() && v.get<int>() != 0)) ? tq("On") : tq("Off"); }

// ---- vector icons for the navigation buttons ----
QIcon navIcon(int kind) {
    auto make = [&](const QColor& c) {
        QPixmap pm(56, 56); pm.setDevicePixelRatio(2); pm.fill(Qt::transparent);
        QPainter p(&pm); p.setRenderHint(QPainter::Antialiasing); p.setPen(QPen(c, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.setBrush(Qt::NoBrush);
        switch (kind) {
        case 0: p.drawRoundedRect(QRectF(4, 5, 20, 14), 2, 2); p.drawLine(14, 19, 14, 23); p.drawLine(9, 23, 19, 23); p.drawLine(8, 12, 11, 15); p.drawLine(11, 15, 17, 9); break;   // overview: monitor with check
        case 1: p.drawRoundedRect(QRectF(3, 9, 17, 12), 3, 3); p.drawEllipse(QPointF(11.5, 15), 3.5, 3.5); p.drawLine(20, 13, 25, 10); p.drawLine(25, 10, 25, 20); p.drawLine(25, 20, 20, 17); break;   // camera
        case 2: p.drawEllipse(QPointF(14, 14), 10, 10); p.setBrush(c); p.setPen(Qt::NoPen); p.drawEllipse(QPointF(14, 14), 4.5, 4.5); break;   // recording dot
        case 3: p.drawEllipse(QRectF(5, 4, 18, 6)); p.drawLine(5, 7, 5, 21); p.drawLine(23, 7, 23, 21); p.drawArc(QRectF(5, 18, 18, 6), 180 * 16, 180 * 16); p.drawArc(QRectF(5, 11, 18, 6), 180 * 16, 180 * 16); break;   // disk stack
        case 4: p.drawEllipse(QPointF(14, 6), 3, 3); p.drawEllipse(QPointF(6, 21), 3, 3); p.drawEllipse(QPointF(22, 21), 3, 3); p.drawLine(14, 9, 7, 18); p.drawLine(14, 9, 21, 18); p.drawLine(9, 21, 19, 21); break;   // network
        case 5: p.drawEllipse(QPointF(14, 14), 10, 10); p.drawLine(14, 14, 14, 8); p.drawLine(14, 14, 19, 16); break;   // clock
        case 6: p.drawEllipse(QPointF(14, 9), 4.5, 4.5); { QPainterPath a; a.moveTo(5, 24); a.cubicTo(5, 15, 23, 15, 23, 24); p.drawPath(a); } break;   // account
        default: for (int i = 0; i < 3; i++) { p.drawLine(4, 7 + i * 7, 24, 7 + i * 7); p.drawEllipse(QPointF(i == 1 ? 18 : 10, 7 + i * 7), 2.2, 2.2); } break;   // advanced: sliders
        }
        return pm;
    };
    QIcon ic; ic.addPixmap(make(themeIsDark() ? QColor(176, 184, 196) : QColor(80, 90, 105)), QIcon::Normal); ic.addPixmap(make(Qt::white), QIcon::Selected); return ic;
}

// ---- page building blocks ----
QWidget* wrapPage(const QString& title, const QString& desc, QWidget* body, bool scroll = true) {
    auto* page = new QWidget; auto* l = new QVBoxLayout(page); l->setContentsMargins(16, 10, 8, 8); l->setSpacing(6);
    auto* h = new QLabel(title); QFont f = h->font(); f.setPointSizeF(f.pointSizeF() * 1.5); f.setBold(true); h->setFont(f);
    auto* d = new QLabel(desc); d->setWordWrap(true); d->setStyleSheet("color:palette(placeholder-text)");
    l->addWidget(h); l->addWidget(d); l->addSpacing(4);
    if (scroll) { auto* sa = new QScrollArea; sa->setWidgetResizable(true); sa->setFrameShape(QFrame::NoFrame); sa->setWidget(body); l->addWidget(sa, 1); }
    else l->addWidget(body, 1);
    return page;
}
struct Row { QString label, value, tip; };
QWidget* groups(const std::vector<std::pair<QString, std::vector<Row>>>& gs) {
    auto* w = new QWidget; auto* l = new QVBoxLayout(w); l->setContentsMargins(0, 0, 8, 0); l->setSpacing(12);
    for (auto& [title, rows] : gs) {
        auto* box = new QGroupBox(title); auto* f = new QFormLayout(box); f->setLabelAlignment(Qt::AlignLeft); f->setHorizontalSpacing(24); f->setVerticalSpacing(6);
        for (auto& r : rows) {
            auto* lab = new QLabel(r.label + ":"); lab->setStyleSheet("color:palette(placeholder-text)");
            auto* v = new QLabel(r.value); v->setTextInteractionFlags(Qt::TextSelectableByMouse); v->setWordWrap(true);
            if (!r.tip.isEmpty()) { lab->setToolTip(r.tip); v->setToolTip(r.tip); }
            f->addRow(lab, v);
        }
        l->addWidget(box);
    }
    l->addStretch(1); return w;
}
QTableWidget* table(const QStringList& cols, const std::vector<QStringList>& rows) {
    auto* t = new QTableWidget(static_cast<int>(rows.size()), cols.size()); t->setHorizontalHeaderLabels(cols);
    t->verticalHeader()->hide(); t->setEditTriggers(QAbstractItemView::NoEditTriggers); t->setSelectionBehavior(QAbstractItemView::SelectRows); t->setAlternatingRowColors(true);
    t->setShowGrid(false); t->horizontalHeader()->setStretchLastSection(false); t->horizontalHeader()->setHighlightSections(false);
    for (size_t r = 0; r < rows.size(); r++) for (int c = 0; c < cols.size(); c++) t->setItem(static_cast<int>(r), c, new QTableWidgetItem(rows[r].value(c)));
    t->resizeColumnsToContents(); return t;
}
QString stream(const json& f) {
    if (!f.is_object() || !f.contains("Video")) return QString::fromUtf8("—");
    const json& v = f["Video"];
    QString s = txt(v, "/Compression") + " " + txt(v, "/Resolution") + ", " + txt(v, "/FPS") + " fps, " + txt(v, "/BitRate") + " kbps " + txt(v, "/BitRateControl");
    if (f.contains("VideoEnable") && f["VideoEnable"].is_boolean() && !f["VideoEnable"].get<bool>()) s += " (" + tq("off") + ")";
    return s;
}
}  // namespace

RecorderView::RecorderView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this); root->setContentsMargins(6, 6, 6, 6); root->setSpacing(6);
    auto* top = new QHBoxLayout;
    combo_ = new QComboBox; combo_->setMinimumWidth(200);
    refresh_ = new QPushButton(tq("Refresh")); save_ = new QPushButton(tq("Save as JSON..."));
    state_ = new QLabel;
    auto* ro = new QLabel(tq("Read-only view. Serial numbers, MAC addresses and credentials are hidden. Settings can be changed only in the recorder's own menu or the official app.")); ro->setEnabled(false);
    top->addWidget(combo_); top->addWidget(refresh_); top->addWidget(save_); top->addSpacing(12); top->addWidget(state_); top->addStretch(1);
    root->addLayout(top); root->addWidget(ro);
    auto* body = new QHBoxLayout; body->setSpacing(0);
    nav_ = new QListWidget; nav_->setViewMode(QListView::IconMode); nav_->setMovement(QListView::Static); nav_->setFlow(QListView::TopToBottom); nav_->setWrapping(false);
    nav_->setIconSize(QSize(28, 28)); nav_->setGridSize(QSize(148, 72)); nav_->setFixedWidth(152); nav_->setWordWrap(true); nav_->setUniformItemSizes(true); nav_->setSpacing(0);
    nav_->setStyleSheet("QListWidget{background:palette(base);border:0;border-right:1px solid palette(mid);} QListWidget::item{border-radius:6px;margin:3px 6px;padding-top:6px;} QListWidget::item:hover{background:palette(midlight);} QListWidget::item:selected{background:palette(highlight);color:white;}");
    struct Nav { const char* title; const char* tip; };
    const Nav navs[] = {
        {"Overview", "Model, firmware, health of the recorder at a glance"}, {"Cameras", "Connected cameras: status and video settings of the main and sub streams"},
        {"Recording setup", "How and when channels are recorded, and what happens when the disk is full"}, {"Storage", "Hard disks, free space and the time range of the stored recordings"},
        {"Network", "Address, ports and time server of the recorder"}, {"Time and region", "Clock, date and time formats, language, daylight saving"},
        {"Accounts", "Users and permission groups of the recorder"}, {"Advanced", "Every setting read from the recorder as a raw tree, with filter and export"}};
    for (int i = 0; i < 8; i++) { auto* it = new QListWidgetItem(navIcon(i), tq(navs[i].title)); it->setTextAlignment(Qt::AlignHCenter | Qt::AlignBottom); it->setToolTip(tq(navs[i].tip)); it->setSizeHint(QSize(112, 72)); nav_->addItem(it); }
    connect(qApp, &QGuiApplication::paletteChanged, this, [this] { for (int i = 0; i < nav_->count(); i++) nav_->item(i)->setIcon(navIcon(i)); });
    stack_ = new QStackedWidget;
    for (int i = 0; i < 8; i++) stack_->addWidget(new QWidget);
    body->addWidget(nav_); body->addWidget(stack_, 1); root->addLayout(body, 1);
    nav_->setCurrentRow(0);
    connect(nav_, &QListWidget::currentRowChanged, this, [this](int r) { if (r >= 0) { page_ = r; stack_->setCurrentIndex(r); } });
    connect(combo_, &QComboBox::activated, this, [this](int i) {
        if (i >= 0 && i < static_cast<int>(model().cfg.devices.size())) { select(model().cfg.devices[i].id); return; }
        devicesChanged();                                   // the last entry "+ Add new recorder..." : restore the selection, then ask the main window
        emit addRecorderRequested();
    });
    connect(refresh_, &QPushButton::clicked, this, &RecorderView::reload);
    connect(save_, &QPushButton::clicked, this, &RecorderView::saveJson);
    devicesChanged();
}

void RecorderView::setPage(int i) { nav_->setCurrentRow(std::max(0, std::min(7, i))); }

void RecorderView::devicesChanged() {
    combo_->clear();
    for (auto& d : model().cfg.devices) combo_->addItem(qs(d.name));
    if (dev_.empty() && !model().cfg.devices.empty()) dev_ = model().cfg.devices[0].id;
    combo_->insertSeparator(combo_->count()); combo_->addItem("+  " + tq("Add new recorder..."));
    for (size_t i = 0; i < model().cfg.devices.size(); i++) if (model().cfg.devices[i].id == dev_) combo_->setCurrentIndex(static_cast<int>(i));
    if (!model().findDev(dev_)) { dev_.clear(); det_.reset(); data_.clear(); }
}

void RecorderView::select(const std::string& dev) { dev_ = dev; devicesChanged(); reload(); }

void RecorderView::reload() {
    Device* d = model().findDev(dev_); if (!d) return;
    shown_ = 0; finished_ = false; data_.clear();
    det_ = std::make_shared<RecorderDetails>();
    fetchRecorderDetails(*d, model().infoOf(dev_)->channels, det_);
    state_->setText(tq("Loading...")); state_->setStyleSheet(QString()); refresh_->setEnabled(false);
}

void RecorderView::tick() {
    if (!det_ && !dev_.empty()) reload();
    if (!det_) return;
    if (det_->count() != shown_ || (det_->done && !finished_)) { try { render(); } catch (const std::exception& e) { state_->setText(QString::fromUtf8(e.what())); finished_ = true; refresh_->setEnabled(true); } }
}

json RecorderView::sec(const std::string& name) const { for (auto& [n, v] : data_) if (n == name) return v; return json(); }

void RecorderView::render() {
    data_.clear(); for (auto& [n, v] : det_->snapshot()) data_.emplace_back(n, masked(v));
    shown_ = data_.size();
    int keep = page_;
    QWidget* pages[8] = {pageOverview(), pageCameras(), pageRecording(), pageStorage(), pageNetwork(), pageTime(), pageAccounts(), pageAdvanced()};
    for (int i = 0; i < 8; i++) { QWidget* old = stack_->widget(i); stack_->removeWidget(old); old->deleteLater(); stack_->insertWidget(i, pages[i]); }
    stack_->setCurrentIndex(keep);
    if (det_->done) { finished_ = true; refresh_->setEnabled(true); state_->setText(det_->err().empty() ? QString() : tq("Offline") + ": " + qs(det_->err())); state_->setStyleSheet(det_->err().empty() ? QString() : "color:#e0453f"); }
}

static QWidget* wait(const QString& t) { auto* l = new QLabel(t); l->setAlignment(Qt::AlignCenter); l->setEnabled(false); return l; }

QWidget* RecorderView::pageOverview() {
    json si = sec("SystemInfo"), di = sec("DeviceInformation"), gg = sec("General.General"), cs = sec("NetWork.ChnStatus"), st = sec("StorageInfo"), tm = sec("RecorderTime");
    int channels = model().infoOf(dev_)->channels, online = 0;
    if (cs.is_array()) for (int i = 0; i < channels && i < static_cast<int>(cs.size()); i++) if (cs[i].is_object() && cs[i].contains("Status") && cs[i]["Status"].is_string() && cs[i]["Status"].get<std::string>() == "Connected") online++;
    QString built = txt(si, "/BuildTime");
    std::vector<std::pair<QString, std::vector<Row>>> g = {
        {tq("Device"), {{tq("Model"), txt(si, "/HardWare")}, {tq("Firmware"), txt(si, "/SoftWareVersion"), tq("Software version reported by the recorder")}, {tq("Built"), built},
                        {tq("Name"), txt(gg, "/MachineName")}}},
        {tq("State"), {{tq("Cameras online"), cs.is_array() ? QString("%1 / %2").arg(online).arg(channels) : QString::fromUtf8("—")},
                       {tq("Disks"), st.is_array() ? QString::number(st.size()) : QString::fromUtf8("—")},
                       {tq("Connected clients"), txt(di, "/ConnectNum"), tq("Sessions currently open on the recorder (including this one)")},
                       {tq("Recorder clock"), txt(tm, "/RecorderClock")}, {tq("Uptime"), txt(si, "/DeviceRunTime"), tq("Raw value reported by the recorder; the unit is not confirmed")}}},
        {tq("Capabilities"), {{tq("Channels"), txt(si, "/DigChannel")}, {tq("Alarm inputs / outputs"), txt(si, "/AlarmInChannel") + " / " + txt(si, "/AlarmOutChannel")},
                              {tq("Audio inputs"), txt(si, "/AudioInChannel")}, {tq("Two-way audio"), txt(si, "/TalkInChannel") + " / " + txt(si, "/TalkOutChannel")}}}};
    if (data_.empty()) return wrapPage(tq("Overview"), tq("Model, firmware, health of the recorder at a glance"), wait(tq("Loading...")), false);
    return wrapPage(tq("Overview"), tq("Model, firmware, health of the recorder at a glance"), groups(g));
}

QWidget* RecorderView::pageCameras() {
    json cs = sec("NetWork.ChnStatus"); auto inf = model().infoOf(dev_); std::vector<QStringList> rows;
    for (int i = 0; i < inf->channels; i++) {
        json de = sec("NetUse.DigitalEncode.[" + std::to_string(i) + "]"); json e = de.is_array() && !de.empty() ? de[0] : json();
        json c = cs.is_array() && i < static_cast<int>(cs.size()) ? cs[i] : json();
        QString name = c.is_object() && c.contains("ChnName") && c["ChnName"].is_string() && !c["ChnName"].get<std::string>().empty() ? qs(c["ChnName"].get<std::string>()) : qs(inf->name(i));
        QString res = c.is_object() ? txt(c, "/CurRes") + " (max " + txt(c, "/MaxRes") + ")" : QString::fromUtf8("—");
        QString audio = e.is_object() ? onOff(at(e, "/MainFormat/AudioEnable")) : QString::fromUtf8("—");
        rows.push_back({QString::number(i + 1), name, c.is_object() ? txt(c, "/Status") : QString::fromUtf8("—"), res, e.is_object() ? stream(e["MainFormat"]) : "—", e.is_object() ? stream(e["ExtraFormat"]) : "—", audio});
    }
    auto* t = table({"#", tq("Name"), tq("Status"), tq("Resolution"), tq("Main stream (recording)"), tq("Sub stream (live grid)"), tq("Audio")}, rows);
    return wrapPage(tq("Cameras"), tq("Connected cameras: status and video settings of the main and sub streams"), t, false);
}

QWidget* RecorderView::pageRecording() {
    json gg = sec("General.General"), rec = sec("Record"), low = sec("Storage");
    json ls = at(low, "/StorageLowSpace");
    QString ow = txt(gg, "/OverWrite");
    std::vector<std::pair<QString, std::vector<Row>>> g = {
        {tq("When the disk is full"), {{tq("Mode"), ow, tq("OverWrite: the oldest recordings are replaced; otherwise recording stops")}}},
        {tq("Low space alert"), {{tq("Enabled"), onOff(at(ls, "/Enable"))}, {tq("Alert below (% free)"), txt(ls, "/LowerLimit")}}}};
    auto* w = new QWidget; auto* l = new QVBoxLayout(w); l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(groups(g));
    std::vector<QStringList> rows; auto inf = model().infoOf(dev_);
    if (rec.is_array()) for (int i = 0; i < inf->channels && i < static_cast<int>(rec.size()); i++)
        rows.push_back({QString::number(i + 1), qs(inf->name(i)), txt(rec[i], "/RecordMode"), txt(rec[i], "/PreRecord") + " s", txt(rec[i], "/PacketLength") + " min", onOff(at(rec[i], "/Redundancy"))});
    auto* t = table({"#", tq("Camera"), tq("Record mode"), tq("Pre-record"), tq("File length"), tq("Redundancy")}, rows);
    auto* tl = new QLabel(tq("Recording settings per camera. The weekly schedule is under Advanced > Record.")); tl->setEnabled(false);
    l->addWidget(tl); l->addWidget(t, 1);
    return wrapPage(tq("Recording setup"), tq("How and when channels are recorded, and what happens when the disk is full"), w, false);
}

QWidget* RecorderView::pageStorage() {
    json st = sec("StorageInfo"); std::vector<QStringList> rows; int disk = 0;
    if (st.is_array()) for (auto& d : st) {
        disk++;
        QString model_ = txt(d, "/ModelNumber"); int pn = 0;
        if (d.is_object() && d.contains("Partition") && d["Partition"].is_array()) for (auto& p : d["Partition"]) {
            pn++; long long total = hexOrNum(at(p, "/TotalSpace")), free_ = hexOrNum(at(p, "/RemainSpace"));
            if (total == 0) continue;
            QString from = txt(p, "/OldStartTime"), to = txt(p, "/NewEndTime");
            rows.push_back({QString::number(disk), model_, QString::number(pn), (p.contains("IsCurrent") && p["IsCurrent"].is_boolean() && p["IsCurrent"].get<bool>()) ? tq("Recording now") : tq("Spare"), sizeMb(total), sizeMb(free_), from, to, txt(p, "/Status") == "0" ? tq("OK") : txt(p, "/Status")});
        }
    }
    auto* w = new QWidget; auto* l = new QVBoxLayout(w); l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(table({tq("Disk"), tq("Model"), tq("Partition"), tq("Role"), tq("Size"), tq("Free"), tq("Oldest recording"), tq("Newest recording"), tq("Status")}, rows), 1);
    auto* n = new QLabel(tq("Sizes assume the recorder reports megabytes. Formatting and partitioning are not available here.")); n->setEnabled(false); l->addWidget(n);
    return wrapPage(tq("Storage"), tq("Hard disks, free space and the time range of the stored recordings"), w, false);
}

QWidget* RecorderView::pageNetwork() {
    json nc = sec("NetWork.NetCommon"), dh = sec("NetWork.NetDHCP"), ntp = sec("NetWork.NetNTP");
    std::vector<std::pair<QString, std::vector<Row>>> g = {
        {tq("Address"), {{tq("DHCP"), dh.is_array() && !dh.empty() ? onOff(at(dh[0], "/Enable")) : "—"}, {tq("IP address"), txt(nc, "/HostIP")}, {tq("Subnet mask"), txt(nc, "/Submask")},
                         {tq("Gateway"), txt(nc, "/GateWay")}, {tq("Host name"), txt(nc, "/HostName")}}},
        {tq("Ports and limits"), {{tq("Media port (TCP)"), txt(nc, "/TCPPort"), tq("The port this application connects to")}, {tq("Web port (HTTP)"), txt(nc, "/HttpPort")}, {tq("SSL port"), txt(nc, "/SSLPort")},
                                  {tq("UDP port"), txt(nc, "/UDPPort")}, {tq("Max connections"), txt(nc, "/TCPMaxConn")}, {tq("Transfer plan"), txt(nc, "/TransferPlan")}}},
        {tq("Time server (NTP)"), {{tq("Enabled"), onOff(at(ntp, "/Enable"))}, {tq("Server"), txt(ntp, "/Server/Address")}, {tq("Port"), txt(ntp, "/Server/Port")},
                                   {tq("Update period (min)"), txt(ntp, "/UpdatePeriod")}, {tq("Time zone"), txt(ntp, "/TimeZone"), tq("Raw value reported by the recorder")}}}};
    if (data_.empty()) return wrapPage(tq("Network"), tq("Address, ports and time server of the recorder"), wait(tq("Loading...")), false);
    return wrapPage(tq("Network"), tq("Address, ports and time server of the recorder"), groups(g));
}

QWidget* RecorderView::pageTime() {
    json tm = sec("RecorderTime"), lo = sec("General.Location"), ntp = sec("NetWork.NetNTP");
    std::vector<std::pair<QString, std::vector<Row>>> g = {
        {tq("Clock"), {{tq("Recorder clock"), txt(tm, "/RecorderClock")}, {tq("Difference to this computer (s)"), txt(tm, "/DifferenceToThisPC_s"), tq("Recorder time minus the time of this computer; timeline positions use the recorder clock")},
                       {tq("Time zone"), txt(ntp, "/TimeZone")}, {tq("Automatic time (NTP)"), onOff(at(ntp, "/Enable"))}}},
        {tq("Format"), {{tq("Date format"), txt(lo, "/DateFormat")}, {tq("Date separator"), txt(lo, "/DateSeparator")}, {tq("Time format"), txt(lo, "/TimeFormat")},
                        {tq("Language"), txt(lo, "/Language")}, {tq("Video format"), txt(lo, "/VideoFormat")}}},
        {tq("Daylight saving"), {{tq("Rule"), txt(lo, "/DSTRule")}}}};
    if (data_.empty()) return wrapPage(tq("Time and region"), tq("Clock, date and time formats, language, daylight saving"), wait(tq("Loading...")), false);
    return wrapPage(tq("Time and region"), tq("Clock, date and time formats, language, daylight saving"), groups(g));
}

QWidget* RecorderView::pageAccounts() {
    json us = sec("Users"), gs = sec("Groups"); std::vector<QStringList> ur, gr;
    if (us.is_array()) for (auto& u : us) ur.push_back({txt(u, "/Name"), txt(u, "/Group"), txt(u, "/Memo"), onOff(at(u, "/Reserved")), onOff(at(u, "/Sharable")), at(u, "/AuthorityList").is_array() ? QString::number(at(u, "/AuthorityList").size()) : "—"});
    if (gs.is_array()) for (auto& g : gs) gr.push_back({txt(g, "/Name"), txt(g, "/Memo"), at(g, "/AuthorityList").is_array() ? QString::number(at(g, "/AuthorityList").size()) : "—"});
    auto* w = new QWidget; auto* l = new QVBoxLayout(w); l->setContentsMargins(0, 0, 0, 0);
    auto h1 = new QLabel(tq("Users")); QFont f = h1->font(); f.setBold(true); h1->setFont(f);
    l->addWidget(h1);
    if (us.is_object() && us.contains("error")) { auto* e = new QLabel(scalar(us["error"])); e->setEnabled(false); l->addWidget(e); }
    else l->addWidget(table({tq("User"), tq("Group"), tq("Description"), tq("Built-in"), tq("Shared login"), tq("Permissions")}, ur), 2);
    auto h2 = new QLabel(tq("Groups")); h2->setFont(f); l->addWidget(h2);
    if (gs.is_object() && gs.contains("error")) { auto* e = new QLabel(scalar(gs["error"])); e->setEnabled(false); l->addWidget(e); }
    else l->addWidget(table({tq("Group"), tq("Description"), tq("Permissions")}, gr), 1);
    auto* n = new QLabel(tq("Passwords and their hashes are never read into this application.")); n->setEnabled(false); l->addWidget(n);
    return wrapPage(tq("Accounts"), tq("Users and permission groups of the recorder"), w, false);
}

QWidget* RecorderView::pageAdvanced() {
    auto* w = new QWidget; auto* l = new QVBoxLayout(w); l->setContentsMargins(0, 0, 0, 0);
    filter_ = new QLineEdit; filter_->setPlaceholderText(tq("Filter...")); filter_->setClearButtonEnabled(true); filter_->setMaximumWidth(300);
    tree_ = new QTreeWidget; tree_->setColumnCount(2); tree_->setHeaderLabels({tq("Setting"), tq("Value")}); tree_->setAlternatingRowColors(true); tree_->setUniformRowHeights(true);
    tree_->setColumnWidth(0, 340); tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    for (auto& [n, v] : data_) {
        auto* top = new QTreeWidgetItem(tree_, QStringList{qs(n), v.contains("error") ? scalar(v["error"]) : QString()});
        QFont f = top->font(0); f.setBold(true); top->setFont(0, f);
        if (!v.contains("error")) fill(top, v);
    }
    l->addWidget(filter_); l->addWidget(tree_, 1);
    connect(filter_, &QLineEdit::textChanged, this, [this] { applyFilter(); });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& p) {
        auto* it = tree_->itemAt(p); if (!it) return;
        QMenu m(this); m.addAction(tq("Copy"), this, [it] { QApplication::clipboard()->setText(it->text(0) + ": " + it->text(1)); });
        m.exec(tree_->viewport()->mapToGlobal(p)); });
    return wrapPage(tq("Advanced"), tq("Every setting read from the recorder as a raw tree, with filter and export"), w, false);
}

void RecorderView::applyFilter() {
    if (!tree_ || !filter_) return;
    QString f = filter_->text().trimmed();
    std::function<bool(QTreeWidgetItem*)> vis = [&](QTreeWidgetItem* it) {
        bool self = f.isEmpty() || it->text(0).contains(f, Qt::CaseInsensitive) || it->text(1).contains(f, Qt::CaseInsensitive), any = false;
        for (int i = 0; i < it->childCount(); i++) any |= vis(it->child(i));
        it->setHidden(!(self || any)); if (any && !f.isEmpty()) it->setExpanded(true); return self || any;
    };
    for (int i = 0; i < tree_->topLevelItemCount(); i++) vis(tree_->topLevelItem(i));
}

void RecorderView::saveJson() {
    if (!det_) return;
    QString f = QFileDialog::getSaveFileName(this, tq("Save as JSON..."), userDir("Pictures") + "/recorder.json", "JSON (*.json)");
    if (f.isEmpty()) return;
    json out = json::object(); for (auto& [n, v] : data_) out[n] = v;
    QFile file(f); if (file.open(QIODevice::WriteOnly)) { file.write(QByteArray::fromStdString(out.dump(2))); emit message(tq("Saved") + ": " + f); }
}
