#include "ui/pages/MaintenancePage.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "services/Diagnostics.hpp"
#include "services/EndKeepService.hpp"
#include "ui/components/Artwork.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/EndKeepCard.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ContentTransaction.hpp"
#include "server/ServerManager.hpp"
#include "services/Maintenance.hpp"
#include "monitoring/ResourceSample.hpp"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QSettings>
#include <QTimer>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
QString value(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }
QString when(qint64 time)
{
    return time > 0 ? QDateTime::fromMSecsSinceEpoch(time).toString("yyyy-MM-dd HH:mm") : QStringLiteral("—");
}
QStringList lines(const QString &text)
{
    auto names = text.split('\n', Qt::SkipEmptyParts);
    for (auto &name : names) name = name.trimmed();
    names.removeAll(QString{});
    return names;
}
template<class Work,class Done>
void background(QWidget *parent, Work work, Done done)
{
    auto *watcher = new QFutureWatcher<std::invoke_result_t<Work>>(parent);
    QObject::connect(watcher,&QFutureWatcherBase::finished,parent,[watcher,done]{
        done(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}
bool applyDialog(QDialog &dialog, QFormLayout &form, const QString &caption)
{
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(caption);
    form.addRow(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}
}

MaintenancePage::MaintenancePage(ServerManager &servers,Maintenance &service,bool scheduler)
    : servers_(servers), service_(service), scheduler_(scheduler)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 14, 20, 18);
    layout->setSpacing(12);

    auto *bar = new QHBoxLayout;
    bar->setSpacing(8);
    const auto button = [&](const QString &name, const auto &action, bool primary = false, const QString &icon = {}) {
        if (!scheduler_) {
            auto *control = new ActionButton(name, icon, primary);
            control->setAppearance(theme_, animated_);
            actionButtons_.append(control);
            bar->addWidget(control);
            connect(control, &QPushButton::clicked, this, action);
            return;
        }
        auto *control = new QPushButton(name);
        bar->addWidget(control);
        connect(control, &QPushButton::clicked, this, action);
    };

    if (scheduler_) {
        layout->addWidget(label(tr("Scheduler"), "heading"));
        summary_ = label({}, "caption");
        summary_->setObjectName("maintenancePageSummary");
        summary_->setTextFormat(Qt::PlainText);
        summary_->setWordWrap(true);
        layout->addWidget(summary_);
    } else {
        // Modern Hero Banner Card for Backups
        heroCard_ = panel("serverHeroCard", this);
        heroCard_->setObjectName(QStringLiteral("serverHeroCard"));
        auto *heroLay = new QVBoxLayout(heroCard_);
        heroLay->setContentsMargins(18, 16, 18, 14);
        heroLay->setSpacing(10);

        auto *topRow = new QHBoxLayout;
        topRow->setSpacing(12);
        auto *titleCol = new QVBoxLayout;
        titleCol->setSpacing(3);
        auto *titleLine = new QHBoxLayout;
        titleLine->setSpacing(10);
        titleLine->addWidget(label(tr("Backups"), "heading", heroCard_));
        heroBadge_ = new StatusBadge(tr("Ready"), NoticeTone::Muted, heroCard_);
        titleLine->addWidget(heroBadge_);
        titleLine->addStretch();
        titleCol->addLayout(titleLine);

        summary_ = label({}, "caption", heroCard_);
        summary_->setObjectName("maintenancePageSummary");
        summary_->setTextFormat(Qt::PlainText);
        summary_->setWordWrap(true);
        titleCol->addWidget(summary_);
        topRow->addLayout(titleCol, 1);

        auto *createHeroBtn = new ActionButton(tr("Create Backup"), QStringLiteral("backups"), true);
        createHeroBtn->setObjectName(QStringLiteral("createBackupHeroButton"));
        createHeroBtn->setAppearance(theme_, animated_);
        actionButtons_.append(createHeroBtn);
        connect(createHeroBtn, &QPushButton::clicked, this, [this] { createBackup(); });
        topRow->addWidget(createHeroBtn, 0, Qt::AlignVCenter);
        heroLay->addLayout(topRow);
        heroLay->addLayout(bar);
        layout->addWidget(heroCard_);

        // 4-Tile Stat Grid matching Worlds & Dashboard
        auto *statGrid = new QGridLayout;
        statGrid->setSpacing(10);
        const auto makeStat = [&](int col, const QString &title, const QString &initial, QLabel *&valOut) {
            auto *tile = panel("card", this);
            auto *tl = new QVBoxLayout(tile);
            tl->setContentsMargins(14, 12, 14, 12);
            tl->setSpacing(3);
            tl->addWidget(label(title, "caption", tile));
            valOut = label(initial, "heading", tile);
            tl->addWidget(valOut);
            statGrid->addWidget(tile, 0, col);
        };
        makeStat(0, tr("Total Backups"), QStringLiteral("0"), statTotalVal_);
        makeStat(1, tr("Stored Data"), QStringLiteral("0 B"), statStoredVal_);
        makeStat(2, tr("Latest Backup"), QStringLiteral("—"), statLatestVal_);
        makeStat(3, tr("Integrity Verified"), QStringLiteral("0 / 0"), statVerifiedVal_);
        layout->addLayout(statGrid);
    }

    progressCard_ = panel("card", this);
    auto *progLay = new QVBoxLayout(progressCard_);
    progLay->setContentsMargins(14, 10, 14, 10);
    progLay->setSpacing(6);
    progressStatus_ = label({}, "caption", progressCard_);
    progressStatus_->setWordWrap(true);
    progress_ = new QProgressBar(progressCard_);
    progress_->setObjectName("backupProgress");
    progress_->setTextVisible(false);
    progress_->setFixedHeight(8);
    controls::attachSmoothProgress(progress_, theme_);
    progressAnimation_.setTargetObject(progress_);
    progressAnimation_.setPropertyName("value");
    progressAnimation_.setDuration(design::motion::progressMs);
    progressAnimation_.setEasingCurve(design::motion::standardEase);
    progLay->addWidget(progressStatus_);
    progLay->addWidget(progress_);
    layout->addWidget(progressCard_);
    progressCard_->hide();
    progressStatus_->hide();
    progress_->hide();

    if (scheduler_) {
        auto *createBtn = new ActionButton(tr("Create task"), QStringLiteral("scheduler"), true);
        createBtn->setAppearance(theme_, animated_);
        actionButtons_.append(createBtn);
        connect(createBtn, &QPushButton::clicked, this, [this] { editTask(); });
        bar->addWidget(createBtn);

        auto *editBtn = new ActionButton(tr("Edit"), QStringLiteral("configuration"));
        editBtn->setAppearance(theme_, animated_);
        actionButtons_.append(editBtn);
        connect(editBtn, &QPushButton::clicked, this, [this] { if (!selected().isEmpty()) editTask(selected()); });
        bar->addWidget(editBtn);

        auto *runBtn = new ActionButton(tr("Run now"), QStringLiteral("start"));
        runBtn->setAppearance(theme_, animated_);
        actionButtons_.append(runBtn);
        connect(runBtn, &QPushButton::clicked, this, [this] {
            const auto task = selected();
            if (!task.isEmpty() && QMessageBox::question(this,tr("Run task"),tr("Run the selected task now?")) == QMessageBox::Yes)
                result(service_.runTask(value(task,"id")));
        });
        bar->addWidget(runBtn);

        auto *moreBtn = new ActionButton(tr("More"), QStringLiteral("files"));
        moreBtn->setAppearance(theme_, animated_);
        actionButtons_.append(moreBtn);
        auto *moreMenu = new QMenu(moreBtn);
        moreMenu->addAction(tr("Enable / Disable selected"), this, [this] {
            const auto selectedTask = selected();
            if (selectedTask.isEmpty()) return;
            auto task = selectedTask;
            task.insert("enabled", !task.value("enabled").toBool());
            result(service_.saveTask(task));
        });
        moreMenu->addAction(tr("Duplicate selected"), this, [this] {
            const auto selectedTask = selected();
            if (selectedTask.isEmpty()) return;
            auto task = selectedTask;
            task.remove("id");
            task.insert("enabled", false);
            editTask(task);
        });
        moreMenu->addAction(tr("Delete selected"), this, [this] {
            const auto selectedTask = selected();
            if (!selectedTask.isEmpty() && QMessageBox::question(this, tr("Delete task"), tr("Delete the schedule for this task?")) == QMessageBox::Yes)
                result(service_.removeTask(value(selectedTask, "id")));
        });
        moreMenu->addSeparator();
        moreMenu->addAction(tr("Pause / Resume scheduler"), this, [this] { service_.setPaused(!service_.paused()); });
        moreMenu->addAction(tr("Calendar…"), this, [this] {
            QDialog calendar(this);
            calendar.setWindowTitle(tr("Upcoming executions"));
            auto *column = new QVBoxLayout(&calendar);
            auto *dates = new QCalendarWidget;
            auto *upcoming = new QPlainTextEdit;
            upcoming->setReadOnly(true);
            column->addWidget(dates);
            column->addWidget(upcoming);
            const auto update = [this,dates,upcoming] {
                const auto date = dates->selectedDate();
                QStringList entries;
                for (const auto &entry : service_.tasks()) {
                    const auto task = entry.toObject();
                    if (!task.value("enabled").toBool()) continue;
                    const auto first = Maintenance::nextOccurrence(task,date.startOfDay(QTimeZone::systemTimeZone()).addMSecs(-1));
                    if (first.isValid() && first.toLocalTime().date() == date)
                        entries.append(when(first.toMSecsSinceEpoch()) + " · " + value(task,"name"));
                }
                upcoming->setPlainText(entries.isEmpty() ? tr("No calendar tasks on this date.") : entries.join('\n'));
            };
            connect(dates,&QCalendarWidget::selectionChanged,&calendar,update);
            update();
            calendar.exec();
        });
        moreMenu->addAction(tr("History…"), this, [this] {
            const auto history = service_.history();
            QDialog dialog(this);
            dialog.resize(720,440);
            dialog.setWindowTitle(tr("Task execution history"));
            auto *column = new QVBoxLayout(&dialog);
            auto *entries = new QPlainTextEdit;
            entries->setReadOnly(true);
            QStringList output;
            for (const auto &entry : history) {
                const auto item = entry.toObject();
                output.append(when(item.value("started").toInteger(item.value("scheduled").toInteger())) + " · " + value(item,"name")
                    + " · " + value(item,"status") + " · " + value(item,"detail"));
            }
            entries->setPlainText(output.join('\n'));
            column->addWidget(entries);
            auto *save = new QPushButton(tr("Export history as JSON"));
            column->addWidget(save);
            connect(save,&QPushButton::clicked,&dialog,[this,history]{
                const auto path = QFileDialog::getSaveFileName(this,tr("Export task history"),"maintenance-history.json",tr("JSON (*.json)"));
                if (!path.isEmpty() && !content::saveBytes(path,QJsonDocument(history).toJson())) result(tr("Could not save task history."));
            });
            dialog.exec();
        });
        moreBtn->setMenu(moreMenu);
        bar->addWidget(moreBtn);
    } else {
        button(tr("Restore / Verify…"), [this]{ backupAction(); }, false, QStringLiteral("settings"));
        auto *moreBtn = new ActionButton(tr("More"), QStringLiteral("files"));
        moreBtn->setAppearance(theme_, animated_);
        actionButtons_.append(moreBtn);
        auto *moreMenu = new QMenu(moreBtn);
        moreMenu->addAction(tr("Import ZIP…"), this, [this] {
            const auto source = QFileDialog::getOpenFileName(this, tr("Import portable server data"), {}, tr("ZIP (*.zip)"));
            if (!source.isEmpty()) run({{"name", tr("Import backup archive")}, {"action", "importBackup"}, {"source", source}});
        });
        moreMenu->addAction(tr("Backup folder…"), this, [this] {
            const auto id = serverId();
            if (id.isEmpty()) return;
            QDialog dialog(this);
            dialog.setWindowTitle(tr("Backup repository"));
            QFormLayout form(&dialog);
            auto *path = new QLineEdit(service_.repository(id));
            path->setMinimumWidth(390);
            form.addRow(tr("Absolute directory"), path);
            if (applyDialog(dialog, form, tr("Save"))) result(service_.setRepository(id, path->text().trimmed()));
        });
        moreMenu->addAction(tr("Retention policy…"), this, [this] { retention(); });
        moreMenu->addAction(tr("Recover interrupted restore…"), this, [this] {
            if (!serverId().isEmpty() && QMessageBox::question(this, tr("Recover interrupted restore"),
                tr("Reconcile the offline server's recovery journal now?")) == QMessageBox::Yes)
                run({{"name", tr("Recover interrupted restore")}, {"action", "recoverRestore"}});
        });
        moreBtn->setMenu(moreMenu);
        bar->addWidget(moreBtn);
    }
    button(tr("Cancel"), [this]{ if (!serverId().isEmpty()) service_.cancel(serverId()); });
    bar->addStretch();
    if (scheduler_)
        layout->addLayout(bar);

    auto *listCard = panel("card", this);
    auto *listLay = new QVBoxLayout(listCard);
    listLay->setContentsMargins(14, 12, 14, 12);
    listLay->setSpacing(10);
    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(label(scheduler_ ? tr("Scheduled Tasks") : tr("Backup History"), "section", listCard));
    searchRow->addStretch();
    search_ = new QLineEdit(listCard);
    search_->setPlaceholderText(scheduler_ ? tr("Search tasks…") : tr("Search backups…"));
    search_->setMaximumWidth(280);
    searchRow->addWidget(search_);
    listLay->addLayout(searchRow);

    table_ = new QTableWidget(listCard);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->setFrameShape(QFrame::NoFrame);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(38);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    listLay->addWidget(table_, 1);
    art_ = label({}, nullptr, listCard);
    listLay->addWidget(art_);
    layout->addWidget(listCard, 1);

    if (!scheduler_) {
        endKeepCard_ = new EndKeepCard(this);
        layout->addWidget(endKeepCard_);
    }
    connect(search_,&QLineEdit::textChanged,this,[this](const QString &text){
        for (int row = 0; row < table_->rowCount(); ++row)
            table_->setRowHidden(row,!table_->item(row,0)->text().contains(text,Qt::CaseInsensitive));
    });
    connect(table_,&QTableWidget::cellDoubleClicked,this,[this]{
        if (scheduler_) { if (!selected().isEmpty()) editTask(selected()); }
        else backupAction();
    });
    connect(&servers_,&ServerManager::activeChanged,this,[this]{ if (isVisible()) refresh(); });
    connect(&service_,&Maintenance::changed,this,[this]{ if (isVisible()) refresh(); });
    connect(&service_, &Maintenance::databaseProgressChanged, this, [this](const QString &server, int percent) {
        if (isVisible() && server == serverId()) refreshBackupProgress(percent);
    });
}

void MaintenancePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

QString MaintenancePage::serverId() const { return servers_.active() ? servers_.active()->definition().id : QString{}; }
QJsonObject MaintenancePage::selected() const
{
    const int row = table_->currentRow();
    return row >= 0 && row < rows_.size() ? rows_[row].toObject() : QJsonObject{};
}
void MaintenancePage::result(const QString &error)
{
    if (!error.isEmpty()) QMessageBox::warning(this,windowTitle().isEmpty() ? tr("Maintenance") : windowTitle(),error);
    refresh();
}
void MaintenancePage::run(QJsonObject task)
{
    task.insert("server",serverId());
    result(service_.runManual(task));
}

void MaintenancePage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (heroBadge_)
        heroBadge_->setAppearance(theme);
    for (ActionButton *btn : actionButtons_) {
        if (btn) btn->setAppearance(theme, animated);
    }
    if (endKeepCard_)
        endKeepCard_->setAppearance(theme, animated);
    controls::enhanceTree(this, theme);
}

