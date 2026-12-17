#include "views.hpp"
#include "dialogs.hpp"
#include <QButtonGroup>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QShortcut>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

static QToolButton* tbtn(QWidget* parent, const QString& text, QStyle::StandardPixmap icon, const QString& tip, bool textBeside = false) {
    auto* b = new QToolButton(parent);
    b->setText(text); b->setToolTip(tip); b->setAccessibleName(tip.isEmpty() ? text : tip);
    if (icon != QStyle::SP_CustomBase) b->setIcon(parent->style()->standardIcon(icon));
    b->setToolButtonStyle(textBeside || icon == QStyle::SP_CustomBase ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    b->setAutoRaise(false);
    return b;
}

// ================================================================= LiveView
LiveView::LiveView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this); root->setContentsMargins(6, 6, 6, 6); root->setSpacing(6);
    auto* bar = new QHBoxLayout; bar->setSpacing(6);
    bar->addWidget(new QLabel(tq("Grid")));
    gridGroup_ = new QButtonGroup(this); gridGroup_->setExclusive(true);
    for (int g = 1; g <= 4; g++) {
        auto* b = new QToolButton; b->setText(QString("%1×%1").arg(g)); b->setCheckable(true); b->setChecked(g == model().cfg.grid);
        b->setToolTip(tq("Grid") + QString(" %1×%1").arg(g)); b->setShortcut(QKeySequence(QString("Ctrl+%1").arg(g)));
        gridGroup_->addButton(b, g); bar->addWidget(b);
    }
    connect(gridGroup_, &QButtonGroup::idClicked, this, [this](int g) { setGrid(g); });
    bar->addSpacing(16);
    tour_ = new QCheckBox(tq("Tour")); tour_->setChecked(model().cfg.tour);
    tour_->setToolTip(tq("Tour interval (s)") + ": " + QString::number(model().cfg.tourSec));
    connect(tour_, &QCheckBox::toggled, this, [this](bool on) { model().cfg.tour = on; model().save(); tourAt_ = std::chrono::steady_clock::now(); });
    bar->addWidget(tour_);
    bar->addSpacing(16);
    prev_ = tbtn(this, "<", QStyle::SP_ArrowLeft, tq("Previous page")); next_ = tbtn(this, ">", QStyle::SP_ArrowRight, tq("Next page"));
    pageLabel_ = new QLabel;
    connect(prev_, &QToolButton::clicked, this, [this] { page_ = (page_ + pages() - 1) % pages(); dirty_ = true; });
    connect(next_, &QToolButton::clicked, this, [this] { page_ = (page_ + 1) % pages(); dirty_ = true; });
    bar->addWidget(prev_); bar->addWidget(pageLabel_); bar->addWidget(next_);
    restore_ = tbtn(this, tq("Maximize / restore"), QStyle::SP_TitleBarNormalButton, tq("Maximize / restore"), true);
    connect(restore_, &QToolButton::clicked, this, [this] { maxSlot_ = -1; dirty_ = true; });
    restore_->hide(); bar->addWidget(restore_);
    connected_ = model().cfg.st.autoConnect;
    connect_ = tbtn(this, tq("Connect"), QStyle::SP_MediaPlay, tq("Connect to the cameras"), true);
    connect(connect_, &QToolButton::clicked, this, [this] { connected_ = !connected_; dirty_ = true; });
    bar->addSpacing(16); bar->addWidget(connect_);
    bar->addStretch(1);
    root->addLayout(bar);
    gridHost_ = new QWidget; grid_ = new QGridLayout(gridHost_); grid_->setContentsMargins(0, 0, 0, 0); grid_->setSpacing(3);
    root->addWidget(gridHost_, 1);
    for (int i = 0; i < 16; i++) {
        auto* t = new VideoTile(gridHost_); tiles_.push_back(t); t->hide();
        connect(t, &VideoTile::maximizeToggled, this, [this](int slot) { maxSlot_ = maxSlot_ >= 0 ? -1 : slot; dirty_ = true; });
        connect(t, &VideoTile::playbackRequested, this, &LiveView::playbackRequested);
        connect(t, &VideoTile::removeRequested, this, [this](int slot) {
            auto& c = model().cfg.cams; if (slot >= 0 && slot < static_cast<int>(c.size())) { c.erase(c.begin() + slot); maxSlot_ = -1; model().save(); dirty_ = true; } });
        connect(t, &VideoTile::dropped, this, &LiveView::onDropped);
        connect(t, &VideoTile::message, this, &LiveView::message);
    }
}

