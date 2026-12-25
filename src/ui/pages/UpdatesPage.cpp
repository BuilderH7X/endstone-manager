#include "ui/pages/UpdatesPage.hpp"
#include "server/ServerManager.hpp"
#include "server/ServerProcess.hpp"
#include "services/LipManager.hpp"
#include "services/ReleaseNotesSanitizer.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/Controls.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/pages/WhatsNewDialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QElapsedTimer>
#include <QLocale>
#include <QMessageBox>
#include <QTimer>
#include <memory>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {

NoticeTone toneForUpdateStatus(UpdateStatus s)
{
    switch (s) {
    case UpdateStatus::UpToDate:
    case UpdateStatus::ReadyToInstall:
        return NoticeTone::Accent;
    case UpdateStatus::UpdateAvailable:
    case UpdateStatus::Checking:
    case UpdateStatus::Downloading:
    case UpdateStatus::Verifying:
    case UpdateStatus::Installing:
        return NoticeTone::Info;
    case UpdateStatus::RestartRequired:
    case UpdateStatus::Offline:
    case UpdateStatus::VersionUnknown:
        return NoticeTone::Warning;
    case UpdateStatus::IncompatibleUpdate:
    case UpdateStatus::UpdateFailed:
        return NoticeTone::Error;
    case UpdateStatus::NotInstalled:
        return NoticeTone::Muted;
    }
    return NoticeTone::Muted;
}

QString formatBytes(qint64 bytes)
{
    if (bytes <= 0)
        return QCoreApplication::translate("UpdateCenter", "Size unknown");
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KiB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MiB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

QString releaseKindLabel(updates::ReleaseKind k)
{
    switch (k) {
    case updates::ReleaseKind::Major: return QCoreApplication::translate("UpdateCenter", "Major");
    case updates::ReleaseKind::Minor: return QCoreApplication::translate("UpdateCenter", "Minor");
    case updates::ReleaseKind::Patch: return QCoreApplication::translate("UpdateCenter", "Patch");
    case updates::ReleaseKind::Prerelease: return QCoreApplication::translate("UpdateCenter", "Preview");
    }
    return {};
}

} // namespace

