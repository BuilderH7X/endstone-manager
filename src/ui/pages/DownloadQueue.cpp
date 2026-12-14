#include "ui/pages/DownloadQueue.hpp"
#include "content/PackageArchive.hpp"
#include "monitoring/ResourceSample.hpp"
#include "services/Diagnostics.hpp"

#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryFile>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>
#include <utility>

namespace {
constexpr qint64 packageLimit = 256LL * 1024 * 1024;
constexpr int queueLimit = 24, historyLimit = 50;

bool packageUrl(const QUrl &url)
{
    return url.isValid() && url.scheme() == "https" && !url.host().isEmpty() && url.userInfo().isEmpty() && !url.hasFragment();
}

class DownloadQueue final : public QDialog {
public:
    explicit DownloadQueue(QWidget *parent) : QDialog(parent)
    {
        setObjectName("contentDownloadQueue");
        setWindowTitle(tr("Content downloads"));
        resize(700, 480);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout;
        address_ = new QLineEdit;
        address_->setMaxLength(4096);
        address_->setObjectName("queuedDownloadUrl");
        checksum_ = new QLineEdit;
        checksum_->setObjectName("queuedDownloadChecksum");
        checksum_->setMaxLength(64);
        form->addRow(tr("Public HTTPS package URL"), address_);
        form->addRow(tr("Expected SHA-256 (optional)"), checksum_);
        layout->addLayout(form);
        auto *actions = new QHBoxLayout;
        auto *add = new QPushButton(tr("Choose destination and queue…"));
        add->setObjectName("enqueueContentDownload");
        cancel_ = new QPushButton(tr("Cancel selected download"));
        retry_ = new QPushButton(tr("Retry selected download"));
        actions->addWidget(add);
        actions->addWidget(cancel_);
        actions->addWidget(retry_);
        layout->addLayout(actions);
        tasks_ = new QListWidget;
        tasks_->setAccessibleName(tr("Current download queue"));
        layout->addWidget(tasks_, 2);
        status_ = new QLabel;
        status_->setWordWrap(true);
        status_->setTextFormat(Qt::PlainText);
        layout->addWidget(status_);
        progress_ = new QProgressBar;
        progress_->hide();
        layout->addWidget(progress_);
        auto *saved = new QListWidget;
        saved->setAccessibleName(tr("Previous download results"));
        history_ = QSettings().value("downloads/history").toStringList().mid(0, historyLimit);
        if (!history_.isEmpty()) saved->addItems(history_);
        layout->addWidget(new QLabel(tr("Recent results")));
        layout->addWidget(saved, 1);
        historyView_ = saved;
        connect(add, &QPushButton::clicked, this, [this] { enqueue(); });
        connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
        connect(retry_, &QPushButton::clicked, this, [this] { retry(); });
        connect(tasks_, &QListWidget::currentRowChanged, this, [this] { buttons(); });
        clock_.setInterval(250);
        connect(&clock_, &QTimer::timeout, this, [this] { progress(); });
        buttons();
    }

    ~DownloadQueue() override
    {
        if (reply_) disconnect(reply_, nullptr, this, nullptr);
    }

private:
    enum class State { Queued, Running, Complete, Failed, Cancelled };
    struct Task {
        QUrl address;
        QString target;
        QByteArray expected;
        State state = State::Queued;
    };