void LiveView::shutdown() { for (auto* t : tiles_) t->clearCamera(); }
void PlaybackView::shutdown() { video_->setSource(nullptr); reapAsync(worker_); }

void LiveView::setActive(bool on) { active_ = on; for (auto* t : tiles_) t->setPaused(!on); }

void LiveView::setGrid(int n) {
    model().cfg.grid = n; model().save(); page_ = 0; maxSlot_ = -1; dirty_ = true;
    if (auto* b = gridGroup_->button(n)) b->setChecked(true);
}

void LiveView::showCamera(const CamRef& c) {
    auto& cams = model().cfg.cams;
    auto it = std::find(cams.begin(), cams.end(), c);
    if (it == cams.end()) { cams.push_back(c); it = cams.end() - 1; model().save(); }
    page_ = static_cast<int>(it - cams.begin()) / perPage(); maxSlot_ = -1; dirty_ = true;
}

void LiveView::flash(const std::string& dev, int ch) { flashAt_[dev + ":" + std::to_string(ch)] = std::chrono::steady_clock::now(); }

void LiveView::onDropped(int slot, const QString& kind, const QString& data) {
    auto& cams = model().cfg.cams;
    int n = static_cast<int>(cams.size());
    if (kind == "slot") {
        int from = data.toInt(); if (from < 0 || from >= n || from == slot) return;
        if (slot >= 0 && slot < n) std::swap(cams[from], cams[slot]);
        else { CamRef c = cams[from]; cams.erase(cams.begin() + from); cams.push_back(c); }
    } else {
        QStringList p = data.split('|'); if (p.size() != 2) return;
        CamRef r{ss(p[0]), p[1].toInt()};
        auto ex = std::find(cams.begin(), cams.end(), r);
        if (ex != cams.end()) { if (slot >= 0 && slot < n) std::swap(*ex, cams[slot]); }
        else if (slot >= 0 && slot < n) cams[slot] = r; else cams.push_back(r);
    }
    model().save(); dirty_ = true;
}

void LiveView::relayout() {
    while (grid_->count()) grid_->takeAt(0);
    int n = maxSlot_ >= 0 ? 1 : model().cfg.grid;
    for (int i = 0; i < 16; i++) tiles_[i]->setVisible(i < n * n);
    for (int i = 0; i < n * n; i++) grid_->addWidget(tiles_[i], i / n, i % n);
    for (int i = 0; i < n; i++) { grid_->setRowStretch(i, 1); grid_->setColumnStretch(i, 1); }
    for (int i = n; i < 4; i++) { grid_->setRowStretch(i, 0); grid_->setColumnStretch(i, 0); }
}

bool LiveView::mainWanted() const {
    const std::string& s = model().cfg.st.startStream;
    return s == "main" || (s == "auto" && model().cfg.grid == 1);
}

void LiveView::reconcile() {
    auto& cams = model().cfg.cams;
    if (page_ >= pages()) page_ = 0;
    int n = maxSlot_ >= 0 ? 1 : model().cfg.grid;
    relayout();
    for (int i = 0; i < 16; i++) {
        VideoTile* t = tiles_[i];
        if (i >= n * n) { t->clearCamera(); continue; }
        int k = maxSlot_ >= 0 ? maxSlot_ : page_ * perPage() + i;
        if (k < static_cast<int>(cams.size())) { t->setCamera(cams[k], maxSlot_ >= 0 || mainWanted(), k, connected_); t->setPaused(!active_); }
        else { t->clearCamera(); t->setSlot(k); }
    }
    restore_->setVisible(maxSlot_ >= 0);
    connect_->setText(connected_ ? tq("Disconnect") : tq("Connect")); connect_->setIcon(style()->standardIcon(connected_ ? QStyle::SP_MediaStop : QStyle::SP_MediaPlay));
    connect_->setToolTip(connected_ ? tq("Stop all camera streams") : tq("Connect to the cameras"));
    prev_->setVisible(maxSlot_ < 0 && pages() > 1); next_->setVisible(maxSlot_ < 0 && pages() > 1);
    pageLabel_->setVisible(maxSlot_ < 0 && pages() > 1);
    pageLabel_->setText(QString("%1 %2/%3").arg(tq("Page")).arg(page_ + 1).arg(pages()));
    dirty_ = false;
}

