#include "widgets.hpp"
#include <QApplication>
#include <QContextMenuEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QTime>
#include <QToolTip>
#include <QDir>
#include <QDateTime>
#include <QRegularExpression>
#include <filesystem>
#include <cmath>

constexpr int TimelineWidget::kZoom[4];

// ------------------------------------------------------------------ VideoSurface
VideoSurface::VideoSurface(QWidget* parent) : QWidget(parent) {
    setMinimumSize(80, 45);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAutoFillBackground(false);
}

bool VideoSurface::poll() {
    if (!box_) return false;
    uint64_t s; auto p = box_->get(s);
    if (!p || s == serial_) return false;
    serial_ = s; cur_ = p;
    img_ = QImage(p->px.data(), p->w, p->h, p->w * 4, QImage::Format_RGBA8888);
    update();
    return true;
}

static void overlayLabel(QPainter& p, const QPoint& at, const QString& t, const QColor& c = Qt::white, bool rightBottom = false, const QRect& bounds = QRect()) {
    QFontMetrics fm(p.font());
    QRect r = fm.boundingRect(t).adjusted(-6, -2, 6, 2);
    r.moveTo(rightBottom ? QPoint(bounds.right() - r.width() - 6, bounds.bottom() - r.height() - 6) : at);
    p.setPen(Qt::NoPen); p.setBrush(QColor(0, 0, 0, 150)); p.drawRoundedRect(r, 4, 4);
    p.setPen(c); p.drawText(r, Qt::AlignCenter, t);
}

