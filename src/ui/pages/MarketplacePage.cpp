#include "ui/pages/MarketplacePage.hpp"
#include "content/BedrockPacks.hpp"
#include "content/ImportReview.hpp"
#include "content/PackageArchive.hpp"
#include "content/Plugins.hpp"
#include "monitoring/ResourceSample.hpp"
#include "server/ServerManager.hpp"
#include "services/Diagnostics.hpp"
#include "services/LeviLaminaPlan.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/DownloadQueue.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

using namespace marketplace;

namespace {
QString defaultCacheRoot()
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(appData.isEmpty() ? QDir::tempPath() : appData).filePath("marketplace-cache");
}

NoticeTone compatibilityTone(CompatibilityStatus status)
{
    switch (status) {
    case CompatibilityStatus::Compatible: return NoticeTone::Accent;
    case CompatibilityStatus::Incompatible: return NoticeTone::Error;
    case CompatibilityStatus::CompatibleWithWarnings:
    case CompatibilityStatus::DependencyRequired:
    case CompatibilityStatus::RequiresExperimental:
    case CompatibilityStatus::ManualReviewRequired: return NoticeTone::Warning;
    case CompatibilityStatus::NotTestedOnVersion:
    case CompatibilityStatus::UnknownCompatibility:
    default: return NoticeTone::Info;
    }
}

QString formatDownloads(qint64 count)
{
    if (count < 0) return {};
    if (count >= 1000000) return QStringLiteral("%1M").arg(count / 1000000.0, 0, 'f', 1);
    if (count >= 1000) return QStringLiteral("%1k").arg(count / 1000.0, 0, 'f', 1);
    return QString::number(count);
}
} // namespace

MarketplacePage::MarketplacePage(ServerManager &manager, const QString &cacheDirectory, QWidget *parent)
    : MarketplacePage(manager, cacheDirectory, nullptr, parent)
{
}

MarketplacePage::MarketplacePage(ServerManager &manager,
                                 const QString &cacheDirectory,
                                 content::ContentInventoryService *inventory,
                                 QWidget *parent)
    : QWidget(parent)
    , manager_(manager)
    , service_(cacheDirectory.isEmpty() ? defaultCacheRoot() : cacheDirectory, this)
    , inventory_(inventory ? inventory : new content::ContentInventoryService(this))
{
    setObjectName("marketplacePage");
    if (inventory == nullptr && !cacheDirectory.isEmpty())
        inventory_->setCacheDirectory(cacheDirectory);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName("marketplaceStack");
    catalogView_ = buildCatalogView();
    detailView_ = buildDetailView();
    stack_->addWidget(catalogView_);
    stack_->addWidget(detailView_);
    outer->addWidget(stack_, 1);

    searchDebounce_.setSingleShot(true);
    searchDebounce_.setInterval(260);
    connect(&searchDebounce_, &QTimer::timeout, this, [this] {
        currentPage_ = 0;
        const QString trimmed = searchEdit_->text().trimmed();
        for (auto it = quickTagPills_.cbegin(); it != quickTagPills_.cend(); ++it)
            it.value()->setPrimary(trimmed.compare(it.key(), Qt::CaseInsensitive) == 0);
        applyFiltersAndRender();
        const QString prov = providerFilter_->currentData().toString();
        const auto cfg = service_.loadConfig();
        if (cfg.offlineMode)
            return;
        if (trimmed.isEmpty()) {
            if (hadRemoteSearch_ && shouldTriggerRemoteQuery(prov)) {
                hadRemoteSearch_ = false;
                refresh(true);
            }
            return;
        }
        if (shouldTriggerRemoteQuery(prov)) {
            hadRemoteSearch_ = true;
            refresh(true);
        }
    });

    connect(inventory_, &content::ContentInventoryService::snapshotReady, this,
        [this](const QString &serverId, quint64) {
            auto *active = manager_.active();
            if (!active || active->definition().id != serverId)
                return;
            if (const auto *snap = inventory_->cached(serverId)) {
                if (applyCachedInventorySnapshot(*snap)) {
                    applyFiltersAndRender();
                    if (stack_->currentWidget() == detailView_)
                        renderDetails();
                }
            }
        });

    connect(&service_, &MarketplaceService::searchFinished, this, [this](quint64) {
        searching_ = false;
        loadingMore_ = false;
        refreshBtn_->setEnabled(true);
        if (loadMoreBtn_) {
            loadMoreBtn_->setLoading(false);
            loadMoreBtn_->setText(tr("Load More"));
        }
        lastRenderSignature_.clear();
        refreshInstalledSnapshot(true);
        applyFiltersAndRender();
        updateProviderBanner();
    });

    connect(&service_, &MarketplaceService::detailsLoaded, this, [this](const MarketplaceListing &detailed, const QString &err) {
        if (detailed.id != activeDetail_.id || detailed.provider != activeDetail_.provider)
            return;
        activeDetail_ = detailed;
        renderDetails();
        if (!err.isEmpty() && detailNotice_) {
            detailNotice_->setNotice(NoticeTone::Warning, tr("Release details note"), err);
            detailNotice_->show();
        }
    });

    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        lastRenderSignature_.clear();
        refreshInstalledSnapshot(true);
        applyFiltersAndRender();
        if (stack_->currentWidget() == detailView_)
            renderDetails();
    });

    setAppearance(theme_, animated_);
    updateProviderBanner();
}