void LiveView::tick() {
    auto now = std::chrono::steady_clock::now();
    if (model().cfg.tour && maxSlot_ < 0 && pages() > 1 && now - tourAt_ > std::chrono::seconds(model().cfg.tourSec)) { page_ = (page_ + 1) % pages(); tourAt_ = now; dirty_ = true; }
    if (dirty_) reconcile();
    int n = maxSlot_ >= 0 ? 1 : model().cfg.grid;
    for (int i = 0; i < n * n; i++) {
        VideoTile* t = tiles_[i]; bool al = false;
        int k = t->slot();
        if (k >= 0 && k < static_cast<int>(model().cfg.cams.size())) {
            const CamRef& c = model().cfg.cams[k];
            auto it = flashAt_.find(c.dev + ":" + std::to_string(c.ch));
            al = it != flashAt_.end() && now - it->second < std::chrono::seconds(model().cfg.st.alarmFlashSec);
        }
        t->tick(al);
    }
}

// ================================================================= PlaybackView
static const int kSpeedLevel[] = {-1, 0, 1, 3, 4};
static const char* kSpeedName[] = {"0.5×", "1×", "2×", "5×", "11×"};

PlaybackView::PlaybackView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this); root->setContentsMargins(6, 6, 6, 6); root->setSpacing(6);
    auto* top = new QHBoxLayout;
    recCombo_ = new QComboBox; recCombo_->setMinimumWidth(160); recCombo_->setToolTip(tq("Recorder"));
    chCombo_ = new QComboBox; chCombo_->setMinimumWidth(140); chCombo_->setToolTip(tq("Channel"));
    auto* pd = tbtn(this, "<", QStyle::SP_ArrowLeft, tq("Previous day")); auto* nd = tbtn(this, ">", QStyle::SP_ArrowRight, tq("Next day"));
    date_ = new QDateEdit; date_->setCalendarPopup(true); date_->setDisplayFormat("yyyy-MM-dd");
    clock_ = new QLabel; clock_->setEnabled(false);
    top->addWidget(recCombo_); top->addWidget(chCombo_); top->addSpacing(12); top->addWidget(pd); top->addWidget(date_); top->addWidget(nd); top->addStretch(1);
    auto* legend = new QLabel("<span style='color:#5b9dff'>■</span> " + tq("Recording") + " &nbsp; <span style='color:#ff9800'>■</span> " + tq("Event (motion)"));
    top->addWidget(legend); top->addSpacing(16); top->addWidget(clock_);
    root->addLayout(top);
    video_ = new VideoSurface; root->addWidget(video_, 1);
    time_ = new QLabel; QFont f = time_->font(); f.setPointSizeF(f.pointSizeF() * 1.3); f.setBold(true); time_->setFont(f);
    root->addWidget(time_);
    line_ = new TimelineWidget; line_->setFixedHeight(58); root->addWidget(line_);
    auto* ctl = new QHBoxLayout; ctl->setSpacing(4);
    prevRec_ = tbtn(this, "", QStyle::SP_MediaSkipBackward, tq("Previous recording"));
    back_ = tbtn(this, "-10 s", QStyle::SP_MediaSeekBackward, "-10 s", true);
    play_ = tbtn(this, tq("Pause"), QStyle::SP_MediaPause, tq("Play") + " / " + tq("Pause"), true);
    fwd_ = tbtn(this, "+10 s", QStyle::SP_MediaSeekForward, "+10 s", true); fwd_->setLayoutDirection(Qt::RightToLeft);
    nextRec_ = tbtn(this, "", QStyle::SP_MediaSkipForward, tq("Next recording"));
    speed_ = new QComboBox; for (auto s : kSpeedName) speed_->addItem(s); speed_->setCurrentIndex(1); speed_->setToolTip(tq("Speed"));
    prevEv_ = tbtn(this, tq("Previous event"), QStyle::SP_CustomBase, tq("Previous event") + " (P)"); nextEv_ = tbtn(this, tq("Next event"), QStyle::SP_CustomBase, tq("Next event") + " (N)");
    recent_ = new QToolButton; recent_->setText(tq("Recent")); recent_->setPopupMode(QToolButton::InstantPopup);
    auto* rm = new QMenu(recent_);
    for (int m : {1, 2, 5, 10}) rm->addAction(QString("%1 %2").arg(m).arg(tq("min ago")), this, [this, m] { goTo(model().devNow(dev_) - m * 60); });
    recent_->setMenu(rm);
    zin_ = tbtn(this, tq("Zoom in"), QStyle::SP_CustomBase, tq("Zoom in") + " (Z)"); zout_ = tbtn(this, tq("Zoom out"), QStyle::SP_CustomBase, tq("Zoom out") + " (X)");
    snap_ = tbtn(this, tq("Snapshot"), QStyle::SP_CustomBase, tq("Snapshot")); exp_ = tbtn(this, tq("Export clip..."), QStyle::SP_DialogSaveButton, tq("Export clip..."), true);
    for (QWidget* w : std::initializer_list<QWidget*>{prevRec_, back_, play_, fwd_, nextRec_}) ctl->addWidget(w);
    ctl->addSpacing(12); ctl->addWidget(speed_); ctl->addSpacing(12);
    for (QWidget* w : std::initializer_list<QWidget*>{prevEv_, nextEv_, recent_}) ctl->addWidget(w);
    ctl->addSpacing(12);
    for (QWidget* w : std::initializer_list<QWidget*>{zin_, zout_, snap_, exp_}) ctl->addWidget(w);
    ctl->addStretch(1);
    root->addLayout(ctl);

    connect(recCombo_, &QComboBox::activated, this, [this](int i) { if (i >= 0 && i < static_cast<int>(model().cfg.devices.size())) open(model().cfg.devices[i].id, 0, 0); });
    connect(chCombo_, &QComboBox::activated, this, [this](int i) { if (i >= 0) open(dev_, i, 0); });
    connect(pd, &QToolButton::clicked, this, [this] { reopen(day_ - 86400, 0); });
    connect(nd, &QToolButton::clicked, this, [this] { if (day_ + 86400 <= model().devNow(dev_)) reopen(day_ + 86400, 0); });
    connect(date_, &QDateEdit::userDateChanged, this, [this](const QDate& d) { if (!blockSignals_) reopen(toSec(d.year(), d.month(), d.day(), 0, 0, 0), 0); });
    connect(line_, &TimelineWidget::seekRequested, this, [this](Sec t) { goTo(t); });
    connect(line_, &TimelineWidget::zoomChanged, this, [this](int) { });
    connect(play_, &QToolButton::clicked, this, [this] { if (worker_) { if (worker_->paused()) worker_->resume(); else worker_->pause(); } });
    connect(back_, &QToolButton::clicked, this, [this] { goTo(pos() - model().cfg.st.jumpSec); });
    connect(fwd_, &QToolButton::clicked, this, [this] { goTo(pos() + model().cfg.st.jumpSec); });
    connect(prevRec_, &QToolButton::clicked, this, [this] { Sec t = findRec(false); if (t >= 0) goTo(t); });
    connect(nextRec_, &QToolButton::clicked, this, [this] { Sec t = findRec(true); if (t >= 0) goTo(t); });
    connect(prevEv_, &QToolButton::clicked, this, [this] { Sec t = findEvent(false); if (t >= 0) goTo(t); });
    connect(nextEv_, &QToolButton::clicked, this, [this] { Sec t = findEvent(true); if (t >= 0) goTo(t); });
    connect(speed_, &QComboBox::activated, this, [this](int i) { speedIdx_ = i; if (worker_) worker_->setSpeed(kSpeedLevel[i]); });
    connect(zin_, &QToolButton::clicked, this, [this] { setZoom(line_->zoomIndex() + 1); });
    connect(zout_, &QToolButton::clicked, this, [this] { setZoom(line_->zoomIndex() - 1); });
    connect(snap_, &QToolButton::clicked, this, [this] {
        if (!video_->hasPicture()) return;
        Device* dv = model().findDev(dev_);
        QString f = saveSnapshot(video_->snapshot(), dv ? qs(dv->name) : QString(), qs(model().infoOf(dev_)->name(ch_)), ch_ + 1, pos(), this);
        emit message(f.isEmpty() ? tq("Snapshot failed") : tq("Saved") + ": " + f); });
    connect(exp_, &QToolButton::clicked, this, [this] { openExportDialog(); });
    auto sc = [this](const QKeySequence& k, std::function<void()> fn) { auto* s = new QShortcut(k, this); s->setContext(Qt::WidgetWithChildrenShortcut); connect(s, &QShortcut::activated, this, fn); };
    sc(Qt::Key_Space, [this] { play_->click(); });
    sc(Qt::Key_Left, [this] { goTo(pos() - model().cfg.st.jumpSec); }); sc(Qt::Key_Right, [this] { goTo(pos() + model().cfg.st.jumpSec); });
    sc(Qt::SHIFT | Qt::Key_Left, [this] { goTo(pos() - 60); }); sc(Qt::SHIFT | Qt::Key_Right, [this] { goTo(pos() + 60); });
    sc(Qt::Key_N, [this] { nextEv_->click(); }); sc(Qt::Key_P, [this] { prevEv_->click(); });
    sc(Qt::Key_Z, [this] { zin_->click(); }); sc(Qt::Key_X, [this] { zout_->click(); });
    devicesChanged();
}