void MaintenancePage::updateBackupStats(int total, int verified, qint64 storedBytes, qint64 latestCreatedMs)
{
    if (scheduler_) return;
    if (statTotalVal_) {
        const int prev = lastTotalCount_;
        lastTotalCount_ = total;
        if (animated_ && isVisible() && prev != total) {
            AnimationEngine::instance().animateCounter(
                statTotalVal_, QStringLiteral("backupTotalCount"),
                static_cast<double>(prev), static_cast<double>(total),
                [lbl = statTotalVal_](double v) {
                    if (lbl) lbl->setText(QString::number(qRound(v)));
                });
        } else {
            statTotalVal_->setText(QString::number(total));
        }
    }
    if (statStoredVal_)
        statStoredVal_->setText(formatBytes(storedBytes));
    if (statLatestVal_)
        statLatestVal_->setText(latestCreatedMs > 0 ? when(latestCreatedMs) : QStringLiteral("—"));
    if (statVerifiedVal_)
        statVerifiedVal_->setText(QStringLiteral("%1 / %2").arg(verified).arg(total));
    if (heroBadge_) {
        if (total == 0)
            heroBadge_->setBadge(tr("No Backups"), NoticeTone::Muted);
        else if (verified == total)
            heroBadge_->setBadge(tr("All Verified"), NoticeTone::Accent);
        else
            heroBadge_->setBadge(tr("%1 Unverified").arg(total - verified), NoticeTone::Warning);
    }
}