void VideoSurface::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(10, 11, 13));
    if (!img_.isNull()) {
        QSize src = aspect_ > 0 ? QSize(static_cast<int>(img_.height() * aspect_ + 0.5), img_.height()) : img_.size();
        QSize s = src.scaled(size(), Qt::KeepAspectRatio);
        QRect r(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s);
        p.setRenderHint(QPainter::SmoothPixmapTransform, !fast_);
        p.drawImage(r, img_);
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    if (!title_.isEmpty()) overlayLabel(p, QPoint(6, 6), title_);
    if (!center_.isEmpty()) {
        QFontMetrics fm(p.font()); QRect r = fm.boundingRect(center_).adjusted(-10, -4, 10, 4);
        r.moveCenter(rect().center());
        p.setPen(Qt::NoPen); p.setBrush(QColor(0, 0, 0, 170)); p.drawRoundedRect(r, 6, 6);
        p.setPen(QColor(255, 210, 130)); p.drawText(r, Qt::AlignCenter, center_);
    }
    if (!info_.isEmpty()) overlayLabel(p, QPoint(), info_, QColor(190, 215, 255), true, rect());
    if (alarm_) {
        bool on = (QTime::currentTime().msec() / 330 + QTime::currentTime().second()) % 2 == 0;
        p.setBrush(Qt::NoBrush); p.setPen(QPen(on ? QColor(255, 50, 50) : QColor(130, 25, 25), 4));
        p.drawRect(rect().adjusted(2, 2, -2, -2));
    } else {
        p.setBrush(Qt::NoBrush); p.setPen(QColor(48, 52, 60)); p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
}

// ------------------------------------------------------------------ VideoTile
VideoTile::VideoTile(QWidget* parent) : VideoSurface(parent) { setAcceptDrops(true); setMouseTracking(true); setFocusPolicy(Qt::StrongFocus); setFast(true); }

void VideoTile::setCamera(const CamRef& cam, bool mainStream, int slot, bool connect) {
    slot_ = slot;
    if (!connect) {
        if (has_ && cam_ == cam && waiting_) return;
        clearCamera(); cam_ = cam; main_ = mainStream; has_ = true; waiting_ = true; return;
    }
    Device* d = model().findDev(cam.dev);
    bool sameDev = d && d->host == dev_.host && d->port == dev_.port && d->user == dev_.user && d->password == dev_.password;
    if (has_ && cam_ == cam && main_ == mainStream && worker_ && !waiting_ && sameDev) return;      // an edited address or password recreates the stream
    clearCamera();
    if (!d) return;
    cam_ = cam; dev_ = *d; main_ = mainStream; has_ = true;
    worker_ = std::make_unique<LiveWorker>(*d, cam.ch, mainStream);
    worker_->paused = paused_;
    setSource(&worker_->frames);
}

void VideoTile::clearCamera() {
    setSource(nullptr); reapAsync(worker_); has_ = false; waiting_ = false; clearPicture();
    setTitle(QString()); setCenterText(QString()); setInfo(QString()); setAlarm(false);
}

void VideoTile::tick(bool alarm) {
    if (!has_) {
        setTitle(QString()); setCenterText(tq("Drop a camera here")); setInfo(QString()); setAlarm(false);
        return;
    }
    if (waiting_) { setTitle(model().camName(cam_.dev, cam_.ch)); setCenterText(tq("Not connected")); setInfo(QString()); setAlarm(alarm); return; }
    poll();
    setAspect(!main_ && model().cfg.stretchSub ? 16.0 / 9.0 : 0);
    if (titleTick_++ % 15 == 0) setTitle(model().camName(cam_.dev, cam_.ch));
    Link l = worker_ ? worker_->link.load() : Link::Idle;
    QString c;
    if (l == Link::Connecting && worker_->error.get().empty()) c = tq("Connecting...");
    else if (l != Link::Live && worker_) c = tq("Offline") + ": " + qs(worker_->error.get());
    setCenterText(c);
    if (l == Link::Live && (underMouse() || main_))
        setInfo(QString("%1x%2 %3 %4 fps").arg(worker_->width.load()).arg(worker_->height.load()).arg(worker_->hevc ? "H.265" : "H.264").arg(worker_->fps.load()));
    else setInfo(QString());
    setAlarm(alarm);
    if (alarm) update();                 // keep the border blinking
}

void VideoTile::mouseDoubleClickEvent(QMouseEvent*) { if (has_) emit maximizeToggled(slot_); }
void VideoTile::mousePressEvent(QMouseEvent* e) { if (e->button() == Qt::LeftButton) pressPos_ = e->pos(); }
void VideoTile::mouseMoveEvent(QMouseEvent* e) {
    if (!has_ || !(e->buttons() & Qt::LeftButton) || (e->pos() - pressPos_).manhattanLength() < QApplication::startDragDistance()) return;
    auto* m = new QMimeData; m->setData("application/x-xmeye-slot", QByteArray::number(slot_));
    QDrag d(this); d.setMimeData(m); d.exec(Qt::MoveAction);
}
void VideoTile::keyPressEvent(QKeyEvent* e) {
    if (!has_) { VideoSurface::keyPressEvent(e); return; }
    switch (e->key()) {
    case Qt::Key_Return: case Qt::Key_Enter: emit maximizeToggled(slot_); break;
    case Qt::Key_P: emit playbackRequested(qs(cam_.dev), cam_.ch); break;
    case Qt::Key_Delete: emit removeRequested(slot_); break;
    default: VideoSurface::keyPressEvent(e);
    }
}

void VideoTile::contextMenuEvent(QContextMenuEvent* e) {
    if (!has_) return;
    QMenu m(this);
    m.addAction(tq("Maximize / restore"), this, [this] { emit maximizeToggled(slot_); });
    QAction* snap = m.addAction(tq("Snapshot")); snap->setEnabled(hasPicture());
    m.addAction(tq("Open playback"), this, [this] { emit playbackRequested(qs(cam_.dev), cam_.ch); });
    m.addSeparator();
    m.addAction(tq("Remove from view"), this, [this] { emit removeRequested(slot_); });
    QAction* a = m.exec(e->globalPos());
    if (a == snap) {
        Device* dv = model().findDev(cam_.dev);
        QString f = saveSnapshot(snapshot(), dv ? qs(dv->name) : QString(), qs(model().infoOf(cam_.dev)->name(cam_.ch)), cam_.ch + 1, localNowSec(), this);
        emit message(f.isEmpty() ? tq("Snapshot failed") : tq("Saved") + ": " + f);
    }
}
void VideoTile::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasFormat("application/x-xmeye-slot") || e->mimeData()->hasFormat("application/x-xmeye-cam")) e->acceptProposedAction();
}
void VideoTile::dropEvent(QDropEvent* e) {
    if (e->mimeData()->hasFormat("application/x-xmeye-slot")) emit dropped(slot_, "slot", QString::fromUtf8(e->mimeData()->data("application/x-xmeye-slot")));
    else if (e->mimeData()->hasFormat("application/x-xmeye-cam")) emit dropped(slot_, "cam", QString::fromUtf8(e->mimeData()->data("application/x-xmeye-cam")));
    e->acceptProposedAction();
}

