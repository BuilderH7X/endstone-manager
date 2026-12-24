#include "ui/pages/ContentWorkspace.hpp"

#include "server/ServerManager.hpp"
#include "services/Diagnostics.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/CompatibilityPage.hpp"
#include "ui/pages/ContentPage.hpp"
#include "ui/pages/ImportPage.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {
NoticeTone healthTone(extensions::ExtensionHealth health)
{
    using H = extensions::ExtensionHealth;
    switch (health) {
    case H::Enabled: return NoticeTone::Accent;
    case H::Failed: return NoticeTone::Error;
    case H::Disabled:
    default: return NoticeTone::Muted;
    }
}

QString loaderDisplayName(const ServerDefinition &def)
{
    if (!def.leviLamina.isEmpty()) return QObject::tr("LeviLamina");
    if (!def.endstone.isEmpty()) return QObject::tr("Endstone");
    return QObject::tr("Bedrock Dedicated");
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
        tr("Manage installed plugins or mods, Bedrock add-ons, static compatibility checks, local extensions, and package imports."), this);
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
    tabs_->addTab("compatibility", tr("Compatibility"), "check", tr("Run static compatibility, dependency, and conflict checks"));
    tabs_->addTab("extensions", tr("Extensions"), "extensions", tr("Enable, disable, or manage local Manager extensions"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    importBar_ = new QWidget(this);
    auto *barLayout = new QHBoxLayout(importBar_);
    barLayout->setContentsMargins(0, 0, 0, 0);
    barLayout->setSpacing(8);
    backFromImport_ = new ActionButton(tr("Back to Content"), "chevron");
    barLayout->addWidget(backFromImport_);
    barLayout->addWidget(label(tr("Contextual Import — drop or browse a local package for the active server"), "caption", importBar_));
    barLayout->addStretch();
    connect(backFromImport_, &QPushButton::clicked, this, [this] { openSection("plugins"); });
    importBar_->hide();
    layout->addWidget(importBar_);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName("contentWorkspaceStack");
    layout->addWidget(stack_, 1);

    extensions_ = buildExtensionsView();
    importHost_ = buildImportHost();
    stack_->addWidget(extensions_);
    stack_->addWidget(importHost_);

    connect(&manager_, &ServerManager::activeChanged, this, &ContentWorkspace::updateContext);
    connect(&manager_, &ServerManager::activityChanged, this, &ContentWorkspace::updateContext);

    tabs_->setCurrentId("plugins", false);
    switchTab("plugins");
    updateContext();
}

QWidget *ContentWorkspace::buildImportHost()
{
    auto *host = new QWidget(stack_);
    auto *layout = new QVBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    importDisabled_ = new EmptyState("download", tr("Import Center Disabled"),
        tr("Enable the Import Center extension in Extensions to inspect and stage local .mcaddon, .mcpack, .mcworld and plugin files."), host);
    importDisabled_->setPrimaryAction(tr("Enable Import Center"), "extensions", [this] {
        applyExtensionState("extensions/importCenter", "enabled");
    });
    layout->addWidget(importDisabled_, 1);
    return host;
}

QWidget *ContentWorkspace::buildExtensionsView()
{
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto *center = new QWidget(scroll);
    center->setObjectName("pageRoot");
    center->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(center);
    layout->setContentsMargins(4, 6, 4, 12);
    layout->setSpacing(10);

    auto *intro = label(tr("Manage built-in local content extensions. External marketplace and catalogue providers were removed in favor of a provider-independent contributor boundary."), "caption", center);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    for (const auto &desc : extensions::ExtensionRegistry::allDescriptors()) {
        auto *card = new ContentCard(desc.title, desc.summary, center);
        card->setObjectName(QStringLiteral("extensionCard_%1").arg(desc.key));
        card->setMetadata(QStringLiteral("%1 · Extension v%2").arg(desc.capabilitySummary, desc.version));

        auto *badge = new StatusBadge({}, NoticeTone::Muted, card);
        auto *status = label({}, "caption", card);
        status->setTextFormat(Qt::PlainText);

        auto *open = new ActionButton(tr("Open"), desc.iconName);
        auto *change = new ActionButton(tr("Enable"), {}, true);
        auto *settingsBtn = new ActionButton(tr("Settings…"), "settings");
        auto *refreshBtn = new ActionButton(tr("Refresh"), "restart");
        auto *repairBtn = new ActionButton(tr("Repair"), "reset");
        auto *diagBtn = new ActionButton(tr("Diagnostics"), "info");
        auto *remove = new ActionButton(tr("Remove"));

        change->setObjectName(QStringLiteral("changeImportExtension"));
        remove->setObjectName(QStringLiteral("removeImportExtension"));
        open->setObjectName(QStringLiteral("openExtension_%1").arg(desc.key));
        settingsBtn->setObjectName(QStringLiteral("settingsExtension_%1").arg(desc.key));
        refreshBtn->setObjectName(QStringLiteral("refreshExtension_%1").arg(desc.key));
        repairBtn->setObjectName(QStringLiteral("repairExtension_%1").arg(desc.key));
        diagBtn->setObjectName(QStringLiteral("diagExtension_%1").arg(desc.key));

        status->setWordWrap(true);
        card->addAction(badge);
        card->addAction(status);
        if (auto *cardLayout = qobject_cast<QVBoxLayout *>(card->layout())) {
            auto *btnBar = new QWidget(card);
            auto *btnRow = new QHBoxLayout(btnBar);
            btnRow->setContentsMargins(0, 4, 0, 0);
            btnRow->setSpacing(6);
            btnRow->addWidget(open);
            btnRow->addWidget(change);
            btnRow->addWidget(settingsBtn);
            btnRow->addWidget(refreshBtn);
            btnRow->addWidget(repairBtn);
            btnRow->addWidget(diagBtn);
            btnRow->addWidget(remove);
            btnRow->addStretch();
            cardLayout->addWidget(btnBar);
        }
        layout->addWidget(card);

        ExtensionWidgets widgets;
        widgets.id = desc.id;
        widgets.key = QStringLiteral("extensions/importCenter");
        widgets.sectionId = desc.targetSection;
        widgets.badge = badge;
        widgets.status = status;
        widgets.open = open;
        widgets.change = change;
        widgets.settingsBtn = settingsBtn;
        widgets.refreshBtn = refreshBtn;
        widgets.repairBtn = repairBtn;
        widgets.diagBtn = diagBtn;
        widgets.remove = remove;
        extWidgets_.append(widgets);

        connect(open, &QPushButton::clicked, this, [this, section = widgets.sectionId] {
            openSection(section);
        });
        connect(change, &QPushButton::clicked, this, [this, key = widgets.key] {
            const auto current = QSettings().value(key, QStringLiteral("enabled")).toString();
            const bool turnOn = (current == QStringLiteral("installed"));
            const QString next = current == QStringLiteral("removed") ? QStringLiteral("installed")
                : turnOn ? QStringLiteral("enabled") : QStringLiteral("installed");
            applyExtensionState(key, next);
        });
        connect(settingsBtn, &QPushButton::clicked, this, [this] { openSection("import"); });
        connect(refreshBtn, &QPushButton::clicked, this, [this] {
            if (const auto *s = manager_.active())
                inventory_.invalidate(s->definition().id);
            refreshExtensionStates();
            if (notify) notify(tr("Add-on Manager inventory cache refreshed."));
        });
        connect(repairBtn, &QPushButton::clicked, this, [this, id = desc.id, title = desc.title] {
            const QString msg = extensions::ExtensionRegistry::repair(id);
            refreshExtensionStates();
            if (notify) notify(tr("%1: %2").arg(title, msg));
        });
        connect(diagBtn, &QPushButton::clicked, this, [this, id = desc.id, title = desc.title] {
            const QString report = extensions::ExtensionRegistry::diagnosticsReport(id);
            QDialog dlg(this);
            dlg.setObjectName("extensionDiagnosticsDialog");
            dlg.setWindowTitle(tr("Extension Diagnostics — %1").arg(title));
            dlg.resize(580, 420);
            auto *dl = new QVBoxLayout(&dlg);
            auto *view = new QPlainTextEdit(report, &dlg);
            view->setReadOnly(true);
            dl->addWidget(view, 1);
            auto *bb = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
            auto *copyBtn = bb->addButton(tr("Copy Sanitized Report"), QDialogButtonBox::ActionRole);
            connect(copyBtn, &QPushButton::clicked, &dlg, [report, copyBtn] {
                if (auto *cb = QApplication::clipboard())
                    cb->setText(report);
                copyBtn->setText(tr("Copied"));
            });
            connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            dl->addWidget(bb);
            dlg.exec();
        });
        connect(remove, &QPushButton::clicked, this, [this, key = widgets.key] {
            applyExtensionState(key, QStringLiteral("removed"));
        });
    }
    layout->addStretch();
    scroll->setWidget(center);
    refreshExtensionStates();
    return scroll;
}

void ContentWorkspace::applyExtensionState(const QString &key, const QString &value)
{
    if (key == "extensions/importCenter") {
        if (value != "enabled" && import_ && import_->busy()) {
            for (const auto &item : extWidgets_) {
                if (item.key == key && item.status)
                    item.status->setText(tr("Wait for the current extension operation to finish."));
            }
            Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Extensions, "EXT-001",
                                "An extension state change was deferred during active work.");
            return;
        }
        if (value != "enabled" && import_) {
            importHost_->layout()->removeWidget(import_);
            import_->deleteLater();
            import_ = nullptr;
        }
        QSettings().setValue(key, value);
        QSettings().setValue(QStringLiteral("extensions/registry/addon-manager/enabled"), value == "enabled");
    } else {
        QSettings().setValue(key, value);
    }
    Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Extensions, "EXT-002",
                        "An extension state changed.");
    refreshExtensionStates();
    if (value == "enabled" && key == "extensions/importCenter" && !importBar_->isHidden())
        ensureSection("import");
}