void PlaybackView::devicesChanged() {
    recCombo_->clear();
    for (auto& d : model().cfg.devices) recCombo_->addItem(qs(d.name));
    if (dev_.empty() && !model().cfg.devices.empty()) { dev_ = model().cfg.devices[0].id; day_ = dayStart(model().devNow(dev_)); }
    for (size_t i = 0; i < model().cfg.devices.size(); i++) if (model().cfg.devices[i].id == dev_) recCombo_->setCurrentIndex(static_cast<int>(i));
    chSig_ = -1;
}

void PlaybackView::setZoom(int idx) { line_->setZoomIndex(idx, pos()); line_->setFixedHeight(line_->zoomIndex() ? 108 : 58); }

Sec PlaybackView::pos() const { return worker_ ? worker_->position() : (pendingSet_ ? pending_ : day_); }

void PlaybackView::reopen(Sec day, Sec at) {
    Device* d = model().findDev(dev_); if (!d) return;
    video_->setSource(nullptr); reapAsync(worker_); video_->clearPicture();
    day_ = dayStart(day);
    map_ = std::make_shared<DayMap>(); fetchDayMap(*d, ch_, day_, map_); mapApplied_ = false;
    line_->setDay(day_); line_->setMinutes({});
    pending_ = at; pendingSet_ = at != 0;
    blockSignals_ = true; Civil c = fromSec(day_); date_->setDate(QDate(c.y, c.mo, c.d)); blockSignals_ = false;
}

