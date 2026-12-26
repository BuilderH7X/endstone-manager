#include "ui/pages/ContentWorkspace.hpp"

#include "content/ContentProviderBoundary.hpp"
#include "server/ServerManager.hpp"
#include "services/Diagnostics.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/AddonPortalPage.hpp"
#include "ui/pages/CompatibilityPage.hpp"
#include "ui/pages/ContentPage.hpp"
#include "ui/pages/ImportPage.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

QString loaderDisplayName(const ServerDefinition &def)
{
    if (!def.leviLamina.isEmpty()) return QObject::tr("LeviLamina");
    if (!def.endstone.isEmpty()) return QObject::tr("Endstone");
    return QObject::tr("Bedrock Dedicated");
}

QString redirectLegacySection(const QString &section)
{
    if (section == QLatin1String("marketplace")
        || section == QLatin1String("levicatalogue")
        || section == QLatin1String("catalogue")) {
        return QStringLiteral("plugins");
    }
    if (section == QLatin1String("extensions"))
        return QStringLiteral("mcpedl");
    return section;
}

} // namespace

ContentWorkspace::ContentWorkspace(ServerManager &manager, QWidget *parent)
    : QWidget(parent), manager_(manager), inventory_(this)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    header_ = new PageHeader(tr("Content"),
        tr("Manage installed plugins or mods, Bedrock add-ons, community portals, and compatibility checks."), this);
    importButton_ = new ActionButton(tr("Import Content"), "download", true);
    importButton_->setObjectName("importContentButton");
    importButton_->setToolTip(tr("Inspect and import a local world, add-on, or plugin package"));
    connect(importButton_, &QPushButton::clicked, this, [this] { openSection("import"); });
    header_->addAction(importButton_);
    layout->addWidget(header_);

    tabs_ = new SectionTabs(this);
    tabs_->setObjectName("contentSectionTabs");
    tabs_->addTab("plugins", tr("Plugins & Mods"), "plugins", tr("Manage Endstone plugins or LeviLamina mods"));
    tabs_->addTab("addons", tr("Add-ons"), "addons", tr("Manage Bedrock behavior and resource packs"));
    tabs_->addTab("mcpedl", tr("MCPEDL"), "catalogue", tr("Browse and install Bedrock add-ons from api.mcpedl.com"));
    tabs_->addTab("curseforge", tr("CurseForge"), "plugins", tr("Browse and install Bedrock add-ons from CurseForge"));
    tabs_->addTab("compatibility", tr("Compatibility"), "check", tr("Run static compatibility, dependency, and conflict checks"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    importBar_ = new QWidget(this);
    auto *barLayout = new QHBoxLayout(importBar_);
    barLayout->setContentsMargins(0, 0, 0, 0);
    barLayout->setSpacing(8);
    backFromImport_ = new ActionButton(tr("Back to Content"), "chevron");
    barLayout->addWidget(backFromImport_);
    barLayout->addWidget(label(tr("Contextual Import \u2014 drop or browse a local package for the active server"), "caption", importBar_));
    barLayout->addStretch();
    connect(backFromImport_, &QPushButton::clicked, this, [this] { openSection("plugins"); });
    importBar_->hide();
    layout->addWidget(importBar_);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName("contentWorkspaceStack");
    layout->addWidget(stack_, 1);

    importHost_ = buildImportHost();
    stack_->addWidget(importHost_);

    connect(&manager_, &ServerManager::activeChanged, this, &ContentWorkspace::updateContext);
    connect(&manager_, &ServerManager::activityChanged, this, &ContentWorkspace::updateContext);

    tabs_->setCurrentId("plugins", false);
    switchTab("plugins");
    refreshExtensionStates();
    updateContext();
}

QWidget *ContentWorkspace::buildImportHost()
{
    auto *host = new QWidget(stack_);
    auto *layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    return host;
}

void ContentWorkspace::refreshExtensionStates()
{
    const auto ensureEnabled = [](extensions::ExtensionId id) {
        if (!extensions::ExtensionRegistry::isInstalled(id))
            extensions::ExtensionRegistry::setInstalled(id, true);
        if (!extensions::ExtensionRegistry::isEnabled(id))
            extensions::ExtensionRegistry::setEnabled(id, true);
    };
    ensureEnabled(extensions::ExtensionId::AddonManager);
    ensureEnabled(extensions::ExtensionId::Mcpedl);
    ensureEnabled(extensions::ExtensionId::CurseForge);
    if (tabs_) {
        tabs_->setTabVisible(QStringLiteral("mcpedl"), true);
        tabs_->setTabVisible(QStringLiteral("curseforge"), true);
    }
    if (import_)
        import_->setVisible(true);
}

void ContentWorkspace::ensureSection(const QString &id)
{
    if (id == "plugins" && !plugins_) {
        plugins_ = new ContentPage(manager_, false, &inventory_, stack_);
        plugins_->setAppearance(theme_, animated_);
        plugins_->openPerformance = [this] { if (openPerformance) openPerformance(); };
        plugins_->openOptimization = [this] { if (openOptimization) openOptimization(); };
        plugins_->retryCompanion = [this] { if (retryCompanion) retryCompanion(); };
        plugins_->openCompanionSettings = [this] { if (openCompanionSettings) openCompanionSettings(); };
        plugins_->openImport = [this] { openSection("import"); };
        plugins_->editPluginConfig = [this] { if (editPluginConfig) editPluginConfig(); };
        plugins_->notify = [this](const QString &text) { if (notify) notify(text); };
        stack_->addWidget(plugins_);
    } else if (id == "addons" && !addons_) {
        addons_ = new ContentPage(manager_, true, &inventory_, stack_);
        addons_->setAppearance(theme_, animated_);
        addons_->openPerformance = [this] { if (openPerformance) openPerformance(); };
        addons_->openImport = [this] { openSection("import"); };
        addons_->notify = [this](const QString &text) { if (notify) notify(text); };
        stack_->addWidget(addons_);
    } else if (id == "mcpedl" && !mcpedl_) {
        mcpedl_ = new AddonPortalPage(AddonPortalPage::PortalKind::Mcpedl, manager_, &inventory_, stack_);
        mcpedl_->setAppearance(theme_, animated_);
        mcpedl_->notify = [this](const QString &text) { if (notify) notify(text); };
        mcpedl_->installSucceeded = [this](const QString &title) { if (addonInstalled) addonInstalled(title); };
        content::provider::ContentProviderRegistry::instance().registerProvider(mcpedl_->providerObject());
        stack_->addWidget(mcpedl_);
    } else if (id == "curseforge" && !curseforge_) {
        curseforge_ = new AddonPortalPage(AddonPortalPage::PortalKind::CurseForge, manager_, &inventory_, stack_);
        curseforge_->setAppearance(theme_, animated_);
        curseforge_->notify = [this](const QString &text) { if (notify) notify(text); };
        curseforge_->installSucceeded = [this](const QString &title) { if (addonInstalled) addonInstalled(title); };
        content::provider::ContentProviderRegistry::instance().registerProvider(curseforge_->providerObject());
        stack_->addWidget(curseforge_);
    } else if (id == "compatibility" && !compatibility_) {
        compatibility_ = new CompatibilityPage(manager_, compatService_, stack_);
        compatibility_->setAppearance(theme_, animated_);
        compatibility_->notify = [this](const QString &text) { if (notify) notify(text); };
        stack_->addWidget(compatibility_);
    } else if (id == "import" && !import_) {
        import_ = new ImportPage(manager_, &inventory_, importHost_);
        import_->setAppearance(theme_, animated_);
        importHost_->layout()->addWidget(import_);
    }
}

void ContentWorkspace::switchTab(const QString &id)
{
    importBar_->hide();
    tabs_->show();
    const QString targetId = redirectLegacySection(id);
    ensureSection(targetId);
    QWidget *target = plugins_;
    if (targetId == "plugins" && plugins_)
        target = plugins_;
    else if (targetId == "addons" && addons_)
        target = addons_;
    else if (targetId == "mcpedl" && mcpedl_)
        target = mcpedl_;
    else if (targetId == "curseforge" && curseforge_)
        target = curseforge_;
    else if (targetId == "compatibility" && compatibility_)
        target = compatibility_;
    if (!target) return;
    PageTransition::transitionTo(stack_, target, animated_, MotionController::Scope::PageTransition,
                                 design::motion::workspaceTab().distancePx);
    refreshExtensionStates();
    updateContext();
}

void ContentWorkspace::openSection(const QString &section)
{
    if (section == "import") {
        tabs_->hide();
        importBar_->show();
        ensureSection("import");
        PageTransition::transitionTo(stack_, importHost_, animated_, MotionController::Scope::PageTransition,
                                     design::motion::workspaceTab().distancePx);
        refreshExtensionStates();
        updateContext();
        return;
    }
    const QString targetId = redirectLegacySection(section);
    refreshExtensionStates();
    tabs_->setCurrentId(targetId, false);
    if (tabs_->currentId() == targetId)
        switchTab(targetId);
}

QString ContentWorkspace::currentSection() const
{
    if (!importBar_->isHidden())
        return QStringLiteral("import");
    return tabs_->currentId();
}

void ContentWorkspace::selectWorld(const QString &world)
{
    openSection("addons");
    if (addons_)
        addons_->selectWorld(world);
}

void ContentWorkspace::updateContext()
{
    auto *server = manager_.active();
    if (isVisible()) {
        if (server) {
            const QJsonArray companionPlugins = server->companion().supports("plugins")
                ? server->companion().plugins() : QJsonArray{};
            inventory_.setActiveObservation(true, server->definition(), companionPlugins);
        } else {
            inventory_.setActiveObservation(false);
        }
    }
    if (!server) {
        header_->setContextBadge(tr("No server selected"), NoticeTone::Muted);
        header_->setSubtitle(tr("Select or create a server to manage plugins, mods, add-ons, MCPEDL/CurseForge portals, and local imports."));
        return;
    }
    const auto &def = server->definition();
    const bool isLevi = !def.leviLamina.isEmpty();
    const bool isEndstone = !isLevi && !def.endstone.isEmpty();
    const QString loaderName = loaderDisplayName(def);
    header_->setContextBadge(loaderName, (isLevi || isEndstone) ? NoticeTone::Accent : NoticeTone::Warning);
    if (isEndstone)
        header_->setSubtitle(tr("Managing Endstone plugins, Bedrock add-ons, community portals, and compatibility for %1.").arg(def.name));
    else if (isLevi)
        header_->setSubtitle(tr("Managing LeviLamina server mods, Bedrock add-ons, community portals, and compatibility for %1.").arg(def.name));
    else
        header_->setSubtitle(tr("Managing Bedrock add-ons, community portals, and world packs for %1.").arg(def.name));
}

bool ContentWorkspace::busy() const
{
    return (import_ && import_->applying())
        || (mcpedl_ && mcpedl_->busy())
        || (curseforge_ && curseforge_->busy());
}

void ContentWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (tabs_) tabs_->setAppearance(theme);
    if (importButton_) importButton_->setAppearance(theme, animated);
    if (backFromImport_) backFromImport_->setAppearance(theme, animated);
    if (plugins_) plugins_->setAppearance(theme, animated);
    if (addons_) addons_->setAppearance(theme, animated);
    if (mcpedl_) mcpedl_->setAppearance(theme, animated);
    if (curseforge_) curseforge_->setAppearance(theme, animated);
    if (compatibility_) compatibility_->setAppearance(theme, animated);
    if (import_) import_->setAppearance(theme, animated);
}

void ContentWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshExtensionStates();
    updateContext();
}

void ContentWorkspace::hideEvent(QHideEvent *event)
{
    inventory_.setActiveObservation(false);
    QWidget::hideEvent(event);
}

void ContentWorkspace::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
}