// ------------------------------------------------------------------ TimelineWidget
TimelineWidget::TimelineWidget(QWidget* parent) : QWidget(parent) { setMouseTracking(true); setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); setFocusPolicy(Qt::NoFocus); }

QRectF TimelineWidget::barRect(bool zoomBar) const { return QRectF(10, zoomBar ? 62 : 12, std::max(10, width() - 20), 16); }

Sec TimelineWidget::timeAt(double x, bool zoomBar) const {
    QRectF r = barRect(zoomBar);
    double f = std::max(0.0, std::min(1.0, (x - r.left()) / r.width()));
    Sec t = zoomBar ? zoomStart_ + static_cast<Sec>(std::llround(f * kZoom[zoom_] * 60)) : day_ + static_cast<Sec>(std::llround(f * 86400));
    return std::min(t, day_ + 86399);        // the right edge must not jump to the next day
}

void TimelineWidget::setPosition(Sec p) {
    pos_ = p;
    if (zoom_ && !scrubbing_) {
        Sec span = kZoom[zoom_] * 60;
        if (p < zoomStart_ || p >= zoomStart_ + span) zoomStart_ = std::max(day_, std::min(p - span / 2, day_ + 86400 - span));
    }
    update();
}

void TimelineWidget::setZoomIndex(int i, Sec center) {
    zoom_ = std::max(0, std::min(3, i));
    if (zoom_) { Sec span = kZoom[zoom_] * 60; zoomStart_ = std::max(day_, std::min(center - span / 2, day_ + 86400 - span)); }
    setFixedHeight(zoom_ ? 108 : 58);
    emit zoomChanged(zoom_); update();
}