void PlaybackView::open(const std::string& dev, int ch, Sec at) {
    dev_ = dev; ch_ = ch; chSig_ = -1;
    for (size_t i = 0; i < model().cfg.devices.size(); i++) if (model().cfg.devices[i].id == dev_) recCombo_->setCurrentIndex(static_cast<int>(i));
    reopen(at ? at : model().devNow(dev_), at);
}

void PlaybackView::goTo(Sec t) {
    if (!worker_ && !map_) return;
    if (dayStart(t) != day_) { reopen(t, t); return; }
    if (worker_) worker_->seek(t); else { pending_ = t; pendingSet_ = true; }
}

void PlaybackView::startIfReady() {
    if (worker_ || !map_ || !map_->done) return;
    Device* d = model().findDev(dev_); if (!d) return;
    const auto& m = map_->minutes; Sec at = 0;
    if (pendingSet_) at = pending_;
    else if (model().cfg.st.playStart == "back" && dayStart(model().devNow(dev_)) == day_) at = model().devNow(dev_) - model().cfg.st.playBackMin * 60;
    else {
        int last = -1, first = 0;
        for (int i = 1439; i >= 0 && m.size() == 1440; i--) if (m[i]) { last = i; break; }
        if (last < 0) return;
        for (int i = 0; i < 1440; i++) if (m[i]) { first = i; break; }
        at = day_ + std::max(first, last - 5) * 60;
    }
    at = std::max(day_, std::min(at, std::min(day_ + 86399, model().devNow(dev_))));
    pendingSet_ = false;
    worker_ = std::make_unique<PlaybackWorker>(*d, ch_, at, day_ + 86399);
    video_->setSource(&worker_->frames); video_->clearPicture();
    speedIdx_ = model().cfg.st.playSpeed; speed_->setCurrentIndex(speedIdx_); if (speedIdx_ != 1) worker_->setSpeed(kSpeedLevel[speedIdx_]);
}

Sec PlaybackView::findRec(bool next) const {
    auto m = mins(); if (m.size() != 1440) return -1;
    int cur = static_cast<int>((pos() - day_) / 60);
    if (next) { for (int i = std::max(cur + 1, 0); i < 1440; i++) if (m[i] && (i == 0 || !m[i - 1])) return day_ + i * 60; }
    else for (int i = std::min(cur - 1, 1439); i >= 0; i--) if (m[i] && (i == 0 || !m[i - 1])) return day_ + i * 60;
    return -1;
}

