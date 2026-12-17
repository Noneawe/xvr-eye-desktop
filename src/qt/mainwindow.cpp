#include "mainwindow.hpp"
#include "theme.hpp"
#include "dialogs.hpp"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QDrag>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMessageBox>
#include <QPainter>
#include <QStatusBar>
#include <QTabWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QLocale>
#include <QShortcut>
#include <QTimer>
#include <QTreeWidget>
#include <algorithm>

namespace {
// Tree that starts a drag with the camera reference ("device|channel").
class CamTree : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;
protected:
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override {
        auto* m = new QMimeData;
        if (!items.isEmpty() && items[0]->data(0, Qt::UserRole + 1).toInt() == 1)
            m->setData("application/x-xmeye-cam", (items[0]->data(0, Qt::UserRole).toString() + "|" + QString::number(items[0]->data(0, Qt::UserRole + 2).toInt())).toUtf8());
        return m;
    }
};
QIcon dotIcon(const QColor& c) {
    QPixmap pm(16, 16); pm.fill(Qt::transparent);
    QPainter p(&pm); p.setRenderHint(QPainter::Antialiasing); p.setBrush(c); p.setPen(Qt::NoPen); p.drawEllipse(QRectF(3.5, 3.5, 9, 9));
    return QIcon(pm);
}
const char* eventName(const std::string& e) {
    if (e.find("Motion") != std::string::npos) return T("Motion");
    if (e.find("Human") != std::string::npos) return T("Human");
    return T("Alarm");
}
}  // namespace