UpdatesPage::UpdatesPage(ServerManager &servers, const Theme &theme, bool animated, QWidget *parent)
    : QWidget(parent), servers_(servers), theme_(theme), animated_(animated), engine_(QString{}, this), selfUpdater_(this)
{
    setObjectName(QStringLiteral("updatesPage"));
    setAttribute(Qt::WA_StyledBackground);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(12);

    header_ = new PageHeader(
        tr("Updates"),
        tr("Discover, review, download, verify, and install updates for Manager, servers, Companion, Optimizer, and content."),
        this);
    checkAllBtn_ = new ActionButton(tr("Check for All Updates"), QStringLiteral("refresh"), true);
    checkAllBtn_->setObjectName(QStringLiteral("checkAllUpdatesButton"));
    checkAllBtn_->setAppearance(theme_, animated_);
    header_->addAction(checkAllBtn_);
    root->addWidget(header_);

    auto *statusBarRow = new QHBoxLayout;
    statusBarRow->setSpacing(10);
    progressBar_ = new QProgressBar(this);
    progressBar_->setObjectName(QStringLiteral("updatesProgressBar"));
    progressBar_->setRange(0, engine_.totalSources());
    progressBar_->setValue(0);
    progressBar_->setTextVisible(false);
    progressBar_->setFixedHeight(6);
    progressBar_->setVisible(false);

    progressLabel_ = label(tr("Ready to check official upstream releases."), "caption", this);
    progressLabel_->setObjectName(QStringLiteral("updatesProgressLabel"));
    lastCheckedLabel_ = label({}, "caption", this);
    lastCheckedLabel_->setObjectName(QStringLiteral("updatesLastCheckedLabel"));
    statusBarRow->addWidget(progressLabel_, 1);
    statusBarRow->addWidget(progressBar_, 1);
    statusBarRow->addWidget(lastCheckedLabel_);
    root->addLayout(statusBarRow);

    tabs_ = new SectionTabs(this);
    tabs_->setObjectName(QStringLiteral("updatesSectionTabs"));
    tabs_->addTab(QStringLiteral("overview"), tr("Updates"), QStringLiteral("updates"), tr("Check components and install reviewed updates"));
    tabs_->addTab(QStringLiteral("releases"), tr("Release History"), QStringLiteral("releases"), tr("Browse official releases, What's New, and changelogs"));
    tabs_->addTab(QStringLiteral("history"), tr("Operation Log"), QStringLiteral("history"), tr("Review past updates, backups, and rollbacks"));
    tabs_->addTab(QStringLiteral("preferences"), tr("Preferences"), QStringLiteral("settings"), tr("Configure check intervals, channels, and What's New behavior"));
    tabs_->setCurrentId(QStringLiteral("overview"));
    tabs_->setAppearance(theme_);
    root->addWidget(tabs_);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("updatesSectionStack"));
    root->addWidget(stack_, 1);

    // -------------------------------------------------------------------------
    // 1. Overview Section
    // -------------------------------------------------------------------------
    auto *overviewPage = new QWidget(stack_);
    auto *ovLay = new QVBoxLayout(overviewPage);
    ovLay->setContentsMargins(0, 4, 0, 0);
    ovLay->setSpacing(10);

    auto *filterRow = new QHBoxLayout;
    filterRow->setSpacing(8);
    serverCombo_ = new QComboBox(overviewPage);
    serverCombo_->setObjectName(QStringLiteral("updatesServerCombo"));
    serverCombo_->setAccessibleName(tr("Target server"));

    allServersCheck_ = new QCheckBox(tr("All servers"), overviewPage);
    allServersCheck_->setObjectName(QStringLiteral("updatesAllServersCheck"));

    categoryCombo_ = new QComboBox(overviewPage);
    categoryCombo_->setObjectName(QStringLiteral("updatesCategoryCombo"));
    categoryCombo_->setAccessibleName(tr("Update category filter"));
    categoryCombo_->addItem(tr("All categories"), -1);
    categoryCombo_->addItem(tr("Manager & Bridge"), 100);
    categoryCombo_->addItem(tr("Server Runtimes (BDS / Endstone / LeviLamina)"), 101);
    categoryCombo_->addItem(tr("Companion & Optimizer"), 102);
    categoryCombo_->addItem(tr("Plugins & Add-ons"), 103);
    categoryCombo_->addItem(tr("Bundled Extensions"), static_cast<int>(UpdateCategory::BundledExtension));

    downloadsBtn_ = new ActionButton(tr("Downloads…"), QStringLiteral("downloads"));
    downloadsBtn_->setObjectName(QStringLiteral("updatesDownloadsButton"));
    downloadsBtn_->setAppearance(theme_, animated_);
    connect(downloadsBtn_, &QPushButton::clicked, this, [this] {
        if (onOpenDownloads)
            onOpenDownloads();
    });

    filterRow->addWidget(label(tr("Server:"), "caption", overviewPage));
    filterRow->addWidget(serverCombo_);
    filterRow->addWidget(allServersCheck_);
    filterRow->addWidget(label(tr("Category:"), "caption", overviewPage));
    filterRow->addWidget(categoryCombo_);
    filterRow->addStretch();
    filterRow->addWidget(downloadsBtn_);
    ovLay->addLayout(filterRow);

    compatBanner_ = new InlineNotice(NoticeTone::Info, overviewPage);
    compatBanner_->setObjectName(QStringLiteral("updatesCompatibilityBanner"));
    compatBanner_->setVisible(false);
    compatBanner_->setAppearance(theme_, animated_);
    ovLay->addWidget(compatBanner_);

    auto *scroll = new QScrollArea(overviewPage);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    cardsHost_ = new QWidget(scroll);
    cardsHost_->setObjectName(QStringLiteral("updatesCardsHost"));
    cardsHost_->setAttribute(Qt::WA_StyledBackground);
    cardsLayout_ = new QVBoxLayout(cardsHost_);
    cardsLayout_->setContentsMargins(0, 0, 4, 0);
    cardsLayout_->setSpacing(10);
    cardsLayout_->addStretch();
    scroll->setWidget(cardsHost_);
    ovLay->addWidget(scroll, 1);
    stack_->addWidget(overviewPage);

    // -------------------------------------------------------------------------
    // 2. Release History Section
    // -------------------------------------------------------------------------
    auto *relPage = new QWidget(stack_);
    auto *relLay = new QVBoxLayout(relPage);
    relLay->setContentsMargins(0, 4, 0, 0);
    relLay->setSpacing(10);

    auto *relBar = new QHBoxLayout;
    releaseKindCombo_ = new QComboBox(relPage);
    releaseKindCombo_->setObjectName(QStringLiteral("releaseKindFilterCombo"));
    releaseKindCombo_->addItem(tr("All releases"), QStringLiteral("all"));
    releaseKindCombo_->addItem(tr("Major releases"), QStringLiteral("major"));
    releaseKindCombo_->addItem(tr("Minor releases"), QStringLiteral("minor"));
    releaseKindCombo_->addItem(tr("Patch updates"), QStringLiteral("patch"));
    releaseKindCombo_->addItem(tr("Prereleases"), QStringLiteral("prerelease"));

    whatsNewBtn_ = new ActionButton(tr("Open What's New…"), QStringLiteral("updates"), true);
    whatsNewBtn_->setObjectName(QStringLiteral("openWhatsNewButton"));
    whatsNewBtn_->setAppearance(theme_, animated_);

    relBar->addWidget(label(tr("Filter:"), "caption", relPage));
    relBar->addWidget(releaseKindCombo_);
    relBar->addStretch();
    relBar->addWidget(whatsNewBtn_);
    relLay->addLayout(relBar);

    deltaSummaryLabel_ = label(
        tr("Refresh upstream releases or load cached notes to inspect installed vs. available changes."),
        "caption", relPage);
    deltaSummaryLabel_->setObjectName(QStringLiteral("releaseDeltaSummaryLabel"));
    deltaSummaryLabel_->setWordWrap(true);
    relLay->addWidget(deltaSummaryLabel_);

    auto *relSplit = new QHBoxLayout;
    relSplit->setSpacing(12);
    releaseList_ = new QListWidget(relPage);
    releaseList_->setObjectName(QStringLiteral("releaseHistoryList"));
    releaseList_->setMinimumWidth(250);
    releaseList_->setMaximumWidth(310);

    releaseNotesBrowser_ = updates::createSafeReleaseNotesBrowser(relPage);
    releaseNotesBrowser_->setObjectName(QStringLiteral("releaseHistoryNotesBrowser"));

    relSplit->addWidget(releaseList_);
    relSplit->addWidget(releaseNotesBrowser_, 1);
    relLay->addLayout(relSplit, 1);
    stack_->addWidget(relPage);

    // -------------------------------------------------------------------------
    // 3. Operation Log Section
    // -------------------------------------------------------------------------
    auto *logPage = new QWidget(stack_);
    auto *logLay = new QVBoxLayout(logPage);
    logLay->setContentsMargins(0, 4, 0, 0);
    logLay->setSpacing(10);

    auto *logBar = new QHBoxLayout;
    logBar->addWidget(label(tr("Recorded Manager & server runtime updates, backups, and rollbacks."), "caption", logPage));
    logBar->addStretch();
    clearLogBtn_ = new ActionButton(tr("Clear Log"));
    clearLogBtn_->setObjectName(QStringLiteral("clearUpdateLogButton"));
    clearLogBtn_->setAppearance(theme_, animated_);
    connect(clearLogBtn_, &QPushButton::clicked, this, [this] {
        updates::UpdateHistoryStore().clear();
        rebuildOperationLog();
    });
    logBar->addWidget(clearLogBtn_);
    logLay->addLayout(logBar);

    auto *logScroll = new QScrollArea(logPage);
    logScroll->setWidgetResizable(true);
    logScroll->setFrameShape(QFrame::NoFrame);
    logScroll->viewport()->setAutoFillBackground(false);
    opLogHost_ = new QWidget(logScroll);
    opLogHost_->setObjectName(QStringLiteral("updatesOpLogHost"));
    opLogHost_->setAttribute(Qt::WA_StyledBackground);
    opLogLayout_ = new QVBoxLayout(opLogHost_);
    opLogLayout_->setContentsMargins(0, 0, 4, 0);
    opLogLayout_->setSpacing(8);
    opLogLayout_->addStretch();
    logScroll->setWidget(opLogHost_);
    logLay->addWidget(logScroll, 1);
    stack_->addWidget(logPage);

    // -------------------------------------------------------------------------
    // 4. Preferences Section
    // -------------------------------------------------------------------------
    auto *prefPage = new QWidget(stack_);
    auto *prefScroll = new QScrollArea(prefPage);
    prefScroll->setWidgetResizable(true);
    prefScroll->setFrameShape(QFrame::NoFrame);
    prefScroll->viewport()->setAutoFillBackground(false);
    auto *prefInner = new QWidget(prefScroll);
    prefInner->setObjectName(QStringLiteral("updatesPrefHost"));
    prefInner->setAttribute(Qt::WA_StyledBackground);
    auto *prefLay = new QVBoxLayout(prefInner);
    prefLay->setContentsMargins(4, 6, 4, 6);
    prefLay->setSpacing(10);

    auto *prefCard = panel("card", prefInner);
    auto *prefCardLay = new QVBoxLayout(prefCard);
    prefCardLay->setContentsMargins(16, 14, 16, 14);
    prefCardLay->setSpacing(10);
    prefCardLay->addWidget(label(tr("Update Discovery, Channel & Automation"), "section", prefCard));

    prefAutoCheck_ = new QCheckBox(tr("Enabled"), prefCard);
    prefAutoCheck_->setObjectName(QStringLiteral("prefAutoCheckUpdates"));
    prefCardLay->addWidget(new SettingsRow(tr("Automatic update checks"), tr("Query official release feeds in the background using the interval below."), prefAutoCheck_, prefCard));

    prefIntervalSpin_ = new QSpinBox(prefCard);
    prefIntervalSpin_->setObjectName(QStringLiteral("prefCheckIntervalHours"));
    prefIntervalSpin_->setRange(1, 720);
    prefIntervalSpin_->setSuffix(tr(" h"));
    prefCardLay->addWidget(new SettingsRow(tr("Check interval"), tr("Minimum hours between automatic background checks."), prefIntervalSpin_, prefCard));

    prefChannelCombo_ = new QComboBox(prefCard);
    prefChannelCombo_->setObjectName(QStringLiteral("prefUpdateChannel"));
    prefChannelCombo_->addItem(tr("Stable (Recommended)"), static_cast<int>(updates::UpdateChannel::Stable));
    prefChannelCombo_->addItem(tr("Preview (Prereleases)"), static_cast<int>(updates::UpdateChannel::Preview));
    prefCardLay->addWidget(new SettingsRow(tr("Update channel"), tr("Stable never upgrades automatically to preview or prerelease builds."), prefChannelCombo_, prefCard));

    prefNotify_ = new QCheckBox(tr("Enabled"), prefCard);
    prefNotify_->setObjectName(QStringLiteral("prefUpdateNotifications"));
    prefCardLay->addWidget(new SettingsRow(tr("Update notifications"), tr("Show non-blocking toast prompts with Review and Remind Me Later."), prefNotify_, prefCard));

    prefAutoDownload_ = new QCheckBox(tr("Download & verify automatically in the background"), prefCard);
    prefAutoDownload_->setObjectName(QStringLiteral("prefAutoDownload"));
    prefCardLay->addWidget(new SettingsRow(tr("Background auto-download"), tr("Silently download and SHA-256 verify newer Manager packages in the background for one-click in-app updates (no Setup wizard)."), prefAutoDownload_, prefCard));

    prefWhatsNew_ = new QCheckBox(tr("Show automatically after Manager updates"), prefCard);
    prefWhatsNew_->setObjectName(QStringLiteral("prefShowWhatsNew"));
    prefCardLay->addWidget(new SettingsRow(tr("What's New dialog"), tr("Display concise release highlights once per newly installed Manager version."), prefWhatsNew_, prefCard));

    prefCacheLimitSpin_ = new QSpinBox(prefCard);
    prefCacheLimitSpin_->setObjectName(QStringLiteral("prefCacheLimitMiB"));
    prefCacheLimitSpin_->setRange(64, 4096);
    prefCacheLimitSpin_->setSuffix(tr(" MiB"));
    prefCardLay->addWidget(new SettingsRow(tr("Download cache limit"), tr("Maximum local disk budget for downloaded update packages and metadata."), prefCacheLimitSpin_, prefCard));

    auto *clearCacheBtn = new ActionButton(tr("Clear Update Cache"));
    clearCacheBtn->setObjectName(QStringLiteral("clearUpdateCacheButton"));
    clearCacheBtn->setAppearance(theme_, animated_);
    connect(clearCacheBtn, &QPushButton::clicked, this, [this] {
        engine_.clearCache();
        if (onStatusMessage)
            onStatusMessage(tr("Update metadata cache cleared."));
        rebuildOverviewCards();
    });
    prefCardLay->addWidget(clearCacheBtn, 0, Qt::AlignLeft);

    prefLay->addWidget(prefCard);
    prefLay->addStretch();
    prefScroll->setWidget(prefInner);
    auto *prefOuter = new QVBoxLayout(prefPage);
    prefOuter->setContentsMargins(0, 0, 0, 0);
    prefOuter->addWidget(prefScroll);
    stack_->addWidget(prefPage);

    // -------------------------------------------------------------------------
    // Signals & Initial Load
    // -------------------------------------------------------------------------
    const auto savePrefsFromUi = [this] {
        if (loadingPrefs_)
            return;
        auto prefs = updates::UpdatePreferences::load();
        prefs.autoCheck = prefAutoCheck_->isChecked();
        prefs.intervalHours = prefIntervalSpin_->value();
        prefs.channel = static_cast<updates::UpdateChannel>(prefChannelCombo_->currentData().toInt());
        prefs.notifications = prefNotify_->isChecked();
        prefs.autoDownload = prefAutoDownload_->isChecked();
        prefs.autoInstall = false; // Automatic unattended installation remains off by default
        prefs.showWhatsNew = prefWhatsNew_->isChecked();
        prefs.cacheLimitMiB = prefCacheLimitSpin_->value();
        prefs.save();
        header_->setContextBadge(
            prefs.channel == updates::UpdateChannel::Preview ? tr("Preview channel") : tr("Stable channel"),
            prefs.channel == updates::UpdateChannel::Preview ? NoticeTone::Warning : NoticeTone::Accent);
        rebuildOverviewCards();
        rebuildReleaseHistory();
    };

    connect(prefAutoCheck_, &QCheckBox::toggled, this, savePrefsFromUi);
    connect(prefIntervalSpin_, qOverload<int>(&QSpinBox::valueChanged), this, savePrefsFromUi);
    connect(prefChannelCombo_, &QComboBox::currentIndexChanged, this, savePrefsFromUi);
    connect(prefNotify_, &QCheckBox::toggled, this, savePrefsFromUi);
    connect(prefAutoDownload_, &QCheckBox::toggled, this, savePrefsFromUi);
    connect(prefWhatsNew_, &QCheckBox::toggled, this, savePrefsFromUi);
    connect(prefCacheLimitSpin_, qOverload<int>(&QSpinBox::valueChanged), this, savePrefsFromUi);

    tabs_->currentChanged = [this](const QString &id) {
        int idx = 0;
        if (id == QStringLiteral("overview")) {
            idx = 0;
            rebuildOverviewCards();
        } else if (id == QStringLiteral("releases")) {
            idx = 1;
            rebuildReleaseHistory();
        } else if (id == QStringLiteral("history")) {
            idx = 2;
            rebuildOperationLog();
        } else if (id == QStringLiteral("preferences")) {
            idx = 3;
            loadPreferencesUi();
        }
        PageTransition::transitionTo(stack_, stack_->widget(idx), animated_,
                                     MotionController::Scope::PageTransition,
                                     design::motion::workspaceTab().distancePx);
    };

    connect(checkAllBtn_, &QPushButton::clicked, this, [this] { checkAllUpdates(true); });
    connect(serverCombo_, &QComboBox::currentIndexChanged, this, [this] { rebuildOverviewCards(); });
    connect(allServersCheck_, &QCheckBox::toggled, this, [this](bool allOn) {
        serverCombo_->setEnabled(!allOn);
        rebuildOverviewCards();
    });
    connect(categoryCombo_, &QComboBox::currentIndexChanged, this, [this] { rebuildOverviewCards(); });

    connect(releaseKindCombo_, &QComboBox::currentIndexChanged, this, [this] { rebuildReleaseHistory(); });
    connect(releaseList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= displayedReleases_.size()) {
            updates::setSafeReleaseMarkdown(releaseNotesBrowser_, {});
            return;
        }
        const auto &rel = displayedReleases_.at(row);
        const QString installed = QCoreApplication::applicationVersion().isEmpty()
            ? QStringLiteral(ENDSTONE_VERSION) : QCoreApplication::applicationVersion();
        const auto skipped = updates::releasesBetween(
            installed, rel.version, engine_.snapshot().managerReleases,
            updates::UpdatePreferences::load().channel == updates::UpdateChannel::Preview);
        QString combined = rel.rawNotes;
        if (skipped.size() > 1) {
            combined.prepend(tr("> Comparing against installed `%1`: includes **%2** intermediate release(s).\n\n")
                .arg(installed).arg(skipped.size() - 1));
        }
        updates::setSafeReleaseMarkdown(releaseNotesBrowser_, combined);
    });
    connect(whatsNewBtn_, &QPushButton::clicked, this, [this] {
        const int row = releaseList_->currentRow();
        if (row >= 0 && row < displayedReleases_.size()) {
            openWhatsNewForRelease(displayedReleases_.at(row));
            return;
        }
        updates::ManagerReleaseInfo fallback;
        fallback.version = QStringLiteral(ENDSTONE_VERSION);
        fallback.tagName = QStringLiteral("v") + fallback.version;
        fallback.title = tr("Endstone Manager %1").arg(fallback.tagName);
        fallback.rawNotes = tr("Check for All Updates to load official GitHub release notes.");
        fallback.sanitizedNotes = fallback.rawNotes;
        openWhatsNewForRelease(fallback);
    });

    connect(&engine_, &updates::UpdateEngine::checkStarted, this, [this] {
        checkAllBtn_->setEnabled(false);
        progressBar_->setVisible(true);
        progressBar_->setValue(0);
        progressLabel_->setText(tr("Checking official upstream release feeds…"));
    });
    connect(&engine_, &updates::UpdateEngine::checkProgress, this, [this](int done, int total, const QString &src) {
        progressBar_->setMaximum(qMax(1, total));
        progressBar_->setValue(done);
        progressLabel_->setText(tr("Checked %1 (%2/%3)…").arg(src).arg(done).arg(total));
    });
    connect(&engine_, &updates::UpdateEngine::checkFinished, this, [this](bool anyOk) {
        checkAllBtn_->setEnabled(true);
        progressBar_->setVisible(false);
        const auto ts = engine_.snapshot().lastCompletedCheck;
        lastCheckedLabel_->setText(ts.isValid()
            ? tr("Last checked: %1").arg(ts.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")))
            : QString{});
        progressLabel_->setText(anyOk
            ? tr("Upstream release check completed.")
            : tr("Upstream feeds unavailable; showing cached or unchecked states cleanly."));
        rebuildOverviewCards();
        rebuildReleaseHistory();
    });

    const auto syncServersCombo = [this] {
        const QString currentId = serverCombo_->currentData().toString();
        serverCombo_->blockSignals(true);
        serverCombo_->clear();
        for (ServerProcess *sp : servers_.servers()) {
            if (!sp) continue;
            const auto &def = sp->definition();
            serverCombo_->addItem(def.name, def.id);
        }
        if (serverCombo_->count() == 0)
            serverCombo_->addItem(tr("(No servers registered)"), QString{});
        int restoreIdx = serverCombo_->findData(currentId);
        if (restoreIdx < 0 && servers_.active())
            restoreIdx = serverCombo_->findData(servers_.active()->definition().id);
        if (restoreIdx >= 0)
            serverCombo_->setCurrentIndex(restoreIdx);
        serverCombo_->blockSignals(false);
    };

    connect(&servers_, &ServerManager::changed, this, [this, syncServersCombo] {
        syncServersCombo();
        rebuildOverviewCards();
    });
    connect(&servers_, &ServerManager::activeChanged, this, [this, syncServersCombo] {
        syncServersCombo();
        rebuildOverviewCards();
    });

    syncServersCombo();
    loadPreferencesUi();
    engine_.loadCache();
    if (engine_.snapshot().lastCompletedCheck.isValid()) {
        lastCheckedLabel_->setText(tr("Cached: %1").arg(
            engine_.snapshot().lastCompletedCheck.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
    }
    rebuildOverviewCards();
    rebuildReleaseHistory();
    rebuildOperationLog();
}

void UpdatesPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme_);
    if (tabs_) tabs_->setAppearance(theme_);
    if (checkAllBtn_) checkAllBtn_->setAppearance(theme_, animated_);
    if (downloadsBtn_) downloadsBtn_->setAppearance(theme_, animated_);
    if (whatsNewBtn_) whatsNewBtn_->setAppearance(theme_, animated_);
    if (clearLogBtn_) clearLogBtn_->setAppearance(theme_, animated_);
    if (compatBanner_) compatBanner_->setAppearance(theme_, animated_);
    rebuildOverviewCards();
    rebuildOperationLog();
}

