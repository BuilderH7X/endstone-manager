#include "ui/pages/CompatibilityPage.hpp"

#include "server/ServerManager.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QSaveFile>
#include <QScrollArea>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

namespace {

NoticeTone toneForStatus(content::compat::CompatibilityStatus st)
{
    using S = content::compat::CompatibilityStatus;
    switch (st) {
    case S::Compatible: return NoticeTone::Accent;
    case S::CompatibleWithWarnings:
    case S::PotentiallyIncompatible: return NoticeTone::Warning;
    case S::Incompatible: return NoticeTone::Error;
    case S::Unknown:
    case S::NotScanned:
    default: return NoticeTone::Muted;
    }
}

NoticeTone toneForSeverity(content::compat::IssueSeverity sev)
{
    using S = content::compat::IssueSeverity;
    switch (sev) {
    case S::Critical:
    case S::Error: return NoticeTone::Error;
    case S::Warning: return NoticeTone::Warning;
    case S::Notice: return NoticeTone::Info;
    case S::Info:
    default: return NoticeTone::Muted;
    }
}

QString statusGlyph(content::compat::CompatibilityStatus st)
{
    using S = content::compat::CompatibilityStatus;
    switch (st) {
    case S::Compatible: return QStringLiteral("● ");
    case S::CompatibleWithWarnings:
    case S::PotentiallyIncompatible: return QStringLiteral("▲ ");
    case S::Incompatible: return QStringLiteral("× ");
    case S::Unknown:
    case S::NotScanned:
    default: return QStringLiteral("? ");
    }
}

QWidget *makeKpiCard(const QString &title, QLabel *&valueOut, QWidget *parent)
{
    auto *card = panel("card", parent);
    card->setMinimumWidth(84);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *l = new QVBoxLayout(card);
    l->setContentsMargins(12, 8, 12, 8);
    l->setSpacing(2);
    auto *cap = label(title, "caption", card);
    valueOut = label(QStringLiteral("—"), "metric", card);
    l->addWidget(cap);
    l->addWidget(valueOut);
    return card;
}

} // namespace

CompatibilityPage::CompatibilityPage(ServerManager &manager,
                                     content::compat::CompatibilityService &service,
                                     QWidget *parent)
    : QWidget(parent), manager_(manager), service_(service)
{
    setObjectName(QStringLiteral("compatibilityPage"));
    setAttribute(Qt::WA_StyledBackground);
    buildUi();

    connect(&service_, &content::compat::CompatibilityService::scanStarted, this, [this](const QString &serverId) {
        if (serverId != currentServerId_) return;
        progressBar_->setRange(0, 0);
        progressBar_->show();
        scanBtn_->setEnabled(false);
        cancelBtn_->setVisible(true);
        scanMetaLabel_->setText(tr("Scanning server content safely off the UI thread…"));
    });
    connect(&service_, &content::compat::CompatibilityService::scanCancelled, this, [this](const QString &serverId) {
        if (serverId != currentServerId_) return;
        progressBar_->hide();
        scanBtn_->setEnabled(true);
        cancelBtn_->setVisible(false);
        scanMetaLabel_->setText(tr("Scan cancelled."));
    });
    connect(&service_, &content::compat::CompatibilityService::scanFinished, this,
            [this](const content::compat::CompatibilityReport &report) {
                if (report.serverId != currentServerId_) return;
                applyReport(report);
            });
    connect(&manager_, &ServerManager::activeChanged, this, &CompatibilityPage::refreshContext);
    refreshContext();
}

