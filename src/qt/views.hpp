// The two main tabs: the live camera grid and the playback view.
#pragma once
#include "widgets.hpp"
#include <QComboBox>
#include <QDateEdit>
#include <QLabel>
#include <QToolButton>
#include <chrono>
#include <map>

class QGridLayout;
class QButtonGroup;
class QCheckBox;
class QSpinBox;

class LiveView : public QWidget {
    Q_OBJECT
public:
    explicit LiveView(QWidget* parent = nullptr);
    void tick();                                       // every ~33 ms
    void camerasChanged() { dirty_ = true; }
    void showCamera(const CamRef& c);                   // switch to its page
    void flash(const std::string& dev, int ch);         // alarm: blink the tile
    void setGrid(int n);
    void setActive(bool on);
    void shutdown();                                    // release every stream (application exit)                            // hidden live view: decoding is suspended
signals:
    void playbackRequested(const QString& dev, int ch);
    void message(const QString& text);
protected:
    void showEvent(QShowEvent*) override { setActive(true); }
    void hideEvent(QHideEvent*) override { setActive(false); }
private:
    bool active_ = true;
    void relayout();
    void reconcile();
    void onDropped(int slot, const QString& kind, const QString& data);
    int perPage() const { return model().cfg.grid * model().cfg.grid; }
    int pages() const { return std::max(1, (static_cast<int>(model().cfg.cams.size()) + perPage() - 1) / perPage()); }
    std::vector<VideoTile*> tiles_;
    QWidget* gridHost_; QGridLayout* grid_;
    QButtonGroup* gridGroup_; QCheckBox* tour_; QLabel* pageLabel_; QToolButton *prev_, *next_, *restore_;
    int page_ = 0, maxSlot_ = -1;
    bool connected_ = true; QToolButton* connect_;
    bool mainWanted() const;
    bool dirty_ = true;
    std::chrono::steady_clock::time_point tourAt_ = std::chrono::steady_clock::now();
    std::map<std::string, std::chrono::steady_clock::time_point> flashAt_;
};

class PlaybackView : public QWidget {
    Q_OBJECT
public:
    explicit PlaybackView(QWidget* parent = nullptr);
    void open(const std::string& dev, int ch, Sec at);  // at = 0: near the newest recording of that day
    void tick();
    void devicesChanged();
    void setZoom(int idx);
    void shutdown();
    void openExportDialog();
signals:
    void message(const QString& text);
private:
    void reopen(Sec day, Sec at);
    void goTo(Sec t);
    void startIfReady();
    Sec pos() const;
    std::string dev_, devSig_; int ch_ = 0; Sec day_ = 0, pending_ = 0; bool pendingSet_ = false, mapApplied_ = false;
    std::shared_ptr<DayMap> map_;
    std::unique_ptr<PlaybackWorker> worker_;
    int speedIdx_ = 1; int chSig_ = -1;
    VideoSurface* video_; TimelineWidget* line_;
    QComboBox *recCombo_, *chCombo_, *speed_; QDateEdit* date_; QLabel *clock_, *time_;
    QToolButton *prevRec_, *back_, *play_, *fwd_, *nextRec_, *prevEv_, *nextEv_, *recent_, *zin_, *zout_, *snap_, *exp_;
    bool blockSignals_ = false;
    std::vector<uint8_t> mins() const { return map_ && map_->done ? map_->minutes : std::vector<uint8_t>(); }
    Sec findRec(bool next) const; Sec findEvent(bool next) const;
};