void UpdatesPage::openSection(const QString &sectionId)
{
    if (tabs_)
        tabs_->setCurrentId(sectionId, true);
}

QString UpdatesPage::currentSectionId() const
{
    return tabs_ ? tabs_->currentId() : QStringLiteral("overview");
}

void UpdatesPage::checkAllUpdates(bool forceRefresh)
{
    const auto prefs = updates::UpdatePreferences::load();
    engine_.checkAll(forceRefresh, prefs.channel);
}

int UpdatesPage::releaseHistoryCount() const
{
    return releaseList_ ? releaseList_->count() : 0;
}

int UpdatesPage::operationHistoryCount() const
{
    return updates::UpdateHistoryStore().entries().size();
}

void UpdatesPage::loadPreferencesUi()
{
    loadingPrefs_ = true;
    const auto prefs = updates::UpdatePreferences::load();
    prefAutoCheck_->setChecked(prefs.autoCheck);
    prefIntervalSpin_->setValue(prefs.intervalHours);
    const int chIdx = prefChannelCombo_->findData(static_cast<int>(prefs.channel));
    if (chIdx >= 0)
        prefChannelCombo_->setCurrentIndex(chIdx);
    prefNotify_->setChecked(prefs.notifications);
    prefAutoDownload_->setChecked(prefs.autoDownload);
    prefWhatsNew_->setChecked(prefs.showWhatsNew);
    prefCacheLimitSpin_->setValue(prefs.cacheLimitMiB);
    header_->setContextBadge(
        prefs.channel == updates::UpdateChannel::Preview ? tr("Preview channel") : tr("Stable channel"),
        prefs.channel == updates::UpdateChannel::Preview ? NoticeTone::Warning : NoticeTone::Accent);
    loadingPrefs_ = false;
}