void CompatibilityPage::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 6, 4, 8);
    root->setSpacing(10);

    // Top summary row (KPI cards) + clean action bar below so narrow widths never clip
    auto *kpiRow = new QHBoxLayout;
    kpiRow->setSpacing(8);

    kpiCards_.append(makeKpiCard(tr("Items Scanned"), kpiItemsVal_, this));
    kpiCards_.append(makeKpiCard(tr("Compatible"), kpiCompatVal_, this));
    kpiCards_.append(makeKpiCard(tr("Warnings"), kpiWarnVal_, this));
    kpiCards_.append(makeKpiCard(tr("Incompatible"), kpiIncompatVal_, this));
    kpiCards_.append(makeKpiCard(tr("Total Issues"), kpiIssuesVal_, this));
    for (auto *c : kpiCards_)
        kpiRow->addWidget(c, 1);
    root->addLayout(kpiRow);

    auto *actionRow = new QHBoxLayout;
    actionRow->setSpacing(6);
    scanBtn_ = new ActionButton(tr("Scan Now"), QStringLiteral("search"), true);
    scanBtn_->setParent(this);
    scanBtn_->setObjectName(QStringLiteral("compatScanButton"));
    cancelBtn_ = new ActionButton(tr("Cancel"), QStringLiteral("close"), false);
    cancelBtn_->setParent(this);
    cancelBtn_->setObjectName(QStringLiteral("compatCancelButton"));
    cancelBtn_->setVisible(false);
    exportJsonBtn_ = new ActionButton(tr("Export JSON"), QStringLiteral("files"), false);
    exportJsonBtn_->setParent(this);
    exportJsonBtn_->setObjectName(QStringLiteral("compatExportJsonButton"));
    exportJsonBtn_->setEnabled(false);
    exportMdBtn_ = new ActionButton(tr("Export Markdown"), QStringLiteral("files"), false);
    exportMdBtn_->setParent(this);
    exportMdBtn_->setObjectName(QStringLiteral("compatExportMdButton"));
    exportMdBtn_->setEnabled(false);
    actionRow->addWidget(scanBtn_);
    actionRow->addWidget(cancelBtn_);
    actionRow->addWidget(exportJsonBtn_);
    actionRow->addWidget(exportMdBtn_);
    actionRow->addStretch(1);

    scanMetaLabel_ = label(tr("Not scanned yet"), "caption", this);
    scanMetaLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    actionRow->addWidget(scanMetaLabel_);
    root->addLayout(actionRow);

    progressBar_ = new QProgressBar(this);
    progressBar_->setObjectName(QStringLiteral("compatProgressBar"));
    progressBar_->setMaximumHeight(6);
    progressBar_->setTextVisible(false);
    progressBar_->hide();
    controls::attachSmoothProgress(progressBar_, theme_);
    root->addWidget(progressBar_);

    disclaimerNotice_ = new InlineNotice(NoticeTone::Info, this);
    disclaimerNotice_->setObjectName(QStringLiteral("compatDisclaimerNotice"));
    disclaimerNotice_->setNotice(
        NoticeTone::Info,
        tr("Static Compatibility Analysis — Runtime Behavior Unverified"),
        tr("Checks manifests, versions, dependencies, duplicate UUID/ID conflicts, file overlaps, and world activation references without executing content. Always test packs in a disposable world before production use."));
    root->addWidget(disclaimerNotice_);

    // Filters bar
    auto *filterBar = new QHBoxLayout;
    filterBar->setSpacing(8);

    searchEdit_ = new QLineEdit(this);
    searchEdit_->setObjectName(QStringLiteral("compatSearchEdit"));
    searchEdit_->setPlaceholderText(tr("Filter by name, UUID, issue code, or path…"));
    searchEdit_->setClearButtonEnabled(true);
    filterBar->addWidget(searchEdit_, 2);

    kindFilter_ = new QComboBox(this);
    kindFilter_->setObjectName(QStringLiteral("compatKindFilter"));
    kindFilter_->addItem(tr("All types"), QString{});
    kindFilter_->addItem(tr("Behavior Packs"), QStringLiteral("behavior_pack"));
    kindFilter_->addItem(tr("Resource Packs"), QStringLiteral("resource_pack"));
    kindFilter_->addItem(tr("World Packs"), QStringLiteral("world_pack"));
    kindFilter_->addItem(tr("Endstone Plugins"), QStringLiteral("endstone_plugin"));
    kindFilter_->addItem(tr("LeviLamina Mods"), QStringLiteral("levilamina_mod"));
    filterBar->addWidget(kindFilter_);

    statusFilter_ = new QComboBox(this);
    statusFilter_->setObjectName(QStringLiteral("compatStatusFilter"));
    statusFilter_->addItem(tr("All statuses"), QString{});
    statusFilter_->addItem(tr("Incompatible"), QStringLiteral("incompatible"));
    statusFilter_->addItem(tr("Potentially incompatible"), QStringLiteral("potentially_incompatible"));
    statusFilter_->addItem(tr("Warnings"), QStringLiteral("warnings"));
    statusFilter_->addItem(tr("Unknown"), QStringLiteral("unknown"));
    statusFilter_->addItem(tr("Compatible"), QStringLiteral("compatible"));
    filterBar->addWidget(statusFilter_);

    severityFilter_ = new QComboBox(this);
    severityFilter_->setObjectName(QStringLiteral("compatSeverityFilter"));
    severityFilter_->addItem(tr("Any severity"), QString{});
    severityFilter_->addItem(tr("Critical only"), QStringLiteral("critical"));
    severityFilter_->addItem(tr("Error or higher"), QStringLiteral("error"));
    severityFilter_->addItem(tr("Warning or higher"), QStringLiteral("warning"));
    filterBar->addWidget(severityFilter_);
    root->addLayout(filterBar);

    emptyState_ = new EmptyState(
        QStringLiteral("check"),
        tr("Compatibility Intelligence"),
        tr("Run a static compatibility scan to inspect installed packs, plugins, dependencies, version rules, conflicts, and world references."),
        this);
    emptyState_->setObjectName(QStringLiteral("compatEmptyState"));
    emptyState_->setPrimaryAction(tr("Run Compatibility Scan"), QStringLiteral("search"), [this] { startScan(true); });
    root->addWidget(emptyState_, 1);

    resultsHost_ = new QWidget(this);
    auto *resLayout = new QVBoxLayout(resultsHost_);
    resLayout->setContentsMargins(0, 0, 0, 0);

    splitter_ = new QSplitter(Qt::Horizontal, resultsHost_);
    splitter_->setObjectName(QStringLiteral("compatSplitter"));
    splitter_->setChildrenCollapsible(false);

    itemList_ = new QListWidget(splitter_);
    itemList_->setObjectName(QStringLiteral("compatItemList"));
    itemList_->setMinimumWidth(250);
    itemList_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    itemList_->setTextElideMode(Qt::ElideRight);
    itemList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    itemList_->setUniformItemSizes(false);
    itemList_->setSpacing(2);
    controls::enhanceTree(itemList_, theme_);
    splitter_->addWidget(itemList_);

    detailScroll_ = new QScrollArea(splitter_);
    detailScroll_->setWidgetResizable(true);
    detailScroll_->setMinimumWidth(340);
    detailScroll_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    detailScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    detailScroll_->viewport()->setAutoFillBackground(false);
    detailHost_ = new QWidget(detailScroll_);
    detailHost_->setObjectName(QStringLiteral("compatDetailHost"));
    detailHost_->setAttribute(Qt::WA_StyledBackground);
    detailHost_->setMinimumWidth(0);
    detailLayout_ = new QVBoxLayout(detailHost_);
    detailLayout_->setContentsMargins(14, 10, 14, 14);
    detailLayout_->setSpacing(10);
    detailScroll_->setWidget(detailHost_);
    splitter_->addWidget(detailScroll_);

    splitter_->setStretchFactor(0, 4);
    splitter_->setStretchFactor(1, 6);
    splitter_->setSizes({360, 560});
    resLayout->addWidget(splitter_, 1);
    resultsHost_->hide();
    root->addWidget(resultsHost_, 1);

    connect(scanBtn_, &QPushButton::clicked, this, [this] { startScan(true); });
    connect(cancelBtn_, &QPushButton::clicked, this, [this] { cancelScan(); });
    connect(exportJsonBtn_, &QPushButton::clicked, this, [this] { exportReport(false); });
    connect(exportMdBtn_, &QPushButton::clicked, this, [this] { exportReport(true); });
    connect(searchEdit_, &QLineEdit::textChanged, this, [this] { rebuildItemList(); });
    connect(kindFilter_, &QComboBox::currentIndexChanged, this, [this] { rebuildItemList(); });
    connect(statusFilter_, &QComboBox::currentIndexChanged, this, [this] { rebuildItemList(); });
    connect(severityFilter_, &QComboBox::currentIndexChanged, this, [this] { rebuildItemList(); });
    connect(itemList_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *cur, QListWidgetItem *) {
        if (!cur) {
            clearDetails();
            return;
        }
        selectedItemId_ = cur->data(Qt::UserRole).toString();
        renderSelectedItem(selectedItemId_);
    });
}