void MaintenancePage::refresh()
{
    refreshBackupProgress();
    if (endKeepCard_)
        endKeepCard_->updateForServer(servers_.active());
    const int ticket = ++generation_;
    const auto id = serverId();
    const auto selectedId = value(selected(),"id");
    const auto render = [this,ticket,id,selectedId](const QJsonArray &values,const QString &failure) {
        if (ticket != generation_) return;
        rows_ = values;
        table_->clear();
        const QStringList headers = scheduler_ ? QStringList{tr("Task"),tr("Action"),tr("Enabled"),tr("Next execution")}
            : QStringList{tr("Backup"),tr("Type"),tr("Created"),tr("Logical size"),tr("New stored data"),tr("Verification")};
        table_->setColumnCount(headers.size());
        table_->setHorizontalHeaderLabels(headers);
        table_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table_->setRowCount(rows_.size());
        qint64 stored = 0;
        qint64 latestCreated = 0;
        int verified = 0;
        for (qsizetype row = 0; row < rows_.size(); ++row) {
            const auto entry = rows_[row].toObject();
            const auto status = value(entry,"verification");
            if (status == "Integrity verified" || status == "Files reconstructed") ++verified;
            const auto newBytes = entry.value("stored").toInteger();
            const auto createdMs = entry.value("created").toInteger();
            stored += newBytes;
            latestCreated = qMax(latestCreated, createdMs);
            QStringList fields;
            if (scheduler_) fields = {value(entry,"name"),value(entry,"action"),
                entry.value("enabled").toBool() ? tr("Yes") : tr("No"),when(entry.value("next").toInteger())};
            else {
                const QString desc = value(entry,"description").isEmpty() ? value(entry,"id") : value(entry,"description");
                const bool isEndKeep = desc.contains(QStringLiteral("EndKeep"), Qt::CaseInsensitive)
                    || value(entry,"engine").contains(QStringLiteral("endkeep"), Qt::CaseInsensitive);
                const QString typeStr = value(entry,"consistency") == "bedrock-live" ? tr("Live world database") :
                    QStringList{tr("Full server"),tr("World"),tr("Configuration"),tr("Custom"),tr("Offline world database")}.value(entry.value("kind").toInt());
                fields = {desc,
                    isEndKeep ? tr("Made with EndKeep · %1").arg(typeStr) : typeStr,
                    when(createdMs),formatBytes(entry.value("bytes").toInteger()),formatBytes(newBytes),status};
            }
            if (entry.value("pinned").toBool()) fields[0].prepend(tr("Pinned · "));
            for (qsizetype column = 0; column < fields.size(); ++column) table_->setItem(int(row),int(column),new QTableWidgetItem(fields[column]));
            table_->setRowHidden(int(row),!fields.front().contains(search_->text(),Qt::CaseInsensitive));
            if (value(entry,"id") == selectedId) table_->selectRow(int(row));
        }
        updateBackupStats(int(rows_.size()), verified, stored, latestCreated);
        emptyArtwork(art_,scheduler_ ? "scheduler" : "backups",rows_.isEmpty());
        const auto upcoming = service_.summary(id);
        if (!failure.isEmpty()) summary_->setText(failure);
        else if (id.isEmpty()) summary_->setText(tr("Select a managed server."));
        else if (scheduler_) summary_->setText(tr("%n task(s) across managed servers",nullptr,rows_.size()) + " · "
            + (service_.paused() ? tr("Paused") : tr("Enabled")) + " · " + tr("Endstone Manager must stay open.")
            + (upcoming.isEmpty() ? QString{} : " " + upcoming));
        else summary_->setText(tr("%n backup(s)",nullptr,rows_.size()) + tr(" · %1 verified · %2 newly stored across listed backups\n%3")
            .arg(verified).arg(formatBytes(stored),service_.repository(id)) + (upcoming.isEmpty() ? QString{} : "\n" + upcoming));
    };
    if (scheduler_ || id.isEmpty()) { render(scheduler_ ? service_.tasks() : QJsonArray{},{}); return; }
    background(this,[id,path = service_.repository(id)]{
        QString error;
        auto result = content::BackupRepository(path).backups(id,&error);
        return std::pair{result,error};
    },[render](const auto &result){ render(result.first,result.second); });
}