void UpdatesPage::rebuildOverviewCards()
{
    while (cardsLayout_->count() > 1) {
        QLayoutItem *item = cardsLayout_->takeAt(0);
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }
    cardCount_ = 0;

    const auto prefs = updates::UpdatePreferences::load();
    QList<ServerDefinition> targetServers;
    if (allServersCheck_->isChecked() && !servers_.servers().isEmpty()) {
        for (ServerProcess *sp : servers_.servers())
            if (sp) targetServers.append(sp->definition());
    } else {
        const QString selId = serverCombo_->currentData().toString();
        if (auto *sp = servers_.find(selId))
            targetServers.append(sp->definition());
        else if (servers_.active())
            targetServers.append(servers_.active()->definition());
        else
            targetServers.append(ServerDefinition{});
    }

    // Compatibility notice for active server
    if (!targetServers.isEmpty() && !targetServers.first().id.isEmpty()) {
        const auto compat = engine_.compatibilityForServer(targetServers.first(), prefs.channel);
        if (compat.upstreamBedrockBlocked || compat.pairedUpdateRequired) {
            compatBanner_->setNotice(
                compat.upstreamBedrockBlocked ? NoticeTone::Warning : NoticeTone::Info,
                compat.upstreamBedrockBlocked
                    ? tr("Runtime Compatibility Protection Active")
                    : tr("Paired Runtime Update Required"),
                compat.summary);
            compatBanner_->setVisible(true);
        } else {
            compatBanner_->setVisible(false);
        }
    } else {
        compatBanner_->setVisible(false);
    }

    const int catFilter = categoryCombo_->currentData().toInt();
    const auto matchesFilter = [catFilter](UpdateCategory c) {
        if (catFilter < 0) return true;
        if (catFilter == 100) return c == UpdateCategory::EndstoneManager || c == UpdateCategory::CompanionPackage;
        if (catFilter == 101) return c == UpdateCategory::EndstoneRuntime || c == UpdateCategory::LeviLaminaRuntime || c == UpdateCategory::BedrockServer;
        if (catFilter == 102) return c == UpdateCategory::CompanionPackage || c == UpdateCategory::EndstoneOptimizer;
        if (catFilter == 103) return c == UpdateCategory::Plugin || c == UpdateCategory::LipMod || c == UpdateCategory::MarketplaceAddon;
        return static_cast<int>(c) == catFilter;
    };

    bool renderedManagerCard = false;
    for (const ServerDefinition &srv : targetServers) {
        QList<LipInstalledPackage> lips;
        if (!srv.leviLamina.isEmpty() && !srv.directory.isEmpty())
            lips = listInstalledLipPackages(srv.directory);
        const auto entries = engine_.entriesForServer(srv, prefs.channel, lips);

        for (const auto &e : entries) {
            if (!matchesFilter(e.category))
                continue;
            if (e.category == UpdateCategory::EndstoneManager) {
                if (renderedManagerCard) continue;
                renderedManagerCard = true;
            }

            const QString cardTitle = (!srv.name.isEmpty() && e.category != UpdateCategory::EndstoneManager && e.category != UpdateCategory::BundledExtension && allServersCheck_->isChecked())
                ? QStringLiteral("%1 · %2").arg(e.itemName, srv.name)
                : e.itemName;

            auto *card = new ContentCard(cardTitle, e.statusReason.isEmpty() ? e.changelogSummary : e.statusReason, cardsHost_);
            card->setProperty("updateCardIndex", cardCount_);
            card->setBadge(updateStatusLabel(e.status), toneForUpdateStatus(e.status));

            QStringList meta;
            meta << tr("Installed: %1").arg(e.installedVersion.isEmpty() ? tr("Unknown") : e.installedVersion);
            if (!e.latestUpstreamVersion.isEmpty())
                meta << tr("Upstream: %1").arg(e.latestUpstreamVersion);
            if (!e.latestCompatibleVersion.isEmpty())
                meta << tr("Compatible: %1").arg(e.latestCompatibleVersion);
            if (!e.latestVerifiedVersion.isEmpty())
                meta << tr("Verified baseline: %1").arg(e.latestVerifiedVersion);
            if (!e.releaseDate.isEmpty())
                meta << tr("Released: %1").arg(e.releaseDate);
            if (e.downloadBytes > 0)
                meta << formatBytes(e.downloadBytes);
            if (e.lastChecked.isValid())
                meta << tr("Checked: %1").arg(e.lastChecked.toLocalTime().toString(QStringLiteral("HH:mm")));
            if (e.restartRequired)
                meta << tr("Restart required");
            card->setMetadata(meta.join(QStringLiteral(" · ")));
            card->setAppearance(theme_);

            auto *checkBtn = new ActionButton(tr("Check"));
            checkBtn->setAppearance(theme_, animated_);
            connect(checkBtn, &QPushButton::clicked, this, [this] { checkAllUpdates(true); });
            card->addAction(checkBtn);

            if (!e.releaseNotesMarkdown.isEmpty() || !e.changelogSummary.isEmpty()) {
                auto *notesBtn = new ActionButton(tr("Changelog"));
                notesBtn->setAppearance(theme_, animated_);
                connect(notesBtn, &QPushButton::clicked, this, [this, e] {
                    openReleaseNotesModal(
                        tr("%1 — Release Notes").arg(e.itemName),
                        e.releaseNotesMarkdown.isEmpty() ? e.changelogSummary : e.releaseNotesMarkdown,
                        e.releaseUrl);
                });
                card->addAction(notesBtn);
            }

            if (e.category == UpdateCategory::EndstoneManager) {
                auto *updBtn = new ActionButton(
                    e.updateAvailable ? tr("Review & Update…") : tr("Manage Self-Update…"),
                    QStringLiteral("updates"), e.updateAvailable);
                updBtn->setObjectName(QStringLiteral("managerSelfUpdateButton"));
                updBtn->setAppearance(theme_, animated_);
                connect(updBtn, &QPushButton::clicked, this, [this, e] { openManagerSelfUpdateDialog(e); });
                card->addAction(updBtn);
            } else if ((e.category == UpdateCategory::EndstoneRuntime || e.category == UpdateCategory::BedrockServer
                        || e.category == UpdateCategory::CompanionPackage || e.category == UpdateCategory::EndstoneOptimizer)
                       && !srv.id.isEmpty()) {
                const bool isAddonComp = (e.category == UpdateCategory::CompanionPackage || e.category == UpdateCategory::EndstoneOptimizer);
                const bool alreadyUpToDate = isAddonComp && e.status == UpdateStatus::UpToDate;
                auto *revBtn = new ActionButton(
                    alreadyUpToDate ? tr("Already Installed") : tr("Review Runtime Update…"),
                    QStringLiteral("updates"), e.updateAvailable);
                revBtn->setObjectName(QStringLiteral("reviewRuntimeUpdateButton_%1").arg(srv.id));
                revBtn->setEnabled(!alreadyUpToDate);
                revBtn->setAppearance(theme_, animated_);
                connect(revBtn, &QPushButton::clicked, this, [this, sid = srv.id] { openRuntimeUpdateReviewDialog(sid); });
                card->addAction(revBtn);

                const auto rb = updates::loadRuntimeRollbackRecord(srv.id, QString{});
                if (rb.present) {
                    auto *rbBtn = new ActionButton(tr("Rollback…"));
                    rbBtn->setAppearance(theme_, animated_);
                    connect(rbBtn, &QPushButton::clicked, this, [this, sid = srv.id] { openRuntimeRollbackDialog(sid); });
                    card->addAction(rbBtn);
                }
            } else if (e.category == UpdateCategory::BundledExtension || e.category == UpdateCategory::MarketplaceAddon || e.category == UpdateCategory::Plugin) {
                auto *goBtn = new ActionButton(tr("Open Content…"));
                goBtn->setAppearance(theme_, animated_);
                connect(goBtn, &QPushButton::clicked, this, [this] {
                    if (onOpenContent)
                        onOpenContent();
                });
                card->addAction(goBtn);
            }

            cardsLayout_->insertWidget(cardsLayout_->count() - 1, card);
            ++cardCount_;
        }
    }

    if (cardCount_ == 0) {
        auto *empty = new EmptyState(
            QStringLiteral("updates"),
            tr("No matching update components"),
            tr("Clear filters or register a server to inspect runtime and add-on updates."),
            cardsHost_);
        empty->setAppearance(theme_, animated_);
        cardsLayout_->insertWidget(0, empty);
    }
}