void CompatibilityPage::refreshContext()
{
    auto *srv = manager_.active();
    const QString nextId = srv ? srv->definition().id : QString{};
    if (nextId != currentServerId_) {
        currentServerId_ = nextId;
        selectedItemId_.clear();
        hasReport_ = false;
        currentReport_ = {};
        if (const auto *cached = !currentServerId_.isEmpty() ? service_.lastReport(currentServerId_) : nullptr) {
            applyReport(*cached);
        } else {
            updateSummaryPills(nullptr);
            resultsHost_->hide();
            emptyState_->show();
            exportJsonBtn_->setEnabled(false);
            exportMdBtn_->setEnabled(false);
            scanBtn_->setEnabled(!currentServerId_.isEmpty());
            cancelBtn_->setVisible(false);
            progressBar_->hide();
            scanMetaLabel_->setText(currentServerId_.isEmpty()
                ? tr("Select a server to scan")
                : tr("Not scanned yet"));
        }
    }
}

void CompatibilityPage::startScan(bool force)
{
    auto *srv = manager_.active();
    if (!srv) {
        if (notify) notify(tr("Select a server before running a compatibility scan."));
        return;
    }
    const QJsonArray companionPlugins = srv->companion().supports(QStringLiteral("plugins"))
        ? srv->companion().plugins() : QJsonArray{};
    currentServerId_ = srv->definition().id;
    service_.requestScan(srv->definition(), companionPlugins, force);
}