void MaintenancePage::refreshBackupProgress(int finalPercent)
{
    const auto [activePercent, status] = service_.databaseProgress(serverId());
    if (activePercent < 0 && finalPercent != 100) {
        if (progress_->value() >= 82 && !progressStatus_->text().isEmpty() && progress_->isVisible()
            && progressStatus_->text() == tr("Live database backup completed.")) return;
        progressAnimation_.stop();
        if (progressCard_) progressCard_->hide();
        progress_->hide();
        progressStatus_->hide();
        progress_->reset();
        return;
    }
    const int percent = finalPercent == 100 ? 100 : activePercent;
    progressStatus_->setText(percent == 100 ? tr("Live database backup completed.") : status);
    if (progressCard_) progressCard_->show();
    progressStatus_->show();
    progress_->show();
    QSettings settings;
    const bool motion = !Diagnostics::safeMode() && settings.value("appearance/animations", true).toBool()
        && !settings.value("appearance/lowResource", false).toBool()
        && settings.value("appearance/effectsProfile") != "minimal";
    if (progressAnimation_.endValue().toInt() != percent || progressAnimation_.state() != QAbstractAnimation::Running) {
        progressAnimation_.stop();
        if (motion && progress_->value() != percent) {
            progressAnimation_.setStartValue(qMax(0, progress_->value()));
            progressAnimation_.setEndValue(percent);
            progressAnimation_.start();
        } else progress_->setValue(percent);
    }
    if (percent == 100) QTimer::singleShot(1300, this, [this] {
        if (service_.databaseProgress(serverId()).first >= 0) return;
        progressAnimation_.stop();
        if (progressCard_) progressCard_->hide();
        progress_->hide();
        progressStatus_->hide();
        progress_->reset();
    });
}