void ContentWorkspace::refreshExtensionStates()
{
    const QSettings settings;
    for (const auto &item : extWidgets_) {
        const QString state = settings.value(item.key, QStringLiteral("enabled")).toString();
        const bool enabled = (state == QStringLiteral("enabled"));
        const bool removed = (state == QStringLiteral("removed"));

        if (item.change)
            item.change->setText(removed ? tr("Install") : enabled ? tr("Disable") : tr("Enable"));
        if (item.remove)
            item.remove->setVisible(!removed);
        if (item.open)
            item.open->setVisible(enabled);

        const auto runtimeState = extensions::ExtensionRegistry::evaluateState(item.id);
        if (removed) {
            if (item.badge) {
                item.badge->setBadge(tr("Available"), NoticeTone::Muted);
                item.badge->setAppearance(theme_);
            }
            if (item.status)
                item.status->setText(tr("Not installed · zero allocation"));
        } else {
            if (item.badge) {
                item.badge->setBadge(runtimeState.badgeText, healthTone(runtimeState.health));
                item.badge->setAppearance(theme_);
            }
            if (item.status)
                item.status->setText(runtimeState.statusText);
        }
    }

    const bool importEnabled = settings.value("extensions/importCenter", "enabled").toString() == "enabled";
    if (importDisabled_)
        importDisabled_->setVisible(!importEnabled);
    if (import_)
        import_->setVisible(importEnabled);
}

