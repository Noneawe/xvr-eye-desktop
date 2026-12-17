// "Recorder" tab: read-only status and settings of one recorder, split into pages (icon buttons on the left):
// Overview, Cameras, Recording, Storage, Network, Time and region, Accounts, Advanced (raw tree).
#pragma once
#include "model.hpp"
#include <QWidget>
#include <memory>

class QComboBox; class QLabel; class QLineEdit; class QTreeWidget; class QPushButton; class QListWidget; class QStackedWidget; class QVBoxLayout;

class RecorderView : public QWidget {
    Q_OBJECT
public:
    explicit RecorderView(QWidget* parent = nullptr);
    void select(const std::string& dev);       // shows that recorder and loads its data
    void devicesChanged();
    void tick();
    void setPage(int i);
signals:
    void message(const QString& text);
    void addRecorderRequested();
private:
    void reload();
    void render();
    void applyFilter();
    void saveJson();
    // page builders: each fills a fresh widget from the loaded sections
    QWidget* pageOverview(); QWidget* pageCameras(); QWidget* pageRecording(); QWidget* pageStorage();
    QWidget* pageNetwork(); QWidget* pageTime(); QWidget* pageAccounts(); QWidget* pageAdvanced();
    json sec(const std::string& name) const;     // masked copy of a loaded section, null when missing
    std::string dev_; std::shared_ptr<RecorderDetails> det_; size_t shown_ = 0; bool finished_ = false;
    std::vector<std::pair<std::string, json>> data_;
    QComboBox* combo_; QLabel* state_; QPushButton *refresh_, *save_;
    QListWidget* nav_; QStackedWidget* stack_; QLineEdit* filter_ = nullptr; QTreeWidget* tree_ = nullptr;
    int page_ = 0;
};