void UpdatesPage::rebuildReleaseHistory()
{
    if (!releaseList_)
        return;
    releaseList_->clear();
    displayedReleases_.clear();

    const QString filter = releaseKindCombo_ ? releaseKindCombo_->currentData().toString() : QStringLiteral("all");
    const auto prefs = updates::UpdatePreferences::load();
    const bool showPre = (prefs.channel == updates::UpdateChannel::Preview) || (filter == QStringLiteral("prerelease"));
    const QString installed = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral(ENDSTONE_VERSION) : QCoreApplication::applicationVersion();

    for (const auto &rel : engine_.snapshot().managerReleases) {
        if (!showPre && rel.prerelease)
            continue;
        if (filter == QStringLiteral("major") && rel.kind != updates::ReleaseKind::Major)
            continue;
        if (filter == QStringLiteral("minor") && rel.kind != updates::ReleaseKind::Minor)
            continue;
        if (filter == QStringLiteral("patch") && rel.kind != updates::ReleaseKind::Patch)
            continue;
        if (filter == QStringLiteral("prerelease") && !rel.prerelease)
            continue;

        displayedReleases_.append(rel);
        const QString dateStr = rel.publishedAt.isValid() ? rel.publishedAt.toString(QStringLiteral("yyyy-MM-dd")) : tr("Draft");
        const QString rowText = QStringLiteral("%1 (%2)\n%3 · %4")
            .arg(rel.tagName, releaseKindLabel(rel.kind), rel.title, dateStr);
        releaseList_->addItem(rowText);
    }

    const auto *latest = updates::selectTargetManagerRelease(engine_.snapshot().managerReleases, installed, prefs.channel);
    if (latest) {
        const auto skipped = updates::releasesBetween(installed, latest->version, engine_.snapshot().managerReleases, prefs.channel == updates::UpdateChannel::Preview);
        deltaSummaryLabel_->setText(
            tr("Installed: %1 · Latest on %2 channel: %3 (%4 release(s) since installed).")
                .arg(installed, prefs.channel == updates::UpdateChannel::Preview ? tr("Preview") : tr("Stable"),
                     latest->tagName)
                .arg(skipped.size()));
    } else if (!engine_.snapshot().managerReleases.isEmpty()) {
        deltaSummaryLabel_->setText(tr("Installed version %1 is current with cached official release metadata.").arg(installed));
    }

    if (releaseList_->count() > 0)
        releaseList_->setCurrentRow(0);
    else
        updates::setSafeReleaseMarkdown(releaseNotesBrowser_, tr("Click Check for All Updates to download official Endstone Manager release history."));
}