MainWindow::MainWindow() {
    setWindowTitle("XVR Eye Desktop"); resize(1500, 900);
    tabs_ = new QTabWidget; tabs_->setDocumentMode(true);
    live_ = new LiveView; pb_ = new PlaybackView; rec_ = new RecorderView; set_ = new SettingsView;
    tabs_->addTab(live_, tq("Live")); tabs_->addTab(pb_, tq("Playback")); tabs_->addTab(rec_, tq("Recorder")); tabs_->addTab(set_, tq("Settings"));
    setCentralWidget(tabs_);

    tree_ = new CamTree; tree_->setHeaderHidden(true); tree_->setDragEnabled(true); tree_->setDragDropMode(QAbstractItemView::DragOnly);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu); tree_->setIndentation(14); tree_->setUniformRowHeights(true); tree_->setMinimumWidth(190);
    auto* leftBox = new QWidget; auto* lv = new QVBoxLayout(leftBox); lv->setContentsMargins(6, 6, 6, 6); lv->setSpacing(6);
    emptyHint_ = new QLabel(tq("No recorders yet. Add the first one to see its cameras here.")); emptyHint_->setWordWrap(true); emptyHint_->setEnabled(false);
    auto* addBtn = new QPushButton("+  " + tq("Add recorder")); addBtn->setObjectName("addRecorderButton"); addBtn->setToolTip(tq("Add a recorder (Ctrl+N)")); addBtn->setMinimumHeight(32);
    addBtn->setStyleSheet("QPushButton#addRecorderButton { background:#2d7ff9; color:white; font-weight:600; border:0; border-radius:4px; } QPushButton#addRecorderButton:hover { background:#4a92fa; }");
    connect(addBtn, &QPushButton::clicked, this, &MainWindow::addRecorder);
    lv->addWidget(addBtn); lv->addWidget(emptyHint_); lv->addWidget(tree_, 1);
    auto* left = new QDockWidget(tq("Recorders"), this); left->setObjectName("dockRecorders"); left->setWidget(leftBox); left->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::LeftDockWidgetArea, left);
    alarms_ = new QListWidget; alarms_->setAlternatingRowColors(false); alarms_->setToolTip(tq("Double-click: open playback")); alarms_->setMinimumWidth(240);
    auto* right = new QDockWidget(tq("Alarms"), this); right->setObjectName("dockAlarms"); right->setWidget(alarms_); right->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::RightDockWidgetArea, right);
    resizeDocks({left, right}, {240, 320}, Qt::Horizontal);
    statusInfo_ = new QLabel; statusBar()->addPermanentWidget(statusInfo_);

    auto* mRec = menuBar()->addMenu(tq("Recorders"));
    mRec->addAction(tq("Add recorder..."), QKeySequence("Ctrl+N"), this, &MainWindow::addRecorder);
    mRec->addSeparator();
    mRec->addAction(tq("Quit"), QKeySequence::Quit, this, &QWidget::close);
    auto* mView = menuBar()->addMenu(tq("View"));
    auto* mLang = mView->addMenu(tq("Language")); auto* grp = new QActionGroup(this);
    std::vector<std::pair<std::string, QString>> langItems{{"auto", tq("Automatic")}};
    for (auto& li : languages()) langItems.push_back({li.tag, QString::fromUtf8(li.name)});
    for (auto& [k, l] : langItems) {
        QAction* a = mLang->addAction(flagIcon(k), l); a->setCheckable(true); a->setActionGroup(grp); a->setChecked(model().cfg.lang == k);
        connect(a, &QAction::triggered, this, [this, k = std::string(k)] {
            model().cfg.lang = k; setLanguage(k, QLocale::system().name().toStdString()); model().save();
            QMessageBox::information(this, "XVR Eye Desktop", tq("Restart the application to change the language."));
        });
    }
    auto* mTheme = mView->addMenu(tq("Theme")); auto* tgrp = new QActionGroup(this);
    for (auto [k, l] : {std::pair<const char*, const char*>{"auto", "Automatic (follows the system)"}, {"dark", "Dark"}, {"light", "Light"}}) {
        QAction* a = mTheme->addAction(tq(l)); a->setCheckable(true); a->setActionGroup(tgrp); a->setChecked(model().cfg.st.theme == k);
        connect(a, &QAction::triggered, this, [this, k = std::string(k)] { model().cfg.st.theme = k; applyTheme(*qApp, k); model().save(); });
    }
    auto* mTour = mView->addAction(tq("Tour interval (s)") + "...");
    connect(mTour, &QAction::triggered, this, [this] {
        bool ok = false; int v = QInputDialog::getInt(this, tq("Tour interval (s)"), tq("Tour interval (s)"), model().cfg.tourSec, 3, 3600, 1, &ok);
        if (ok) { model().cfg.tourSec = v; model().save(); }
    });
    QAction* st = mView->addAction(tq("Stretch sub streams to 16:9")); st->setCheckable(true); st->setChecked(model().cfg.stretchSub);
    st->setToolTip(tq("Shows 4:3 sub streams in the same 16:9 shape as the main stream"));
    connect(st, &QAction::toggled, this, [](bool on) { model().cfg.stretchSub = on; model().save(); });
    mView->addSeparator();
    mView->addAction(left->toggleViewAction()); mView->addAction(right->toggleViewAction());
    QAction* fs = mView->addAction(tq("Full screen")); fs->setShortcut(QKeySequence(Qt::Key_F11)); fs->setCheckable(true);
    connect(fs, &QAction::toggled, this, [this](bool on) { on ? showFullScreen() : showNormal(); });

    connect(tree_, &QTreeWidget::customContextMenuRequested, this, &MainWindow::treeMenu);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int) {
        if (it->data(0, Qt::UserRole + 1).toInt() != 1) return;
        live_->showCamera({ss(it->data(0, Qt::UserRole).toString()), it->data(0, Qt::UserRole + 2).toInt()}); tabs_->setCurrentWidget(live_);
    });
    connect(alarms_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        int i = it->data(Qt::UserRole).toInt(); if (i < 0 || i >= static_cast<int>(alarmLog_.size())) return;
        const AlarmEvent& e = alarmLog_[i]; openPlayback(e.deviceId, e.channel, e.time - 5);
    });
    connect(live_, &LiveView::playbackRequested, this, [this](const QString& d, int c) { openPlayback(ss(d), c, 0); });
    connect(live_, &LiveView::message, this, &MainWindow::showMessage);
    connect(pb_, &PlaybackView::message, this, &MainWindow::showMessage);
    connect(rec_, &RecorderView::message, this, &MainWindow::showMessage);
    connect(rec_, &RecorderView::addRecorderRequested, this, &MainWindow::addRecorder);
    connect(set_, &SettingsView::message, this, &MainWindow::showMessage);
    connect(set_, &SettingsView::recordersEdited, this, [this] { pb_->devicesChanged(); rec_->devicesChanged(); live_->camerasChanged(); rebuildTree(); });

    for (auto& d : model().cfg.devices) { model().startAlarm(d); model().infoOf(d.id); }
    timer_ = new QTimer(this); connect(timer_, &QTimer::timeout, this, &MainWindow::tick); timer_->start(33);
    rebuildTree();
    tabs_->setCurrentIndex(std::max(0, std::min(2, model().cfg.st.startTab)));
    if (!model().cfg.winGeom.empty()) restoreGeometry(QByteArray::fromBase64(QByteArray::fromStdString(model().cfg.winGeom)));
    if (!model().cfg.winState.empty()) restoreState(QByteArray::fromBase64(QByteArray::fromStdString(model().cfg.winState)));
    auto* esc = new QShortcut(QKeySequence(Qt::Key_Escape), this); connect(esc, &QShortcut::activated, this, [this] { if (isFullScreen()) showNormal(); });
}