QWidget *MarketplacePage::buildCatalogView()
{
    auto *page = new QWidget(stack_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(8);

    // Search + primary actions bar
    auto *topBar = new QHBoxLayout;
    topBar->setSpacing(8);
    searchEdit_ = new QLineEdit;
    searchEdit_->setObjectName("marketplaceSearchEdit");
    searchEdit_->setPlaceholderText(tr("Search plugins, mods, add-ons, worlds and authors…"));
    searchEdit_->setAccessibleName(tr("Search marketplace"));
    searchEdit_->setClearButtonEnabled(true);
    topBar->addWidget(searchEdit_, 1);

    refreshBtn_ = new ActionButton(tr("Refresh"), "restart");
    refreshBtn_->setObjectName("marketplaceRefreshBtn");
    addRepoBtn_ = new ActionButton(tr("Add GitHub Repo…"), "plugins");
    addRepoBtn_->setObjectName("marketplaceAddRepoBtn");
    downloadsBtn_ = new ActionButton(tr("Downloads…"), "download");
    downloadsBtn_->setObjectName("marketplaceDownloadsBtn");
    settingsBtn_ = new ActionButton(tr("Settings…"), "settings");
    settingsBtn_->setObjectName("marketplaceSettingsBtn");
    topBar->addWidget(refreshBtn_);
    topBar->addWidget(addRepoBtn_);
    topBar->addWidget(downloadsBtn_);
    topBar->addWidget(settingsBtn_);
    layout->addLayout(topBar);

    providerStripWidget_ = new QWidget(page);
    providerStripWidget_->setObjectName("marketplaceProviderStrip");
    auto *providerStripLayout = new QHBoxLayout(providerStripWidget_);
    providerStripLayout->setContentsMargins(0, 0, 0, 0);
    providerStripLayout->setSpacing(6);
    const auto addProviderPill = [&](const QString &labelText, const QString &key, const QString &icon) {
        auto *pill = new ActionButton(labelText, icon, key.isEmpty());
        pill->setObjectName(QStringLiteral("providerPill_%1").arg(key.isEmpty() ? QStringLiteral("all") : key));
        connect(pill, &QPushButton::clicked, this, [this, key] { selectProvider(key); });
        providerStripLayout->addWidget(pill);
        providerPills_.insert(key, pill);
    };
    addProviderPill(tr("All Sources"), {}, "search");
    for (const auto &cap : service_.allCapabilities())
        addProviderPill(cap.displayName, cap.key, cap.key == "github" ? "download" : "plugins");
    providerStripLayout->addStretch();
    layout->addWidget(providerStripWidget_);

    // Filters + Sort bar
    auto *filterBar = new QHBoxLayout;
    filterBar->setSpacing(8);
    providerFilter_ = new QComboBox(page);
    providerFilter_->setObjectName("marketplaceProviderFilter");
    providerFilter_->setAccessibleName(tr("Provider filter"));
    providerFilter_->addItem(tr("All providers"), QString{});
    for (const auto &cap : service_.allCapabilities())
        providerFilter_->addItem(cap.displayName, cap.key);

    kindFilter_ = new QComboBox(page);
    kindFilter_->setObjectName("marketplaceKindFilter");
    kindFilter_->setAccessibleName(tr("Content type filter"));
    for (int k = 0; k <= static_cast<int>(ContentKind::UtilityTool); ++k) {
        const auto kind = static_cast<ContentKind>(k);
        kindFilter_->addItem(contentKindLabel(kind), k);
    }

    categoryFilter_ = new QComboBox(page);
    categoryFilter_->setObjectName("marketplaceCategoryFilter");
    categoryFilter_->setAccessibleName(tr("Category filter"));
    for (int c = 0; c <= static_cast<int>(ContentCategory::DevelopmentTools); ++c) {
        const auto cat = static_cast<ContentCategory>(c);
        categoryFilter_->addItem(categoryLabel(cat), c);
    }

    sortCombo_ = new QComboBox(page);
    sortCombo_->setObjectName("marketplaceSortCombo");
    sortCombo_->setAccessibleName(tr("Sort order"));
    sortCombo_->addItem(tr("Sort: Relevance"), static_cast<int>(SortOrder::Relevance));
    sortCombo_->addItem(tr("Sort: Recently updated"), static_cast<int>(SortOrder::Updated));
    sortCombo_->addItem(tr("Sort: Downloads"), static_cast<int>(SortOrder::Downloads));
    sortCombo_->addItem(tr("Sort: Trending (this week)"), static_cast<int>(SortOrder::PopularWeek));
    sortCombo_->addItem(tr("Sort: Top (this month)"), static_cast<int>(SortOrder::PopularMonth));
    sortCombo_->addItem(tr("Sort: Name"), static_cast<int>(SortOrder::Name));

    compatibleOnly_ = new QCheckBox(tr("Compatible only"), page);
    compatibleOnly_->setObjectName("marketplaceCompatibleOnly");
    installedOnly_ = new QCheckBox(tr("Installed"), page);
    installedOnly_->setObjectName("marketplaceInstalledOnly");

    providerFilter_->hide();
    categoryFilter_->hide();
    filterBar->addWidget(kindFilter_);
    filterBar->addWidget(sortCombo_);
    filterBar->addWidget(compatibleOnly_);
    filterBar->addWidget(installedOnly_);
    filterBar->addStretch();
    layout->addLayout(filterBar);

    categoryStripWidget_ = new QWidget(page);
    categoryStripWidget_->setObjectName("marketplaceCategoryStrip");
    auto *catStripLayout = new QHBoxLayout(categoryStripWidget_);
    catStripLayout->setContentsMargins(0, 0, 0, 0);
    catStripLayout->setSpacing(6);
    const QList<QPair<QString, int>> quickCats{
        {tr("All Categories"), static_cast<int>(ContentCategory::All)},
        {tr("Endstone Plugins"), static_cast<int>(ContentCategory::EndstonePlugins)},
        {tr("LeviLamina Mods"), static_cast<int>(ContentCategory::LeviLaminaMods)},
        {tr("Add-ons"), static_cast<int>(ContentCategory::Addons)},
        {tr("Resource Packs"), static_cast<int>(ContentCategory::ResourcePacks)},
        {tr("Worlds"), static_cast<int>(ContentCategory::Worlds)},
        {tr("Performance"), static_cast<int>(ContentCategory::Performance)}
    };
    for (const auto &entry : quickCats) {
        auto *pill = new ActionButton(entry.first, {}, entry.second == static_cast<int>(ContentCategory::All));
        pill->setObjectName(QStringLiteral("categoryPill_%1").arg(entry.second));
        connect(pill, &QPushButton::clicked, this, [this, catVal = entry.second] {
            const int idx = categoryFilter_->findData(catVal);
            if (idx >= 0) categoryFilter_->setCurrentIndex(idx);
        });
        catStripLayout->addWidget(pill);
        categoryPills_.insert(entry.second, pill);
    }
    catStripLayout->addStretch();
    layout->addWidget(categoryStripWidget_);

    quickTagsWidget_ = new QWidget(page);
    quickTagsWidget_->setObjectName("marketplaceQuickTags");
    auto *tagsLayout = new QHBoxLayout(quickTagsWidget_);
    tagsLayout->setContentsMargins(0, 0, 0, 0);
    tagsLayout->setSpacing(6);
    tagsLayout->addWidget(label(tr("Popular:"), "muted", quickTagsWidget_));
    const QList<QPair<QString, QString>> quickTags{
        {tr("Furniture"), QStringLiteral("furniture")},
        {tr("Backpacks"), QStringLiteral("backpack")},
        {tr("Weapons"), QStringLiteral("weapon")},
        {tr("Guns"), QStringLiteral("guns")},
        {tr("Zombies"), QStringLiteral("zombie")},
        {tr("Shaders"), QStringLiteral("shader")},
        {tr("Vehicles"), QStringLiteral("vehicle")},
        {tr("SkyBlock"), QStringLiteral("skyblock")}
    };
    for (const auto &tag : quickTags) {
        auto *chip = new ActionButton(tag.first, {}, false);
        chip->setObjectName(QStringLiteral("quickTag_%1").arg(tag.second));
        connect(chip, &QPushButton::clicked, this, [this, qVal = tag.second] {
            searchDebounce_.stop();
            const bool active = searchEdit_->text().trimmed().compare(qVal, Qt::CaseInsensitive) == 0;
            {
                const QSignalBlocker block(searchEdit_);
                searchEdit_->setText(active ? QString{} : qVal);
            }
            for (auto it = quickTagPills_.cbegin(); it != quickTagPills_.cend(); ++it)
                it.value()->setPrimary(!active && it.key() == qVal);
            currentPage_ = 0;
            applyFiltersAndRender();
            const QString prov = providerFilter_->currentData().toString();
            if (!service_.loadConfig().offlineMode && shouldTriggerRemoteQuery(prov)) {
                hadRemoteSearch_ = !active;
                refresh(true);
            }
        });
        tagsLayout->addWidget(chip);
        quickTagPills_.insert(tag.second, chip);
    }
    tagsLayout->addStretch();
    layout->addWidget(quickTagsWidget_);

    curseForgeSetupPanel_ = panel("card", page);
    curseForgeSetupPanel_->setObjectName("curseForgeSetupPanel");
    curseForgeSetupPanel_->hide();
    auto *cfLayout = new QVBoxLayout(curseForgeSetupPanel_);
    cfLayout->setContentsMargins(14, 12, 14, 12);
    cfLayout->setSpacing(8);
    cfLayout->addWidget(label(tr("Connect your personal CurseForge API key"), "section", curseForgeSetupPanel_));
    auto *cfDesc = label(tr("CurseForge requires an official v1 x-api-key header. Endstone Manager never embeds a hardcoded key — enter your own key from console.curseforge.com to search and install Bedrock add-ons and worlds."), "caption", curseForgeSetupPanel_);
    cfDesc->setWordWrap(true);
    cfLayout->addWidget(cfDesc);
    auto *cfRow = new QHBoxLayout;
    cfRow->setSpacing(8);
    cfInlineKeyEdit_ = new QLineEdit(curseForgeSetupPanel_);
    cfInlineKeyEdit_->setObjectName("curseForgeInlineApiKeyEdit");
    cfInlineKeyEdit_->setEchoMode(QLineEdit::Password);
    cfInlineKeyEdit_->setPlaceholderText(tr("Paste CurseForge v1 x-api-key…"));
    cfTestKeyBtn_ = new ActionButton(tr("Test Connection"), "restart", false);
    cfTestKeyBtn_->setObjectName("curseForgeTestKeyBtn");
    cfSaveKeyBtn_ = new ActionButton(tr("Save & Connect"), "start", true);
    cfSaveKeyBtn_->setObjectName("curseForgeSaveKeyBtn");
    cfGetKeyBtn_ = new ActionButton(tr("Get API Key…"), "search", false);
    cfGetKeyBtn_->setObjectName("curseForgeGetKeyBtn");
    cfRow->addWidget(cfInlineKeyEdit_, 1);
    cfRow->addWidget(cfTestKeyBtn_);
    cfRow->addWidget(cfSaveKeyBtn_);
    cfRow->addWidget(cfGetKeyBtn_);
    cfLayout->addLayout(cfRow);
    cfTestStatus_ = label({}, "caption", curseForgeSetupPanel_);
    cfTestStatus_->setObjectName("curseForgeTestStatus");
    cfTestStatus_->setWordWrap(true);
    cfTestStatus_->hide();
    cfLayout->addWidget(cfTestStatus_);
    layout->addWidget(curseForgeSetupPanel_);

    connect(cfTestKeyBtn_, &QPushButton::clicked, this, [this] {
        const QString key = cfInlineKeyEdit_->text().trimmed();
        if (key.isEmpty()) {
            cfTestStatus_->setText(tr("Enter a personal CurseForge v1 x-api-key to test."));
            cfTestStatus_->show();
            return;
        }
        cfTestKeyBtn_->setEnabled(false);
        cfTestStatus_->setText(tr("Testing CurseForge API key…"));
        cfTestStatus_->show();
        service_.testCurseForgeKey(key, this, [this](bool ok, const QString &message) {
            if (cfTestKeyBtn_) cfTestKeyBtn_->setEnabled(true);
            if (cfTestStatus_) {
                cfTestStatus_->setText(ok ? tr("✓ %1").arg(message) : tr("✗ %1").arg(message));
                cfTestStatus_->show();
            }
        });
    });
    connect(cfSaveKeyBtn_, &QPushButton::clicked, this, [this] {
        const QString key = cfInlineKeyEdit_->text().trimmed();
        if (key.isEmpty()) return;
        auto cfg = service_.loadConfig();
        cfg.curseForgeApiKey = key;
        service_.saveConfig(cfg);
        service_.setProviderEnabled(ProviderId::CurseForge, true);
        cfInlineKeyEdit_->clear();
        if (cfTestStatus_) cfTestStatus_->hide();
        updateProviderBanner();
        refresh(true);
    });
    connect(cfGetKeyBtn_, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://console.curseforge.com/")));
    });

    playFabSetupPanel_ = panel("card", page);
    playFabSetupPanel_->setObjectName("playFabSetupPanel");
    playFabSetupPanel_->hide();
    auto *pfLayout = new QVBoxLayout(playFabSetupPanel_);
    pfLayout->setContentsMargins(14, 12, 14, 12);
    pfLayout->setSpacing(8);
    pfLayout->addWidget(label(tr("Connect Minecraft Marketplace Catalog (PlayFab Economy V2)"), "section", playFabSetupPanel_));
    auto *pfDesc = label(tr("Minecraft's PlayFab Catalog V2 (20ca2.playfabapi.com/Catalog/SearchItems) requires an authorized X-EntityToken or compatible public catalog relay endpoint. Paid/DRM packages never decrypt inside Manager; authorized plain exports open cleanly in Add-on Manager."), "caption", playFabSetupPanel_);
    pfDesc->setWordWrap(true);
    pfLayout->addWidget(pfDesc);
    auto *pfRow = new QHBoxLayout;
    pfRow->setSpacing(8);
    playFabEndpointEdit_ = new QLineEdit(service_.loadConfig().playFabEndpoint, playFabSetupPanel_);
    playFabEndpointEdit_->setObjectName("playFabEndpointEdit");
    playFabEndpointEdit_->setPlaceholderText(QStringLiteral("https://20ca2.playfabapi.com"));
    playFabTokenEdit_ = new QLineEdit(playFabSetupPanel_);
    playFabTokenEdit_->setObjectName("playFabTokenEdit");
    playFabTokenEdit_->setEchoMode(QLineEdit::Password);
    playFabTokenEdit_->setPlaceholderText(tr("Authorized PlayFab X-EntityToken (optional for public relay)"));
    pfRow->addWidget(playFabEndpointEdit_, 1);
    pfRow->addWidget(playFabTokenEdit_, 1);
    pfLayout->addLayout(pfRow);
    auto *pfBtnRow = new QHBoxLayout;
    pfBtnRow->setSpacing(8);
    playFabTestBtn_ = new ActionButton(tr("Test Connection"), "restart", false);
    playFabTestBtn_->setObjectName("playFabTestBtn");
    playFabSaveBtn_ = new ActionButton(tr("Save & Connect"), "start", true);
    playFabSaveBtn_->setObjectName("playFabSaveBtn");
    playFabOpenBtn_ = new ActionButton(tr("Open Official Marketplace…"), "search", false);
    playFabOpenBtn_->setObjectName("playFabOpenBtn");
    playFabImportBtn_ = new ActionButton(tr("Open Add-on Manager…"), "files", false);
    playFabImportBtn_->setObjectName("playFabImportBtn");
    pfBtnRow->addWidget(playFabTestBtn_);
    pfBtnRow->addWidget(playFabSaveBtn_);
    pfBtnRow->addWidget(playFabOpenBtn_);
    pfBtnRow->addWidget(playFabImportBtn_);
    pfBtnRow->addStretch();
    pfLayout->addLayout(pfBtnRow);
    playFabStatus_ = label({}, "caption", playFabSetupPanel_);
    playFabStatus_->setObjectName("playFabTestStatus");
    playFabStatus_->setWordWrap(true);
    playFabStatus_->hide();
    pfLayout->addWidget(playFabStatus_);
    layout->addWidget(playFabSetupPanel_);

    connect(playFabTestBtn_, &QPushButton::clicked, this, [this] {
        playFabTestBtn_->setEnabled(false);
        playFabStatus_->setText(tr("Testing PlayFab Catalog V2 endpoint…"));
        playFabStatus_->show();
        service_.testPlayFabToken(playFabEndpointEdit_->text(), playFabTokenEdit_->text(), this,
            [this](bool ok, const QString &message) {
                if (playFabTestBtn_) playFabTestBtn_->setEnabled(true);
                if (playFabStatus_) {
                    playFabStatus_->setText(ok ? tr("✓ %1").arg(message) : tr("✗ %1").arg(message));
                    playFabStatus_->show();
                }
            });
    });
    connect(playFabSaveBtn_, &QPushButton::clicked, this, [this] {
        auto cfg = service_.loadConfig();
        cfg.playFabEndpoint = playFabEndpointEdit_->text().trimmed();
        if (cfg.playFabEndpoint.isEmpty())
            cfg.playFabEndpoint = QStringLiteral("https://20ca2.playfabapi.com");
        if (!playFabTokenEdit_->text().trimmed().isEmpty())
            cfg.playFabEntityToken = playFabTokenEdit_->text().trimmed();
        service_.saveConfig(cfg);
        service_.setProviderEnabled(ProviderId::OfficialMarketplace, true);
        playFabTokenEdit_->clear();
        if (playFabStatus_) playFabStatus_->hide();
        updateProviderBanner();
        refresh(true);
    });
    connect(playFabOpenBtn_, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.minecraft.net/en-us/marketplace")));
    });
    connect(playFabImportBtn_, &QPushButton::clicked, this, [this] {
        if (openImportCenter) openImportCenter();
    });

    providerNotice_ = new InlineNotice(NoticeTone::Info, page);
    providerNotice_->setObjectName("marketplaceProviderNotice");
    providerNotice_->hide();
    layout->addWidget(providerNotice_);

    summaryLabel_ = label(tr("Ready to browse Endstone plugins, LeviLamina mods, Bedrock packs and GitHub releases."), "caption", page);
    summaryLabel_->setWordWrap(true);
    layout->addWidget(summaryLabel_);

    cardsScroll_ = new QScrollArea(page);
    cardsScroll_->setObjectName("marketplaceCardsScroll");
    cardsScroll_->setWidgetResizable(true);
    cardsScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    cardsScroll_->viewport()->setAutoFillBackground(false);

    cardsHost_ = new QWidget(cardsScroll_);
    cardsHost_->setObjectName("pageRoot");
    cardsHost_->setAttribute(Qt::WA_StyledBackground);
    cardsHost_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::MinimumExpanding);
    auto *hostLayout = new QVBoxLayout(cardsHost_);
    hostLayout->setContentsMargins(0, 2, 4, 8);
    hostLayout->setSpacing(10);

    emptyState_ = new EmptyState("search", tr("No listings match your filters"),
        tr("Try clearing filters, enabling additional providers in Settings, or refreshing online sources."), cardsHost_);
    emptyState_->setPrimaryAction(tr("Refresh Marketplace"), "restart", [this] { refresh(true); });
    hostLayout->addWidget(emptyState_);

    cardsGrid_ = new QGridLayout;
    cardsGrid_->setContentsMargins(0, 0, 0, 0);
    cardsGrid_->setSpacing(10);
    cardsGrid_->setAlignment(Qt::AlignTop);
    hostLayout->addLayout(cardsGrid_);
    hostLayout->addStretch(1);
    cardsScroll_->setWidget(cardsHost_);
    layout->addWidget(cardsScroll_, 1);

    // Pagination footer
    auto *pager = new QHBoxLayout;
    pager->setSpacing(8);
    prevPageBtn_ = new QPushButton(tr("Previous"));
    prevPageBtn_->setObjectName("marketplacePrevPage");
    nextPageBtn_ = new QPushButton(tr("Next"));
    nextPageBtn_->setObjectName("marketplaceNextPage");
    loadMoreBtn_ = new ActionButton(tr("Load More"), "download", false);
    loadMoreBtn_->setObjectName("marketplaceLoadMoreBtn");
    loadMoreBtn_->hide();
    pageLabel_ = label({}, "caption");
    pager->addWidget(pageLabel_);
    pager->addStretch();
    pager->addWidget(loadMoreBtn_);
    pager->addWidget(prevPageBtn_);
    pager->addWidget(nextPageBtn_);
    layout->addLayout(pager);

    connect(searchEdit_, &QLineEdit::textChanged, this, [this] { searchDebounce_.start(); });
    connect(providerFilter_, &QComboBox::currentIndexChanged, this, [this] {
        currentPage_ = 0;
        const QString selKey = providerFilter_->currentData().toString();
        for (auto it = providerPills_.cbegin(); it != providerPills_.cend(); ++it)
            it.value()->setPrimary(it.key() == selKey);
        updateQuickTagsVisibility();
        updateProviderBanner();
        applyFiltersAndRender();
    });
    connect(kindFilter_, &QComboBox::currentIndexChanged, this, [this] {
        currentPage_ = 0;
        applyFiltersAndRender();
        const QString prov = providerFilter_->currentData().toString();
        if (!service_.loadConfig().offlineMode && prov == QStringLiteral("curseforge") && shouldTriggerRemoteQuery(prov))
            refresh(true);
    });
    connect(categoryFilter_, &QComboBox::currentIndexChanged, this, [this] {
        currentPage_ = 0;
        const int selCat = categoryFilter_->currentData().toInt();
        for (auto it = categoryPills_.cbegin(); it != categoryPills_.cend(); ++it)
            it.value()->setPrimary(it.key() == selCat);
        applyFiltersAndRender();
        const QString prov = providerFilter_->currentData().toString();
        if (!service_.loadConfig().offlineMode && prov == QStringLiteral("curseforge")
            && kindFilter_->currentData().toInt() == static_cast<int>(ContentKind::Unknown)
            && shouldTriggerRemoteQuery(prov))
            refresh(true);
    });
    connect(sortCombo_, &QComboBox::currentIndexChanged, this, [this] {
        currentPage_ = 0;
        applyFiltersAndRender();
        const QString prov = providerFilter_->currentData().toString();
        if (!service_.loadConfig().offlineMode && shouldTriggerRemoteQuery(prov))
            refresh(true);
    });
    connect(compatibleOnly_, &QCheckBox::toggled, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
    connect(installedOnly_, &QCheckBox::toggled, this, [this] { currentPage_ = 0; applyFiltersAndRender(); });
    connect(refreshBtn_, &QPushButton::clicked, this, [this] { refresh(true); });
    connect(addRepoBtn_, &QPushButton::clicked, this, &MarketplacePage::promptAddGitHubRepo);
    connect(downloadsBtn_, &QPushButton::clicked, this, [this] { showDownloadQueue(window()); });
    connect(settingsBtn_, &QPushButton::clicked, this, &MarketplacePage::openSettingsDialog);
    connect(loadMoreBtn_, &QPushButton::clicked, this, &MarketplacePage::loadMoreRemote);
    connect(prevPageBtn_, &QPushButton::clicked, this, [this] {
        if (currentPage_ > 0) {
            --currentPage_;
            rebuildCards();
        }
    });
    connect(nextPageBtn_, &QPushButton::clicked, this, [this] {
        if ((currentPage_ + 1) * 24 < filtered_.size()) {
            ++currentPage_;
            rebuildCards();
        }
    });

    return page;
}