Sec PlaybackView::findEvent(bool next) const {
    auto m = mins(); if (m.size() != 1440) return -1;
    auto isStart = [&](int i) { if (!(m[i] & 2)) return false; for (int k = std::max(0, i - 3); k < i; k++) if (m[k] & 2) return false; return true; };
    int cur = static_cast<int>((pos() - day_) / 60);
    if (next) { for (int i = std::max(cur + 1, 0); i < 1440; i++) if (isStart(i)) return day_ + i * 60; }
    else { int c = cur - ((pos() - day_) % 60 < 20 ? 1 : 0); for (int i = std::min(c, 1439); i >= 0; i--) if (isStart(i)) return day_ + i * 60; }
    return -1;
}

void PlaybackView::openExportDialog() {
    Device* d = model().findDev(dev_); if (!d) return;
    ExportDialog dlg(*d, ch_, day_, std::max(day_, pos() - 5), qs(model().infoOf(dev_)->name(ch_)), this);
    dlg.exec();
}

void PlaybackView::tick() {
    if (dev_.empty() && !model().cfg.devices.empty()) devicesChanged();
    Device* d = model().findDev(dev_);
    if (!d) { video_->setCenterText(tq("No recorders. Use Recorders > Add recorder.")); return; }
    if (!map_) reopen(day_ ? day_ : dayStart(model().devNow(dev_)), 0);
    { std::string sg = d->host + ":" + std::to_string(d->port) + "/" + d->user + "/" + d->password;
      if (devSig_.empty()) devSig_ = sg; else if (sg != devSig_) { devSig_ = sg; reopen(day_, pos()); return; } }
    auto inf = model().infoOf(dev_);
    int sig = inf->channels.load() * 1000 + static_cast<int>(inf->link.load());
    if (sig != chSig_) {
        chSig_ = sig; chCombo_->clear();
        for (int c = 0; c < inf->channels; c++) chCombo_->addItem(qs(inf->name(c)));
        chCombo_->setCurrentIndex(std::min(ch_, std::max(0, inf->channels.load() - 1)));
    }
    clock_->setText(tq("Recorder clock") + ": " + qs(fmtDateTime(model().devNow(dev_))));
    if (map_ && map_->done && !mapApplied_) { line_->setMinutes(map_->minutes); mapApplied_ = true; }
    startIfReady();
    video_->poll();
    QString status;
    if (map_ && !map_->done) status = tq("Loading...");
    else if (map_ && !map_->error.empty()) status = qs(map_->error);
    else if (mins().empty()) status = tq("No recordings on this day");
    else if (worker_) {
        if (worker_->link == Link::Error) status = tq("Offline") + ": " + qs(worker_->error.get());
        else if (worker_->seeking() || worker_->link == Link::Connecting) status = tq("Seeking...");
        else if (worker_->ended) status = tq("End of recording");
    }
    video_->setCenterText(status);
    Sec p = pos();
    video_->setTitle(qs(d->name) + " / " + qs(inf->name(ch_)) + "  " + qs(fmtDateTime(p)));
    time_->setText(qs(fmtTime(p)));
    line_->setPosition(p);
    bool have = worker_ != nullptr, paused = have && worker_->paused();
    back_->setText(QString("-%1 s").arg(model().cfg.st.jumpSec)); fwd_->setText(QString("+%1 s").arg(model().cfg.st.jumpSec));
    play_->setText(paused ? tq("Play") : tq("Pause"));
    play_->setIcon(style()->standardIcon(paused ? QStyle::SP_MediaPlay : QStyle::SP_MediaPause));
    for (QToolButton* b : {play_, back_, fwd_}) b->setEnabled(have);
    prevRec_->setEnabled(findRec(false) >= 0); nextRec_->setEnabled(findRec(true) >= 0);
    prevEv_->setEnabled(findEvent(false) >= 0); nextEv_->setEnabled(findEvent(true) >= 0);
    zin_->setEnabled(line_->zoomIndex() < 3); zout_->setEnabled(line_->zoomIndex() > 0);
    snap_->setEnabled(video_->hasPicture()); exp_->setEnabled(map_ != nullptr);
    date_->setMaximumDate(QDate::currentDate().addDays(1));
}
