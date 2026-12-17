#include "dialogs.hpp"
#include "export.hpp"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QCloseEvent>
#include <QTimeEdit>
#include "workers.hpp"
#include <QTimer>
#include <QVBoxLayout>

RecorderDialog::RecorderDialog(const Device* ex, QWidget* parent) : QDialog(parent) {
    setWindowTitle(ex ? tq("Edit recorder") : tq("Add recorder")); setModal(true);
    if (ex) base_ = *ex;
    auto* form = new QFormLayout;
    name_ = new QLineEdit(qs(base_.name)); host_ = new QLineEdit(qs(base_.host)); host_->setPlaceholderText("192.168.1.10");
    port_ = new QSpinBox; port_->setRange(1, 65535); port_->setValue(base_.port);
    user_ = new QLineEdit(ex ? qs(base_.user) : "admin"); pass_ = new QLineEdit(qs(base_.password)); pass_->setEchoMode(QLineEdit::Password);
    form->addRow(tq("Name") + ":", name_); form->addRow(tq("Address") + ":", host_); form->addRow(tq("Port") + ":", port_);
    form->addRow(tq("User") + ":", user_); form->addRow(tq("Password") + ":", pass_);
    auto* hint = new QLabel(tq("Enter the address (IP or host name) of the recorder as in the official app. The default port is 34567; the user is usually admin.")); hint->setWordWrap(true); hint->setEnabled(false);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Save)->setText(tq("Save")); bb->button(QDialogButtonBox::Cancel)->setText(tq("Cancel"));
    bb->button(QDialogButtonBox::Save)->setDefault(true);
    test_ = new QPushButton(tq("Test connection")); result_ = new QLabel; result_->setWordWrap(true); result_->setTextFormat(Qt::RichText);
    auto* tr = new QHBoxLayout; tr->addWidget(test_); tr->addStretch(1);
    auto* l = new QVBoxLayout(this); l->addWidget(hint); l->addLayout(form); l->addLayout(tr); l->addWidget(result_); l->addWidget(bb);
    timer_ = new QTimer(this);
    connect(test_, &QPushButton::clicked, this, [this] {
        if (host_->text().trimmed().isEmpty()) { host_->setFocus(); return; }
        run_ = std::make_shared<ConnTest>(); testConnection(result(), run_); test_->setEnabled(false); result_->setText(tq("Testing...")); timer_->start(150); });
    connect(timer_, &QTimer::timeout, this, [this] { showTest(result_, run_, test_, timer_); });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, this, [this] { if (host_->text().trimmed().isEmpty()) { host_->setFocus(); return; } accept(); });
    auto okState = [this, bb] { bb->button(QDialogButtonBox::Save)->setEnabled(!host_->text().trimmed().isEmpty()); test_->setEnabled(!host_->text().trimmed().isEmpty() && !timer_->isActive()); };
    connect(host_, &QLineEdit::textChanged, this, okState); okState();
    if (!ex) host_->setFocus();
    setMinimumWidth(420);
}
void showTest(QLabel* out, const std::shared_ptr<ConnTest>& run, QPushButton* btn, QTimer* timer) {
    if (!run) return;
    QString html;
    for (auto& s : run->snapshot()) html += QString("<span style='color:%1'>%2</span> <b>%3</b>: %4<br>").arg(s.ok ? "#2fa35a" : "#e0453f", s.ok ? "&#10004;" : "&#10008;", tq(s.what.c_str()).toHtmlEscaped(), qs(s.detail).toHtmlEscaped());
    out->setText(html);
    if (run->done) { timer->stop(); if (btn) btn->setEnabled(true); }
}

Device RecorderDialog::result() const {
    Device d = base_; d.host = ss(host_->text().trimmed()); d.name = name_->text().trimmed().isEmpty() ? d.host : ss(name_->text().trimmed());
    d.port = port_->value(); d.user = ss(user_->text()); d.password = ss(pass_->text()); return d;
}