QWidget *MarketplacePage::buildDetailView()
{
    auto *page = new QWidget(stack_);
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 4, 0, 0);
    outer->setSpacing(10);

    auto *navBar = new QHBoxLayout;
    backBtn_ = new ActionButton(tr("Back to results"), "chevron");
    backBtn_->setObjectName("marketplaceDetailBack");
    connect(backBtn_, &QPushButton::clicked, this, [this] {
        stack_->setCurrentWidget(catalogView_);
        if (cardsScroll_ && cardsScroll_->verticalScrollBar()) {
            const int savedPos = catalogScrollPos_;
            QTimer::singleShot(0, this, [this, savedPos] {
                if (cardsScroll_ && cardsScroll_->verticalScrollBar())
                    cardsScroll_->verticalScrollBar()->setValue(savedPos);
            });
        }
    });
    navBar->addWidget(backBtn_);
    navBar->addStretch();
    outer->addLayout(navBar);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto *body = new QWidget(scroll);
    body->setObjectName("pageRoot");
    body->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(2, 4, 4, 14);
    layout->setSpacing(10);

    auto *headerCard = panel("card", body);
    auto *hdrLayout = new QHBoxLayout(headerCard);
    hdrLayout->setContentsMargins(16, 14, 16, 14);
    hdrLayout->setSpacing(14);
    detailThumb_ = label({}, nullptr, headerCard);
    detailThumb_->setFixedSize(72, 72);
    detailThumb_->setAlignment(Qt::AlignCenter);
    hdrLayout->addWidget(detailThumb_, 0, Qt::AlignTop);

    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(4);
    detailTitle_ = label({}, "heading", headerCard);
    detailTitle_->setWordWrap(true);
    titleCol->addWidget(detailTitle_);
    detailMeta_ = label({}, "caption", headerCard);
    detailMeta_->setWordWrap(true);
    titleCol->addWidget(detailMeta_);
    auto *badges = new QHBoxLayout;
    badges->setSpacing(6);
    detailProviderBadge_ = new StatusBadge({}, NoticeTone::Muted, headerCard);
    detailCompatBadge_ = new StatusBadge({}, NoticeTone::Muted, headerCard);
    detailInstallBadge_ = new StatusBadge({}, NoticeTone::Muted, headerCard);
    badges->addWidget(detailProviderBadge_);
    badges->addWidget(detailCompatBadge_);
    badges->addWidget(detailInstallBadge_);
    badges->addStretch();
    titleCol->addLayout(badges);
    hdrLayout->addLayout(titleCol, 1);
    layout->addWidget(headerCard);

    detailNotice_ = new InlineNotice(NoticeTone::Info, body);
    detailNotice_->setObjectName("marketplaceDetailNotice");
    layout->addWidget(detailNotice_);

    detailCompatSection_ = new ExpandableSection(tr("Compatibility review & metadata"), false, body);
    detailCompatSection_->setObjectName("marketplaceDetailCompatSection");
    detailCompatInfo_ = label({}, "caption", detailCompatSection_);
    detailCompatInfo_->setWordWrap(true);
    detailCompatInfo_->setTextFormat(Qt::PlainText);
    detailCompatSection_->bodyLayout()->addWidget(detailCompatInfo_);
    layout->addWidget(detailCompatSection_);

    auto *installCard = panel("card");
    auto *installLayout = new QVBoxLayout(installCard);
    installLayout->setContentsMargins(16, 12, 16, 12);
    installLayout->setSpacing(8);
    installLayout->addWidget(label(tr("Release & Installation"), "section"));

    auto *relRow = new QHBoxLayout;
    releaseCombo_ = new QComboBox;
    releaseCombo_->setObjectName("marketplaceReleaseCombo");
    relRow->addWidget(releaseCombo_, 1);
    primaryInstallBtn_ = new ActionButton(tr("Install"), "download", true);
    primaryInstallBtn_->setObjectName("marketplaceDetailInstallBtn");
    openProviderBtn_ = new ActionButton(tr("Open Provider"), "search");
    importFallbackBtn_ = new ActionButton(tr("Import File…"), "files");
    relRow->addWidget(primaryInstallBtn_);
    relRow->addWidget(openProviderBtn_);
    relRow->addWidget(importFallbackBtn_);
    installLayout->addLayout(relRow);

    releaseInfo_ = label({}, "caption");
    releaseInfo_->setWordWrap(true);
    installLayout->addWidget(releaseInfo_);
    layout->addWidget(installCard);

    screenshotsContainer_ = new QWidget;
    screenshotsLayout_ = new QHBoxLayout(screenshotsContainer_);
    screenshotsLayout_->setContentsMargins(0, 0, 0, 0);
    screenshotsLayout_->setSpacing(8);
    screenshotsLayout_->addStretch();
    screenshotsContainer_->hide();
    layout->addWidget(screenshotsContainer_);

    auto *depsCard = panel("card");
    auto *depsCardLayout = new QVBoxLayout(depsCard);
    depsCardLayout->setContentsMargins(16, 12, 16, 12);
    depsCardLayout->setSpacing(6);
    depsCardLayout->addWidget(label(tr("Dependencies & Requirements"), "section"));
    depsContainer_ = new QWidget;
    depsLayout_ = new QVBoxLayout(depsContainer_);
    depsLayout_->setContentsMargins(0, 0, 0, 0);
    depsLayout_->setSpacing(4);
    depsCardLayout->addWidget(depsContainer_);
    layout->addWidget(depsCard);

    auto *descCard = panel("card");
    auto *descLayout = new QVBoxLayout(descCard);
    descLayout->setContentsMargins(16, 12, 16, 12);
    descLayout->setSpacing(6);
    descLayout->addWidget(label(tr("Description"), "section"));
    detailDescription_ = new QPlainTextEdit;
    detailDescription_->setReadOnly(true);
    detailDescription_->setMinimumHeight(110);
    descLayout->addWidget(detailDescription_);
    descLayout->addWidget(label(tr("Release Changelog"), "section"));
    detailChangelog_ = new QPlainTextEdit;
    detailChangelog_->setReadOnly(true);
    detailChangelog_->setMinimumHeight(90);
    descLayout->addWidget(detailChangelog_);
    layout->addWidget(descCard);

    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    connect(releaseCombo_, &QComboBox::currentIndexChanged, this, [this] {
        renderDetails(false);
    });
    connect(primaryInstallBtn_, &QPushButton::clicked, this, [this] {
        const int rIdx = releaseCombo_->currentIndex();
        const MarketplaceRelease *rel = (rIdx >= 0 && rIdx < activeDetail_.releases.size())
            ? &activeDetail_.releases.at(rIdx) : nullptr;
        if (rel && rel->downloadMode == DownloadMode::LipPlanOnly)
            reviewLipPlan();
        else if (rel && rel->downloadMode == DownloadMode::ExternalBrowserOnly) {
            if (isSafeProviderUrl(rel->externalPageUrl.isValid() ? rel->externalPageUrl : activeDetail_.projectUrl))
                QDesktopServices::openUrl(rel->externalPageUrl.isValid() ? rel->externalPageUrl : activeDetail_.projectUrl);
        } else {
            installSelectedRelease();
        }
    });
    connect(openProviderBtn_, &QPushButton::clicked, this, [this] {
        if (isSafeProviderUrl(activeDetail_.projectUrl))
            QDesktopServices::openUrl(activeDetail_.projectUrl);
    });
    connect(importFallbackBtn_, &QPushButton::clicked, this, [this] {
        if (openImportCenter) openImportCenter();
    });

    return page;
}

