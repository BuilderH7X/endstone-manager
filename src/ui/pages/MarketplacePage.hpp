#pragma once

#include "content/ContentInventory.hpp"
#include "marketplace/MarketplaceProviders.hpp"
#include "ui/themes/Theme.hpp"

#include <QHash>
#include <QList>
#include <QTimer>
#include <QWidget>
#include <functional>

class ActionButton;
class ContentCard;
class EmptyState;
class ExpandableSection;
class InlineNotice;
class QCheckBox;
class QComboBox;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTemporaryDir;
class QVBoxLayout;
class ServerManager;
class StatusBadge;

class MarketplacePage final : public QWidget {
public:
    MarketplacePage(ServerManager &manager, const QString &cacheDirectory = {}, QWidget *parent = nullptr);
    MarketplacePage(ServerManager &manager, const QString &cacheDirectory,
                    content::ContentInventoryService *inventory, QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void refresh(bool forceRemote = false);
    void selectProvider(const QString &providerKey);
    void renderSeededForTesting();
    void setOfflineModeForTesting(bool offline);

    marketplace::MarketplaceService &service() { return service_; }
    QList<marketplace::MarketplaceListing> filteredListings() const { return filtered_; }
    int visibleCardCount() const;
    bool inDetailView() const;
    bool busy() const { return searching_ || activeDownloads_ > 0; }

    std::function<void()> openImportCenter;
    std::function<void()> openPluginsTab;
    std::function<void(const QString &message)> notify;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *buildCatalogView();
    QWidget *buildDetailView();

    marketplace::MarketplaceQuery currentQuery() const;
    void refreshInstalledSnapshot(bool requestBackground = true);
    bool applyCachedInventorySnapshot(const content::ServerInventorySnapshot &snap);
    void applyFiltersAndRender();
    void rebuildCards();
    void updateProviderBanner();
    void updateGuidedPanels();
    void updateQuickTagsVisibility();
    bool shouldTriggerRemoteQuery(const QString &providerKey) const;
    void loadMoreRemote();
    void openDetails(const marketplace::MarketplaceListing &listing);
    void renderDetails(bool selectBestRelease = false);
    void installSelectedRelease();
    void reviewLipPlan();
    void openSettingsDialog();
    void promptAddGitHubRepo();
    int responsiveColumns() const;

    ServerManager &manager_;
    marketplace::MarketplaceService service_;
    content::ContentInventoryService *inventory_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    bool initialLoaded_ = false;
    bool searching_ = false;
    bool loadingMore_ = false;
    bool hadRemoteSearch_ = false;
    int activeDownloads_ = 0;
    int currentPage_ = 0;
    int columns_ = 2;
    quint64 installedSnapshotGen_ = 0;
    int catalogScrollPos_ = 0;
    QString installedSnapshotServerId_;
    QString lastRenderSignature_;

    QTimer searchDebounce_;
    QStackedWidget *stack_ = nullptr;

    // Catalog controls
    QWidget *catalogView_ = nullptr;
    QLineEdit *searchEdit_ = nullptr;
    QComboBox *providerFilter_ = nullptr;
    QComboBox *kindFilter_ = nullptr;
    QComboBox *categoryFilter_ = nullptr;
    QComboBox *sortCombo_ = nullptr;
    QCheckBox *compatibleOnly_ = nullptr;
    QCheckBox *installedOnly_ = nullptr;
    ActionButton *refreshBtn_ = nullptr;
    ActionButton *addRepoBtn_ = nullptr;
    ActionButton *downloadsBtn_ = nullptr;
    ActionButton *settingsBtn_ = nullptr;
    InlineNotice *providerNotice_ = nullptr;
    QWidget *providerStripWidget_ = nullptr;
    QHash<QString, ActionButton *> providerPills_;
    QWidget *categoryStripWidget_ = nullptr;
    QHash<int, ActionButton *> categoryPills_;
    QWidget *quickTagsWidget_ = nullptr;
    QHash<QString, ActionButton *> quickTagPills_;
    QFrame *curseForgeSetupPanel_ = nullptr;
    QLineEdit *cfInlineKeyEdit_ = nullptr;
    ActionButton *cfSaveKeyBtn_ = nullptr;
    ActionButton *cfTestKeyBtn_ = nullptr;
    ActionButton *cfGetKeyBtn_ = nullptr;
    QLabel *cfTestStatus_ = nullptr;
    QFrame *playFabSetupPanel_ = nullptr;
    QLineEdit *playFabEndpointEdit_ = nullptr;
    QLineEdit *playFabTokenEdit_ = nullptr;
    ActionButton *playFabTestBtn_ = nullptr;
    ActionButton *playFabSaveBtn_ = nullptr;
    ActionButton *playFabOpenBtn_ = nullptr;
    ActionButton *playFabImportBtn_ = nullptr;
    QLabel *playFabStatus_ = nullptr;
    QLabel *summaryLabel_ = nullptr;
    QScrollArea *cardsScroll_ = nullptr;
    QWidget *cardsHost_ = nullptr;
    QGridLayout *cardsGrid_ = nullptr;
    EmptyState *emptyState_ = nullptr;
    QPushButton *prevPageBtn_ = nullptr;
    QPushButton *nextPageBtn_ = nullptr;
    ActionButton *loadMoreBtn_ = nullptr;
    QLabel *pageLabel_ = nullptr;

    // Detail controls
    QWidget *detailView_ = nullptr;
    ActionButton *backBtn_ = nullptr;
    QLabel *detailThumb_ = nullptr;
    QLabel *detailTitle_ = nullptr;
    QLabel *detailMeta_ = nullptr;
    StatusBadge *detailProviderBadge_ = nullptr;
    StatusBadge *detailCompatBadge_ = nullptr;
    StatusBadge *detailInstallBadge_ = nullptr;
    InlineNotice *detailNotice_ = nullptr;
    ExpandableSection *detailCompatSection_ = nullptr;
    QLabel *detailCompatInfo_ = nullptr;
    QComboBox *releaseCombo_ = nullptr;
    QLabel *releaseInfo_ = nullptr;
    QPlainTextEdit *detailDescription_ = nullptr;
    QPlainTextEdit *detailChangelog_ = nullptr;
    QWidget *depsContainer_ = nullptr;
    QVBoxLayout *depsLayout_ = nullptr;
    QWidget *screenshotsContainer_ = nullptr;
    QHBoxLayout *screenshotsLayout_ = nullptr;
    ActionButton *primaryInstallBtn_ = nullptr;
    ActionButton *openProviderBtn_ = nullptr;
    ActionButton *importFallbackBtn_ = nullptr;

    // Cached server-side installation inventory
    QStringList installedPackageIds_;
    QHash<QString, QString> pluginVersions_;
    QHash<QString, QString> packVersions_;
    QHash<QString, QString> lipVersions_;
    QList<marketplace::ProvenanceReceipt> receipts_;
    QList<marketplace::MarketplaceListing> filtered_;
    QHash<QString, marketplace::MarketplaceListing> catalogIndex_;
    marketplace::MarketplaceListing activeDetail_;
};