ExportDialog::ExportDialog(const Device& d, int ch, Sec day, Sec start, const QString& chName, QWidget* parent) : QDialog(parent), dev_(d), ch_(ch), day_(day) {
    setWindowTitle(tq("Export clip...")); setModal(true);
    Sec end = std::min(day + 86399, start + 60);
    auto mk = [&](Sec t) { auto* e = new QTimeEdit(QTime(0, 0).addSecs(static_cast<int>(t - day))); e->setDisplayFormat("HH:mm:ss"); return e; };
    from_ = mk(start); to_ = mk(end);
    audio_ = new QCheckBox(tq("Include audio")); audio_->setChecked(model().cfg.st.exportAudio);
    fast_ = new QCheckBox(tq("Fast transfer (faster than real time when the link allows)")); fast_->setChecked(model().cfg.st.exportFast);
    QMap<QString, QString> tk{{"recorder", qs(d.name)}, {"channel", chName}, {"ch", QString::number(ch + 1)}, {"date", qs(fmtDate(day))}, {"time", qs(fmtTime(start)).replace(':', '-')},
                              {"datetime", qs(fmtDate(day)).remove('-') + "_" + qs(fmtTime(start)).remove(':')}};
    path_ = new QLineEdit(exportFolder() + "/" + expandName(qs(model().cfg.st.exportName), tk) + ".mp4");
    browse_ = new QPushButton(tq("Browse..."));
    auto* pr = new QHBoxLayout; pr->addWidget(path_, 1); pr->addWidget(browse_);
    auto* form = new QFormLayout;
    form->addRow(tq("Recording") + ":", new QLabel(chName + ", " + qs(fmtDate(day))));
    form->addRow(tq("From (HH:MM:SS)"), from_); form->addRow(tq("To (HH:MM:SS)"), to_);
    form->addRow(audio_); form->addRow(fast_);
    form->addRow(tq("File") + ":", pr);
    auto* hint = new QLabel(tq("The video is copied without re-encoding; the cut starts at the keyframe before the start time.")); hint->setWordWrap(true); hint->setEnabled(false);
    status_ = new QLabel; status_->setWordWrap(true);
    bar_ = new QProgressBar; bar_->setRange(0, 1000); bar_->setVisible(false);
    go_ = new QPushButton(tq("Export")); go_->setDefault(true); cancel_ = new QPushButton(tq("Cancel")); cancel_->setVisible(false); close_ = new QPushButton(tq("Close"));
    auto* bt = new QHBoxLayout; bt->addStretch(1); bt->addWidget(go_); bt->addWidget(cancel_); bt->addWidget(close_);
    auto* l = new QVBoxLayout(this); l->addLayout(form); l->addWidget(hint); l->addWidget(bar_); l->addWidget(status_); l->addLayout(bt);
    setMinimumWidth(560);
    timer_ = new QTimer(this); connect(timer_, &QTimer::timeout, this, &ExportDialog::poll);
    connect(go_, &QPushButton::clicked, this, &ExportDialog::startExport);
    connect(cancel_, &QPushButton::clicked, this, [this] { if (job_) job_->cancel(); });
    connect(close_, &QPushButton::clicked, this, &QDialog::accept);
    connect(browse_, &QPushButton::clicked, this, &ExportDialog::browse);
}
ExportDialog::~ExportDialog() { if (job_) { job_->cancel(); std::unique_ptr<ExportJob> j = std::move(job_); reapAsync(j); } }

// While an export runs, Esc / the close button must not leave a dialog that blocks on its destruction: ask for an explicit cancel first.
void ExportDialog::reject() {
    if (job_ && job_->state == ExportJob::State::Running) { status_->setStyleSheet("color:#c98a00"); status_->setText(tq("Press Cancel to stop the export first.")); return; }
    QDialog::reject();
}
void ExportDialog::closeEvent(QCloseEvent* e) { if (job_ && job_->state == ExportJob::State::Running) { e->ignore(); reject(); } else QDialog::closeEvent(e); }

void ExportDialog::browse() {
    QString f = QFileDialog::getSaveFileName(this, tq("Export clip..."), path_->text(), "MP4 (*.mp4)");
    if (!f.isEmpty()) path_->setText(f.endsWith(".mp4", Qt::CaseInsensitive) ? f : f + ".mp4");
}

void ExportDialog::startExport() {
    int b = QTime(0, 0).secsTo(from_->time()), e = QTime(0, 0).secsTo(to_->time());
    QString err;
    if (e - b < 10) err = tq("The clip must be at least 10 seconds long");
    else if (e - b > 4 * 3600) err = tq("The clip can be at most 4 hours long");
    else if (path_->text().trimmed().isEmpty()) err = tq("File") + "?";
    status_->setStyleSheet(err.isEmpty() ? QString() : "color:#e0453f");
    if (!err.isEmpty()) { status_->setText(err); return; }
    QString target = resolveTarget(this, path_->text().trimmed(), model().cfg.st.exportExists);
    if (target.isEmpty()) return;                       // cancelled in the "file exists" question
    path_->setText(target);
    job_ = std::make_unique<ExportJob>(dev_, ch_, day_ + b, day_ + e, ss(target), audio_->isChecked(), fast_->isChecked() ? 4 : 0);
    for (QWidget* w : std::initializer_list<QWidget*>{from_, to_, audio_, fast_, path_, browse_, go_, close_}) w->setEnabled(false);
    cancel_->setVisible(true); bar_->setVisible(true); bar_->setValue(0); status_->setText(QString()); timer_->start(200);
}

void ExportDialog::poll() {
    if (!job_) return;
    auto st = job_->state.load();
    bar_->setValue(static_cast<int>(job_->progress * 1000));
    if (st == ExportJob::State::Running) return;
    timer_->stop(); cancel_->setVisible(false); bar_->setVisible(st == ExportJob::State::Done);
    for (QWidget* w : std::initializer_list<QWidget*>{from_, to_, audio_, fast_, path_, browse_, go_, close_}) w->setEnabled(true);
    if (st == ExportJob::State::Done) { status_->setStyleSheet("color:#2fa35a"); status_->setText(tq("Saved") + ": " + qs(job_->path()) + " (" + qs(job_->message.get()) + ")"); bar_->setValue(1000); }
    else if (st == ExportJob::State::Failed) { status_->setStyleSheet("color:#e0453f"); status_->setText(qs(job_->message.get())); }
    else { status_->setStyleSheet(QString()); status_->setText(tq("Cancelled")); }
}