void ContentWorkspace::ensureSection(const QString &id)
{
    const QSettings settings;
    if (id == "plugins" && !plugins_) {
        plugins_ = new ContentPage(manager_, false, &inventory_, stack_);
        plugins_->setAppearance(theme_, animated_);
        plugins_->openPerformance = [this] { if (openPerformance) openPerformance(); };
        plugins_->openOptimization = [this] { if (openOptimization) openOptimization(); };
        plugins_->retryCompanion = [this] { if (retryCompanion) retryCompanion(); };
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
    } else if (id == "compatibility" && !compatibility_) {
        compatibility_ = new CompatibilityPage(manager_, compatService_, stack_);
        compatibility_->setAppearance(theme_, animated_);
        compatibility_->notify = [this](const QString &text) { if (notify) notify(text); };
        stack_->addWidget(compatibility_);
    } else if (id == "import" && settings.value("extensions/importCenter", "enabled").toString() == "enabled" && !import_) {
        import_ = new ImportPage(manager_, &inventory_, importHost_);
        import_->setAppearance(theme_, animated_);
        importHost_->layout()->addWidget(import_);
        importDisabled_->hide();
    }
}

void ContentWorkspace::switchTab(const QString &id)
{
    importBar_->hide();
    tabs_->show();
    const QString targetId = (id == "marketplace" || id == "levicatalogue" || id == "catalogue")
        ? QStringLiteral("plugins") : id;
    ensureSection(targetId);
    QWidget *target = extensions_;
    if (targetId == "plugins" && plugins_)
        target = plugins_;
    else if (targetId == "addons" && addons_)
        target = addons_;
    else if (targetId == "compatibility" && compatibility_)
        target = compatibility_;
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
    const QString targetId = (section == "marketplace" || section == "levicatalogue" || section == "catalogue")
        ? QStringLiteral("plugins") : section;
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
        header_->setSubtitle(tr("Select or create a server to manage plugins, mods, add-ons, compatibility checks, and local imports."));
        return;
    }
    const auto &def = server->definition();
    const bool isLevi = !def.leviLamina.isEmpty();
    const bool isEndstone = !isLevi && !def.endstone.isEmpty();
    const QString loaderName = loaderDisplayName(def);
    header_->setContextBadge(loaderName, (isLevi || isEndstone) ? NoticeTone::Accent : NoticeTone::Warning);
    if (isEndstone)
        header_->setSubtitle(tr("Managing Endstone plugins, Bedrock add-ons, and compatibility for %1.").arg(def.name));
    else if (isLevi)
        header_->setSubtitle(tr("Managing LeviLamina server mods, Bedrock add-ons, and compatibility for %1.").arg(def.name));
    else
        header_->setSubtitle(tr("Managing Bedrock add-ons and world packs for %1 (server plugins require Endstone or LeviLamina).").arg(def.name));
}

bool ContentWorkspace::busy() const
{
    return (import_ && import_->applying());
}

void ContentWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (tabs_) tabs_->setAppearance(theme);
    if (importButton_) importButton_->setAppearance(theme, animated);
    if (backFromImport_) backFromImport_->setAppearance(theme, animated);
    if (importDisabled_) importDisabled_->setAppearance(theme, animated);
    if (plugins_) plugins_->setAppearance(theme, animated);
    if (addons_) addons_->setAppearance(theme, animated);
    if (compatibility_) compatibility_->setAppearance(theme, animated);
    if (import_) import_->setAppearance(theme, animated);
    for (const auto &item : extWidgets_) {
        if (item.badge) item.badge->setAppearance(theme);
        if (item.open) item.open->setAppearance(theme, animated);
        if (item.change) item.change->setAppearance(theme, animated);
        if (item.settingsBtn) item.settingsBtn->setAppearance(theme, animated);
        if (item.refreshBtn) item.refreshBtn->setAppearance(theme, animated);
        if (item.repairBtn) item.repairBtn->setAppearance(theme, animated);
        if (item.diagBtn) item.diagBtn->setAppearance(theme, animated);
        if (item.remove) item.remove->setAppearance(theme, animated);
    }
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