void MainWindow::openPlayback(const std::string& dev, int ch, Sec at) {
    pb_->open(dev, ch, at); tabs_->setCurrentWidget(pb_);
}

void MainWindow::closeEvent(QCloseEvent* e) {
    timer_->stop();
    model().cfg.winGeom = ss(QString::fromLatin1(saveGeometry().toBase64())); model().cfg.winState = ss(QString::fromLatin1(saveState().toBase64())); model().save();
    live_->shutdown(); pb_->shutdown();                                  // stop all streams without waiting for each thread in turn
    e->accept();
}

void MainWindow::addRecorder() {
    RecorderDialog dlg(nullptr, this);
    if (dlg.exec() != QDialog::Accepted) return;
    Device d = dlg.result(); d.id = newId(); model().cfg.devices.push_back(d); model().startAlarm(d); model().infoOf(d.id); model().save();
    pb_->devicesChanged(); rec_->devicesChanged(); set_->devicesChanged(); rebuildTree();
    showMessage(tq("Recorder added") + ": " + qs(d.name) + " - " + tq("double-click a camera in the list to show it"));
}
void MainWindow::editRecorder(const std::string& id) {
    Device* cur = model().findDev(id); if (!cur) return;
    RecorderDialog dlg(cur, this);
    if (dlg.exec() != QDialog::Accepted) return;
    Device d = dlg.result(); *cur = d; model().dropAlarm(id); model().info.erase(id); model().startAlarm(d); model().infoOf(id); model().save();
    pb_->devicesChanged(); rec_->devicesChanged(); set_->devicesChanged(); rebuildTree();
}
void MainWindow::removeRecorder(const std::string& id) {
    Device* d = model().findDev(id); if (!d) return;
    if (QMessageBox::question(this, tq("Remove"), tq("Remove recorder") + " \"" + qs(d->name) + "\"?") != QMessageBox::Yes) return;
    model().dropAlarm(id); model().info.erase(id);
    auto& c = model().cfg.cams; c.erase(std::remove_if(c.begin(), c.end(), [&](const CamRef& r) { return r.dev == id; }), c.end());
    auto& v = model().cfg.devices; v.erase(std::remove_if(v.begin(), v.end(), [&](const Device& x) { return x.id == id; }), v.end());
    model().save(); live_->camerasChanged(); pb_->devicesChanged(); rec_->devicesChanged(); set_->devicesChanged(); rebuildTree();
}

void MainWindow::treeMenu(const QPoint& p) {
    QTreeWidgetItem* it = tree_->itemAt(p); if (!it) return;
    std::string id = ss(it->data(0, Qt::UserRole).toString()); bool isCh = it->data(0, Qt::UserRole + 1).toInt() == 1; int ch = it->data(0, Qt::UserRole + 2).toInt();
    QMenu m(this);
    if (isCh) {
        m.addAction(tq("Add to view"), this, [=, this] { live_->showCamera({id, ch}); tabs_->setCurrentWidget(live_); });
        m.addAction(tq("Open playback"), this, [=, this] { openPlayback(id, ch, 0); });
    } else {
        m.addAction(tq("Add all channels to view"), this, [=, this] {
            auto inf = model().infoOf(id);
            for (int c = 0; c < inf->channels; c++) { CamRef r{id, c}; auto& v = model().cfg.cams; if (std::find(v.begin(), v.end(), r) == v.end()) v.push_back(r); }
            model().save(); live_->camerasChanged(); });
        m.addAction(tq("Open playback"), this, [=, this] { openPlayback(id, 0, 0); });
        m.addAction(tq("Manage recorder"), this, [=, this] { rec_->select(id); tabs_->setCurrentWidget(rec_); });
        m.addAction(tq("Refresh"), this, [=, this] { model().info.erase(id); model().infoOf(id); });
        m.addSeparator();
        m.addAction(tq("Edit..."), this, [=, this] { editRecorder(id); });
        m.addAction(tq("Remove"), this, [=, this] { removeRecorder(id); });
    }
    m.exec(tree_->viewport()->mapToGlobal(p));
}