void MaintenancePage::createBackup()
{
    auto *server = servers_.active();
    if (!server) return;
    const auto ekProbe = endkeep::probeServerEnvironment(server);
    const bool hasEndKeep = !ekProbe.installedVersion.isEmpty() || ekProbe.activeInCompanion;
    const auto id = server->definition().id;
    QDialog dialog(this);
    dialog.setWindowTitle(hasEndKeep ? tr("Create backup (EndKeep v%1 detected)").arg(ekProbe.installedVersion.isEmpty() ? QStringLiteral("0.7.0") : ekProbe.installedVersion)
                                     : tr("Create backup"));
    dialog.resize(535,440);
    QFormLayout form(&dialog);
    auto *kind = new QComboBox;
    kind->addItems({tr("Server data"),tr("Selected worlds"),tr("Configuration"),tr("Custom files"),tr("Active world database")});
    kind->setCurrentIndex(int(content::BackupKind::Database));
    auto *selection = new QPlainTextEdit;
    selection->setPlaceholderText(tr("Enter a world folder name or server-relative path per line"));
    selection->setFixedHeight(88);
    auto *description = new QLineEdit(hasEndKeep ? tr("World backup (Made with EndKeep)") : tr("World database backup"));
    auto *compression = new QComboBox;
    for (const auto &[name,level] : {std::pair{tr("Store"),0},{tr("Fast"),1},{tr("Balanced"),3},{tr("Maximum"),9}})
        compression->addItem(name,level);
    compression->setCurrentIndex(2);
    auto *stop = new QCheckBox(tr("Allow graceful shutdown if running"));
    auto *restart = new QCheckBox(tr("Restart after success if the server was running"));
    auto *verify = new QCheckBox(tr("Read and verify every stored file"));
    auto *logs = new QCheckBox(tr("Include server logs"));
    auto *retain = new QCheckBox(tr("Apply this server's retention policy after success"));
    verify->setChecked(true);
    form.addRow(tr("Server"),label(server->definition().name + " · " + server->status()));
    form.addRow(tr("Repository"),label(service_.repository(id),"caption"));
    form.addRow(tr("Type"),kind);
    const bool levi = !server->definition().leviLamina.isEmpty();
    auto *scope = label(levi ? tr("Stop the LeviLamina server before backing up the active world's database.")
                             : tr("Database backups include the active world's db folder and can run while the server is online."), "caption");
    scope->setWordWrap(true);
    form.addRow(scope);
    form.addRow(tr("Selection"),selection);
    form.addRow(tr("Description"),description);
    form.addRow(tr("Compression"),compression);
    for (auto *option : {stop,restart,verify,logs,retain}) form.addRow(option);
    const auto updateScope = [=](int index) {
        scope->setVisible(index == int(content::BackupKind::Database));
        selection->setEnabled(index == int(content::BackupKind::World) || index == int(content::BackupKind::Custom));
        stop->setEnabled(index != int(content::BackupKind::Database));
        restart->setEnabled(stop->isEnabled());
        logs->setEnabled(index == int(content::BackupKind::Server));
    };
    connect(kind, &QComboBox::currentIndexChanged, &dialog, updateScope);
    updateScope(kind->currentIndex());
    if (!applyDialog(dialog,form,tr("Create backup")) || serverId() != id) return;
    run({{"name",description->text()},{"action","backup"},{"kind",kind->currentIndex()},
        {"paths",QJsonArray::fromStringList(lines(selection->toPlainText()))},{"allowStop",stop->isChecked()},
        {"restart",restart->isChecked()},{"verify",verify->isChecked()},{"logs",logs->isChecked()},
        {"prune",retain->isChecked()},{"compression",compression->currentData().toInt()}});
}

