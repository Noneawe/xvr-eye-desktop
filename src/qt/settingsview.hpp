// "Settings" tab: application preferences in sections (icon navigation like the Recorder tab). Every change is saved at once.
#pragma once
#include "model.hpp"
#include <QWidget>

class QListWidget; class QStackedWidget; class QTableWidget; class QLabel; class QTimer;

class SettingsView : public QWidget {
    Q_OBJECT
public:
    explicit SettingsView(QWidget* parent = nullptr);
    void devicesChanged();                      // refresh the recorder list
    void setPage(int i);
signals:
    void recordersEdited();                     // add / edit / remove done here
    void message(const QString& text);
private:
    QWidget* pageStartup(); QWidget* pageRecorders(); QWidget* pageExport(); QWidget* pageSnapshots();
    QWidget* pagePlayback(); QWidget* pageAlarms(); QWidget* pageAppearance(); QWidget* pageAbout();
    void fillRecorders();
    void testSelected();
    int selectedRecorder() const;
    QListWidget* nav_; QStackedWidget* stack_;
    QTableWidget* recTable_ = nullptr; QLabel* testOut_ = nullptr; QTimer* testTimer_ = nullptr;
    std::shared_ptr<struct ConnTest> run_;
};
