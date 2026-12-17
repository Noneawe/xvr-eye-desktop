// Modal dialogs: recorder editor and MP4 export.
#pragma once
#include "model.hpp"
#include <QDialog>
#include <memory>

class QLineEdit; class QSpinBox; class QCheckBox; class QLabel; class QProgressBar; class QPushButton; class QTimeEdit; class QTimer;

void showTest(QLabel* out, const std::shared_ptr<struct ConnTest>& run, QPushButton* btn, QTimer* timer);   // renders the steps of a connection test

class RecorderDialog : public QDialog {
    Q_OBJECT
public:
    explicit RecorderDialog(const Device* existing, QWidget* parent = nullptr);
    Device result() const;
private:
    QLineEdit *name_, *host_, *user_, *pass_; QSpinBox* port_; Device base_;
    QPushButton* test_; QLabel* result_; QTimer* timer_; std::shared_ptr<struct ConnTest> run_;
};

class ExportDialog : public QDialog {
    Q_OBJECT
public:
    ExportDialog(const Device& d, int ch, Sec day, Sec start, const QString& channelName, QWidget* parent = nullptr);
    ~ExportDialog() override;
    void reject() override;
protected:
    void closeEvent(QCloseEvent*) override;
private:
    void startExport();
    void poll();
    void browse();
    Device dev_; int ch_; Sec day_;
    QTimeEdit *from_, *to_; QCheckBox *audio_, *fast_; QLineEdit* path_; QLabel* status_; QProgressBar* bar_;
    QPushButton *go_, *cancel_, *close_, *browse_;
    std::unique_ptr<class ExportJob> job_; QTimer* timer_;
};