void CompatibilityPage::cancelScan()
{
    service_.cancelScan();
}

void CompatibilityPage::applyReport(const content::compat::CompatibilityReport &report)
{
    currentReport_ = report;
    hasReport_ = true;
    progressBar_->hide();
    scanBtn_->setEnabled(true);
    cancelBtn_->setVisible(false);
    exportJsonBtn_->setEnabled(true);
    exportMdBtn_->setEnabled(true);
    updateSummaryPills(&report);

    scanMetaLabel_->setText(tr("Scanned %1 items · %2 issues · %3 ms")
        .arg(report.totalItems())
        .arg(report.totalIssues())
        .arg(report.durationMs));

    if (report.items.isEmpty()) {
        resultsHost_->hide();
        emptyState_->show();
        emptyState_->setState(QStringLiteral("check"), tr("No installed content found"),
            tr("This server has no installed behavior packs, resource packs, plugins, or mods to scan yet."));
    } else {
        emptyState_->hide();
        resultsHost_->show();
        updateResponsiveLayout();
        rebuildItemList();
    }
}

void CompatibilityPage::updateSummaryPills(const content::compat::CompatibilityReport *report)
{
    if (!report) {
        kpiItemsVal_->setText(QStringLiteral("—"));
        kpiCompatVal_->setText(QStringLiteral("—"));
        kpiWarnVal_->setText(QStringLiteral("—"));
        kpiIncompatVal_->setText(QStringLiteral("—"));
        kpiIssuesVal_->setText(QStringLiteral("—"));
        return;
    }
    kpiItemsVal_->setText(QString::number(report->totalItems()));
    kpiCompatVal_->setText(QString::number(report->compatibleCount()));
    kpiWarnVal_->setText(QString::number(report->warningItemCount() + report->potentiallyIncompatibleCount()));
    kpiIncompatVal_->setText(QString::number(report->incompatibleCount()));
    kpiIssuesVal_->setText(QString::number(report->totalIssues()));
}

