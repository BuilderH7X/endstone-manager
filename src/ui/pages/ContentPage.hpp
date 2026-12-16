#pragma once

#include "content/BedrockPacks.hpp"
#include "content/ContentInventory.hpp"
#include "content/ContentProvenance.hpp"
#include "content/DependencyGraph.hpp"
#include "content/Plugins.hpp"
#include "marketplace/MarketplaceCache.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "ui/themes/Theme.hpp"

#include <QFileSystemWatcher>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <memory>

class ActionButton;
class EmptyState;
class ExpandableSection;
class InlineNotice;
class QCheckBox;
class QComboBox;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSortFilterProxyModel;
class QStackedWidget;
class QStandardItemModel;
class QTableView;
class QTemporaryDir;
class QVBoxLayout;
class ServerManager;
class StatusBadge;

class ContentPage final : public QWidget {
public:
    void selectWorld(const QString &world);
    ContentPage(ServerManager &manager, bool packs, QWidget *parent = nullptr);
    ContentPage(ServerManager &manager, bool packs, content::ContentInventoryService *inventory, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);

    int visibleCardCount() const;
    int filteredItemCount() const;
    bool inDetailView() const;
    bool showingBuiltinPacks() const;
    void setShowBuiltinPacks(bool show);
    void setCompactTableMode(bool tableMode);
    content::InventoryCounts addonCounts() const { return addonCounts_; }
    QList<content::AddonGroup> groupedAddons() const { return addonGroups_; }
    QList<content::PluginInfo> pluginInventory() const { return plugins_; }

    // Benchmarking & test hooks (synthetic normalized records only)
    void renderSyntheticInventoryForTesting(int count);

    std::function<void()> openPerformance;
    std::function<void()> openOptimization;
    std::function<void()> editPluginConfig;
    std::function<void()> retryCompanion;
    std::function<void()> openMarketplace;
    std::function<void(const QString &message)> notify;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QString preferredWorld_;
    void refresh(bool force = true);
    void applyInventorySnapshot(const content::ServerInventorySnapshot &snapshot);
    void applyFiltersAndRender();
    void rebuildCards();
    void updateTable();
    void syncWatcher();
    void openDetails(int index);
    void renderDetails();
    void openConfigEditor(const QString &relativePath);
    void openBulkAction(const QString &actionKind);
    void togglePackActivation(const content::AddonGroup &group, bool activate);
    void chooseFile(bool directory, bool update = false);
    void openPackage(const QString &file, const QString &replace = {}, const QString &source = {},
                     const QByteArray &expected = {}, std::shared_ptr<QTemporaryDir> temporary = {});
    void chooseRemote(bool update = false);
    void showLipPlan(const QString &packageId, int actionMode = -1);
    void promptInstallLipMod();
    void removePluginOrToggle(const content::PluginInfo &plugin, bool remove);
    void uninstallAddonGroup(const content::AddonGroup &group);
    void confirmUnverifiedGroup(const content::AddonGroup &group);
    void worldEditor();
    void examineConflicts();
    void showDependenciesDialog(int index);
    void validateRuntime();
    void rollback();
    void mutate(std::function<QString()> work);
    void setBusy(bool busy, const QString &status);
    bool displayingMods() const;
    int responsiveColumns() const;
    int selected() const;
    QString findUpdateVersion(const QString &identity, const QString &uuid, const QString &installedVer) const;

    ServerManager &manager_;
    content::ContentInventoryService *inventory_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    bool packs_ = false;
    bool busy_ = false;
    bool rescan_ = false;
    bool tableMode_ = false;
    bool bulkMode_ = false;
    bool syntheticMode_ = false;
    int columns_ = 2;
    int currentPage_ = 0;
    int activeDetailIndex_ = -1;
    quint64 scanGeneration_ = 0;
    QString loadedServerId_;
    QString lastRenderSignature_;

    QList<content::Pack> rawAddons_;
    QList<content::ClassifiedPack> classifiedAddons_;
    QList<content::AddonGroup> addonGroups_;
    QHash<QString, content::WorldPacks> worldsData_;
    QList<content::PluginInfo> plugins_;
    QHash<QString, QStringList> pluginConfigFiles_;
    QList<marketplace::ProvenanceReceipt> receipts_;
    QHash<QString, marketplace::MarketplaceListing> marketCatalogIndex_;
    content::InventoryCounts addonCounts_;
    QStringList worlds_;
    QList<int> filteredIndices_;
    QSet<QString> selectedBulkIds_;

    QFileSystemWatcher watcher_;
    QTimer watcherDebounce_;

    QStackedWidget *pageStack_ = nullptr;
    QWidget *catalogView_ = nullptr;
    QWidget *detailView_ = nullptr;

    QLabel *heading_ = nullptr;
    QLabel *status_ = nullptr;
    QLabel *countsSummary_ = nullptr;
    QLabel *pageLabel_ = nullptr;
    QLineEdit *searchEdit_ = nullptr;
    QComboBox *world_ = nullptr;
    QComboBox *filter_ = nullptr;
    QComboBox *originFilter_ = nullptr;
    QComboBox *kind_ = nullptr;
    QComboBox *compatibility_ = nullptr;
    QComboBox *sortCombo_ = nullptr;
    QCheckBox *showBuiltinCheck_ = nullptr;
    QCheckBox *bulkModeCheck_ = nullptr;
    QPushButton *viewModeBtn_ = nullptr;
    QPushButton *resetFiltersBtn_ = nullptr;
    QPushButton *prevPageBtn_ = nullptr;
    QPushButton *nextPageBtn_ = nullptr;

    QWidget *bulkBar_ = nullptr;
    QLabel *bulkCountLabel_ = nullptr;

    QScrollArea *cardsScroll_ = nullptr;
    QWidget *cardsHost_ = nullptr;
    QGridLayout *cardsGrid_ = nullptr;
    QWidget *builtinHeaderWidget_ = nullptr;
    QGridLayout *builtinGrid_ = nullptr;
    EmptyState *emptyState_ = nullptr;

    QStandardItemModel *model_ = nullptr;
    QSortFilterProxyModel *proxy_ = nullptr;
    QTableView *table_ = nullptr;

    // Detail view controls
    ActionButton *detailBackBtn_ = nullptr;
    QLabel *detailIcon_ = nullptr;
    QLabel *detailTitle_ = nullptr;
    QLabel *detailMeta_ = nullptr;
    StatusBadge *detailOriginBadge_ = nullptr;
    StatusBadge *detailCompatBadge_ = nullptr;
    StatusBadge *detailStateBadge_ = nullptr;
    InlineNotice *detailNotice_ = nullptr;
    QHBoxLayout *detailActionsLayout_ = nullptr;
    QPlainTextEdit *detailOverview_ = nullptr;
    QPlainTextEdit *detailWorldsRuntime_ = nullptr;
    QVBoxLayout *detailConfigsLayout_ = nullptr;
    content::DependencyGraphWidget *detailGraphWidget_ = nullptr;
    QPlainTextEdit *detailDepsText_ = nullptr;
    QPlainTextEdit *detailAdvancedText_ = nullptr;
    ExpandableSection *detailAdvancedSection_ = nullptr;

    QList<ActionButton *> buttons_, endstoneActions_, packToolbarActions_;
    ActionButton *lipUpdate_ = nullptr, *lipInstall_ = nullptr;
};