MarketplaceQuery MarketplacePage::currentQuery() const
{
    MarketplaceQuery q;
    q.searchText = searchEdit_->text();
    q.providerKey = providerFilter_->currentData().toString();
    q.kindFilter = static_cast<ContentKind>(kindFilter_->currentData().toInt());
    q.category = static_cast<ContentCategory>(categoryFilter_->currentData().toInt());
    q.sort = static_cast<SortOrder>(sortCombo_->currentData().toInt());
    q.compatibleOnly = compatibleOnly_->isChecked();
    q.installedOnly = installedOnly_->isChecked();
    q.offlineMode = service_.loadConfig().offlineMode;
    return q;
}

void MarketplacePage::refresh(bool forceRemote)
{
    if (searching_ && !forceRemote) return;
    searching_ = true;
    loadingMore_ = false;
    refreshBtn_->setEnabled(false);
    if (loadMoreBtn_) {
        loadMoreBtn_->setLoading(false);
        loadMoreBtn_->setText(tr("Load More"));
    }
    refreshInstalledSnapshot(true);
    const auto q = currentQuery();
    const auto *server = manager_.active();
    service_.search(q, server ? &server->definition() : nullptr,
                    installedPackageIds_, pluginVersions_, packVersions_, lipVersions_);
    if (filtered_.isEmpty())
        rebuildCards();
}

void MarketplacePage::setOfflineModeForTesting(bool offline)
{
    auto cfg = service_.loadConfig();
    cfg.offlineMode = offline;
    service_.saveConfig(cfg);
}

void MarketplacePage::renderSeededForTesting()
{
    searching_ = false;
    refreshBtn_->setEnabled(true);
    lastRenderSignature_.clear();
    refreshInstalledSnapshot(false);
    applyFiltersAndRender();
}

bool MarketplacePage::applyCachedInventorySnapshot(const content::ServerInventorySnapshot &snap)
{
    if (!snap.valid)
        return false;
    if (installedSnapshotServerId_ == snap.serverId && installedSnapshotGen_ == snap.generation)
        return false;
    installedSnapshotServerId_ = snap.serverId;
    installedSnapshotGen_ = snap.generation;
    installedPackageIds_ = snap.installedPackageIds;
    pluginVersions_ = snap.pluginVersions;
    packVersions_ = snap.packVersions;
    lipVersions_ = snap.lipVersions;
    receipts_ = snap.receipts;
    lastRenderSignature_.clear();
    return true;
}

void MarketplacePage::refreshInstalledSnapshot(bool requestBackground)
{
    auto *server = manager_.active();
    if (!server) {
        installedSnapshotServerId_.clear();
        installedSnapshotGen_ = 0;
        installedPackageIds_.clear();
        pluginVersions_.clear();
        packVersions_.clear();
        lipVersions_.clear();
        receipts_.clear();
        return;
    }

    const auto &def = server->definition();
    if (const auto *cached = inventory_->cached(def.id)) {
        applyCachedInventorySnapshot(*cached);
    } else if (installedSnapshotServerId_ != def.id) {
        installedSnapshotServerId_.clear();
        installedSnapshotGen_ = 0;
        installedPackageIds_.clear();
        pluginVersions_.clear();
        packVersions_.clear();
        lipVersions_.clear();
        receipts_.clear();
    }

    if (requestBackground) {
        const QJsonArray companionPlugins = server->companion().supports("plugins")
            ? server->companion().plugins() : QJsonArray{};
        inventory_->requestRefresh(def, companionPlugins, false);
    }
}

void MarketplacePage::applyFiltersAndRender()
{
    const auto *server = manager_.active();
    const auto q = currentQuery();
    filtered_ = service_.filterAndSort(q, server ? &server->definition() : nullptr,
                                       installedPackageIds_, pluginVersions_, packVersions_, lipVersions_, receipts_);
    catalogIndex_.clear();
    for (const auto &item : filtered_)
        catalogIndex_.insert(item.id.toCaseFolded(), item);

    const int maxPage = qMax(0, (filtered_.size() - 1) / 24);
    if (currentPage_ > maxPage)
        currentPage_ = maxPage;

    rebuildCards();
}

void MarketplacePage::selectProvider(const QString &providerKey)
{
    if (stack_ && catalogView_)
        stack_->setCurrentWidget(catalogView_);
    const int idx = providerFilter_->findData(providerKey);
    if (idx >= 0) {
        if (providerFilter_->currentIndex() == idx) {
            updateProviderBanner();
            applyFiltersAndRender();
        } else {
            providerFilter_->setCurrentIndex(idx);
        }
    }
}

void MarketplacePage::updateQuickTagsVisibility()
{
    if (!quickTagsWidget_ || !providerFilter_) return;
    const QString sel = providerFilter_->currentData().toString();
    const bool waitingForAuth = (curseForgeSetupPanel_ && !curseForgeSetupPanel_->isHidden())
        || (playFabSetupPanel_ && !playFabSetupPanel_->isHidden());
    const bool show = !waitingForAuth
        && (sel.isEmpty() || sel == QStringLiteral("mcpedl")
            || sel == QStringLiteral("curseforge") || sel == QStringLiteral("marketplace"));
    quickTagsWidget_->setVisible(show);
}