void UpdatesPage::rebuildOperationLog()
{
    if (!opLogLayout_)
        return;
    while (opLogLayout_->count() > 1) {
        QLayoutItem *item = opLogLayout_->takeAt(0);
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }

    const auto logs = updates::UpdateHistoryStore().entries();
    if (logs.isEmpty()) {
        auto *empty = new EmptyState(
            QStringLiteral("history"),
            tr("No update operations recorded yet"),
            tr("Completed Manager updates, runtime upgrades, backups, and rollbacks appear here."),
            opLogHost_);
        empty->setAppearance(theme_, animated_);
        opLogLayout_->insertWidget(0, empty);
        return;
    }

    for (const auto &e : logs) {
        const QString title = e.serverName.isEmpty()
            ? QStringLiteral("%1 (%2 → %3)").arg(e.component, e.previousVersion, e.newVersion)
            : QStringLiteral("%1 · %2 (%3 → %4)").arg(e.component, e.serverName, e.previousVersion, e.newVersion);
        auto *card = new ContentCard(title, e.detail, opLogHost_);
        NoticeTone tone = NoticeTone::Info;
        if (e.result == QStringLiteral("Succeeded")) tone = NoticeTone::Accent;
        else if (e.result == QStringLiteral("RolledBack")) tone = NoticeTone::Warning;
        else if (e.result == QStringLiteral("Failed")) tone = NoticeTone::Error;
        card->setBadge(e.result, tone);
        QStringList meta;
        meta << e.timestampUtc.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (!e.backupId.isEmpty())
            meta << tr("Backup: %1").arg(e.backupId);
        if (!e.rollbackStatus.isEmpty())
            meta << tr("Rollback: %1").arg(e.rollbackStatus);
        card->setMetadata(meta.join(QStringLiteral(" · ")));
        card->setAppearance(theme_);
        opLogLayout_->insertWidget(opLogLayout_->count() - 1, card);
    }
}

void UpdatesPage::openReleaseNotesModal(const QString &title, const QString &markdown, const QUrl &releaseUrl)
{
    auto *dlg = new QDialog(this);
    dlg->setObjectName(QStringLiteral("releaseNotesDialog"));
    dialogs::DialogTransition::attach(dlg, dialogs::Profile::Utility);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(title);
    dlg->resize(680, 520);
    auto *lay = new QVBoxLayout(dlg);
    auto *browser = updates::createSafeReleaseNotesBrowser(dlg);
    updates::setSafeReleaseMarkdown(browser, markdown);
    lay->addWidget(browser, 1);

    auto *btns = new QHBoxLayout;
    if (updates::isAllowedReleaseLink(releaseUrl)) {
        auto *openBtn = new ActionButton(tr("Open Official Release Page"));
        openBtn->setAppearance(theme_, animated_);
        connect(openBtn, &QPushButton::clicked, dlg, [releaseUrl] { QDesktopServices::openUrl(releaseUrl); });
        btns->addWidget(openBtn);
    }
    btns->addStretch();
    auto *closeBtn = new ActionButton(tr("Close"), {}, true);
    closeBtn->setAppearance(theme_, animated_);
    connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
    btns->addWidget(closeBtn);
    lay->addLayout(btns);
    theme_.apply(dlg);
    dlg->open();
}

void UpdatesPage::openWhatsNewForRelease(const updates::ManagerReleaseInfo &release)
{
    auto *dlg = new WhatsNewDialog(release, theme_, this);
    dlg->onViewFullChangelog = [this] { openSection(QStringLiteral("releases")); };
    theme_.apply(dlg);
    dlg->open();
}

