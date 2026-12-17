// Main window: recorder tree (left), Live / Playback tabs (centre), alarm list (right), status bar.
#pragma once
#include "views.hpp"
#include "recorderview.hpp"
#include "settingsview.hpp"
#include <QMainWindow>
#include <QStatusBar>
#include <QLabel>

class QTreeWidget; class QTreeWidgetItem; class QListWidget; class QTabWidget; class QTimer; class QDockWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    void addRecorder();
    MainWindow();
    void openPlayback(const std::string& dev, int ch, Sec at);
    LiveView* live() { return live_; }
    PlaybackView* playback() { return pb_; }
    RecorderView* recorder() { return rec_; }
    SettingsView* settings() { return set_; }
    QTabWidget* tabs() { return tabs_; }
    void showMessage(const QString& t) { statusBar()->showMessage(t, 5000); }
protected:
    void closeEvent(QCloseEvent*) override;
private:
    void tick();
    void rebuildTree();
    QLabel* emptyHint_ = nullptr;
    void editRecorder(const std::string& id);
    void removeRecorder(const std::string& id);
    void treeMenu(const QPoint& p);
    void pollAlarms();
    void retranslate();
    QTreeWidget* tree_; QListWidget* alarms_; QTabWidget* tabs_; LiveView* live_; PlaybackView* pb_; RecorderView* rec_; SettingsView* set_;
    QTimer* timer_; QLabel* statusInfo_;
    QString treeSig_; bool autoFill_ = true;
    struct AlarmRow { AlarmEvent e; };
    std::vector<AlarmEvent> alarmLog_;
};