bool MarketplacePage::shouldTriggerRemoteQuery(const QString &providerKey) const
{
    const auto cfg = service_.loadConfig();
    if (providerKey == QStringLiteral("mcpedl"))
        return service_.isProviderEnabled(ProviderId::Mcpedl);
    if (providerKey == QStringLiteral("curseforge"))
        return service_.isProviderEnabled(ProviderId::CurseForge)
            && (!cfg.curseForgeApiKey.trimmed().isEmpty()
                || !qEnvironmentVariable("ENDSTONE_CURSEFORGE_API_KEY").trimmed().isEmpty());
    if (providerKey == QStringLiteral("marketplace")) {
        const bool isDefaultPf = cfg.playFabEndpoint.trimmed().isEmpty()
            || cfg.playFabEndpoint.contains(QStringLiteral("playfabapi.com"), Qt::CaseInsensitive);
        return service_.isProviderEnabled(ProviderId::OfficialMarketplace)
            && (!cfg.playFabEntityToken.trimmed().isEmpty()
                || !qEnvironmentVariable("ENDSTONE_PLAYFAB_TOKEN").trimmed().isEmpty()
                || !isDefaultPf);
    }
    return providerKey.isEmpty();
}

void MarketplacePage::loadMoreRemote()
{
    if (searching_ || loadingMore_) return;
    const QString prov = providerFilter_->currentData().toString();
    if (prov.isEmpty() || service_.loadConfig().offlineMode) return;
    const auto st = service_.providerState(providerFromKey(prov));
    if (!st.hasMorePages) return;

    auto q = currentQuery();
    q.page = st.currentPage + 1;
    q.appendPage = true;
    loadingMore_ = true;
    searching_ = true;
    refreshBtn_->setEnabled(false);
    if (loadMoreBtn_) {
        loadMoreBtn_->setLoading(true);
        loadMoreBtn_->setText(tr("Loading more…"));
    }
    const auto *server = manager_.active();
    service_.search(q, server ? &server->definition() : nullptr,
                    installedPackageIds_, pluginVersions_, packVersions_, lipVersions_);
}

void MarketplacePage::updateGuidedPanels()
{
    const QString selProvider = providerFilter_ ? providerFilter_->currentData().toString() : QString{};
    const auto cfg = service_.loadConfig();
    if (curseForgeSetupPanel_) {
        const bool showCf = selProvider == QStringLiteral("curseforge")
            && cfg.curseForgeApiKey.trimmed().isEmpty()
            && qEnvironmentVariable("ENDSTONE_CURSEFORGE_API_KEY").trimmed().isEmpty();
        curseForgeSetupPanel_->setVisible(showCf);
    }
    if (playFabSetupPanel_) {
        const bool isDefaultPf = cfg.playFabEndpoint.trimmed().isEmpty()
            || cfg.playFabEndpoint.contains(QStringLiteral("playfabapi.com"), Qt::CaseInsensitive);
        const bool showPf = selProvider == QStringLiteral("marketplace")
            && cfg.playFabEntityToken.trimmed().isEmpty()
            && qEnvironmentVariable("ENDSTONE_PLAYFAB_TOKEN").trimmed().isEmpty()
            && isDefaultPf;
        playFabSetupPanel_->setVisible(showPf);
    }
    updateQuickTagsVisibility();
}

void MarketplacePage::updateProviderBanner()
{
    updateGuidedPanels();
    const QString selProvider = providerFilter_->currentData().toString();
    QStringList alerts;
    NoticeTone worst = NoticeTone::Info;

    const bool cfPanelOpen = curseForgeSetupPanel_ && !curseForgeSetupPanel_->isHidden();
    const bool pfPanelOpen = playFabSetupPanel_ && !playFabSetupPanel_->isHidden();

    for (const auto &st : service_.providerStates()) {
        if (!selProvider.isEmpty() && st.key != selProvider)
            continue;
        if (st.status == ProviderStatus::AuthRequired) {
            if ((st.id == ProviderId::CurseForge && cfPanelOpen)
                || (st.id == ProviderId::OfficialMarketplace && pfPanelOpen))
                continue; // Inline setup panel already explains authentication cleanly
            alerts << tr("%1: %2").arg(st.displayName, st.message);
            worst = NoticeTone::Warning;
        } else if (st.status == ProviderStatus::InvalidAuth) {
            alerts << tr("%1: %2").arg(st.displayName, st.message);
            worst = NoticeTone::Warning;
        } else if (st.status == ProviderStatus::RateLimited || st.status == ProviderStatus::NetworkUnavailable
                   || st.status == ProviderStatus::InvalidResponse || st.status == ProviderStatus::Error) {
            alerts << tr("%1: %2%3").arg(st.displayName, st.message,
                st.fromCache ? tr(" (showing offline cache)") : QString{});
            worst = NoticeTone::Warning;
        } else if (st.status == ProviderStatus::Offline && st.fromCache) {
            alerts << tr("%1: Offline cache (%2 items)").arg(st.displayName).arg(st.totalCount);
        } else if (st.status == ProviderStatus::UnsupportedApi && !selProvider.isEmpty()) {
            alerts << tr("%1: %2").arg(st.displayName, st.message);
        }
    }

    if (alerts.isEmpty()) {
        providerNotice_->hide();
    } else {
        providerNotice_->setNotice(worst, tr("Provider status"), alerts.join(QStringLiteral("  ·  ")));
        providerNotice_->setActions(tr("Marketplace Settings"), [this] { openSettingsDialog(); });
        providerNotice_->setAppearance(theme_, animated_);
        providerNotice_->show();
    }
}

int MarketplacePage::responsiveColumns() const
{
    const int w = width();
    if (w >= 1120) return 3;
    if (w >= 760) return 2;
    return 1;
}

int MarketplacePage::visibleCardCount() const
{
    return cardsGrid_ ? cardsGrid_->count() : 0;
}

bool MarketplacePage::inDetailView() const
{
    return stack_ && stack_->currentWidget() == detailView_;
}