void MaintenancePage::backupAction()
{
    const auto row = selected();
    const auto server = serverId(), id = value(row,"id");
    if (id.isEmpty() || server.isEmpty()) return;
    const content::BackupRepository repo(service_.repository(server));
    QMenu actions;
    const auto verify = [&](int mode) { run({{"name",tr("Verify backup")},{"action","verify"},{"backup",id},{"check",mode}}); };
    actions.addAction(tr("Quick verify"),this,[&]{ verify(0); });
    actions.addAction(tr("Full SHA-256 verification"),this,[&]{ verify(1); });
    actions.addAction(tr("Reconstruct in isolated staging"),this,[&]{ verify(2); });
    actions.addAction(tr("Browse manifest"),this,[&,repo]{
        background(this,[repo,id]{
            QString error;
            const auto manifest = repo.manifest(id,error);
            return error.isEmpty() ? QString::fromUtf8(QJsonDocument(manifest).toJson().left(1024 * 1024)) : error;
        },[this](const QString &content){
            QDialog dialog(this);
            dialog.resize(760,560);
            dialog.setWindowTitle(tr("Backup manifest"));
            QVBoxLayout layout(&dialog);
            auto *text = new QPlainTextEdit(content);
            text->setReadOnly(true);
            layout.addWidget(text);
            dialog.exec();
        });
    });
    actions.addAction(tr("Restore data to selected server"),this,[&]{
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Review backup restore"));
        QFormLayout form(&dialog);
        auto *scope = new QPlainTextEdit;
        scope->setPlaceholderText(tr("Leave empty for all included files, or enter exact paths one per line"));
        scope->setFixedHeight(90);
        auto *stop = new QCheckBox(tr("Allow graceful stop if online"));
        auto *restart = new QCheckBox(tr("Restart if previously running and restore succeeds"));
        auto *review = label(tr("Verify and stage files before applying them. Replaced files and worlds remain in the recovery journal."),"caption");
        review->setWordWrap(true);
        form.addRow(tr("Backup"),label(value(row,"description")));
        const auto *target = servers_.active();
        if (!target) return;
        form.addRow(tr("Destination"),label(target->definition().name));
        form.addRow(tr("Backup versions"),label(value(row,"endstone") + " · " + value(row,"bedrock")));
        form.addRow(tr("Server versions"),label(target->definition().endstone + " · " + target->definition().minecraft));
        form.addRow(tr("Scope"),scope);
        form.addRow(review);
        form.addRow(stop);
        form.addRow(restart);
        if (!applyDialog(dialog,form,tr("Apply recoverable restore")) || serverId() != server) return;
        run({{"name",tr("Restore backup")},{"action","restore"},{"backup",id},
            {"paths",QJsonArray::fromStringList(lines(scope->toPlainText()))},{"allowStop",stop->isChecked()},{"restart",restart->isChecked()}});
    });
    actions.addAction(tr("Export portable ZIP"),this,[&]{
        if (QMessageBox::question(this,tr("Export backup data"),tr("The ZIP can include credentials, permission lists, or private world data. Export an unencrypted copy?"))
            != QMessageBox::Yes) return;
        const auto path = QFileDialog::getSaveFileName(this,tr("Export backup"),"endstone-backup.zip",tr("ZIP (*.zip)"));
        if (!path.isEmpty() && serverId() == server)
            run({{"name",tr("Export backup")},{"action","exportBackup"},{"backup",id},{"destination",path}});
    });
    actions.addAction(tr("Extract to a new directory"),this,[&]{
        const auto base = QFileDialog::getExistingDirectory(this,tr("Choose the parent for reconstructed backup data"));
        if (!base.isEmpty() && serverId() == server)
            run({{"name",tr("Reconstruct backup data")},{"action","exportBackup"},{"backup",id},
                {"destination",QDir(base).filePath("recovered-" + id.left(8))}});
    });
    actions.addAction(row.value("pinned").toBool() ? tr("Unpin") : tr("Pin"),this,[&,repo]{
        background(this,[repo,id,row]{ return repo.update(id,value(row,"description"),!row.value("pinned").toBool()); },
            [this](const QString &error){ result(error); });
    });
    actions.addAction(tr("Edit description"),this,[&,repo]{
        bool ok = false;
        const auto name = QInputDialog::getText(this,tr("Edit backup description"),tr("Description"),QLineEdit::Normal,value(row,"description"),&ok);
        if (ok) background(this,[repo,id,row,name]{ return repo.update(id,name,row.value("pinned").toBool()); },
            [this](const QString &error){ result(error); });
    });
    actions.addAction(tr("Delete backup"),this,[&,repo]{
        if (QMessageBox::question(this,tr("Delete backup"),tr("Permanently delete this backup and its unreferenced content?")) == QMessageBox::Yes)
            background(this,[repo,id]{ return repo.remove(id); },[this](const QString &error){ result(error); });
    })->setEnabled(!row.value("pinned").toBool());
    actions.exec(QCursor::pos());
}

void MaintenancePage::retention()
{
    const auto id = serverId();
    if (id.isEmpty()) return;
    const auto policy = service_.retention(id);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Backup retention policy"));
    QFormLayout form(&dialog);
    const auto count = [&form](const QString &title,int current,int min,int max) {
        auto *field = new QSpinBox;
        field->setRange(min,max);
        field->setValue(current);
        form.addRow(title,field);
        return field;
    };
    auto *latest = count(tr("Keep latest"),policy.latest,1,500);
    auto *days = count(tr("Keep for days"),policy.days,0,3650);
    auto *daily = count(tr("Daily copies"),policy.daily,0,365);
    auto *weekly = count(tr("Weekly copies"),policy.weekly,0,520);
    auto *monthly = count(tr("Monthly copies"),policy.monthly,0,120);
    auto *limit = count(tr("Storage target GiB (0 = unlimited)"),int(policy.maxBytes / (1024LL * 1024 * 1024)),0,1000000);
    if (!applyDialog(dialog,form,tr("Save and preview"))) return;
    const content::BackupRetention next{latest->value(),days->value(),daily->value(),weekly->value(),monthly->value(),
        limit->value() * 1024LL * 1024 * 1024};
    if (const auto error = service_.setRetention(id,next); !error.isEmpty()) { result(error); return; }
    background(this,[repo = content::BackupRepository(service_.repository(id)),id,next]{
        QString error;
        const auto candidates = repo.retention(id,next,false,error);
        return error.isEmpty() ? QString::number(candidates.size()) + " eligible backups\n" + candidates.mid(0,24).join('\n') : error;
    },[this](const QString &message){ QMessageBox::information(this,tr("Retention preview"),message); });
}

