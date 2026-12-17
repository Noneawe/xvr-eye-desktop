#include "settingsview.hpp"
#include "theme.hpp"
#include "dialogs.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLocale>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <filesystem>

namespace {
QIcon icon(int kind) {
    auto make = [&](const QColor& c) {
        QPixmap pm(56, 56); pm.setDevicePixelRatio(2); pm.fill(Qt::transparent);
        QPainter p(&pm); p.setRenderHint(QPainter::Antialiasing); p.setPen(QPen(c, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.setBrush(Qt::NoBrush);
        switch (kind) {
        case 0: p.drawArc(QRectF(4, 5, 20, 20), 120 * 16, -300 * 16); p.drawLine(14, 3, 14, 13); break;                                   // startup: power
        case 1: p.drawRoundedRect(QRectF(4, 4, 20, 7), 2, 2); p.drawRoundedRect(QRectF(4, 12, 20, 7), 2, 2); p.drawPoint(8, 7.5); p.drawPoint(8, 15.5); p.drawLine(10, 23, 18, 23); break;   // recorders: server
        case 2: p.drawLine(14, 3, 14, 16); p.drawLine(9, 11, 14, 16); p.drawLine(19, 11, 14, 16); p.drawLine(5, 17, 5, 23); p.drawLine(5, 23, 23, 23); p.drawLine(23, 23, 23, 17); break;   // export: arrow to tray
        case 3: p.drawRoundedRect(QRectF(3, 8, 22, 15), 3, 3); p.drawEllipse(QPointF(14, 15.5), 4.5, 4.5); p.drawLine(9, 8, 11, 4); p.drawLine(11, 4, 17, 4); p.drawLine(17, 4, 19, 8); break;   // snapshot
        case 4: { QPainterPath t; t.moveTo(8, 5); t.lineTo(22, 14); t.lineTo(8, 23); t.closeSubpath(); p.drawPath(t); } break;                              // playback
        case 5: { QPainterPath b; b.moveTo(6, 20); b.cubicTo(8, 17, 8, 14, 8, 11); b.cubicTo(8, 4, 20, 4, 20, 11); b.cubicTo(20, 14, 20, 17, 22, 20); b.closeSubpath(); p.drawPath(b); p.drawArc(QRectF(11, 20, 6, 5), 180 * 16, 180 * 16); } break;   // alarm bell
        case 6: p.drawEllipse(QPointF(14, 14), 5, 5); for (int i = 0; i < 8; i++) { double a = i * M_PI / 4; p.drawLine(QPointF(14 + 8 * cos(a), 14 + 8 * sin(a)), QPointF(14 + 11 * cos(a), 14 + 11 * sin(a))); } break;   // appearance: sun
        default: p.drawEllipse(QPointF(14, 14), 10, 10); p.drawLine(14, 13, 14, 20); p.drawPoint(14, 8.5); break;                                                // about: info
        }
        return pm;
    };
    QIcon ic; ic.addPixmap(make(themeIsDark() ? QColor(176, 184, 196) : QColor(80, 90, 105)), QIcon::Normal); ic.addPixmap(make(Qt::white), QIcon::Selected); return ic;
}
QWidget* wrap(const QString& title, const QString& desc, QWidget* body) {
    auto* page = new QWidget; auto* l = new QVBoxLayout(page); l->setContentsMargins(16, 10, 8, 8); l->setSpacing(6);
    auto* h = new QLabel(title); QFont f = h->font(); f.setPointSizeF(f.pointSizeF() * 1.5); f.setBold(true); h->setFont(f);
    auto* d = new QLabel(desc); d->setWordWrap(true); d->setStyleSheet("color:palette(placeholder-text)");
    l->addWidget(h); l->addWidget(d); l->addSpacing(4);
    auto* sa = new QScrollArea; sa->setWidgetResizable(true); sa->setFrameShape(QFrame::NoFrame); sa->setWidget(body); l->addWidget(sa, 1);
    return page;
}
QGroupBox* box(const QString& title, QWidget* parentBody) {
    auto* b = new QGroupBox(title); parentBody->layout()->addWidget(b); return b;
}
QLabel* hint(const QString& t) { auto* l = new QLabel(t); l->setWordWrap(true); l->setStyleSheet("color:palette(placeholder-text)"); return l; }
QWidget* body() { auto* w = new QWidget; auto* l = new QVBoxLayout(w); l->setContentsMargins(0, 0, 8, 0); l->setSpacing(12); return w; }
void finish(QWidget* w) { static_cast<QVBoxLayout*>(w->layout())->addStretch(1); }
AppSettings& S() { return model().cfg.st; }
void save() { model().save(); }
QString previewName(const QString& tpl, const QString& ext) {
    QMap<QString, QString> t{{"recorder", "NVR"}, {"channel", "Camera 1"}, {"ch", "1"}, {"date", "2026-12-16"}, {"time", "12-00-01"}, {"datetime", "20261216_120001"}};
    return expandName(tpl, t) + ext;
}
const char* kTokens = "{recorder} {channel} {ch} {date} {time} {datetime}";
}  // namespace

SettingsView::SettingsView(QWidget* parent) : QWidget(parent) {
    auto* root = new QHBoxLayout(this); root->setContentsMargins(6, 6, 6, 6); root->setSpacing(0);
    nav_ = new QListWidget; nav_->setViewMode(QListView::IconMode); nav_->setMovement(QListView::Static); nav_->setFlow(QListView::TopToBottom); nav_->setWrapping(false);
    nav_->setIconSize(QSize(28, 28)); nav_->setGridSize(QSize(148, 72)); nav_->setFixedWidth(152); nav_->setWordWrap(true); nav_->setUniformItemSizes(true); nav_->setSpacing(0);
    nav_->setStyleSheet("QListWidget{background:palette(base);border:0;border-right:1px solid palette(mid);} QListWidget::item{border-radius:6px;margin:3px 6px;padding-top:6px;} QListWidget::item:hover{background:palette(midlight);} QListWidget::item:selected{background:palette(highlight);color:white;}");
    struct N { const char* t; const char* tip; };
    const N ns[] = {{"Startup", "What happens when the application starts, and which streams are used"}, {"Recorders", "Recorders and accounts, with a connection test"},
                    {"Export MP4", "Where and how MP4 clips are saved"}, {"Snapshots", "Where and how still pictures are saved"},
                    {"Playback settings", "Defaults of the playback view"}, {"Alarm settings", "How alarms are signalled"},
                    {"Appearance", "Language and tour"}, {"About", "Configuration file, privacy and reset"}};
    for (int i = 0; i < 8; i++) { auto* it = new QListWidgetItem(icon(i), tq(ns[i].t)); it->setTextAlignment(Qt::AlignHCenter | Qt::AlignBottom); it->setToolTip(tq(ns[i].tip)); it->setSizeHint(QSize(112, 72)); nav_->addItem(it); }
    connect(qApp, &QGuiApplication::paletteChanged, this, [this] { for (int i = 0; i < nav_->count(); i++) nav_->item(i)->setIcon(icon(i)); });
    stack_ = new QStackedWidget;
    stack_->addWidget(pageStartup()); stack_->addWidget(pageRecorders()); stack_->addWidget(pageExport()); stack_->addWidget(pageSnapshots());
    stack_->addWidget(pagePlayback()); stack_->addWidget(pageAlarms()); stack_->addWidget(pageAppearance()); stack_->addWidget(pageAbout());
    root->addWidget(nav_); root->addWidget(stack_, 1);
    nav_->setCurrentRow(0);
    connect(nav_, &QListWidget::currentRowChanged, this, [this](int r) { if (r >= 0) stack_->setCurrentIndex(r); });
}

void SettingsView::setPage(int i) { nav_->setCurrentRow(std::max(0, std::min(7, i))); }

// ---------------------------------------------------------------- Startup
QWidget* SettingsView::pageStartup() {
    QWidget* b = body();
    auto* g1 = box(tq("When the application starts"), b); auto* l1 = new QVBoxLayout(g1);
    auto* wait = new QRadioButton(tq("Wait for me: show the live view and connect to the cameras only when I press Connect"));
    auto* now = new QRadioButton(tq("Connect to the cameras at once"));
    (S().autoConnect ? now : wait)->setChecked(true);
    connect(now, &QRadioButton::toggled, this, [](bool on) { S().autoConnect = on; save(); });
    auto* f1 = new QFormLayout;
    auto* tab = new QComboBox; tab->addItems({tq("Live"), tq("Playback"), tq("Recorder")}); tab->setCurrentIndex(S().startTab);
    connect(tab, &QComboBox::activated, this, [](int i) { S().startTab = i; save(); });
    auto* grid = new QComboBox; grid->addItems({tq("Last used"), "1×1", "2×2", "3×3", "4×4"}); grid->setCurrentIndex(S().startGrid);
    connect(grid, &QComboBox::activated, this, [](int i) { S().startGrid = i; save(); });
    f1->addRow(tq("Open tab") + ":", tab); f1->addRow(tq("Grid layout") + ":", grid);
    l1->addWidget(wait); l1->addWidget(now); l1->addLayout(f1);
    l1->addWidget(hint(tq("The recorder tree, alarms and the Recorder tab always connect: only the video streams wait.")));

    auto* g2 = box(tq("Video streams in the live grid"), b); auto* l2 = new QVBoxLayout(g2);
    auto* sub = new QRadioButton(tq("Sub stream: low load, best for many cameras (recommended)"));
    auto* mainR = new QRadioButton(tq("Main stream: full quality, heavy on network and CPU"));
    auto* autoR = new QRadioButton(tq("Automatic: main stream for a 1×1 grid, sub stream otherwise"));
    (S().startStream == "main" ? mainR : S().startStream == "auto" ? autoR : sub)->setChecked(true);
    auto setStream = [this](const char* v) { return [v](bool on) { if (on) { S().startStream = v; save(); } }; };
    connect(sub, &QRadioButton::toggled, this, setStream("sub")); connect(mainR, &QRadioButton::toggled, this, setStream("main")); connect(autoR, &QRadioButton::toggled, this, setStream("auto"));
    auto* stretch = new QCheckBox(tq("Stretch sub streams to 16:9 like the main stream")); stretch->setChecked(model().cfg.stretchSub);
    connect(stretch, &QCheckBox::toggled, this, [](bool on) { model().cfg.stretchSub = on; save(); });
    l2->addWidget(sub); l2->addWidget(mainR); l2->addWidget(autoR); l2->addWidget(stretch);
    l2->addWidget(hint(tq("A maximized tile (double-click) always switches to the main stream. Changes apply to the next connection.")));
    finish(b); return wrap(tq("Startup"), tq("What happens when the application starts, and which streams are used"), b);
}

// ---------------------------------------------------------------- Recorders
QWidget* SettingsView::pageRecorders() {
    QWidget* b = body(); auto* l = static_cast<QVBoxLayout*>(b->layout());
    recTable_ = new QTableWidget(0, 5); recTable_->setHorizontalHeaderLabels({tq("Name"), tq("Address"), tq("Port"), tq("User"), tq("State")});
    recTable_->verticalHeader()->hide(); recTable_->setEditTriggers(QAbstractItemView::NoEditTriggers); recTable_->setSelectionBehavior(QAbstractItemView::SelectRows); recTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    recTable_->setAlternatingRowColors(true); recTable_->setShowGrid(false); recTable_->setMinimumHeight(180); recTable_->horizontalHeader()->setStretchLastSection(true);
    auto* bar = new QHBoxLayout;
    auto* add = new QPushButton(tq("Add...")); auto* edit = new QPushButton(tq("Edit...")); auto* rem = new QPushButton(tq("Remove")); auto* test = new QPushButton(tq("Test connection"));
    test->setDefault(true);
    for (auto* x : {add, edit, rem}) bar->addWidget(x);
    bar->addSpacing(16); bar->addWidget(test); bar->addStretch(1);
    testOut_ = new QLabel; testOut_->setTextFormat(Qt::RichText); testOut_->setWordWrap(true); testOut_->setTextInteractionFlags(Qt::TextSelectableByMouse); testOut_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    testOut_->setMinimumHeight(90);
    l->addWidget(recTable_); l->addLayout(bar);
    auto* g = box(tq("Connection test"), b); auto* gl = new QVBoxLayout(g); gl->addWidget(testOut_);
    gl->addWidget(hint(tq("Passwords are stored in the configuration file in plain text. The test only reads: it logs in, asks for device information and the clock, then disconnects.")));
    testTimer_ = new QTimer(this);
    connect(testTimer_, &QTimer::timeout, this, [this, test] { showTest(testOut_, run_, test, testTimer_); });
    connect(add, &QPushButton::clicked, this, [this] {
        RecorderDialog dlg(nullptr, this); if (dlg.exec() != QDialog::Accepted) return;
        Device d = dlg.result(); d.id = newId(); model().cfg.devices.push_back(d); model().startAlarm(d); model().infoOf(d.id); model().save(); fillRecorders(); emit recordersEdited(); });
    connect(edit, &QPushButton::clicked, this, [this] {
        int r = selectedRecorder(); if (r < 0) return; Device* cur = &model().cfg.devices[r];
        RecorderDialog dlg(cur, this); if (dlg.exec() != QDialog::Accepted) return;
        Device d = dlg.result(); std::string id = d.id; *cur = d; model().dropAlarm(id); model().info.erase(id); model().startAlarm(d); model().infoOf(id); model().save(); fillRecorders(); emit recordersEdited(); });
    connect(rem, &QPushButton::clicked, this, [this] {
        int r = selectedRecorder(); if (r < 0) return; Device d = model().cfg.devices[r];
        if (QMessageBox::question(this, tq("Remove"), tq("Remove recorder") + " \"" + qs(d.name) + "\"?") != QMessageBox::Yes) return;
        model().dropAlarm(d.id); model().info.erase(d.id);
        auto& c = model().cfg.cams; c.erase(std::remove_if(c.begin(), c.end(), [&](const CamRef& x) { return x.dev == d.id; }), c.end());
        model().cfg.devices.erase(model().cfg.devices.begin() + r); model().save(); fillRecorders(); emit recordersEdited(); });
    connect(test, &QPushButton::clicked, this, &SettingsView::testSelected);
    connect(recTable_, &QTableWidget::cellDoubleClicked, this, [edit] { edit->click(); });
    fillRecorders(); finish(b);
    return wrap(tq("Recorders"), tq("Recorders and accounts, with a connection test"), b);
}

int SettingsView::selectedRecorder() const {
    auto sel = recTable_->selectionModel()->selectedRows(); return sel.isEmpty() ? -1 : sel[0].row();
}

void SettingsView::devicesChanged() { fillRecorders(); }

void SettingsView::fillRecorders() {
    if (!recTable_) return;
    int keep = selectedRecorder();
    recTable_->setRowCount(static_cast<int>(model().cfg.devices.size()));
    for (size_t i = 0; i < model().cfg.devices.size(); i++) {
        const Device& d = model().cfg.devices[i]; auto inf = model().infoOf(d.id);
        QString st = inf->link == Link::Live ? tq("Connected") : inf->link == Link::Error ? tq("Offline") + ": " + qs(inf->err()) : tq("Connecting...");
        int r = static_cast<int>(i);
        for (auto [c, v] : {std::pair<int, QString>{0, qs(d.name)}, {1, qs(d.host)}, {2, QString::number(d.port)}, {3, qs(d.user)}, {4, st}}) recTable_->setItem(r, c, new QTableWidgetItem(v));
        recTable_->item(r, 4)->setForeground(inf->link == Link::Live ? QColor(76, 217, 100) : inf->link == Link::Error ? QColor(255, 112, 112) : QColor(214, 180, 70));
    }
    recTable_->resizeColumnsToContents();
    if (keep >= 0 && keep < recTable_->rowCount()) recTable_->selectRow(keep); else if (recTable_->rowCount()) recTable_->selectRow(0);
}

void SettingsView::testSelected() {
    int r = selectedRecorder(); if (r < 0) { testOut_->setText(tq("Select a recorder first.")); return; }
    run_ = std::make_shared<ConnTest>(); testConnection(model().cfg.devices[r], run_); testOut_->setText(tq("Testing...")); testTimer_->start(150);
}

// ---------------------------------------------------------------- Export
static QWidget* folderRow(QLineEdit* ed, const QString& title, const std::function<void(const QString&)>& changed) {
    auto* w = new QWidget; auto* h = new QHBoxLayout(w); h->setContentsMargins(0, 0, 0, 0);
    auto* br = new QPushButton(tq("Browse...")); auto* op = new QPushButton(tq("Open folder")); auto* df = new QPushButton(tq("Default"));
    h->addWidget(ed, 1); h->addWidget(br); h->addWidget(op); h->addWidget(df);
    QObject::connect(br, &QPushButton::clicked, w, [=] { QString d = QFileDialog::getExistingDirectory(w, title, ed->text()); if (!d.isEmpty()) { ed->setText(d); changed(d); } });
    QObject::connect(op, &QPushButton::clicked, w, [=] { QString d = ed->text(); QDir().mkpath(d); QDesktopServices::openUrl(QUrl::fromLocalFile(d)); });
    QObject::connect(df, &QPushButton::clicked, w, [=] { ed->clear(); changed(QString()); });
    QObject::connect(ed, &QLineEdit::editingFinished, w, [=] { changed(ed->text()); });
    return w;
}
static QComboBox* existsCombo(const std::string& cur) {
    auto* c = new QComboBox; c->addItem(tq("Add a number to the name (name_2)"), "suffix"); c->addItem(tq("Overwrite the old file"), "overwrite"); c->addItem(tq("Ask me"), "ask");
    c->setCurrentIndex(std::max(0, c->findData(qs(cur)))); return c;
}

QWidget* SettingsView::pageExport() {
    QWidget* b = body();
    auto* g1 = box(tq("Folder"), b); auto* l1 = new QVBoxLayout(g1);
    auto* ed = new QLineEdit(S().exportDir.empty() ? exportFolder() : qs(S().exportDir));
    l1->addWidget(folderRow(ed, tq("Export folder"), [ed](const QString& d) { S().exportDir = ss(d); save(); if (d.isEmpty()) ed->setText(exportFolder()); }));
    auto* g2 = box(tq("Defaults of the export window"), b); auto* l2 = new QVBoxLayout(g2);
    auto* au = new QCheckBox(tq("Include audio")); au->setChecked(S().exportAudio); connect(au, &QCheckBox::toggled, this, [](bool on) { S().exportAudio = on; save(); });
    auto* fa = new QCheckBox(tq("Fast transfer (faster than real time when the link allows)")); fa->setChecked(S().exportFast); connect(fa, &QCheckBox::toggled, this, [](bool on) { S().exportFast = on; save(); });
    l2->addWidget(au); l2->addWidget(fa);
    auto* g3 = box(tq("File name"), b); auto* l3 = new QFormLayout(g3);
    auto* nm = new QLineEdit(qs(S().exportName)); auto* pv = new QLabel; pv->setStyleSheet("color:#2fa35a");
    auto upd = [nm, pv] { pv->setText(previewName(nm->text(), ".mp4")); };
    connect(nm, &QLineEdit::textChanged, this, [nm, upd](const QString& t) { S().exportName = ss(t); save(); upd(); }); upd();
    auto* ex = existsCombo(S().exportExists); connect(ex, &QComboBox::activated, this, [ex](int i) { S().exportExists = ss(ex->itemData(i).toString()); save(); });
    l3->addRow(tq("Name template") + ":", nm); l3->addRow(tq("Example") + ":", pv); l3->addRow(tq("If the file exists") + ":", ex);
    l3->addRow(hint(tq("Available fields") + ": " + kTokens + ". " + tq("Characters not allowed in file names are replaced with _.")));
    finish(b); return wrap(tq("Export"), tq("Where and how MP4 clips are saved"), b);
}

// ---------------------------------------------------------------- Snapshots
QWidget* SettingsView::pageSnapshots() {
    QWidget* b = body();
    auto* g1 = box(tq("Folder"), b); auto* l1 = new QVBoxLayout(g1);
    auto* ed = new QLineEdit(S().snapDir.empty() ? snapFolder() : qs(S().snapDir));
    l1->addWidget(folderRow(ed, tq("Snapshot folder"), [ed](const QString& d) { S().snapDir = ss(d); save(); if (d.isEmpty()) ed->setText(snapFolder()); }));
    auto* g2 = box(tq("Format"), b); auto* l2 = new QFormLayout(g2);
    auto* fmt = new QComboBox; fmt->addItem("PNG (" + tq("lossless, large") + ")", "png"); fmt->addItem("JPEG (" + tq("smaller") + ")", "jpg"); fmt->setCurrentIndex(S().snapFormat == "jpg" ? 1 : 0);
    auto* q = new QSlider(Qt::Horizontal); q->setRange(10, 100); q->setValue(S().jpgQuality); auto* ql = new QLabel(QString::number(S().jpgQuality) + " %");
    auto* qw = new QWidget; auto* qh = new QHBoxLayout(qw); qh->setContentsMargins(0, 0, 0, 0); qh->addWidget(q, 1); qh->addWidget(ql);
    qw->setEnabled(S().snapFormat == "jpg");
    connect(fmt, &QComboBox::activated, this, [fmt, qw](int i) { S().snapFormat = ss(fmt->itemData(i).toString()); qw->setEnabled(S().snapFormat == "jpg"); save(); });
    connect(q, &QSlider::valueChanged, this, [ql](int v) { S().jpgQuality = v; ql->setText(QString::number(v) + " %"); save(); });
    l2->addRow(tq("File format") + ":", fmt); l2->addRow(tq("JPEG quality") + ":", qw);
    auto* g3 = box(tq("File name"), b); auto* l3 = new QFormLayout(g3);
    auto* nm = new QLineEdit(qs(S().snapName)); auto* pv = new QLabel; pv->setStyleSheet("color:#2fa35a");
    auto upd = [nm, pv, fmt] { pv->setText(previewName(nm->text(), fmt->currentIndex() == 1 ? ".jpg" : ".png")); };
    connect(nm, &QLineEdit::textChanged, this, [nm, upd](const QString& t) { S().snapName = ss(t); save(); upd(); }); connect(fmt, &QComboBox::activated, this, upd); upd();
    auto* ex = existsCombo(S().snapExists); connect(ex, &QComboBox::activated, this, [ex](int i) { S().snapExists = ss(ex->itemData(i).toString()); save(); });
    l3->addRow(tq("Name template") + ":", nm); l3->addRow(tq("Example") + ":", pv); l3->addRow(tq("If the file exists") + ":", ex);
    l3->addRow(hint(tq("Available fields") + ": " + kTokens + ". " + tq("In playback the time of the picture is the recorder time, in the live view this computer's time.")));
    finish(b); return wrap(tq("Snapshots"), tq("Where and how still pictures are saved"), b);
}

// ---------------------------------------------------------------- Playback
QWidget* SettingsView::pagePlayback() {
    QWidget* b = body();
    auto* g1 = box(tq("Where playback starts"), b); auto* l1 = new QVBoxLayout(g1);
    auto* latest = new QRadioButton(tq("Near the newest recording of the day")); auto* back = new QRadioButton(tq("A number of minutes before now"));
    (S().playStart == "back" ? back : latest)->setChecked(true);
    auto* mins = new QSpinBox; mins->setRange(1, 1440); mins->setValue(S().playBackMin); mins->setSuffix(" min"); mins->setEnabled(S().playStart == "back");
    connect(back, &QRadioButton::toggled, this, [mins](bool on) { S().playStart = on ? "back" : "latest"; mins->setEnabled(on); save(); });
    connect(mins, &QSpinBox::valueChanged, this, [](int v) { S().playBackMin = v; save(); });
    auto* row = new QHBoxLayout; row->addWidget(back); row->addWidget(mins); row->addStretch(1);
    l1->addWidget(latest); l1->addLayout(row);
    auto* g2 = box(tq("Controls"), b); auto* l2 = new QFormLayout(g2);
    auto* sp = new QComboBox; sp->addItems({"0.5×", "1×", "2×", "5×", "11×"}); sp->setCurrentIndex(S().playSpeed); connect(sp, &QComboBox::activated, this, [](int i) { S().playSpeed = i; save(); });
    auto* jp = new QSpinBox; jp->setRange(1, 600); jp->setValue(S().jumpSec); jp->setSuffix(" s"); connect(jp, &QSpinBox::valueChanged, this, [](int v) { S().jumpSec = v; save(); });
    l2->addRow(tq("Default speed") + ":", sp); l2->addRow(tq("Jump step (arrow keys, -/+ buttons)") + ":", jp);
    finish(b); return wrap(tq("Playback settings"), tq("Defaults of the playback view"), b);
}

// ---------------------------------------------------------------- Alarms
QWidget* SettingsView::pageAlarms() {
    QWidget* b = body();
    auto* g = box(tq("When a recorder reports motion or another alarm"), b); auto* l = new QFormLayout(g);
    auto* fl = new QSpinBox; fl->setRange(1, 300); fl->setValue(S().alarmFlashSec); fl->setSuffix(" s"); connect(fl, &QSpinBox::valueChanged, this, [](int v) { S().alarmFlashSec = v; save(); });
    auto* bp = new QCheckBox(tq("Play a beep")); bp->setChecked(S().alarmBeep); connect(bp, &QCheckBox::toggled, this, [](bool on) { S().alarmBeep = on; save(); });
    l->addRow(tq("Blink the red frame of the camera for") + ":", fl); l->addRow(bp);
    l->addRow(hint(tq("Alarms from all recorders are listed in the panel on the right; double-click an entry to open the recording.")));
    finish(b); return wrap(tq("Alarm settings"), tq("How alarms are signalled"), b);
}

// ---------------------------------------------------------------- Appearance
QWidget* SettingsView::pageAppearance() {
    QWidget* b = body();
    auto* g = box(tq("Language and tour"), b); auto* l = new QFormLayout(g);
    auto* lang = new QComboBox; lang->setIconSize(QSize(24, 18)); lang->addItem(flagIcon("auto"), tq("Automatic"), "auto"); for (auto& li : languages()) lang->addItem(flagIcon(li.tag), QString::fromUtf8(li.name), li.tag);
    lang->setCurrentIndex(std::max(0, lang->findData(qs(model().cfg.lang))));
    connect(lang, &QComboBox::activated, this, [this, lang](int i) { model().cfg.lang = ss(lang->itemData(i).toString()); setLanguage(model().cfg.lang, QLocale::system().name().toStdString()); save(); QMessageBox::information(this, "XVR Eye Desktop", tq("Restart the application to change the language.")); });
    auto* ts = new QSpinBox; ts->setRange(3, 3600); ts->setValue(model().cfg.tourSec); ts->setSuffix(" s"); connect(ts, &QSpinBox::valueChanged, this, [](int v) { model().cfg.tourSec = v; save(); });
    l->addRow(tq("Language") + ":", lang); l->addRow(tq("Tour interval (s)") + ":", ts);
    auto* gt = box(tq("Theme"), b); auto* lt = new QFormLayout(gt);
    auto* theme = new QComboBox; theme->addItem(tq("Automatic (follows the system)"), "auto"); theme->addItem(tq("Dark"), "dark"); theme->addItem(tq("Light"), "light");
    theme->setCurrentIndex(std::max(0, theme->findData(qs(S().theme))));
    connect(theme, &QComboBox::activated, this, [theme](int i) { S().theme = ss(theme->itemData(i).toString()); applyTheme(*qApp, S().theme); save(); });
    lt->addRow(tq("Theme") + ":", theme);
    finish(b); return wrap(tq("Appearance"), tq("Language and tour"), b);
}

// ---------------------------------------------------------------- About
QWidget* SettingsView::pageAbout() {
    QWidget* b = body();
    auto* g = box(tq("Configuration file"), b); auto* l = new QVBoxLayout(g);
    auto* path = new QLabel(qs(model().dir) + "/config.json"); path->setTextInteractionFlags(Qt::TextSelectableByMouse); path->setWordWrap(true);
    auto* op = new QPushButton(tq("Open folder")); connect(op, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(qs(model().dir))); });
    l->addWidget(path); l->addWidget(op, 0, Qt::AlignLeft);
    l->addWidget(hint(tq("Recorder passwords are stored in this file in plain text (readable only by your user on Linux). Keep the file out of backups and repositories.")));
    auto* g2 = box(tq("Reset"), b); auto* l2 = new QVBoxLayout(g2);
    auto* rs = new QPushButton(tq("Reset settings to defaults")); 
    connect(rs, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tq("Reset"), tq("Reset all settings on this tab to their defaults? Recorders and cameras are kept.")) != QMessageBox::Yes) return;
        model().cfg.st = AppSettings(); applyTheme(*qApp, model().cfg.st.theme); model().save();
        QList<QWidget*> olds; for (int i = 0; i < stack_->count(); i++) if (i != 1) olds << stack_->widget(i);
        for (QWidget* old : olds) { stack_->removeWidget(old); old->deleteLater(); }
        stack_->insertWidget(0, pageStartup()); stack_->insertWidget(2, pageExport()); stack_->insertWidget(3, pageSnapshots()); stack_->insertWidget(4, pagePlayback()); stack_->insertWidget(5, pageAlarms()); stack_->insertWidget(6, pageAppearance()); stack_->insertWidget(7, pageAbout());
        stack_->setCurrentIndex(7); });
    l2->addWidget(rs, 0, Qt::AlignLeft);
    auto* g3 = box(tq("About"), b); auto* l3 = new QVBoxLayout(g3);
    l3->addWidget(new QLabel("XVR Eye Desktop (Qt) · AGPL-3.0"));
    l3->addWidget(hint(tq("Read-only client for recorders that speak DVRIP / XMEye. It never changes settings, deletes recordings or formats disks on the recorder.")));
    finish(b); return wrap(tq("About"), tq("Configuration file, privacy and reset"), b);
}