void TimelineWidget::drawBar(QPainter& p, const QRectF& r, Sec t0, Sec span, int tickMin, bool dayBar) {
    auto X = [&](double s) { return r.left() + (s - static_cast<double>(t0)) / static_cast<double>(span) * r.width(); };
    p.setPen(Qt::NoPen); p.setBrush(palette().color(QPalette::Mid)); p.drawRoundedRect(r, 4, 4);
    if (minutes_.size() == 1440) {
        int i0 = static_cast<int>(std::max<Sec>(0, (t0 - day_) / 60)), i1 = static_cast<int>(std::min<Sec>(1440, (t0 + span - day_ + 59) / 60));
        for (int pass = 0; pass < 2; pass++) {
            int i = i0;
            while (i < i1) {
                auto on = [&](int k) { return pass == 0 ? minutes_[k] != 0 : (minutes_[k] & 2) != 0; };
                if (!on(i)) { i++; continue; }
                int e = i; while (e < i1 && on(e)) e++;
                double x0 = X(static_cast<double>(day_) + i * 60.0), x1 = std::max(X(static_cast<double>(day_) + e * 60.0), x0 + 2);
                p.setBrush(pass == 0 ? QColor(91, 157, 255) : QColor(255, 152, 0));
                p.drawRect(QRectF(x0, pass == 0 ? r.top() : r.top() - 3, x1 - x0, pass == 0 ? r.height() : r.height() + 6));
                i = e;
            }
        }
    }
    QFontMetrics fm(p.font());
    p.setPen(palette().color(QPalette::WindowText));
    for (Sec t = (t0 + tickMin * 60 - 1) / (tickMin * 60) * (tickMin * 60); t <= t0 + span; t += tickMin * 60) {
        double x = X(static_cast<double>(t));
        p.drawLine(QPointF(x, r.bottom() + 1), QPointF(x, r.bottom() + 5));
        Civil c = fromSec(t);
        QString l = dayBar ? QString("%1").arg(c.h, 2, 10, QChar('0')) : QString("%1:%2").arg(c.h, 2, 10, QChar('0')).arg(c.mi, 2, 10, QChar('0'));
        double w = fm.horizontalAdvance(l);
        p.drawText(QPointF(std::min(std::max(x - w / 2, r.left()), r.right() - w), r.bottom() + 6 + fm.ascent()), l);
    }
    auto mark = [&](Sec t, const QColor& c, int wpx) {
        if (t < t0 || t > t0 + span) return;
        double x = X(static_cast<double>(t)); p.setPen(QPen(c, wpx)); p.drawLine(QPointF(x, r.top() - 5), QPointF(x, r.bottom() + 5));
    };
    if (dayBar && zoom_) {
        p.setBrush(Qt::NoBrush); p.setPen(QPen(palette().color(QPalette::WindowText), 1.5));
        p.drawRect(QRectF(X(static_cast<double>(zoomStart_)), r.top() - 5, std::max(4.0, r.width() * kZoom[zoom_] * 60 / 86400.0), r.height() + 10));
    }
    mark(pos_, palette().color(QPalette::WindowText), 3);
    if (scrubbing_ && (dayBar != scrubZoomBar_ || true)) mark(scrub_, QColor(255, 213, 79), 3);
    if (hover_ >= 0 && !scrubbing_) { QColor hc = palette().color(QPalette::WindowText); hc.setAlpha(110); mark(hover_, hc, 1); }
}

void TimelineWidget::paintEvent(QPaintEvent*) {
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing, true);
    drawBar(p, barRect(false), day_, 86400, 180, true);
    if (zoom_) {
        int span = kZoom[zoom_] * 60;
        drawBar(p, barRect(true), zoomStart_, span, kZoom[zoom_] >= 60 ? 10 : (kZoom[zoom_] >= 15 ? 5 : 1), false);
    }
}

void TimelineWidget::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    scrubZoomBar_ = zoom_ && e->position().y() > 50;
    scrub_ = timeAt(e->position().x(), scrubZoomBar_); scrubbing_ = true; update();
}
void TimelineWidget::mouseMoveEvent(QMouseEvent* e) {
    if (scrubbing_) { scrub_ = timeAt(e->position().x(), scrubZoomBar_); QToolTip::showText(e->globalPosition().toPoint(), QString::fromStdString(fmtTime(scrub_)), this); }
    else { bool zb = zoom_ && e->position().y() > 50; hover_ = timeAt(e->position().x(), zb); QToolTip::showText(e->globalPosition().toPoint(), QString::fromStdString(fmtTime(hover_)), this); }
    update();
}
void TimelineWidget::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !scrubbing_) return;
    scrubbing_ = false; update(); emit seekRequested(scrub_);
}
void TimelineWidget::wheelEvent(QWheelEvent* e) {
    int dy = e->angleDelta().y(); if (!dy || scrubbing_) return;
    bool zb = zoom_ && e->position().y() > 50;
    Sec around = timeAt(e->position().x(), zb);
    int ni = std::max(0, std::min(3, zoom_ + (dy > 0 ? 1 : -1)));
    if (ni != zoom_) setZoomIndex(ni, around);
    e->accept();
}