void CompatibilityPage::rebuildItemList()
{
    itemList_->blockSignals(true);
    itemList_->clear();

    if (!hasReport_) {
        itemList_->blockSignals(false);
        clearDetails();
        return;
    }

    const QString query = searchEdit_->text().trimmed().toLower();
    const QString kindKey = kindFilter_->currentData().toString();
    const QString statKey = statusFilter_->currentData().toString();
    const QString sevKey = severityFilter_->currentData().toString();

    int restoreRow = -1;
    for (const auto &item : currentReport_.items) {
        if (!kindKey.isEmpty() && content::compat::contentKindKey(item.kind) != kindKey)
            continue;
        if (!statKey.isEmpty() && content::compat::statusKey(item.status) != statKey)
            continue;
        if (sevKey == QLatin1String("critical") && item.criticalCount() == 0)
            continue;
        if (sevKey == QLatin1String("error") && item.criticalCount() == 0 && item.errorCount() == 0)
            continue;
        if (sevKey == QLatin1String("warning") && item.criticalCount() == 0 && item.errorCount() == 0 && item.warningCount() == 0)
            continue;
        if (!query.isEmpty()) {
            bool match = item.name.toLower().contains(query)
                || item.uuid.toLower().contains(query)
                || item.path.toLower().contains(query)
                || item.version.toLower().contains(query);
            if (!match) {
                for (const auto &iss : item.issues) {
                    if (iss.code.toLower().contains(query) || iss.title.toLower().contains(query)) {
                        match = true;
                        break;
                    }
                }
            }
            if (!match) continue;
        }

        const QString issueTag = item.issues.isEmpty()
            ? tr("0 issues")
            : tr("%1 issue(s)").arg(item.issues.size());
        const QString verTag = item.version.isEmpty() ? QString{} : QStringLiteral(" v%1").arg(item.version);
        const QString line1 = QStringLiteral("%1%2%3").arg(statusGlyph(item.status), item.name, verTag);
        const QString line2 = QStringLiteral("%1  ·  %2  ·  %3")
            .arg(content::compat::contentKindLabel(item.kind), content::compat::statusLabel(item.status), issueTag);

        auto *row = new QListWidgetItem(line1 + '\n' + line2, itemList_);
        row->setData(Qt::UserRole, item.id);
        row->setToolTip(item.path);
        if (item.id == selectedItemId_)
            restoreRow = itemList_->count() - 1;
    }

    itemList_->blockSignals(false);
    if (itemList_->count() == 0) {
        clearDetails();
        auto *none = label(tr("No scanned items match the current filters."), "caption", detailHost_);
        detailLayout_->insertWidget(0, none);
        return;
    }
    const int targetRow = restoreRow >= 0 ? restoreRow : 0;
    itemList_->setCurrentRow(targetRow);
    selectedItemId_ = itemList_->item(targetRow)->data(Qt::UserRole).toString();
    renderSelectedItem(selectedItemId_);
}

void CompatibilityPage::clearDetails()
{
    while (QLayoutItem *child = detailLayout_->takeAt(0)) {
        if (QWidget *w = child->widget())
            w->deleteLater();
        delete child;
    }
}