    void enqueue()
    {
        const QUrl url(address_->text().trimmed(), QUrl::StrictMode);
        const auto checksum = checksum_->text().trimmed().toLower();
        static const QRegularExpression digest(QStringLiteral("^[0-9a-f]{64}$"));
        if (!packageUrl(url) || (!checksum.isEmpty() && !digest.match(checksum).hasMatch())) {
            status_->setText(tr("Enter a public HTTPS URL and an optional full SHA-256 from the provider."));
            return;
        }
        if (entries_.size() >= queueLimit) {
            const auto finished = std::find_if(entries_.cbegin(), entries_.cend(), [](const Task &task) {
                return task.state != State::Queued && task.state != State::Running;
            });
            if (finished == entries_.cend()) {
                status_->setText(tr("The download queue is full."));
                return;
            }
            const auto index = finished - entries_.cbegin();
            entries_.removeAt(index);
            delete tasks_->takeItem(index);
            if (current_ > index) --current_;
        }
        const auto selected = QFileDialog::getSaveFileName(this, tr("Save downloaded content"), {},
            tr("All files (*)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (selected.isEmpty()) return;
        const QFileInfo file(selected);
        const auto parent = file.dir().canonicalPath();
        if (parent.isEmpty() || !content::safeRelativePath(file.fileName()) || file.exists() || file.isSymLink()) {
            status_->setText(tr("Choose an unused filename in an existing local folder."));
            return;
        }
        const auto target = QDir(parent).filePath(file.fileName());
        for (const auto &entry : std::as_const(entries_)) {
            if ((entry.state == State::Queued || entry.state == State::Running)
                && entry.target.compare(target, Qt::CaseInsensitive) == 0) {
                status_->setText(tr("That destination is already queued."));
                return;
            }
        }
        entries_.append(Task{url, target, checksum.toLatin1()});
        tasks_->addItem(tr("%1 · Queued").arg(file.fileName()));
        tasks_->setCurrentRow(tasks_->count() - 1);
        address_->clear();
        checksum_->clear();
        start();
    }

    void buttons()
    {
        const auto row = tasks_->currentRow();
        const auto state = row >= 0 && row < entries_.size() ? entries_.at(row).state : State::Complete;
        cancel_->setEnabled(state == State::Queued || state == State::Running);
        retry_->setEnabled(state == State::Failed || state == State::Cancelled);
    }

    void retry()
    {
        const auto row = tasks_->currentRow();
        if (row < 0 || !retry_->isEnabled()) return;
        auto &task = entries_[row];
        for (const auto &other : std::as_const(entries_)) {
            if ((other.state == State::Queued || other.state == State::Running)
                && other.target.compare(task.target, Qt::CaseInsensitive) == 0) {
                status_->setText(tr("A download already uses this destination."));
                return;
            }
        }
        task.state = State::Queued;
        setTask(row, tr("Queued"));
        start();
    }

    void cancel()
    {
        const auto row = tasks_->currentRow();
        if (row < 0 || !cancel_->isEnabled()) return;
        if (row == current_ && reply_) {
            entries_[row].state = State::Cancelled;
            reply_->abort();
        } else {
            entries_[row].state = State::Cancelled;
            setTask(row, tr("Cancelled"));
            saveResult(row, tr("Cancelled"));
        }
    }

    void start()
    {
        if (current_ >= 0) return;
        for (int row = 0; row < entries_.size(); ++row) {
            const auto &entry = entries_.at(row);
            if (entry.state != State::Queued) continue;
            current_ = row;
            begin(entry);
            return;
        }
    }

    void begin(const Task &task)
    {
        auto *statusItem = tasks_->item(current_);
        statusItem->setToolTip({});
        file_.reset();
        error_.clear();
        total_ = -1;
        transferred_ = 0;
        hash_.reset();
        const QFileInfo destination(task.target);
        if (destination.exists() || destination.isSymLink()) {
            finish(tr("The destination is already in use."));
            return;
        }
        file_ = std::make_unique<QTemporaryFile>(destination.dir().filePath(".endstone-download-XXXXXX.part"));
        if (!file_->open()) {
            finish(tr("Could not create a temporary download beside the destination."));
            return;
        }
        entries_[current_].state = State::Running;
        setTask(current_, tr("Downloading"));
        QNetworkRequest request(task.address);
        request.setHeader(QNetworkRequest::UserAgentHeader, "EndstoneManager");
        request.setRawHeader("Accept-Encoding", "identity");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
        request.setMaximumRedirectsAllowed(5);
        request.setTransferTimeout(20000);
        reply_ = network_.get(request);
        reply_->setReadBufferSize(256 * 1024);
        connect(reply_, &QNetworkReply::redirected, this, [this](const QUrl &url) {
            if (packageUrl(url)) emit reply_->redirectAllowed();
            else { error_ = tr("The download redirected outside public HTTPS."); reply_->abort(); }
        });
        connect(reply_, &QNetworkReply::downloadProgress, this, [this](qint64, qint64 total) { total_ = total; });
        connect(reply_, &QNetworkReply::readyRead, this, [this] {
            receive();
            if (!error_.isEmpty()) reply_->abort();
        });
        connect(reply_, &QNetworkReply::finished, this, [this] { complete(); });
        elapsed_.start();
        clock_.start();
        progress();
    }

    void receive()
    {
        while (reply_ && reply_->bytesAvailable()) {
            const auto bytes = reply_->read(65536);
            if (bytes.isEmpty()) return;
            if (transferred_ + bytes.size() > packageLimit || file_->write(bytes) != bytes.size()) {
                error_ = tr("The download exceeded 256 MiB or could not be written.");
                return;
            }
            transferred_ += bytes.size();
            hash_.addData(bytes);
        }
    }

    void complete()
    {
        clock_.stop();
        auto *finished = reply_;
        if (error_.isEmpty() && finished->error() == QNetworkReply::NoError) receive();
        reply_ = nullptr;
        finished->deleteLater();
        const auto task = entries_.at(current_);
        if (task.state == State::Cancelled) {
            finish({});
            return;
        }
        if (error_.isEmpty() && (finished->error() != QNetworkReply::NoError
               || finished->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200 || transferred_ == 0))
            error_ = tr("The provider didn’t return a complete package.");
        if (error_.isEmpty() && !task.expected.isEmpty() && hash_.result().toHex() != task.expected)
            error_ = tr("The download did not match the expected SHA-256.");
        if (error_.isEmpty() && !file_->flush())
            error_ = tr("Could not flush the temporary download.");
        if (error_.isEmpty()) {
            file_->close();
            if (!file_->rename(task.target))
                error_ = tr("Could not move the download to the requested unused filename.");
            else
                file_->setAutoRemove(false);
        }
        finish(error_);
    }

    void progress()
    {
        if (current_ < 0 || !reply_) return;
        if (elapsed_.elapsed() > 15 * 60 * 1000) {
            error_ = tr("The download exceeded its 15-minute time limit.");
            reply_->abort();
            return;
        }
        const auto seconds = elapsed_.elapsed() / 1000.0;
        const auto rate = seconds > 0 ? qint64(transferred_ / seconds) : 0;
        QString text = tr("%1 transferred").arg(formatBytes(quint64(transferred_)));
        if (total_ > 0) text += tr(" of %1").arg(formatBytes(quint64(total_)));
        if (rate > 0) {
            text += tr(" · %1").arg(formatRate(double(rate)));
            if (total_ >= transferred_) text += tr(" · about %1 s left").arg((total_ - transferred_ + rate - 1) / rate);
        }
        progress_->setVisible(true);
        progress_->setRange(0, total_ > 0 ? 100 : 0);
        if (total_ > 0) progress_->setValue(qMin<qint64>(100, 100 * transferred_ / total_));
        status_->setText(text);
    }

    void finish(const QString &error)
    {
        auto &entry = entries_[current_];
        const bool cancelled = entry.state == State::Cancelled;
        entry.state = cancelled ? State::Cancelled : error.isEmpty() ? State::Complete : State::Failed;
        const auto result = cancelled ? tr("Cancelled") : !error.isEmpty() ? tr("Failed")
            : entry.expected.isEmpty() ? tr("Saved · SHA-256 unverified") : tr("Saved · SHA-256 verified");
        if (!error.isEmpty()) {
            Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Downloads, "DL-002",
                "A queued content download failed.");
            tasks_->item(current_)->setToolTip(error);
        }
        setTask(current_, result);
        saveResult(current_, result);
        file_.reset();
        progress_->hide();
        status_->setText(error.isEmpty() ? result : error);
        current_ = -1;
        QTimer::singleShot(0, this, [this] { start(); });
    }

    void setTask(int row, const QString &state)
    {
        tasks_->item(row)->setText(tr("%1 · %2").arg(QFileInfo(entries_.at(row).target).fileName(), state));
        buttons();
    }

    void saveResult(int row, const QString &state)
    {
        history_.prepend(tr("%1 · %2").arg(QFileInfo(entries_.at(row).target).fileName(), state));
        while (history_.size() > historyLimit) history_.removeLast();
        QSettings().setValue("downloads/history", history_);
        historyView_->clear();
        historyView_->addItems(history_);
    }

    QNetworkAccessManager network_;
    QTimer clock_;
    QElapsedTimer elapsed_;
    QList<Task> entries_;
    QStringList history_;
    QNetworkReply *reply_ = nullptr;
    std::unique_ptr<QTemporaryFile> file_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    qint64 transferred_ = 0, total_ = -1;
    int current_ = -1;
    QString error_;
    QLineEdit *address_, *checksum_;
    QLabel *status_;
    QProgressBar *progress_;
    QListWidget *tasks_, *historyView_;
    QPushButton *cancel_, *retry_;
};
}

void showDownloadQueue(QWidget *parent)
{
    auto *dialog = parent->findChild<QDialog *>("contentDownloadQueue", Qt::FindDirectChildrenOnly);
    if (!dialog) dialog = new DownloadQueue(parent);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