void MaintenancePage::editTask(const QJsonObject &existing)
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Schedule a server task"));
    dialog.resize(620,670);
    auto *layout = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs,1);
    const auto page = [&](const QString &title) {
        auto *widget = new QWidget;
        tabs->addTab(widget,title);
        return new QFormLayout(widget);
    };
    auto *actionForm = page(tr("Action"));
    auto *scheduleForm = page(tr("Schedule"));
    auto *conditionForm = page(tr("Conditions"));
    auto *title = new QLineEdit(value(existing,"name"));
    title->setMaxLength(100);
    auto *server = new QComboBox;
    for (const auto *entry : servers_.servers()) server->addItem(entry->definition().name,entry->definition().id);
    server->setCurrentIndex(qMax(0,server->findData(existing.value("server").toString(serverId()))));
    const auto choices = [&](QFormLayout *form,const QString &label,const char *key,
                             std::initializer_list<std::pair<QString,const char *>> values) {
        auto *control = new QComboBox;
        for (const auto &[name,id] : values) control->addItem(name,QString::fromLatin1(id));
        control->setCurrentIndex(qMax(0,control->findData(value(existing,key))));
        form->addRow(label,control);
        return control;
    };
    actionForm->addRow(tr("Task name"),title);
    actionForm->addRow(tr("Server"),server);
    auto *action = choices(actionForm,tr("Action"),"action",{{tr("Back up active world database"),"backup"},{tr("Verify backups"),"verify"},
        {tr("Apply retention"),"retention"},{tr("Start server"),"start"},{tr("Graceful stop"),"stop"},{tr("Restart"),"restart"},
        {tr("Minecraft commands"),"command"},{tr("Announcement"),"announce"},{tr("Check add-on compatibility"),"compatibility"},
        {tr("Record performance report"),"diagnostic"},{tr("Export console logs"),"exportLogs"},
        {tr("Verified backup and restart"),"maintenance"},{tr("Manager notification"),"notify"}});
    auto *worlds = new QLineEdit;
    QStringList worldNames;
    for (const auto &entry : existing.value("paths").toArray()) worldNames.append(entry.toString());
    worlds->setText(worldNames.join(','));
    worlds->setPlaceholderText(tr("Optional world folder names separated by commas"));
    actionForm->addRow(tr("Maintenance backup scope"),worlds);
    connect(action, &QComboBox::currentIndexChanged, &dialog, [action, worlds] {
        worlds->setEnabled(action->currentData() == "maintenance");
    });
    worlds->setEnabled(action->currentData() == "maintenance");
    auto *message = new QPlainTextEdit(value(existing,"message"));
    if (value(existing,"action") == "command") {
        QStringList commands;
        for (const auto &entry : existing.value("commands").toArray()) commands.append(entry.toString());
        message->setPlainText(commands.join('\n'));
    }
    message->setPlaceholderText(tr("One command per line, or an announcement with {server}"));
    message->setMaximumHeight(110);
    actionForm->addRow(tr("Command or notice"),message);
    auto *approve = new QCheckBox(tr("Approve consequential Minecraft commands"));
    approve->setChecked(existing.value("approveCommands").toBool());
    actionForm->addRow(approve);
    const auto number = [&](QFormLayout *form,const QString &label,const char *key,int fallback,int maximum,int minimum = 0) {
        auto *input = new QSpinBox;
        input->setRange(minimum,maximum);
        input->setValue(existing.value(QLatin1String(key)).toInt(fallback));
        form->addRow(label,input);
        return input;
    };
    auto *countdown = number(actionForm,tr("Restart warning seconds"),"countdown",60,600);
    auto *delay = number(actionForm,tr("Seconds between commands"),"delay",1,300,1);
    auto *trigger = choices(scheduleForm,tr("Trigger"),"trigger",{{tr("Run manually"),"manual"},{tr("Run once"),"once"},
        {tr("Recurring interval"),"interval"},{tr("Daily"),"daily"},{tr("Selected weekdays"),"weekly"},{tr("Monthly"),"monthly"},
        {tr("Server startup"),"startup"},{tr("Server shutdown"),"shutdown"},{tr("Server uptime"),"uptime"},{tr("Sustained performance threshold"),"performance"}});
    auto *anchor = new QDateTimeEdit(QDateTime::fromMSecsSinceEpoch(existing.value("anchor").toInteger(QDateTime::currentMSecsSinceEpoch() + 60000)));
    anchor->setCalendarPopup(true);
    scheduleForm->addRow(tr("Run once or interval anchor, local time"),anchor);
    auto *zone = new QComboBox;
    for (const auto &id : QTimeZone::availableTimeZoneIds()) zone->addItem(QString::fromUtf8(id),QString::fromUtf8(id));
    zone->setEditable(true);
    zone->setCurrentText(existing.value("zone").toString(QString::fromUtf8(QTimeZone::systemTimeZoneId())));
    scheduleForm->addRow(tr("Calendar timezone"),zone);
    auto *time = new QTimeEdit(QTime::fromString(existing.value("time").toString("03:00"),"HH:mm"));
    time->setDisplayFormat("HH:mm");
    scheduleForm->addRow(tr("Calendar time"),time);
    auto *minutes = number(scheduleForm,tr("Interval in minutes"),"minutes",60,525600,1);
    auto *day = number(scheduleForm,tr("Monthly day"),"day",1,31,1);
    QJsonArray oldDays = existing.value("weekdays").toArray();
    QStringList numbers;
    for (const auto &old : oldDays) numbers.append(QString::number(old.toInt()));
    auto *days = new QLineEdit(numbers.isEmpty() ? "1,2,3,4,5" : numbers.join(','));
    scheduleForm->addRow(tr("Weekdays (Mon 1, Sun 7)"),days);
    auto *missed = choices(scheduleForm,tr("Missed run"),"missed",{{tr("Skip"),"skip"},{tr("Run once"),"once"},{tr("Run within grace period"),"grace"}});
    auto *grace = number(scheduleForm,tr("Grace period in seconds"),"grace",300,86400,5);
    auto *condition = choices(conditionForm,tr("Server condition"),"condition",{{tr("Any"),"any"},{tr("Online"),"online"},{tr("Offline"),"offline"},
        {tr("No connected players"),"empty"},{tr("Companion telemetry available"),"companion"},{tr("No active resource pressure"),"healthy"}});
    auto *stop = new QCheckBox(tr("Allow backups to stop a running server"));
    auto *restart = new QCheckBox(tr("Restore prior online state after successful backup"));
    stop->setChecked(existing.value("allowStop").toBool());
    restart->setChecked(existing.value("restart").toBool());
    const auto updateStop = [action, stop, restart] {
        const auto actionName = action->currentData().toString();
        stop->setEnabled(actionName == "maintenance");
        restart->setEnabled(actionName == "maintenance");
    };
    connect(action, &QComboBox::currentIndexChanged, &dialog, updateStop);
    updateStop();
    conditionForm->addRow(stop);
    conditionForm->addRow(restart);
    auto *conflict = choices(conditionForm,tr("If busy or conditions fail"),"conflict",{{tr("Skip this run"),"skip"},{tr("Retry after delay"),"retry"}});
    auto *retries = number(conditionForm,tr("Maximum retries"),"retries",2,8);
    auto *seconds = number(conditionForm,tr("Retry delay seconds"),"retrySeconds",30,3600,5);
    auto *metric = choices(conditionForm,tr("Performance metric"),"metric",{{tr("Low TPS"),"tps"},{tr("High MSPT"),"mspt"},
        {tr("High CPU (%)"),"cpu"},{tr("High memory (MiB)"),"memory"},{tr("Low storage (GiB)"),"storage"}});
    auto *threshold = number(conditionForm,tr("Threshold"),"threshold",15,1000000);
    auto *duration = number(conditionForm,tr("Uptime or threshold duration seconds"),"duration",120,86400,5);
    auto *cooldown = number(conditionForm,tr("Performance cooldown seconds"),"cooldown",900,86400,30);
    auto *dailyLimit = number(conditionForm,tr("Performance runs per UTC day"),"dailyLimit",4,24,1);
    auto *hysteresis = number(conditionForm,tr("Performance reset margin"),"hysteresis",1,1000000);
    auto *enabled = new QCheckBox(tr("Enable this schedule"));
    enabled->setChecked(existing.value("enabled").toBool());
    layout->addWidget(enabled);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    if (dialog.exec() != QDialog::Accepted) return;
    QJsonArray weekdays;
    for (const auto &day : days->text().split(',')) {
        const int n = day.trimmed().toInt();
        if (n >= 1 && n <= 7 && !weekdays.contains(n)) weekdays.append(n);
    }
    auto paths = lines(QString(worlds->text()).replace(',','\n'));
    QJsonObject task{{"id",value(existing,"id")},{"name",title->text()},{"server",server->currentData().toString()},
        {"action",action->currentData().toString()},{"paths",QJsonArray::fromStringList(paths)},{"kind",paths.isEmpty() ? 0 : 1},
        {"message",message->toPlainText()},{"commands",QJsonArray::fromStringList(lines(message->toPlainText()))},
        {"approveCommands",approve->isChecked()},{"countdown",countdown->value()},{"delay",delay->value()},
        {"trigger",trigger->currentData().toString()},{"anchor",anchor->dateTime().toMSecsSinceEpoch()},{"zone",zone->currentText()},
        {"time",time->time().toString("HH:mm")},{"minutes",minutes->value()},{"day",day->value()},{"weekdays",weekdays},
        {"missed",missed->currentData().toString()},{"grace",grace->value()},{"condition",condition->currentData().toString()},
        {"allowStop",stop->isChecked()},{"restart",restart->isChecked()},{"conflict",conflict->currentData().toString()},
        {"retries",retries->value()},{"retrySeconds",seconds->value()},{"metric",metric->currentData().toString()},
        {"threshold",threshold->value()},{"duration",duration->value()},{"cooldown",cooldown->value()},
        {"dailyLimit",dailyLimit->value()},{"hysteresis",hysteresis->value()},
        {"enabled",enabled->isChecked()},{"verify",true}};
    QStringList upcoming;
    auto now = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < 3; ++i) {
        const auto next = Maintenance::nextOccurrence(task,now);
        if (!next.isValid()) break;
        upcoming.append(when(next.toMSecsSinceEpoch()));
        now = next;
    }
    if (enabled->isChecked() && !upcoming.isEmpty() && QMessageBox::question(this,tr("Review schedule"),
        tr("Save this task with the following local execution times?\n%1").arg(upcoming.join('\n'))) != QMessageBox::Yes) return;
    result(service_.saveTask(task));
}