void CompatibilityPage::renderSelectedItem(const QString &itemId)
{
    clearDetails();
    const auto it = std::find_if(currentReport_.items.cbegin(), currentReport_.items.cend(),
        [&itemId](const content::compat::CompatibilityItemReport &i) { return i.id == itemId; });
    if (it == currentReport_.items.cend()) {
        detailLayout_->addStretch(1);
        return;
    }
    const auto &item = *it;

    // Header block
    auto *hdrCard = panel("card", detailHost_);
    auto *hdr = new QVBoxLayout(hdrCard);
    hdr->setContentsMargins(14, 12, 14, 12);
    hdr->setSpacing(6);

    auto *titleRow = new QHBoxLayout;
    auto *title = label(item.name, "section", hdrCard);
    title->setWordWrap(true);
    titleRow->addWidget(title, 1);
    auto *badge = new StatusBadge(content::compat::statusLabel(item.status), toneForStatus(item.status), hdrCard);
    badge->setAppearance(theme_);
    titleRow->addWidget(badge);
    hdr->addLayout(titleRow);

    const QString meta = QStringLiteral("%1 · %2 · %3")
        .arg(content::compat::contentKindLabel(item.kind),
             item.version.isEmpty() ? tr("Version unspecified") : QStringLiteral("v") + item.version,
             content::compat::confidenceLabel(item.confidence));
    auto *metaLbl = label(meta, "caption", hdrCard);
    metaLbl->setWordWrap(true);
    hdr->addWidget(metaLbl);

    auto *sumLbl = label(item.summary, "body", hdrCard);
    sumLbl->setWordWrap(true);
    hdr->addWidget(sumLbl);

    if (!item.path.isEmpty()) {
        auto *pathLbl = label(item.path, "caption", hdrCard);
        pathLbl->setWordWrap(true);
        hdr->addWidget(pathLbl);
    }

    auto *btnRow = new QHBoxLayout;
    btnRow->setSpacing(6);
    if (!item.path.isEmpty()) {
        auto *openFolder = new ActionButton(tr("Open Folder"), QStringLiteral("files"), false);
        openFolder->setParent(hdrCard);
        openFolder->setAppearance(theme_, animated_);
        connect(openFolder, &QPushButton::clicked, this, [path = item.path] {
            const QFileInfo fi(path);
            const QString target = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
            QDesktopServices::openUrl(QUrl::fromLocalFile(target));
        });
        btnRow->addWidget(openFolder);
    }
    auto *copyBtn = new ActionButton(tr("Copy Diagnostics"), QStringLiteral("files"), false);
    copyBtn->setParent(hdrCard);
    copyBtn->setAppearance(theme_, animated_);
    connect(copyBtn, &QPushButton::clicked, this, [this, item] {
        if (auto *cb = QApplication::clipboard())
            cb->setText(QString::fromUtf8(QJsonDocument(item.toJson()).toJson(QJsonDocument::Indented)));
        SoundManager::feedback(this, "ui/copy");
        if (notify) notify(tr("Copied diagnostics for %1.").arg(item.name));
    });
    btnRow->addWidget(copyBtn);
    auto *rescanBtn = new ActionButton(tr("Rescan"), QStringLiteral("restart"), false);
    rescanBtn->setParent(hdrCard);
    rescanBtn->setAppearance(theme_, animated_);
    connect(rescanBtn, &QPushButton::clicked, this, [this] { startScan(true); });
    btnRow->addWidget(rescanBtn);
    btnRow->addStretch(1);
    hdr->addLayout(btnRow);
    detailLayout_->addWidget(hdrCard);

    if (!item.dependencies.isEmpty() || !item.conflictsWith.isEmpty() || !item.activeInWorlds.isEmpty()) {
        auto *relCard = panel("card", detailHost_);
        auto *rel = new QVBoxLayout(relCard);
        rel->setContentsMargins(14, 10, 14, 10);
        rel->setSpacing(4);
        if (!item.activeInWorlds.isEmpty()) {
            auto *w = label(tr("Active in worlds: %1").arg(item.activeInWorlds.join(QStringLiteral(", "))), "caption", relCard);
            w->setWordWrap(true);
            rel->addWidget(w);
        }
        if (!item.dependencies.isEmpty()) {
            auto *d = label(tr("Dependencies: %1").arg(item.dependencies.join(QStringLiteral(", "))), "caption", relCard);
            d->setWordWrap(true);
            rel->addWidget(d);
        }
        if (!item.conflictsWith.isEmpty()) {
            auto *c = label(tr("Conflicts: %1").arg(item.conflictsWith.join(QStringLiteral("; "))), "caption", relCard);
            c->setWordWrap(true);
            rel->addWidget(c);
        }
        detailLayout_->addWidget(relCard);
    }

    if (item.issues.isEmpty()) {
        auto *okNotice = new InlineNotice(NoticeTone::Accent, detailHost_);
        okNotice->setNotice(NoticeTone::Accent,
            tr("No static issues detected"),
            tr("Manifest structure, version compatibility, dependencies, and conflict checks passed. Runtime gameplay behavior remains unverified until tested on the server."));
        okNotice->setAppearance(theme_, animated_);
        detailLayout_->addWidget(okNotice);
    } else {
        auto *issHdr = label(tr("Diagnostics (%1)").arg(item.issues.size()), "section", detailHost_);
        detailLayout_->addWidget(issHdr);
        for (const auto &iss : item.issues) {
            auto *card = panel("card", detailHost_);
            auto *cl = new QVBoxLayout(card);
            cl->setContentsMargins(12, 10, 12, 10);
            cl->setSpacing(4);

            auto *top = new QHBoxLayout;
            auto *stBadge = new StatusBadge(content::compat::severityLabel(iss.severity), toneForSeverity(iss.severity), card);
            stBadge->setAppearance(theme_);
            top->addWidget(stBadge);
            auto *itTitle = label(iss.title, "smallStrong", card);
            itTitle->setWordWrap(true);
            top->addWidget(itTitle, 1);
            top->addWidget(label(iss.code, "caption", card));
            cl->addLayout(top);

            if (!iss.explanation.isEmpty()) {
                auto *exp = label(iss.explanation, "body", card);
                exp->setWordWrap(true);
                cl->addWidget(exp);
            }
            if (!iss.expectedValue.isEmpty() || !iss.actualValue.isEmpty()) {
                auto *cmp = label(tr("Expected: %1  ·  Actual: %2").arg(iss.expectedValue, iss.actualValue), "caption", card);
                cmp->setWordWrap(true);
                cl->addWidget(cmp);
            }
            if (!iss.filePath.isEmpty()) {
                const QString loc = iss.fieldPath.isEmpty()
                    ? iss.filePath
                    : QStringLiteral("%1 (%2)").arg(iss.filePath, iss.fieldPath);
                auto *locLbl = label(tr("Location: %1").arg(loc), "caption", card);
                locLbl->setWordWrap(true);
                cl->addWidget(locLbl);
            }
            if (!iss.impact.isEmpty()) {
                auto *imp = label(tr("Impact: %1").arg(iss.impact), "caption", card);
                imp->setWordWrap(true);
                cl->addWidget(imp);
            }
            if (!iss.recommendedAction.isEmpty()) {
                auto *rec = label(tr("Recommended fix: %1").arg(iss.recommendedAction), "smallStrong", card);
                rec->setWordWrap(true);
                cl->addWidget(rec);
            }
            detailLayout_->addWidget(card);
        }
    }

    detailLayout_->addStretch(1);
}

