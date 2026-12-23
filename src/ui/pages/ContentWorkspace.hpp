#pragma once

#include "content/CompatibilityEngine.hpp"
#include "content/ContentInventory.hpp"
#include "services/ExtensionRegistry.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class CompatibilityPage;
class ContentCard;
class ContentPage;
class EmptyState;
class ImportPage;
class InlineNotice;
class LeviCataloguePage;
class MarketplacePage;
class PageHeader;
class QLabel;
class QStackedWidget;
class QWidget;
class SectionTabs;
class ServerManager;
class StatusBadge;

class ContentWorkspace final : public QWidget {
public:
    explicit ContentWorkspace(ServerManager &manager, QWidget *parent = nullptr);

    void openSection(const QString &section);
    QString currentSection() const;
    void selectWorld(const QString &world);
    void setAppearance(const Theme &theme, bool animated);

    bool busy() const;
    ImportPage *importPage() const { return import_; }
    ContentPage *pluginsPage() const { return plugins_; }
    ContentPage *addonsPage() const { return addons_; }
    LeviCataloguePage *cataloguePage() const { return catalogue_; }
    MarketplacePage *marketplacePage() const { return marketplace_; }
    CompatibilityPage *compatibilityPage() const { return compatibility_; }
    content::ContentInventoryService &inventory() { return inventory_; }
    content::compat::CompatibilityService &compatibilityService() { return compatService_; }
    void refreshExtensionStates();

    std::function<void()> openPerformance;
    std::function<void()> openOptimization;
    std::function<void()> retryCompanion;
    std::function<void()> editPluginConfig;
    std::function<void(const QString &)> notify;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void switchTab(const QString &id);
    void updateContext();
    void ensureSection(const QString &id);
    void applyExtensionState(const QString &key, const QString &value);
    QWidget *buildExtensionsView();
    QWidget *buildMarketplaceHost();
    QWidget *buildImportHost();

    ServerManager &manager_;
    content::ContentInventoryService inventory_;
    content::compat::CompatibilityService compatService_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    PageHeader *header_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    ActionButton *importButton_ = nullptr, *backFromImport_ = nullptr;
    QWidget *importBar_ = nullptr;
    InlineNotice *loaderNotice_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    QWidget *marketplaceHost_ = nullptr;
    QWidget *marketplaceNoticeHost_ = nullptr;
    EmptyState *marketplaceDisabled_ = nullptr;
    LeviCataloguePage *catalogue_ = nullptr;
    MarketplacePage *marketplace_ = nullptr;

    ContentPage *plugins_ = nullptr;
    ContentPage *addons_ = nullptr;
    CompatibilityPage *compatibility_ = nullptr;
    QWidget *extensions_ = nullptr;

    QWidget *importHost_ = nullptr;
    EmptyState *importDisabled_ = nullptr;
    ImportPage *import_ = nullptr;

    struct ExtensionWidgets {
        extensions::ExtensionId id = extensions::ExtensionId::AddonManager;
        QString key;
        QString sectionId;
        QString providerKey;
        StatusBadge *badge = nullptr;
        QLabel *status = nullptr;
        ActionButton *open = nullptr;
        ActionButton *change = nullptr;
        ActionButton *settingsBtn = nullptr;
        ActionButton *refreshBtn = nullptr;
        ActionButton *clearCacheBtn = nullptr;
        ActionButton *repairBtn = nullptr;
        ActionButton *diagBtn = nullptr;
        ActionButton *remove = nullptr;
    };
    QList<ExtensionWidgets> extWidgets_;
};
