// Custom widgets: video surface / live tile, and the two-level timeline.
#pragma once
#include "model.hpp"
#include <QImage>
#include <QWidget>
#include <memory>

// Paints the latest picture of a FrameBox fitted into the widget, with text overlays.
class VideoSurface : public QWidget {
    Q_OBJECT
public:
    explicit VideoSurface(QWidget* parent = nullptr);
    void setSource(const FrameBox* box) { box_ = box; }
    void setFast(bool f) { fast_ = f; }                     // cheaper scaling for small tiles
    bool poll();                                    // true when a new picture arrived
    void clearPicture() { img_ = QImage(); cur_.reset(); serial_ = 0; update(); }
    void setAspect(double a) { if (a != aspect_) { aspect_ = a; update(); } }   // 0 = keep the picture's own ratio
    void setTitle(const QString& t) { if (t != title_) { title_ = t; update(); } }
    void setCenterText(const QString& t) { if (t != center_) { center_ = t; update(); } }
    void setInfo(const QString& t) { if (t != info_) { info_ = t; update(); } }
    void setAlarm(bool on) { if (on != alarm_) { alarm_ = on; update(); } }
    bool hasPicture() const { return !img_.isNull(); }
    QImage snapshot() const { return img_.copy(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    const FrameBox* box_ = nullptr;
    std::shared_ptr<RgbaImage> cur_;
    QImage img_;
    uint64_t serial_ = 0;
    QString title_, center_, info_;
    bool alarm_ = false;
    double aspect_ = 0; bool fast_ = false;
};

// One camera of the live grid: owns its LiveWorker.
class VideoTile : public VideoSurface {
    Q_OBJECT
public:
    explicit VideoTile(QWidget* parent = nullptr);
    void setCamera(const CamRef& cam, bool mainStream, int slot, bool connect = true);   // slot: index in the camera list; connect=false keeps the tile idle ("waiting")
    void clearCamera();
    void tick(bool alarm);                                        // called by the view's timer
    int slot() const { return slot_; }
    void setPaused(bool p) { paused_ = p; if (worker_) worker_->paused = p; }
    void setSlot(int s) { slot_ = s; }
    const CamRef& cam() const { return cam_; }
signals:
    void maximizeToggled(int slot);
    void playbackRequested(const QString& dev, int ch);
    void removeRequested(int slot);
    void message(const QString& text);
    void dropped(int slot, const QString& kind, const QString& data);   // kind: "slot" or "cam"
protected:
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
private:
    CamRef cam_; Device dev_; bool has_ = false, main_ = false, waiting_ = false; int slot_ = -1; int titleTick_ = 0; bool paused_ = false;
    std::unique_ptr<LiveWorker> worker_;
    QPoint pressPos_;
};

// Day bar (24 h) plus an optional magnified bar. Blue = recorded, orange = motion events.
class TimelineWidget : public QWidget {
    Q_OBJECT
public:
    explicit TimelineWidget(QWidget* parent = nullptr);
    static constexpr int kZoom[4] = {0, 60, 15, 5};              // minutes shown in the magnified bar (0 = off)
    void setDay(Sec day) { day_ = day; update(); }
    void setMinutes(const std::vector<uint8_t>& m) { minutes_ = m; update(); }
    void setPosition(Sec p);
    int zoomIndex() const { return zoom_; }
    void setZoomIndex(int i, Sec center);
    Sec zoomStart() const { return zoomStart_; }
    QSize sizeHint() const override { return QSize(600, 130); }
    QSize minimumSizeHint() const override { return QSize(240, 96); }
signals:
    void seekRequested(Sec when);
    void zoomChanged(int index);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void leaveEvent(QEvent*) override { hover_ = -1; update(); }
private:
    QRectF barRect(bool zoomBar) const;
    Sec timeAt(double x, bool zoomBar) const;
    void drawBar(class QPainter& p, const QRectF& r, Sec t0, Sec span, int tickMin, bool dayBar);
    Sec day_ = 0, pos_ = 0, scrub_ = 0, hover_ = -1, zoomStart_ = 0;
    int zoom_ = 0;
    bool scrubbing_ = false, scrubZoomBar_ = false;
    std::vector<uint8_t> minutes_;
};