void CompatibilityPage::exportReport(bool markdown)
{
    if (!hasReport_) return;
    const QString filter = markdown
        ? tr("Markdown files (*.md)")
        : tr("JSON files (*.json)");
    const QString suggested = QStringLiteral("compatibility-report-%1.%2")
        .arg(currentReport_.serverName.isEmpty() ? QStringLiteral("server") : currentReport_.serverName.toLower().replace(' ', '-'),
             markdown ? QStringLiteral("md") : QStringLiteral("json"));
    const QString path = QFileDialog::getSaveFileName(this, tr("Export Compatibility Report"), suggested, filter);
    if (path.isEmpty()) return;

    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        if (notify) notify(tr("Could not save report: %1").arg(out.errorString()));
        return;
    }
    const QByteArray bytes = markdown
        ? currentReport_.toMarkdown().toUtf8()
        : QJsonDocument(currentReport_.toJson()).toJson(QJsonDocument::Indented);
    out.write(bytes);
    if (!out.commit()) {
        if (notify) notify(tr("Failed to write report: %1").arg(out.errorString()));
        return;
    }
    SoundManager::feedback(this, "files/saved");
    if (notify) notify(tr("Compatibility report exported to %1").arg(QFileInfo(path).fileName()));
}

void CompatibilityPage::updateResponsiveLayout()
{
    if (!splitter_) return;
    const bool vertical = width() < 780;
    const Qt::Orientation desired = vertical ? Qt::Vertical : Qt::Horizontal;
    if (splitter_->orientation() != desired) {
        splitter_->setOrientation(desired);
        if (vertical) {
            detailScroll_->setMinimumWidth(0);
            itemList_->setMinimumWidth(0);
            splitter_->setSizes({200, qMax(240, height() - 320)});
        } else {
            itemList_->setMinimumWidth(250);
            detailScroll_->setMinimumWidth(340);
            const int total = qMax(600, splitter_->width());
            splitter_->setSizes({total * 2 / 5, total * 3 / 5});
        }
    } else if (!vertical && splitter_->sizes().size() == 2 && splitter_->sizes()[1] < 340) {
        const int total = qMax(600, splitter_->width());
        splitter_->setSizes({total * 2 / 5, total * 3 / 5});
    }
}

void CompatibilityPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateResponsiveLayout();
}

void CompatibilityPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshContext();
    updateResponsiveLayout();
}

void CompatibilityPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (disclaimerNotice_) disclaimerNotice_->setAppearance(theme, animated);
    if (scanBtn_) scanBtn_->setAppearance(theme, animated);
    if (cancelBtn_) cancelBtn_->setAppearance(theme, animated);
    if (exportJsonBtn_) exportJsonBtn_->setAppearance(theme, animated);
    if (exportMdBtn_) exportMdBtn_->setAppearance(theme, animated);
    if (emptyState_) emptyState_->setAppearance(theme, animated);
    if (itemList_) controls::enhanceTree(itemList_, theme);
    if (hasReport_ && !selectedItemId_.isEmpty())
        renderSelectedItem(selectedItemId_);
}