void MainWindow::rebuildTree() {
    { static bool lastDark = themeIsDark(); if (lastDark != themeIsDark()) { lastDark = themeIsDark(); treeSig_.clear(); } }
    emptyHint_->setVisible(model().cfg.devices.empty());
    QString sig;
    for (auto& d : model().cfg.devices) {
        auto inf = model().infoOf(d.id);
        sig += qs(d.id) + qs(d.name) + QString::number(static_cast<int>(inf->link.load())) + ":" + QString::number(inf->channels.load()) + ";";
        for (int c = 0; c < inf->channels; c++) {
            bool in = std::find(model().cfg.cams.begin(), model().cfg.cams.end(), CamRef{d.id, c}) != model().cfg.cams.end();
            sig += qs(inf->name(c)) + (in ? "+" : "-") + ",";
        }
    }
    if (sig == treeSig_) return;
    treeSig_ = sig;
    QSet<QString> open;
    for (int i = 0; i < tree_->topLevelItemCount(); i++) if (tree_->topLevelItem(i)->isExpanded()) open.insert(tree_->topLevelItem(i)->data(0, Qt::UserRole).toString());
    bool first = tree_->topLevelItemCount() == 0;
    tree_->clear();
    for (auto& d : model().cfg.devices) {
        auto inf = model().infoOf(d.id);
        auto* top = new QTreeWidgetItem(tree_, QStringList(qs(d.name)));
        QColor col = inf->link == Link::Live ? QColor(76, 217, 100) : inf->link == Link::Error ? QColor(242, 77, 77) : QColor(214, 180, 70);
        top->setIcon(0, dotIcon(col)); top->setData(0, Qt::UserRole, qs(d.id)); top->setData(0, Qt::UserRole + 1, 0);
        top->setToolTip(0, inf->link == Link::Error ? qs(inf->err()) : qs(d.host) + ":" + QString::number(d.port));
        top->setFlags(top->flags() & ~Qt::ItemIsDragEnabled);
        for (int c = 0; c < inf->channels; c++) {
            auto* ch = new QTreeWidgetItem(top, QStringList(qs(inf->name(c))));
            ch->setData(0, Qt::UserRole, qs(d.id)); ch->setData(0, Qt::UserRole + 1, 1); ch->setData(0, Qt::UserRole + 2, c);
            bool in = std::find(model().cfg.cams.begin(), model().cfg.cams.end(), CamRef{d.id, c}) != model().cfg.cams.end();
            if (in) { ch->setForeground(0, palette().color(QPalette::Link)); ch->setToolTip(0, tq("In the live view")); }
            else ch->setToolTip(0, tq("Double-click: add to view") + " · " + tq("Drag to a tile"));
        }
        top->setExpanded(first || open.contains(qs(d.id)));
    }
}

void MainWindow::pollAlarms() {
    for (auto& [id, w] : model().alarmW) for (auto& e : w->drain()) {
        alarmLog_.push_back(e);
        if (e.status != "Stop") { live_->flash(id, e.channel); if (model().cfg.st.alarmBeep) QApplication::beep(); }
        Device* d = model().findDev(e.deviceId);
        QString l = qs(fmtTime(e.time)) + "  " + (d ? qs(d->name) + " / " + qs(model().infoOf(d->id)->name(e.channel)) : QString()) + "  " + QString::fromUtf8(eventName(e.event)) + (e.status == "Stop" ? "  (−)" : "");
        auto* it = new QListWidgetItem(l); it->setData(Qt::UserRole, static_cast<int>(alarmLog_.size()) - 1);
        if (e.status == "Stop") it->setForeground(QColor(140, 140, 140));
        alarms_->insertItem(0, it);
        if (alarms_->count() > 300) delete alarms_->takeItem(alarms_->count() - 1);
    }
}

void MainWindow::tick() {
    pollAlarms();
    if (autoFill_ && model().cfg.cams.empty() && !model().cfg.devices.empty()) {
        auto inf = model().infoOf(model().cfg.devices[0].id);
        if (inf->link == Link::Live) { for (int c = 0; c < inf->channels; c++) model().cfg.cams.push_back({model().cfg.devices[0].id, c}); model().save(); live_->camerasChanged(); autoFill_ = false; }
    }
    static int n = 0; if ((n++ % 15) == 0) { rebuildTree(); if (n % 150 == 1) model().retryFailedInfo(); }
    if (tabs_->currentWidget() == live_) live_->tick(); else if (tabs_->currentWidget() == rec_) rec_->tick(); else if (tabs_->currentWidget() == set_) { if (n % 15 == 0) set_->devicesChanged(); } else pb_->tick();
    if (n % 15 == 0) {
        int on = 0; for (auto& [id, w] : model().alarmW) on += w->link == Link::Live;
        statusInfo_->setText(QString("%1/%2 %3").arg(on).arg(model().cfg.devices.size()).arg(tq("Recorders")));
    }
}