void UpdatesPage::openManagerSelfUpdateDialog(const UpdateEntry &)
{
    if (auto *existing = findChild<QDialog *>(QStringLiteral("managerSelfUpdateDialog"))) {
        existing->raise();
        return;
    }

    const auto prefs = updates::UpdatePreferences::load();
    const auto installed = QCoreApplication::applicationVersion();
    const auto mode = updates::detectInstallMode();
    const auto &releases = engine_.snapshot().managerReleases;
    const auto *target = updates::selectTargetManagerRelease(releases, installed, prefs.channel);
    const updates::ReleaseAssetInfo *asset = nullptr;
    for (const auto &candidate : releases) {
        if (updates::compareVersions(candidate.version, installed) <= 0
            || (prefs.channel == updates::UpdateChannel::Stable && candidate.prerelease))
            continue;
        if (const auto *compatible = updates::managerUpdateAsset(candidate, mode)) {
            target = &candidate;
            asset = compatible;
            break;
        }
    }

    auto *dlg = new QDialog(this);
    dlg->setObjectName(QStringLiteral("managerSelfUpdateDialog"));
    dialogs::DialogTransition::attach(dlg, dialogs::Profile::Utility);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Endstone Manager Update"));
    dlg->resize(660, 520);

    auto *lay = new QVBoxLayout(dlg);
    auto *hdr = new PageHeader(tr("Endstone Manager Update"),
        tr("Installed: %1 · %2").arg(installed, updates::installModeLabel(mode)), dlg);
    hdr->setContextBadge(target ? tr("Available: %1").arg(target->tagName) : tr("No update available"),
        target ? NoticeTone::Info : NoticeTone::Accent);
    hdr->setAppearance(theme_);
    lay->addWidget(hdr);
    if (target) {
        const auto date = target->publishedAt.isValid()
            ? QLocale().toString(target->publishedAt.toLocalTime().date(), QLocale::ShortFormat) : tr("Date unavailable");
        lay->addWidget(label(tr("%1 · %2 · %3").arg(target->prerelease ? tr("Preview") : tr("Stable"),
            date, asset ? formatBytes(asset->sizeBytes) : tr("No compatible package")), "caption", dlg));
    }
    auto *notes = updates::createSafeReleaseNotesBrowser(dlg);
    updates::setSafeReleaseMarkdown(notes, target ? target->rawNotes : tr("No newer release was found on this channel."));
    lay->addWidget(notes, 1);

    auto *progress = new QProgressBar(dlg);
    progress->setObjectName(QStringLiteral("managerUpdateProgress"));
    progress->setTextVisible(false);
    progress->setFixedHeight(9);
    progress->setRange(0, 1000);
    progress->hide();
    const auto paintProgress = [this, progress](bool error) {
        progress->setStyleSheet(QStringLiteral("QProgressBar { background: %1; border: 0; border-radius: 4px; } "
            "QProgressBar::chunk { background: %2; border-radius: 4px; }")
            .arg(theme_.inset.name(), (error ? theme_.error : theme_.accent).name()));
    };
    paintProgress(false);
    controls::attachSmoothProgress(progress, theme_);
    lay->addWidget(progress);
    auto *status = label({}, "caption", dlg);
    status->setObjectName(QStringLiteral("managerUpdateStatus"));
    status->setWordWrap(true);
    lay->addWidget(status);

    auto *row = new QHBoxLayout;
    auto *quickUpdate = new ActionButton(tr("Update & Restart"), QStringLiteral("updates"), true);
    quickUpdate->setObjectName(QStringLiteral("quickAutoUpdateManager"));
    auto *download = new ActionButton(tr("Download Update"), QStringLiteral("downloads"));
    download->setObjectName(QStringLiteral("downloadManagerUpdate"));
    auto *cancel = new ActionButton(tr("Cancel Download"));
    cancel->setObjectName(QStringLiteral("cancelManagerDownload"));
    auto *install = new ActionButton(tr("Install & Restart"), QStringLiteral("updates"), true);
    install->setObjectName(QStringLiteral("installManagerUpdate"));
    auto *manual = new ActionButton(tr("Manual Download"));
    auto *close = new ActionButton(tr("Close"));
    for (auto *button : {quickUpdate, download, cancel, install, manual, close}) {
        button->setAppearance(theme_, animated_);
        row->addWidget(button);
    }
    lay->addLayout(row);
    const auto setActions = [quickUpdate, download, cancel, install, close](bool downloading, bool ready) {
        quickUpdate->setVisible(!ready && !downloading);
        download->setVisible(!ready && !downloading);
        cancel->setVisible(downloading);
        install->setVisible(ready);
        close->setEnabled(!downloading);
    };
    setActions(false, false);
    quickUpdate->setEnabled(asset && !selfUpdater_.busy());
    download->setEnabled(asset && !selfUpdater_.busy());
    manual->setVisible(target != nullptr);
    connect(close, &QPushButton::clicked, dlg, &QDialog::reject);
    connect(cancel, &QPushButton::clicked, &selfUpdater_, &updates::SelfUpdateController::cancelDownload);
    connect(dlg, &QDialog::finished, this, [this] {
        selfUpdater_.cancelDownload();
        selfUpdater_.clearStagedPackage();
    });
    if (target) {
        connect(manual, &QPushButton::clicked, dlg, [tag = target->tagName] {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/BuilderH7X/endstone-manager/releases/tag/") + tag));
        });
    }
    status->setText(mode == updates::InstallMode::LinuxSystemManaged
        ? tr("Install through your package manager. A writable portable copy can update in the app.")
        : asset ? tr("Use Update & Restart for one-click seamless in-app updating (no Setup window), or Download Update to review first.")
        : target ? tr("This release has no compatible package and checksum manifest for your installation.")
        : engine_.snapshot().managerState.ok ? tr("You're up to date.") : tr("Check for updates to load the official release list."));

    if (asset) {
        const auto release = *target;
        const auto package = *asset;
        auto clock = std::make_shared<QElapsedTimer>();
        auto verifiedPath = std::make_shared<QString>();
        auto autoRestartOnReady = std::make_shared<bool>(false);
        using Phase = updates::SelfUpdateController::DownloadPhase;
        connect(&selfUpdater_, &updates::SelfUpdateController::downloadPhaseChanged, dlg,
            [this, status, cancel, clock, progress, paintProgress](Phase phase) {
                paintProgress(false);
                cancel->setEnabled(phase != Phase::Verifying);
                const bool indeterminate = phase == Phase::Preparing && animated_
                    && MotionController::instance().shouldAnimateWidget(progress, MotionController::Scope::MicroInteraction);
                progress->setRange(0, indeterminate ? 0 : 1000);
                progress->setValue(phase == Phase::Verifying ? 1000 : 0);
                if (phase == Phase::Downloading)
                    clock->start();
                status->setText(phase == Phase::Preparing ? tr("Preparing download and fetching SHA256SUMS…")
                    : phase == Phase::Verifying ? tr("Verifying package integrity and preparing seamless update…") : tr("Downloading update…"));
            });
        connect(&selfUpdater_, &updates::SelfUpdateController::downloadProgress, dlg,
            [status, progress, clock](qint64 received, qint64 total) {
                const int value = total > 0 ? int(qMin(received, total) * 1000 / total) : 0;
                progress->setValue(value);
                const qint64 elapsed = clock->isValid() ? clock->elapsed() : 0;
                const qint64 speed = elapsed > 0 ? received * 1000 / elapsed : 0;
                const QString eta = speed > 0 && total > 0
                    ? tr("%1 s remaining").arg((qMax<qint64>(0, total - received) + speed - 1) / speed)
                    : tr("Estimating remaining time");
                status->setText(tr("%1 of %2 · %3% · %4/s · %5")
                    .arg(formatBytes(received), formatBytes(total)).arg(value / 10)
                    .arg(speed ? formatBytes(speed) : QStringLiteral("—"), eta));
            });

        auto *stopTimeout = new QTimer(dlg);
        stopTimeout->setInterval(100);
        auto deadline = std::make_shared<QElapsedTimer>();
        const auto apply = [=, this] {
            if (onApproveApplicationExit && !onApproveApplicationExit()) {
                status->setText(tr("Finish open work before installing the update."));
                install->setEnabled(true);
                close->setEnabled(true);
                return;
            }
            QString error;
            status->setText(tr("Applying verified update and restarting…"));
            if (!selfUpdater_.applyVerifiedPackage(release, package, *verifiedPath, mode, &servers_, &error)) {
                status->setText(error);
                install->setEnabled(true);
                close->setEnabled(true);
            }
        };
        connect(&selfUpdater_, &updates::SelfUpdateController::stageCompleted, dlg,
            [=, this](bool ok, const QString &path, const QString &message) {
                *verifiedPath = ok ? path : QString{};
                const bool cancelled = !ok && selfUpdater_.wasCancelled();
                progress->setRange(0, 1000);
                progress->setVisible(!cancelled);
                paintProgress(!ok);
                if (ok)
                    progress->setValue(1000);
                download->setText(tr("Retry Download"));
                setActions(false, ok);
                status->setText(message);
                if (!dlg->isVisible()) {
                    selfUpdater_.clearStagedPackage();
                    *autoRestartOnReady = false;
                    return;
                }
                if (ok && *autoRestartOnReady) {
                    *autoRestartOnReady = false;
                    const auto active = updates::activeServerNames(servers_);
                    if (active.isEmpty()) {
                        status->setText(tr("Verified! Restarting to apply update in place…"));
                        install->setEnabled(false);
                        close->setEnabled(false);
                        QTimer::singleShot(800, dlg, apply);
                    } else {
                        status->setText(tr("Verified! Stop running server(s) (%1) before restarting.")
                            .arg(active.join(QStringLiteral(", "))));
                    }
                }
            });
        connect(quickUpdate, &QPushButton::clicked, dlg, [=, this] {
            if (selfUpdater_.busy())
                return;
            *autoRestartOnReady = true;
            progress->show();
            setActions(true, false);
            selfUpdater_.downloadAndStage(release, package, mode);
        });
        connect(download, &QPushButton::clicked, dlg, [=, this] {
            if (selfUpdater_.busy())
                return;
            *autoRestartOnReady = false;
            progress->show();
            setActions(true, false);
            selfUpdater_.downloadAndStage(release, package, mode);
        });
        connect(stopTimeout, &QTimer::timeout, dlg, [=, this] {
            if (updates::activeServerNames(servers_).isEmpty()) {
                stopTimeout->stop();
                apply();
            } else if (deadline->hasExpired(15000)) {
                stopTimeout->stop();
                install->setEnabled(true);
                close->setEnabled(true);
                status->setText(tr("Still waiting for servers to stop. The update remains ready."));
            }
        });
        connect(install, &QPushButton::clicked, dlg, [=, this] {
            const auto active = updates::activeServerNames(servers_);
            const auto explanation = active.isEmpty() ? tr("Install the verified package and restart Endstone Manager?")
                : tr("Gracefully stop these servers before installing and restarting?\n\n%1").arg(active.join(QLatin1Char('\n')));
            if (QMessageBox::question(dlg, tr("Install Update"), explanation,
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
                return;

            install->setEnabled(false);
            close->setEnabled(false);
            if (active.isEmpty()) {
                apply();
                return;
            }
            status->setText(tr("Waiting for servers to shut down gracefully…"));
            deadline->start();
            for (auto *server : servers_.servers()) {
                if (server->canStop() || server->running() || server->retryPending())
                    server->stop();
            }
            stopTimeout->start();
        });
    }
    theme_.apply(dlg);
    dlg->open();
}

void UpdatesPage::openRuntimeUpdateReviewDialog(const QString &serverId)
{
    ServerProcess *proc = servers_.find(serverId);
    if (!proc)
        return;
    const auto prefs = updates::UpdatePreferences::load();
    const auto plan = updates::buildRuntimeUpdatePlan(proc->definition(), engine_.snapshot(), prefs.channel);

    auto *dlg = new QDialog(this);
    dlg->setObjectName(QStringLiteral("runtimeUpdateReviewDialog"));
    dialogs::DialogTransition::attach(dlg, dialogs::Profile::Utility);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Runtime Update Review — %1").arg(plan.serverName));
    dlg->resize(680, 560);

    auto *lay = new QVBoxLayout(dlg);
    auto *hdr = new PageHeader(
        tr("Runtime Update Plan: %1").arg(plan.serverName),
        tr("%1 -> %2 · Bedrock %3 -> %4")
            .arg(plan.currentLoaderVersion, plan.proposedLoaderVersion, plan.currentBedrockVersion, plan.proposedBedrockVersion),
        dlg);
    hdr->setContextBadge(
        plan.blocked ? tr("Blocked") : (plan.pairedUpdate ? tr("Paired Runtime Update") : tr("Compatible")),
        plan.blocked ? NoticeTone::Error : NoticeTone::Info);
    hdr->setAppearance(theme_);
    lay->addWidget(hdr);

    auto *details = new QTextBrowser(dlg);
    details->setReadOnly(true);
    QStringList lines;
    lines << tr("• Current loader / BDS: %1 / %2").arg(plan.currentLoaderVersion, plan.currentBedrockVersion);
    lines << tr("• Proposed loader / BDS: %1 / %2").arg(plan.proposedLoaderVersion, plan.proposedBedrockVersion);
    lines << tr("• Companion: %1 -> %2").arg(plan.currentCompanionVersion, plan.proposedCompanionVersion);
    lines << tr("• Download size estimate: %1").arg(formatBytes(plan.estimatedDownloadBytes));
    lines << tr("• Verified backup destination: %1").arg(plan.backupLocation);
    lines << tr("• Expected downtime: %1").arg(plan.requiredDowntime);
    if (!plan.filesToChange.isEmpty())
        lines << tr("• Files updated: %1").arg(plan.filesToChange.join(QStringLiteral(", ")));
    if (!plan.affectedPlugins.isEmpty())
        lines << tr("• Affected native plugins: %1").arg(plan.affectedPlugins.join(QStringLiteral(", ")));
    if (!plan.compatibilityFindings.isEmpty()) {
        lines << QString{};
        lines << tr("Compatibility Findings:");
        for (const QString &f : plan.compatibilityFindings)
            lines << QStringLiteral("  - ") + f;
    }
    if (!plan.blockReason.isEmpty())
        lines << QStringLiteral("\nStatus: ") + plan.blockReason;
    details->setPlainText(lines.join('\n'));
    lay->addWidget(details, 1);

    auto *approveCheck = new QCheckBox(tr("I approve stopping the server, creating a verified backup, and applying this runtime update."), dlg);
    approveCheck->setObjectName(QStringLiteral("approveRuntimeUpdateCheck"));
    lay->addWidget(approveCheck);

    auto *startAfterCheck = new QCheckBox(tr("Start and verify server readiness after applying update"), dlg);
    startAfterCheck->setChecked(true);
    lay->addWidget(startAfterCheck);

    auto *resultLabel = label(tr("Endstone Manager will automatically stop the server, create a verified backup, download and verify the update, and preserve your worlds and plugins."), "caption", dlg);
    resultLabel->setWordWrap(true);
    lay->addWidget(resultLabel);

    auto *btns = new QHBoxLayout;
    auto *applyBtn = new ActionButton(tr("Create Backup & Apply Update"), QStringLiteral("updates"), true);
    applyBtn->setObjectName(QStringLiteral("applyRuntimeUpdateButton"));
    applyBtn->setEnabled(false);
    applyBtn->setAppearance(theme_, animated_);
    connect(approveCheck, &QCheckBox::toggled, applyBtn, [applyBtn, blocked = plan.blocked](bool on) {
        applyBtn->setEnabled(on && !blocked);
    });
    connect(applyBtn, &QPushButton::clicked, dlg, [this, serverId, plan, startAfterCheck, approveCheck, applyBtn, resultLabel] {
        applyBtn->setEnabled(false);
        resultLabel->setText(tr("Stopping server, creating verified backup, downloading & applying runtime update…"));
        QCoreApplication::processEvents();
        const auto snapshot = engine_.snapshot();
        const auto outcome = updates::stageAndApplyRuntimeUpdate(
            servers_, serverId, plan, snapshot, approveCheck->isChecked(), startAfterCheck->isChecked());
        resultLabel->setText(outcome.ok ? outcome.detail : outcome.error);
        rebuildOverviewCards();
        rebuildOperationLog();
        if (!outcome.ok)
            applyBtn->setEnabled(true);
    });

    btns->addStretch();
    btns->addWidget(applyBtn);
    auto *closeBtn = new ActionButton(tr("Close"));
    closeBtn->setAppearance(theme_, animated_);
    connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
    btns->addWidget(closeBtn);
    lay->addLayout(btns);
    theme_.apply(dlg);
    dlg->open();
}

void UpdatesPage::openRuntimeRollbackDialog(const QString &serverId)
{
    const auto rec = updates::loadRuntimeRollbackRecord(serverId, QString{});
    auto *dlg = new QDialog(this);
    dlg->setObjectName(QStringLiteral("runtimeRollbackDialog"));
    dialogs::DialogTransition::attach(dlg, dialogs::Profile::Confirmation);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Rollback Server Runtime"));
    dlg->resize(520, 320);
    auto *lay = new QVBoxLayout(dlg);

    auto *notice = new InlineNotice(rec.worldFormatUpgradeWarning ? NoticeTone::Warning : NoticeTone::Info, dlg);
    notice->setNotice(
        rec.worldFormatUpgradeWarning ? NoticeTone::Warning : NoticeTone::Info,
        rec.worldFormatUpgradeWarning ? tr("World Snapshot Restoration Required") : tr("Restore Pre-Update Snapshot"),
        rec.worldFormatUpgradeWarning
            ? tr("Reverting BDS from %1 to %2 restores pre-update world backup %3 and discards world saves made after the upgrade.")
                  .arg(rec.targetBedrock, rec.previousMinecraft, rec.backupId)
            : tr("Restore verified backup %1 to revert to Endstone %2 / BDS %3.")
                  .arg(rec.backupId, rec.previousEndstone, rec.previousMinecraft));
    notice->setAppearance(theme_, animated_);
    lay->addWidget(notice);

    auto *confirmWorldCheck = new QCheckBox(tr("I understand and approve restoring the pre-update world snapshot."), dlg);
    confirmWorldCheck->setVisible(rec.worldFormatUpgradeWarning);
    confirmWorldCheck->setChecked(!rec.worldFormatUpgradeWarning);
    lay->addWidget(confirmWorldCheck);

    auto *statusLbl = label({}, "caption", dlg);
    lay->addWidget(statusLbl);

    auto *btns = new QHBoxLayout;
    auto *rbBtn = new ActionButton(tr("Restore Snapshot"), QStringLiteral("backup"), true);
    rbBtn->setEnabled(confirmWorldCheck->isChecked());
    rbBtn->setAppearance(theme_, animated_);
    connect(confirmWorldCheck, &QCheckBox::toggled, rbBtn, &QPushButton::setEnabled);
    connect(rbBtn, &QPushButton::clicked, dlg, [this, serverId, confirmWorldCheck, rbBtn, statusLbl] {
        rbBtn->setEnabled(false);
        const auto res = updates::rollbackRuntimeUpdate(servers_, serverId, confirmWorldCheck->isChecked());
        statusLbl->setText(res.ok ? res.detail : res.error);
        rebuildOverviewCards();
        rebuildOperationLog();
        if (!res.ok)
            rbBtn->setEnabled(true);
    });
    btns->addStretch();
    btns->addWidget(rbBtn);
    auto *closeBtn = new ActionButton(tr("Close"));
    closeBtn->setAppearance(theme_, animated_);
    connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
    btns->addWidget(closeBtn);
    lay->addLayout(btns);
    theme_.apply(dlg);
    dlg->open();
}