void MarketplacePage::rebuildCards()
{
    const auto *server = manager_.active();
    const ServerDefinition *def = server ? &server->definition() : nullptr;
    const int targetCols = responsiveColumns();
    const bool offline = service_.loadConfig().offlineMode;

    const QString selProvider = providerFilter_->currentData().toString();
    const ProviderStateInfo selState = selProvider.isEmpty() ? ProviderStateInfo{} : service_.providerState(providerFromKey(selProvider));
    const bool waitingForAuth = (curseForgeSetupPanel_ && !curseForgeSetupPanel_->isHidden())
        || (playFabSetupPanel_ && !playFabSetupPanel_->isHidden());

    const QString renderSig = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10")
        .arg(def ? def->id : QString{})
        .arg(installedSnapshotGen_)
        .arg(searching_ ? 1 : 0)
        .arg(currentPage_)
        .arg(targetCols)
        .arg(filtered_.size())
        .arg(offline ? 1 : 0)
        .arg(theme_.background.rgb(), 0, 16)
        .arg(theme_.accent.rgb(), 0, 16)
        .arg(animated_ ? 1 : 0)
        + QStringLiteral("|%1|%2|%3|%4|%5|%6|%7|%8|%9")
            .arg(searchEdit_->text())
            .arg(providerFilter_->currentIndex())
            .arg(kindFilter_->currentIndex())
            .arg(categoryFilter_->currentIndex())
            .arg(sortCombo_->currentIndex())
            .arg(compatibleOnly_->isChecked() ? 1 : 0)
            .arg(installedOnly_->isChecked() ? 1 : 0)
            .arg(loadingMore_ ? 1 : 0)
            .arg(selState.hasMorePages ? 1 : 0);
    if (!renderSig.isEmpty() && renderSig == lastRenderSignature_)
        return;
    lastRenderSignature_ = renderSig;

    cardsHost_->setUpdatesEnabled(false);

    while (QLayoutItem *child = cardsGrid_->takeAt(0)) {
        if (auto *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }

    const int total = filtered_.size();
    const int totalPages = qMax(1, (total + 23) / 24);
    const int start = currentPage_ * 24;
    const int end = qMin(total, start + 24);

    if (searching_ && !loadingMore_ && !waitingForAuth) {
        summaryLabel_->setText(tr("Searching enabled providers…"));
    } else if (!selProvider.isEmpty() && selState.upstreamTotalCount > 0) {
        summaryLabel_->setText(tr("Showing %1–%2 of %3 loaded (%4 available upstream).")
            .arg(total == 0 ? 0 : start + 1).arg(end).arg(total).arg(selState.upstreamTotalCount));
    } else {
        summaryLabel_->setText(tr("Showing %1–%2 of %3 listings (%4 total across enabled providers).")
            .arg(total == 0 ? 0 : start + 1).arg(end).arg(total).arg(service_.totalUnfilteredListings()));
    }

    pageLabel_->setText(tr("Page %1 of %2").arg(currentPage_ + 1).arg(totalPages));
    prevPageBtn_->setEnabled(currentPage_ > 0);
    nextPageBtn_->setEnabled(end < total);
    if (loadMoreBtn_) {
        const bool canShowMore = !selProvider.isEmpty() && !offline && !waitingForAuth
            && (selState.hasMorePages || loadingMore_);
        loadMoreBtn_->setVisible(canShowMore);
        loadMoreBtn_->setEnabled(canShowMore && !loadingMore_ && !searching_);
    }

    const bool showSkeleton = searching_ && !loadingMore_ && total == 0 && !waitingForAuth;
    emptyState_->setVisible(total == 0 && !showSkeleton && !waitingForAuth);
    columns_ = targetCols;

    if (showSkeleton) {
        for (int i = 0; i < columns_; ++i) {
            auto *skel = new QFrame(cardsHost_);
            skel->setObjectName("marketplaceCard");
            skel->setProperty("marketplaceCard", true);
            skel->setMinimumHeight(188);
            auto *sl = new QVBoxLayout(skel);
            sl->setContentsMargins(14, 12, 14, 12);
            sl->setSpacing(8);
            sl->addWidget(label(tr("Loading marketplace catalog…"), "section", skel));
            sl->addWidget(label(tr("Fetching provider metadata in the background while your workspace stays interactive."), "caption", skel));
            sl->addStretch();
            cardsGrid_->addWidget(skel, 0, i);
        }
        for (int c = 0; c < columns_; ++c)
            cardsGrid_->setColumnStretch(c, 1);
        cardsGrid_->invalidate();
        cardsHost_->updateGeometry();
        cardsHost_->setUpdatesEnabled(true);
        return;
    }

    if (total == 0) {
        cardsHost_->setMinimumHeight(0);
        cardsHost_->updateGeometry();
        cardsHost_->setUpdatesEnabled(true);
        return;
    }

    for (int i = start; i < end; ++i) {
        const auto &item = filtered_.at(i);
        const int bestRelIdx = selectBestCompatibleRelease(item, def, installedPackageIds_);
        const MarketplaceRelease *firstRel = bestRelIdx >= 0 ? &item.releases.at(bestRelIdx) : nullptr;
        const auto compat = evaluateCompatibility(item, firstRel, def, installedPackageIds_);
        const auto inst = matchInstalledContent(item, def, receipts_, pluginVersions_, packVersions_, lipVersions_);

        auto *card = new QFrame(cardsHost_);
        card->setObjectName("marketplaceCard");
        card->setProperty("marketplaceCard", true);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        card->setMinimumHeight(236);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(14, 12, 14, 12);
        cardLayout->setSpacing(8);

        auto *banner = new QFrame(card);
        banner->setFixedHeight(78);
        banner->setStyleSheet(QStringLiteral("background: rgba(128,128,128,0.08); border-radius: 8px;"));
        auto *bannerLay = new QHBoxLayout(banner);
        bannerLay->setContentsMargins(10, 6, 10, 6);
        bannerLay->setSpacing(10);

        auto *thumb = label({}, nullptr, banner);
        thumb->setFixedSize(64, 64);
        thumb->setAlignment(Qt::AlignCenter);
        const QPixmap fallbackPix = interfaceIcon(
            item.provider == ProviderId::GitHubReleases ? "download" : "plugins", theme_.accent)
            .pixmap(QSize(34, 34), devicePixelRatioF());
        thumb->setPixmap(fallbackPix);
        if (item.thumbnailUrl.isValid()) {
            const QPointer<QLabel> thumbGuard(thumb);
            service_.thumbnailCache().fetch(item.thumbnailUrl, offline, [thumbGuard](const QPixmap &pix) {
                if (thumbGuard && !pix.isNull())
                    thumbGuard->setPixmap(pix.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            });
        }
        bannerLay->addWidget(thumb, 0, Qt::AlignVCenter);

        auto *metaCol = new QVBoxLayout;
        metaCol->setSpacing(3);
        auto *titleLbl = label(item.title, "section", banner);
        titleLbl->setWordWrap(true);
        metaCol->addWidget(titleLbl);
        const QString authorText = item.author.isEmpty() ? providerDisplayName(item.provider)
            : QString("%1 · %2").arg(item.author, providerDisplayName(item.provider));
        metaCol->addWidget(label(authorText, "caption", banner));
        metaCol->addStretch();
        bannerLay->addLayout(metaCol, 1);
        cardLayout->addWidget(banner);

        auto *descLbl = label(item.summary.left(180), "caption", card);
        descLbl->setWordWrap(true);
        cardLayout->addWidget(descLbl);

        auto *badgeRow = new QHBoxLayout;
        badgeRow->setSpacing(5);
        auto *kindBadge = new StatusBadge(contentKindLabel(item.kind), NoticeTone::Muted, card);
        auto *compatBadge = new StatusBadge(compat.badgeText, compatibilityTone(compat.status), card);
        compatBadge->setToolTip(compat.reason);
        kindBadge->setAppearance(theme_);
        compatBadge->setAppearance(theme_);
        badgeRow->addWidget(kindBadge);
        badgeRow->addWidget(compatBadge);
        if (item.rating >= 0.0) {
            auto *ratingBadge = new StatusBadge(QStringLiteral("★ %1").arg(item.rating, 0, 'f', 1), NoticeTone::Info, card);
            ratingBadge->setAppearance(theme_);
            badgeRow->addWidget(ratingBadge);
        }
        if (inst.installed) {
            auto *instBadge = new StatusBadge(inst.updateAvailable ? tr("Update %1").arg(inst.availableVersion)
                                                                   : tr("Installed"),
                                              inst.updateAvailable ? NoticeTone::Warning : NoticeTone::Accent, card);
            instBadge->setAppearance(theme_);
            badgeRow->addWidget(instBadge);
        }
        badgeRow->addStretch();
        cardLayout->addLayout(badgeRow);

        QStringList stats;
        if (firstRel && !firstRel->version.isEmpty()) stats << firstRel->version;
        if (item.releases.size() > 1) stats << tr("%1 files").arg(item.releases.size());
        if (!item.supportedBedrockVersions.isEmpty()) stats << tr("Bedrock %1").arg(item.supportedBedrockVersions.first());
        if (item.downloadCount >= 0) stats << tr("%1 downloads").arg(formatDownloads(item.downloadCount));
        if (firstRel && firstRel->fileSizeBytes > 0) stats << formatBytes(quint64(firstRel->fileSizeBytes));
        if (item.updatedAt.isValid()) stats << item.updatedAt.toString(QStringLiteral("yyyy-MM-dd"));
        if (!stats.isEmpty()) {
            auto *statsLbl = label(stats.join(QStringLiteral(" · ")), "muted", card);
            statsLbl->setWordWrap(true);
            cardLayout->addWidget(statsLbl);
        }

        auto *actions = new QHBoxLayout;
        actions->setSpacing(6);
        auto *detailsBtn = new ActionButton(tr("View Details"), "search");
        detailsBtn->setAppearance(theme_, animated_);
        connect(detailsBtn, &QPushButton::clicked, this, [this, item] { openDetails(item); });

        QString ctaText = tr("Review");
        if (inst.installed && inst.updateAvailable) ctaText = tr("Update");
        else if (inst.installed) ctaText = tr("Installed");
        else if (firstRel && firstRel->downloadMode == DownloadMode::DirectDownload && compat.installable) ctaText = tr("Install");
        else if (firstRel && firstRel->downloadMode == DownloadMode::LipPlanOnly) ctaText = tr("Lip Plan");
        else if (item.requiresManualVisit || (firstRel && firstRel->downloadMode == DownloadMode::ExternalBrowserOnly)) ctaText = tr("Open Provider");

        auto *ctaBtn = new ActionButton(ctaText, "download", compat.installable && !inst.installed);
        ctaBtn->setAppearance(theme_, animated_);
        connect(ctaBtn, &QPushButton::clicked, this, [this, item, firstRel] {
            if (firstRel && firstRel->downloadMode == DownloadMode::ExternalBrowserOnly && item.requiresManualVisit) {
                const QUrl target = firstRel->externalPageUrl.isValid() ? firstRel->externalPageUrl : item.projectUrl;
                if (isSafeProviderUrl(target)) QDesktopServices::openUrl(target);
                return;
            }
            openDetails(item);
        });

        actions->addStretch();
        actions->addWidget(detailsBtn);
        actions->addWidget(ctaBtn);
        cardLayout->addLayout(actions);

        const int localIdx = i - start;
        cardsGrid_->addWidget(card, localIdx / columns_, localIdx % columns_);
    }
    for (int c = 0; c < columns_; ++c)
        cardsGrid_->setColumnStretch(c, 1);
    cardsGrid_->invalidate();
    if (auto *hostLayout = cardsHost_->layout()) {
        hostLayout->invalidate();
        const int vpW = cardsScroll_->viewport() ? cardsScroll_->viewport()->width() : cardsHost_->width();
        const int targetW = qMax(320, vpW > 0 ? vpW : 900);
        const int minH = hostLayout->hasHeightForWidth()
            ? hostLayout->totalHeightForWidth(targetW)
            : hostLayout->totalMinimumSize().height();
        cardsHost_->setMinimumHeight(minH);
        if (cardsScroll_->viewport())
            cardsHost_->resize(targetW, qMax(cardsScroll_->viewport()->height(), minH));
        hostLayout->activate();
    }
    cardsHost_->updateGeometry();
    cardsHost_->setUpdatesEnabled(true);
}

void MarketplacePage::openDetails(const MarketplaceListing &listing)
{
    if (cardsScroll_ && cardsScroll_->verticalScrollBar())
        catalogScrollPos_ = cardsScroll_->verticalScrollBar()->value();
    activeDetail_ = listing;
    stack_->setCurrentWidget(detailView_);
    renderDetails(true);
    if (listing.provider == ProviderId::LeviMc || listing.provider == ProviderId::Bedrinth
        || listing.provider == ProviderId::CurseForge || listing.provider == ProviderId::OfficialMarketplace
        || listing.provider == ProviderId::Mcpedl) {
        service_.loadDetails(listing);
    }
}

void MarketplacePage::renderDetails(bool selectBestRelease)
{
    const auto &l = activeDetail_;
    const auto *server = manager_.active();
    const ServerDefinition *def = server ? &server->definition() : nullptr;

    detailTitle_->setText(l.title);
    QStringList metaParts;
    if (!l.author.isEmpty()) metaParts << tr("By %1").arg(l.author);
    metaParts << providerDisplayName(l.provider);
    if (!l.license.isEmpty()) metaParts << tr("License: %1").arg(l.license);
    if (l.rating >= 0.0) metaParts << QStringLiteral("★ %1").arg(l.rating, 0, 'f', 1);
    if (l.downloadCount >= 0) metaParts << tr("%1 downloads").arg(formatDownloads(l.downloadCount));
    if (l.releases.size() > 1) metaParts << tr("%1 available files").arg(l.releases.size());
    detailMeta_->setText(metaParts.join(QStringLiteral("  ·  ")));

    const QPixmap fallback = interfaceIcon("plugins", theme_.accent).pixmap(QSize(56, 56), devicePixelRatioF());
    detailThumb_->setPixmap(fallback);
    if (l.thumbnailUrl.isValid()) {
        const QPointer<QLabel> guard(detailThumb_);
        service_.thumbnailCache().fetch(l.thumbnailUrl, service_.loadConfig().offlineMode, [guard](const QPixmap &pix) {
            if (guard && !pix.isNull())
                guard->setPixmap(pix.scaled(72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        });
    }

    detailProviderBadge_->setBadge(providerDisplayName(l.provider), NoticeTone::Info);
    detailProviderBadge_->setAppearance(theme_);

    int selectedRelIdx = releaseCombo_->currentIndex();
    {
        const QSignalBlocker block(releaseCombo_);
        releaseCombo_->clear();
        for (const auto &rel : l.releases) {
            QString labelText = rel.version;
            if (!rel.fileName.isEmpty() && rel.fileName != rel.version)
                labelText += QStringLiteral(" — ") + rel.fileName;
            if (rel.prerelease)
                labelText += tr(" (prerelease)");
            releaseCombo_->addItem(labelText, rel.id);
        }
        if (!l.releases.isEmpty()) {
            if (selectBestRelease || selectedRelIdx < 0 || selectedRelIdx >= l.releases.size())
                selectedRelIdx = qMax(0, selectBestCompatibleRelease(l, def, installedPackageIds_));
            releaseCombo_->setCurrentIndex(selectedRelIdx);
        } else {
            selectedRelIdx = -1;
        }
    }

    const MarketplaceRelease *rel = (selectedRelIdx >= 0 && selectedRelIdx < l.releases.size())
        ? &l.releases.at(selectedRelIdx) : nullptr;
    const auto compat = evaluateCompatibility(l, rel, def, installedPackageIds_);
    detailCompatBadge_->setBadge(compat.badgeText, compatibilityTone(compat.status));
    detailCompatBadge_->setAppearance(theme_);

    const auto inst = matchInstalledContent(l, def, receipts_, pluginVersions_, packVersions_, lipVersions_);
    if (inst.installed) {
        detailInstallBadge_->setBadge(inst.updateAvailable
            ? tr("Installed %1 → Update %2").arg(inst.installedVersion, inst.availableVersion)
            : tr("Installed (%1)").arg(inst.installedVersion),
            inst.updateAvailable ? NoticeTone::Warning : NoticeTone::Accent);
    } else {
        detailInstallBadge_->setBadge({}, NoticeTone::Muted);
    }
    detailInstallBadge_->setAppearance(theme_);

    detailNotice_->setNotice(compatibilityTone(compat.status), compat.badgeText, compat.reason);
    detailNotice_->setAppearance(theme_, animated_);
    detailNotice_->show();

    if (detailCompatInfo_) {
        const QString serverVer = def && !def->minecraft.isEmpty() ? def->minecraft : tr("Unknown");
        const QString loaderName = !def ? tr("None selected")
            : !def->leviLamina.isEmpty() ? tr("LeviLamina %1").arg(def->leviLamina)
            : !def->endstone.isEmpty() ? tr("Endstone %1").arg(def->endstone)
            : tr("Bedrock Dedicated Server");
        const QString minV = rel && !rel->minBedrockVersion.isEmpty() ? rel->minBedrockVersion : l.minBedrockVersion;
        const QString maxV = rel && !rel->maxBedrockVersion.isEmpty() ? rel->maxBedrockVersion : l.maxBedrockVersion;
        const QStringList tested = rel && !rel->bedrockVersions.isEmpty() ? rel->bedrockVersions : l.supportedBedrockVersions;
        const QString nextAction = !compat.installable
            ? (rel && rel->downloadMode == DownloadMode::ExternalBrowserOnly
                ? tr("Open Provider Website, download the package, and import it in Add-on Manager.")
                : tr("Select a compatible release candidate or matching server loader."))
            : (compat.status == CompatibilityStatus::RequiresExperimental
                ? tr("Download & Install, then enable matching Experimental / Beta APIs in Configuration if needed.")
                : tr("Safe to proceed with Download & Install or local Add-on Manager inspection."));
        QStringList reviewLines{
            tr("Installed BDS Version: %1").arg(serverVer),
            tr("Selected Server Loader: %1").arg(loaderName),
            tr("Content Type: %1").arg(contentKindLabel(l.kind)),
            tr("Minimum Engine Version: %1%2").arg(minV.isEmpty() ? tr("Unspecified") : minV,
                maxV.isEmpty() ? QString{} : tr(" · Max: %1").arg(maxV)),
            tr("Provider Tested Versions: %1").arg(tested.isEmpty() ? tr("Unspecified") : tested.join(", ")),
            tr("Assessment Reason: %1").arg(compat.reason),
            tr("Recommended Action: %1").arg(nextAction)
        };
        detailCompatInfo_->setText(reviewLines.join('\n'));
    }

    detailDescription_->setPlainText(l.fullDescription.isEmpty() ? l.summary : l.fullDescription);
    if (screenshotsContainer_ && screenshotsLayout_) {
        while (QLayoutItem *child = screenshotsLayout_->takeAt(0)) {
            if (auto *w = child->widget()) w->deleteLater();
            delete child;
        }
        const int shotCount = qMin(4, l.screenshotUrls.size());
        screenshotsContainer_->setVisible(shotCount > 0);
        const bool offline = service_.loadConfig().offlineMode;
        for (int i = 0; i < shotCount; ++i) {
            auto *shotLbl = label({}, nullptr, screenshotsContainer_);
            shotLbl->setFixedSize(160, 90);
            shotLbl->setAlignment(Qt::AlignCenter);
            shotLbl->setStyleSheet(QStringLiteral("background: rgba(128,128,128,0.10); border-radius: 6px;"));
            screenshotsLayout_->addWidget(shotLbl);
            const QPointer<QLabel> guard(shotLbl);
            service_.thumbnailCache().fetch(l.screenshotUrls.at(i), offline, [guard](const QPixmap &pix) {
                if (guard && !pix.isNull())
                    guard->setPixmap(pix.scaled(160, 90, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            });
        }
        screenshotsLayout_->addStretch();
    }
    if (rel) {
        const QString shaText = rel->publisherSha256.isEmpty()
            ? tr("Publisher SHA-256 not provided")
            : tr("Publisher SHA-256: %1").arg(QString::fromLatin1(rel->publisherSha256.toHex()).left(16));
        const QString sizeText = rel->fileSizeBytes > 0 ? formatBytes(quint64(rel->fileSizeBytes)) : tr("Size unknown");
        releaseInfo_->setText(tr("Version: %1 · File: %2 · %3 · %4")
            .arg(rel->version, rel->fileName.isEmpty() ? tr("Package") : rel->fileName, sizeText, shaText));
        detailChangelog_->setPlainText(rel->changelog.isEmpty() ? tr("No release changelog provided by author.") : rel->changelog);
    } else {
        releaseInfo_->setText(tr("No downloadable release files listed."));
        detailChangelog_->clear();
    }

    // Dependencies
    while (QLayoutItem *child = depsLayout_->takeAt(0)) {
        if (auto *w = child->widget()) w->deleteLater();
        delete child;
    }
    const auto deps = resolveDependencies(l, rel, installedPackageIds_, catalogIndex_, pluginVersions_);
    if (deps.isEmpty()) {
        depsLayout_->addWidget(label(tr("No external dependencies declared."), "caption"));
    } else {
        for (const auto &d : deps) {
            NoticeTone dTone = NoticeTone::Muted;
            if (d.state == DependencyState::Installed) dTone = NoticeTone::Accent;
            else if (d.state == DependencyState::Missing || d.state == DependencyState::OptionalMissing) dTone = NoticeTone::Warning;
            else dTone = NoticeTone::Error;

            auto *row = new QWidget(depsContainer_);
            auto *hl = new QHBoxLayout(row);
            hl->setContentsMargins(0, 2, 0, 2);
            auto *badge = new StatusBadge(d.name, dTone, row);
            badge->setAppearance(theme_);
            hl->addWidget(badge);
            hl->addWidget(label(QString("%1 %2").arg(d.requiredVersion, d.note).trimmed(), "caption", row), 1);
            depsLayout_->addWidget(row);
        }
    }

    // Primary CTA
    const bool directOk = rel && rel->downloadMode == DownloadMode::DirectDownload && compat.installable;
    const bool lipOk = rel && rel->downloadMode == DownloadMode::LipPlanOnly;
    primaryInstallBtn_->setVisible(directOk || lipOk || (rel && rel->downloadMode == DownloadMode::ExternalBrowserOnly));
    primaryInstallBtn_->setEnabled(directOk || lipOk || (rel && isSafeProviderUrl(rel->externalPageUrl.isValid() ? rel->externalPageUrl : l.projectUrl)));
    if (lipOk) primaryInstallBtn_->setText(tr("Review Lip Plan…"));
    else if (rel && rel->downloadMode == DownloadMode::ExternalBrowserOnly) primaryInstallBtn_->setText(tr("Open Provider Page"));
    else if (inst.installed && inst.updateAvailable) primaryInstallBtn_->setText(tr("Download & Update"));
    else primaryInstallBtn_->setText(tr("Download & Install"));

    openProviderBtn_->setEnabled(isSafeProviderUrl(l.projectUrl));
}

void MarketplacePage::reviewLipPlan()
{
    const auto *server = manager_.active();
    const QString root = defaultCacheRoot();
    QString previewText;
    if (server && !server->definition().leviLamina.isEmpty()) {
        const auto plan = previewLeviLaminaChanges(root, server->definition().directory);
        if (!plan.error.isEmpty())
            previewText = plan.error;
        else {
            previewText = QString::fromUtf8(plan.bytes).trimmed();
            if (previewText.isEmpty())
                previewText = tr("No pending Lip package changes returned for this workspace.");
        }
    } else {
        previewText = tr("Select a Windows LeviLamina server to run official Lip package installation, "
                         "or review %1 on LeviMC. Full Manager-driven in-UI Lip execution arrives in Phase 7.")
            .arg(activeDetail_.lipPackageId);
    }
    QMessageBox box(QMessageBox::Information, tr("Lip Package Plan"), previewText, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

void MarketplacePage::installSelectedRelease()
{
    auto *server = manager_.active();
    if (!server) {
        QMessageBox::information(this, tr("Select a server"), tr("Select a target managed server before installing content."));
        return;
    }
    const int rIdx = releaseCombo_->currentIndex();
    if (rIdx < 0 || rIdx >= activeDetail_.releases.size())
        return;

    const MarketplaceListing listingCopy = activeDetail_;
    const MarketplaceRelease rel = activeDetail_.releases.at(rIdx);
    const ServerDefinition targetDef = server->definition();
    const QString targetServerId = targetDef.id;

    const auto compat = evaluateCompatibility(listingCopy, &rel, &targetDef, installedPackageIds_);
    if (!compat.installable || !isSafeProviderUrl(rel.downloadUrl)) {
        QMessageBox::warning(this, tr("Cannot install directly"), compat.reason);
        return;
    }

    if (server->running()) {
        QMessageBox::information(this, tr("Stop server first"),
            tr("Stop %1 before downloading and installing packages so file transactions stay safe.").arg(targetDef.name));
        return;
    }

    const QString shaNotice = rel.publisherSha256.isEmpty()
        ? tr("No publisher SHA-256 provided — local archive inspection & SHA-256 calculation will run after download.")
        : tr("Publisher SHA-256 %1 will be verified on download.").arg(QString::fromLatin1(rel.publisherSha256.toHex()).left(16));

    const auto confirmBtn = QMessageBox::question(this, tr("Confirm Marketplace Installation"),
        tr("Target server: %1\nPackage: %2 %3\nFile: %4\n\n%5\n\nProceed with download and reviewed installation?")
            .arg(targetDef.name, listingCopy.title, rel.version, rel.fileName, shaNotice),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (confirmBtn != QMessageBox::Yes)
        return;

    auto stagingDir = std::make_shared<QTemporaryDir>();
    if (!stagingDir->isValid()) {
        QMessageBox::warning(this, tr("Staging unavailable"), tr("Could not create temporary staging directory."));
        return;
    }
    const QString safeFileName = QFileInfo(rel.fileName.isEmpty() ? QStringLiteral("package.zip") : rel.fileName).fileName();
    const QString stagedPath = stagingDir->filePath(safeFileName);
    const QByteArray expectedHex = rel.publisherSha256.isEmpty() ? QByteArray{} : rel.publisherSha256.toHex().toLower();

    ++activeDownloads_;
    const QString queueErr = queuePluginDownload(window(), rel.downloadUrl, expectedHex, stagedPath, this,
        [this, listingCopy, rel, targetServerId, stagedPath, stagingDir](const QString &dlError) {
            --activeDownloads_;
            if (!dlError.isEmpty()) {
                if (notify) notify(tr("Download failed: %1").arg(dlError));
                return;
            }
            // Bind strictly to original target server even if active selection changed during download!
            auto *destServer = manager_.find(targetServerId);
            if (!destServer || destServer->running()) {
                if (notify) notify(tr("Target server is missing or running; downloaded package remains staged for manual import."));
                return;
            }
            const ServerDefinition destDef = destServer->definition();
            const QByteArray actualSha = content::sha256File(stagedPath);
            if (!rel.publisherSha256.isEmpty() && actualSha != rel.publisherSha256) {
                QMessageBox::warning(this, tr("Checksum mismatch"), tr("Downloaded file SHA-256 did not match publisher digest."));
                return;
            }

            const auto review = content::inspectImport(stagedPath, destDef);
            QString installError;
            if (!review.error.isEmpty()) {
                // Allow updating existing plugin if inspectImport reported duplicate filename
                const QString existingPlugin = QDir(destDef.directory).filePath("plugins/" + QFileInfo(stagedPath).fileName());
                if (review.kind == content::ImportReview::Kind::Plugin && QFileInfo::exists(existingPlugin)) {
                    installError = content::installPlugin(destDef, review.plugin, existingPlugin, providerKey(listingCopy.provider));
                } else {
                    QMessageBox::warning(this, tr("Package rejected by security review"), review.error);
                    return;
                }
            } else {
                installError = content::applyImport(review, destDef, review.worldName);
            }

            if (!installError.isEmpty()) {
                QMessageBox::warning(this, tr("Installation failed"), installError);
                return;
            }

            ProvenanceReceipt receipt;
            receipt.providerKey = providerKey(listingCopy.provider);
            receipt.listingId = listingCopy.id;
            receipt.title = listingCopy.title;
            receipt.version = !review.plugin.version.isEmpty() ? review.plugin.version : rel.version;
            receipt.manifestUuid = !review.packs.packs.isEmpty() ? review.packs.packs.first().uuid : listingCopy.manifestUuid;
            receipt.packageId = !review.plugin.packageId.isEmpty() ? review.plugin.packageId : listingCopy.canonicalSlug;
            receipt.lipPackageId = listingCopy.lipPackageId;
            receipt.installedPath = QFileInfo(stagedPath).fileName();
            receipt.downloadUrl = rel.downloadUrl.toString();
            receipt.publisherSha256 = rel.publisherSha256;
            receipt.installedSha256 = actualSha;
            receipt.publisherHashVerified = !rel.publisherSha256.isEmpty();
            receipt.installedAt = QDateTime::currentDateTimeUtc();
            recordProvenanceReceipt(destDef.directory, receipt);

            inventory_->invalidate(destDef.id);
            const QJsonArray destCompanion = (destServer && destServer->companion().supports("plugins"))
                ? destServer->companion().plugins() : QJsonArray{};
            inventory_->requestRefresh(destDef, destCompanion, true);
            refreshInstalledSnapshot(false);
            applyFiltersAndRender();
            if (stack_->currentWidget() == detailView_)
                renderDetails();
            if (notify)
                notify(tr("Installed %1 %2 onto %3. Restart the server when ready.").arg(listingCopy.title, rel.version, destDef.name));
        });

    if (!queueErr.isEmpty()) {
        --activeDownloads_;
        QMessageBox::warning(this, tr("Download queue error"), queueErr);
    }
}

void MarketplacePage::promptAddGitHubRepo()
{
    bool ok = false;
    const QString input = QInputDialog::getText(this, tr("Add GitHub Plugin / Pack Repository"),
        tr("Enter a public GitHub repository (owner/repo or https://github.com/owner/repo):"),
        QLineEdit::Normal, {}, &ok);
    if (!ok || input.trimmed().isEmpty()) return;
    const QString normalized = MarketplaceService::normalizeGitHubSlug(input);
    if (normalized.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid repository"), tr("Enter a valid GitHub owner/repository identifier."));
        return;
    }
    service_.addGitHubRepository(normalized);
    refresh(true);
}

void MarketplacePage::openSettingsDialog()
{
    QDialog dlg(this);
    dlg.setObjectName("marketplaceSettingsDialog");
    dlg.setWindowTitle(tr("Marketplace Settings"));
    dlg.resize(580, 520);

    auto *layout = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout;

    auto cfg = service_.loadConfig();
    QList<QPair<ProviderId, QCheckBox *>> providerBoxes;
    for (const auto &cap : service_.allCapabilities()) {
        auto *box = new QCheckBox(cap.displayName);
        box->setChecked(service_.isProviderEnabled(cap.id));
        providerBoxes.append({cap.id, box});
        form->addRow(tr("Enabled provider"), box);
    }

    auto *offlineBox = new QCheckBox(tr("Offline cache browsing only (no remote HTTP requests)"));
    offlineBox->setChecked(cfg.offlineMode);
    form->addRow(tr("Offline mode"), offlineBox);

    auto *cfKey = new QLineEdit(cfg.curseForgeApiKey);
    cfKey->setEchoMode(QLineEdit::Password);
    cfKey->setPlaceholderText(tr("Optional CurseForge v1 x-api-key"));
    form->addRow(tr("CurseForge API key"), cfKey);

    auto *ghToken = new QLineEdit(cfg.githubToken);
    ghToken->setEchoMode(QLineEdit::Password);
    ghToken->setPlaceholderText(tr("Optional GitHub Personal Access Token (higher rate limit)"));
    form->addRow(tr("GitHub PAT"), ghToken);

    auto *pfEndpoint = new QLineEdit(cfg.playFabEndpoint);
    pfEndpoint->setPlaceholderText(QStringLiteral("https://20ca2.playfabapi.com"));
    form->addRow(tr("PlayFab endpoint"), pfEndpoint);

    auto *pfToken = new QLineEdit(cfg.playFabEntityToken);
    pfToken->setEchoMode(QLineEdit::Password);
    pfToken->setPlaceholderText(tr("Optional PlayFab X-EntityToken for Marketplace SearchItems"));
    form->addRow(tr("PlayFab X-EntityToken"), pfToken);

    auto *expirySpin = new QSpinBox;
    expirySpin->setRange(1, 30);
    expirySpin->setValue(service_.metadataCache().expiryDays());
    expirySpin->setSuffix(tr(" days"));
    form->addRow(tr("Cache expiration"), expirySpin);

    auto *cacheMbSpin = new QSpinBox;
    cacheMbSpin->setRange(8, 256);
    cacheMbSpin->setValue(int(service_.metadataCache().maxDiskBytes() / (1024 * 1024)));
    cacheMbSpin->setSuffix(tr(" MiB"));
    form->addRow(tr("Max metadata cache"), cacheMbSpin);

    layout->addLayout(form);

    auto *clearBtn = new ActionButton(tr("Clear cached metadata & thumbnails"), "trash");
    connect(clearBtn, &QPushButton::clicked, &dlg, [this, &dlg] {
        service_.clearAllCaches();
        QMessageBox::information(&dlg, tr("Cache cleared"), tr("Marketplace metadata and thumbnail caches were cleared."));
    });
    layout->addWidget(clearBtn);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;

    for (const auto &pair : providerBoxes)
        service_.setProviderEnabled(pair.first, pair.second->isChecked());
    cfg.offlineMode = offlineBox->isChecked();
    cfg.curseForgeApiKey = cfKey->text();
    cfg.githubToken = ghToken->text();
    cfg.playFabEndpoint = pfEndpoint->text().trimmed();
    cfg.playFabEntityToken = pfToken->text().trimmed();
    service_.saveConfig(cfg);
    service_.metadataCache().setExpiryDays(expirySpin->value());
    service_.metadataCache().setMaxDiskBytes(qint64(cacheMbSpin->value()) * 1024 * 1024);

    refresh(true);
}

void MarketplacePage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    lastRenderSignature_.clear();
    for (auto *btn : {refreshBtn_, addRepoBtn_, downloadsBtn_, settingsBtn_, backBtn_, loadMoreBtn_,
                      primaryInstallBtn_, openProviderBtn_, importFallbackBtn_,
                      cfTestKeyBtn_, cfSaveKeyBtn_, cfGetKeyBtn_,
                      playFabTestBtn_, playFabSaveBtn_, playFabOpenBtn_, playFabImportBtn_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
    for (auto *pill : providerPills_) {
        if (pill) pill->setAppearance(theme, animated);
    }
    for (auto *pill : categoryPills_) {
        if (pill) pill->setAppearance(theme, animated);
    }
    for (auto *chip : quickTagPills_) {
        if (chip) chip->setAppearance(theme, animated);
    }
    if (providerNotice_) providerNotice_->setAppearance(theme, animated);
    if (detailNotice_) detailNotice_->setAppearance(theme, animated);
    if (detailCompatSection_) detailCompatSection_->setAppearance(theme);
    if (emptyState_) emptyState_->setAppearance(theme, animated);
    if (detailProviderBadge_) detailProviderBadge_->setAppearance(theme);
    if (detailCompatBadge_) detailCompatBadge_->setAppearance(theme);
    if (detailInstallBadge_) detailInstallBadge_->setAppearance(theme);
    if (!filtered_.isEmpty())
        rebuildCards();
}

void MarketplacePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshInstalledSnapshot(true);
    if (!initialLoaded_) {
        initialLoaded_ = true;
        refresh(false);
    }
}

void MarketplacePage::hideEvent(QHideEvent *event)
{
    service_.cancelAll();
    searching_ = false;
    loadingMore_ = false;
    if (refreshBtn_) refreshBtn_->setEnabled(true);
    if (loadMoreBtn_) {
        loadMoreBtn_->setLoading(false);
        loadMoreBtn_->setText(tr("Load More"));
    }
    QWidget::hideEvent(event);
}

void MarketplacePage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int cols = responsiveColumns();
    if (cols != columns_ && !filtered_.isEmpty() && stack_->currentWidget() == catalogView_)
        rebuildCards();
}
