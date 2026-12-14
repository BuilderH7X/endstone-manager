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
#include <QPointer>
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
        pause_ = new QPushButton(tr("Pause"));
        pause_->setObjectName("pauseContentDownload");
        actions->addWidget(add);
        actions->addWidget(pause_);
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
        connect(pause_, &QPushButton::clicked, this, [this] { togglePause(); });
        connect(tasks_, &QListWidget::currentRowChanged, this, [this] { buttons(); });
        clock_.setInterval(250);
        connect(&clock_, &QTimer::timeout, this, [this] { progress(); });
        buttons();
    }

    ~DownloadQueue() override
    {
        if (reply_) disconnect(reply_, nullptr, this, nullptr);
    }

    QString queuePlugin(const QUrl &url, const QByteArray &expected, const QString &target,
                        QObject *owner, std::function<void(const QString &)> finished)
    {
        const QPointer<QObject> guard(owner);
        return queue(Task{url, target, expected, State::Queued, 128LL * 1024 * 1024, true,
            [guard, finished = std::move(finished)](const QString &error) {
                if (guard) finished(error);
            }});
    }

private:
    enum class State { Queued, Running, Paused, Complete, Failed, Cancelled };
    struct Task {
        QUrl address;
        QString target;
        QByteArray expected;
        State state = State::Queued;
        qint64 sizeLimit = packageLimit;
        bool staged = false;
        std::function<void(const QString &)> finished;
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
        const auto selected = QFileDialog::getSaveFileName(this, tr("Save downloaded content"), {},
            tr("All files (*)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (selected.isEmpty()) return;
        const QFileInfo file(selected);
        const auto parent = file.dir().canonicalPath();
        if (parent.isEmpty() || !content::safeRelativePath(file.fileName()) || file.exists() || file.isSymLink()) {
            status_->setText(tr("Choose an unused filename in an existing local folder."));
            return;
        }
        const auto error = queue(Task{url, QDir(parent).filePath(file.fileName()), checksum.toLatin1(),
            State::Queued, packageLimit, false, {}});
        if (!error.isEmpty()) {
            status_->setText(error);
            return;
        }
        address_->clear();
        checksum_->clear();
    }

    QString queue(Task task)
    {
        static const QRegularExpression digest(QStringLiteral("^[0-9a-f]{64}$"));
        if (!packageUrl(task.address) || (!task.expected.isEmpty() && !digest.match(QString::fromLatin1(task.expected)).hasMatch()))
            return tr("The package URL or checksum is invalid.");
        for (const auto &entry : std::as_const(entries_)) {
            if ((entry.state == State::Queued || entry.state == State::Running || entry.state == State::Paused)
                && entry.target.compare(task.target, Qt::CaseInsensitive) == 0)
                return tr("That destination is already queued.");
        }
        if (entries_.size() >= queueLimit) {
            const auto finished = std::find_if(entries_.cbegin(), entries_.cend(), [](const Task &entry) {
                return entry.state == State::Complete || entry.state == State::Failed || entry.state == State::Cancelled;
            });
            if (finished == entries_.cend()) return tr("The download queue is full.");
            const auto index = finished - entries_.cbegin();
            if (current_ > index) --current_;
            entries_.removeAt(index);
            delete tasks_->takeItem(index);
        }
        const auto name = QFileInfo(task.target).fileName();
        entries_.append(std::move(task));
        tasks_->addItem(tr("%1 · Queued").arg(name));
        tasks_->setCurrentRow(tasks_->count() - 1);
        QTimer::singleShot(0, this, [this] { start(); });
        return {};
    }

    void buttons()
    {
        const auto row = tasks_->currentRow();
        const auto state = row >= 0 && row < entries_.size() ? entries_.at(row).state : State::Complete;
        cancel_->setEnabled(state == State::Queued || state == State::Running || state == State::Paused);
        retry_->setEnabled((state == State::Failed || state == State::Cancelled) && !entries_.at(row).staged);
        pause_->setText(state == State::Paused ? tr("Resume") : tr("Pause"));
        pause_->setEnabled(row >= 0 && row == current_ && ((!reply_ && state == State::Paused)
            || (reply_ && state == State::Running && canPause_ && transferred_ > 0 && transferred_ < total_)));
    }

    void togglePause()
    {
        if (!pause_->isEnabled() || current_ < 0) return;
        auto &task = entries_[current_];
        if (task.state == State::Paused) {
            task.state = State::Running;
            setTask(current_, tr("Downloading"));
            request(task.address);
            return;
        }
        task.state = State::Paused;
        reply_->abort();
    }

    void retry()
    {
        const auto row = tasks_->currentRow();
        if (row < 0 || !retry_->isEnabled()) return;
        auto &task = entries_[row];
        for (const auto &other : std::as_const(entries_)) {
            if ((other.state == State::Queued || other.state == State::Running || other.state == State::Paused)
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
        if (row == current_) {
            entries_[row].state = State::Cancelled;
            if (reply_) reply_->abort();
            else finish({});
        } else {
            entries_[row].state = State::Cancelled;
            setTask(row, tr("Cancelled"));
            saveResult(row, tr("Cancelled"));
            auto callback = std::move(entries_[row].finished);
            if (callback) callback(tr("Download cancelled."));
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
        transferred_ = 0;
        total_ = -1;
        validator_.clear();
        resource_.clear();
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
        request(task.address);
    }

    void request(const QUrl &address)
    {
        requestedOffset_ = transferred_;
        canPause_ = false;
        rangeChecked_ = requestedOffset_ == 0;
        QNetworkRequest request(address);
        if (requestedOffset_ > 0) {
            request.setRawHeader("Range", "bytes=" + QByteArray::number(requestedOffset_) + '-');
            request.setRawHeader("If-Range", validator_);
        }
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
        connect(reply_, &QNetworkReply::downloadProgress, this, [this](qint64, qint64 total) {
            if (entries_.at(current_).state != State::Running) return;
            if (requestedOffset_ == 0 && reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200)
                total_ = total;
            if (total_ > entries_.at(current_).sizeLimit) {
                error_ = tr("The provider reported a file larger than the package limit.");
                reply_->abort();
            }
        });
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
        if (!reply_ || !reply_->bytesAvailable()) return;
        const auto status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300 && status < 400) {
            reply_->readAll();
            return;
        }
        const auto resource = reply_->url().adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment);
        const auto etag = reply_->rawHeader("ETag").trimmed();
        if (!rangeChecked_) {
            static const QRegularExpression range(QStringLiteral(R"(^bytes ([0-9]+)-([0-9]+)/([0-9]+)$)"));
            const auto match = range.match(QString::fromLatin1(reply_->rawHeader("Content-Range")));
            if (status != 206 || resource != resource_ || etag != validator_ || !match.hasMatch()
                || match.captured(1).toLongLong() != requestedOffset_
                || match.captured(2).toLongLong() != total_ - 1 || match.captured(3).toLongLong() != total_) {
                error_ = tr("The provider could not resume the original file. Retry to download it from the beginning.");
                return;
            }
            rangeChecked_ = true;
        }
        const bool firstData = transferred_ == requestedOffset_;
        if (requestedOffset_ == 0 && firstData && status == 200) {
            const auto size = reply_->header(QNetworkRequest::ContentLengthHeader).toLongLong();
            if (!reply_->hasRawHeader("Content-Encoding") && size > 0) total_ = size;
            if (total_ > entries_.at(current_).sizeLimit) {
                error_ = tr("The provider reported a file larger than the package limit.");
                return;
            }
            if (etag.size() >= 2 && etag.size() <= 160 && etag.startsWith('"') && etag.endsWith('"')
                && reply_->rawHeader("Accept-Ranges").trimmed().toLower() == "bytes") {
                validator_ = etag;
                resource_ = resource;
                canPause_ = true;
            }
        } else if (requestedOffset_ > 0 && rangeChecked_) {
            canPause_ = true;
        }
        while (reply_ && reply_->bytesAvailable()) {
            const auto bytes = reply_->read(65536);
            if (bytes.isEmpty()) return;
            if (transferred_ + bytes.size() > entries_.at(current_).sizeLimit || file_->write(bytes) != bytes.size()) {
                error_ = tr("The download exceeded the package size limit or could not be written.");
                return;
            }
            transferred_ += bytes.size();
            hash_.addData(bytes);
        }
        if (firstData && canPause_) buttons();
    }

    void complete()
    {
        clock_.stop();
        auto *finished = reply_;
        if (entries_.at(current_).state == State::Paused) {
            reply_ = nullptr;
            finished->deleteLater();
            setTask(current_, tr("Paused"));
            status_->setText(tr("Download paused. Resume it or cancel to continue the queue."));
            return;
        }
        if (error_.isEmpty() && finished->error() == QNetworkReply::NoError) receive();
        reply_ = nullptr;
        finished->deleteLater();
        const auto task = entries_.at(current_);
        if (task.state == State::Cancelled) {
            finish({});
            return;
        }
        if (error_.isEmpty() && (finished->error() != QNetworkReply::NoError
               || finished->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != (requestedOffset_ == 0 ? 200 : 206)
               || transferred_ == 0 || (total_ > 0 && transferred_ != total_)))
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
        const auto rate = seconds > 0 ? qint64((transferred_ - requestedOffset_) / seconds) : 0;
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
        buttons();
    }

    void finish(const QString &error)
    {
        auto &entry = entries_[current_];
        const bool cancelled = entry.state == State::Cancelled;
        entry.state = cancelled ? State::Cancelled : error.isEmpty() ? State::Complete : State::Failed;
        const auto result = cancelled ? tr("Cancelled") : !error.isEmpty() ? tr("Failed")
            : entry.staged ? tr("Downloaded for package review")
            : entry.expected.isEmpty() ? tr("Saved · SHA-256 unverified") : tr("Saved · SHA-256 verified");
        auto callback = std::move(entry.finished);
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
        if (callback) callback(cancelled ? tr("Download cancelled.") : error);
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
    QByteArray validator_;
    QUrl resource_;
    qint64 transferred_ = 0, total_ = -1, requestedOffset_ = 0;
    bool canPause_ = false, rangeChecked_ = false;
    int current_ = -1;
    QString error_;
    QLineEdit *address_, *checksum_;
    QLabel *status_;
    QProgressBar *progress_;
    QListWidget *tasks_, *historyView_;
    QPushButton *cancel_, *retry_, *pause_;
};

DownloadQueue *queueWindow(QWidget *parent)
{
    auto *existing = parent->findChild<QDialog *>("contentDownloadQueue", Qt::FindDirectChildrenOnly);
    auto *dialog = existing ? static_cast<DownloadQueue *>(existing) : new DownloadQueue(parent);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    return dialog;
}
}

void showDownloadQueue(QWidget *parent)
{
    queueWindow(parent);
}

QString queuePluginDownload(QWidget *parent, const QUrl &url, const QByteArray &expected, const QString &target,
                            QObject *owner, std::function<void(const QString &)> finished)
{
    return queueWindow(parent)->queuePlugin(url, expected, target, owner, std::move(finished));
}

