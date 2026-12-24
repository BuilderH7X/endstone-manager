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

NoticeTone healthTone(extensions::ExtensionHealth health)
{
    using H = extensions::ExtensionHealth;
    switch (health) {
    case H::Enabled: return NoticeTone::Accent;
    case H::AuthRequired: return NoticeTone::Warning;
    case H::Failed: return NoticeTone::Error;
    case H::Disabled:
    case H::NotInstalled:
    default: return NoticeTone::Muted;
    }
}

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
        tr("Manage installed plugins or mods, Bedrock add-ons, community portals (MCPEDL & CurseForge), compatibility checks, and extensions."), this);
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
    tabs_->addTab("curseforge", tr("CurseForge"), "plugins", tr("Browse CurseForge Bedrock packs using your personal API key"));
    tabs_->addTab("compatibility", tr("Compatibility"), "check", tr("Run static compatibility, dependency, and conflict checks"));
    tabs_->addTab("extensions", tr("Extensions"), "extensions", tr("Install, enable, disable, or manage Manager extensions"));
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

    extensions_ = buildExtensionsView();
    importHost_ = buildImportHost();
    stack_->addWidget(extensions_);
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

    importDisabled_ = new EmptyState("download", tr("Import Center Disabled"),
        tr("Enable the Add-on Manager & Import Center extension in Extensions to inspect and stage local .mcaddon, .mcpack, .mcworld and plugin files."), host);
    importDisabled_->setPrimaryAction(tr("Enable Import Center"), "extensions", [this] {
        applyExtensionAction(extensions::ExtensionId::AddonManager, QStringLiteral("enable"));
    });
    layout->addWidget(importDisabled_, 1);
    return host;
}

QWidget *ContentWorkspace::buildExtensionsView()
{
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);

    auto *center = new QWidget(scroll);
    center->setObjectName("pageRoot");
    center->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(center);
    layout->setContentsMargins(2, 6, 4, 14);
    layout->setSpacing(12);

    // Header banner matching LeviLamina Extension Manager & Store
    extHeaderCard_ = new QFrame(center);
    extHeaderCard_->setObjectName(QStringLiteral("extHeaderCard"));
    auto *ehLay = new QHBoxLayout(extHeaderCard_);
    ehLay->setContentsMargins(14, 12, 14, 12);
    ehLay->setSpacing(12);
    auto *hIcon = new QLabel(extHeaderCard_);
    hIcon->setFixedSize(42, 42);
    hIcon->setAlignment(Qt::AlignCenter);
    hIcon->setPixmap(interfaceIcon(QStringLiteral("extensions"), theme_.accent, 22).pixmap(22, 22));
    ehLay->addWidget(hIcon);

    auto *hText = new QVBoxLayout();
    hText->setSpacing(2);
    auto *hTitle = new QLabel(tr("EXTENSION MANAGER & STORE"), extHeaderCard_);
    QFont htf = hTitle->font();
    htf.setPixelSize(15);
    htf.setWeight(QFont::Black);
    hTitle->setFont(htf);
    hText->addWidget(hTitle);
    auto *hSub = label(tr("Install or toggle modular in-app extensions to show dedicated content portal tabs in this workspace."), "caption", extHeaderCard_);
    hSub->setWordWrap(true);
    hText->addWidget(hSub);
    ehLay->addLayout(hText, 1);

    extServerLabel_ = label(tr("Target: None Selected"), "caption", extHeaderCard_);
    extServerLabel_->setObjectName(QStringLiteral("extTargetServerLabel"));
    ehLay->addWidget(extServerLabel_);

    extRefreshAllBtn_ = new ActionButton(tr("Refresh"), "restart");
    connect(extRefreshAllBtn_, &QPushButton::clicked, this, [this] {
        if (const auto *s = manager_.active())
            inventory_.invalidate(s->definition().id);
        refreshExtensionStates();
        if (notify) notify(tr("Extension states refreshed."));
    });
    ehLay->addWidget(extRefreshAllBtn_);
    layout->addWidget(extHeaderCard_);

    // Open Source & Compliance Notice Banner
    extNoticeCard_ = new QFrame(center);
    extNoticeCard_->setObjectName(QStringLiteral("extComplianceBanner"));
    auto *enLay = new QVBoxLayout(extNoticeCard_);
    enLay->setContentsMargins(14, 10, 14, 10);
    enLay->setSpacing(4);
    auto *enTitleRow = new QHBoxLayout();
    auto *enTitle = new QLabel(tr("Open Source & Compliance Notice"), extNoticeCard_);
    QFont etf = enTitle->font();
    etf.setPixelSize(12);
    etf.setWeight(QFont::Bold);
    enTitle->setFont(etf);
    enTitleRow->addWidget(enTitle);
    auto *policyBadge = new StatusBadge(tr("Apache-2.0"), NoticeTone::Info, extNoticeCard_);
    enTitleRow->addWidget(policyBadge);
    enTitleRow->addStretch();
    enLay->addLayout(enTitleRow);
    auto *enBody = label(
        tr("MCPEDL and CurseForge Bedrock are modular, user-toggleable extensions built cleanly on Endstone Manager's provider boundary. "
           "CurseForge uses your own personal API key (never hardcoded). Protected Marketplace bundles and DRM decryption are intentionally excluded."),
        "caption", extNoticeCard_);
    enBody->setWordWrap(true);
    enLay->addWidget(enBody);
    layout->addWidget(extNoticeCard_);

    // Extensions Card Grid
    extGridHost_ = new QWidget(center);
    extGridLayout_ = new QGridLayout(extGridHost_);
    extGridLayout_->setContentsMargins(0, 0, 0, 0);
    extGridLayout_->setSpacing(12);

    for (const auto &desc : extensions::ExtensionRegistry::allDescriptors()) {
        const QColor accent(desc.accentHex);
        auto *card = new QFrame(extGridHost_);
        card->setObjectName(QStringLiteral("extensionCard_%1").arg(desc.key));
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        cl->setSpacing(8);

        // Card top row: icon, title + version + author, status badge
        auto *top = new QHBoxLayout();
        top->setSpacing(10);
        auto *ic = new QLabel(card);
        ic->setFixedSize(44, 44);
        ic->setAlignment(Qt::AlignCenter);
        ic->setPixmap(interfaceIcon(desc.iconName, accent, 22).pixmap(22, 22));
        top->addWidget(ic);

        auto *titleCol = new QVBoxLayout();
        titleCol->setSpacing(2);
        auto *nameRow = new QHBoxLayout();
        nameRow->setSpacing(6);
        auto *titleLbl = new QLabel(desc.title, card);
        QFont tlf = titleLbl->font();
        tlf.setPixelSize(14);
        tlf.setWeight(QFont::ExtraBold);
        titleLbl->setFont(tlf);
        nameRow->addWidget(titleLbl);
        auto *verPill = new QLabel(QStringLiteral("v%1").arg(desc.version), card);
        nameRow->addWidget(verPill);
        nameRow->addStretch();
        titleCol->addLayout(nameRow);
        titleCol->addWidget(label(tr("by %1").arg(desc.author), "caption", card));
        top->addLayout(titleCol, 1);

        auto *badge = new StatusBadge({}, NoticeTone::Muted, card);
        top->addWidget(badge, 0, Qt::AlignTop);
        cl->addLayout(top);

        auto *summaryLbl = label(desc.summary, "caption", card);
        summaryLbl->setWordWrap(true);
        cl->addWidget(summaryLbl);

        // Tags row
        auto *tagsRow = new QHBoxLayout();
        tagsRow->setSpacing(5);
        for (const auto &tag : desc.tags) {
            auto *chip = new QLabel(tag, card);
            chip->setProperty("extTagChip", true);
            tagsRow->addWidget(chip);
        }
        tagsRow->addStretch();
        cl->addLayout(tagsRow);

        auto *status = label({}, "caption", card);
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        cl->addWidget(status);

        cl->addStretch(1);

        // Separator + action buttons
        auto *sep = new QFrame(card);
        sep->setFrameShape(QFrame::HLine);
        sep->setFixedHeight(1);
        sep->setProperty("extSep", true);
        cl->addWidget(sep);

        auto *btnRow1 = new QHBoxLayout();
        btnRow1->setSpacing(6);
        const QString openText = (desc.id == extensions::ExtensionId::Mcpedl)
            ? tr("Open MCPEDL Tab")
            : (desc.id == extensions::ExtensionId::CurseForge)
                ? tr("Open CurseForge Tab")
                : tr("Open Import Center");
        auto *open = new ActionButton(openText, desc.iconName, true);
        auto *change = new ActionButton(tr("Disable"));
        auto *settingsBtn = new ActionButton(tr("Settings\u2026"), "settings");
        open->setObjectName(QStringLiteral("openExtension_%1").arg(desc.key));
        change->setObjectName(desc.id == extensions::ExtensionId::AddonManager
            ? QStringLiteral("changeImportExtension")
            : QStringLiteral("changeExtension_%1").arg(desc.key));
        settingsBtn->setObjectName(QStringLiteral("settingsExtension_%1").arg(desc.key));
        btnRow1->addWidget(open, 1);
        btnRow1->addWidget(change);
        btnRow1->addWidget(settingsBtn);
        cl->addLayout(btnRow1);

        auto *btnRow2 = new QHBoxLayout();
        btnRow2->setSpacing(6);
        auto *refreshBtn = new ActionButton(tr("Refresh"), "restart");
        auto *repairBtn = new ActionButton(tr("Repair"));
        auto *diagBtn = new ActionButton(tr("Diagnostics"));
        auto *remove = new ActionButton(tr("Uninstall"), "trash");
        refreshBtn->setObjectName(QStringLiteral("refreshExtension_%1").arg(desc.key));
        repairBtn->setObjectName(QStringLiteral("repairExtension_%1").arg(desc.key));
        diagBtn->setObjectName(QStringLiteral("diagExtension_%1").arg(desc.key));
        remove->setObjectName(desc.id == extensions::ExtensionId::AddonManager
            ? QStringLiteral("removeImportExtension")
            : QStringLiteral("removeExtension_%1").arg(desc.key));
        btnRow2->addWidget(refreshBtn);
        btnRow2->addWidget(repairBtn);
        btnRow2->addWidget(diagBtn);
        btnRow2->addStretch();
        btnRow2->addWidget(remove);
        cl->addLayout(btnRow2);

        ExtensionWidgets w;
        w.id = desc.id;
        w.key = desc.key;
        w.accentHex = desc.accentHex;
        w.sectionId = desc.targetSection;
        w.card = card;
        w.icon = ic;
        w.versionPill = verPill;
        w.badge = badge;
        w.status = status;
        w.open = open;
        w.change = change;
        w.settingsBtn = settingsBtn;
        w.refreshBtn = refreshBtn;
        w.repairBtn = repairBtn;
        w.diagBtn = diagBtn;
        w.remove = remove;
        extWidgets_.append(w);

        connect(open, &QPushButton::clicked, this, [this, section = desc.targetSection] {
            openSection(section);
        });
        connect(change, &QPushButton::clicked, this, [this, id = desc.id] {
            if (!extensions::ExtensionRegistry::isInstalled(id))
                applyExtensionAction(id, id == extensions::ExtensionId::AddonManager ? QStringLiteral("install_only") : QStringLiteral("install"));
            else if (extensions::ExtensionRegistry::isEnabled(id))
                applyExtensionAction(id, QStringLiteral("disable"));
            else
                applyExtensionAction(id, QStringLiteral("enable"));
        });
        connect(settingsBtn, &QPushButton::clicked, this, [this, id = desc.id] {
            if (id == extensions::ExtensionId::CurseForge) {
                openSection(QStringLiteral("curseforge"));
                if (curseforge_) curseforge_->openApiKeySettings();
            } else if (id == extensions::ExtensionId::Mcpedl) {
                openSection(QStringLiteral("mcpedl"));
            } else {
                openSection(QStringLiteral("import"));
            }
        });
        connect(refreshBtn, &QPushButton::clicked, this, [this, id = desc.id, title = desc.title] {
            extensions::ExtensionRegistry::clearCache(id);
            if (id == extensions::ExtensionId::AddonManager) {
                if (const auto *s = manager_.active())
                    inventory_.invalidate(s->definition().id);
            } else if (id == extensions::ExtensionId::Mcpedl && mcpedl_) {
                mcpedl_->reloadLive(true);
            } else if (id == extensions::ExtensionId::CurseForge && curseforge_) {
                curseforge_->reloadLive(true);
            }
            refreshExtensionStates();
            if (notify) notify(tr("%1 cache refreshed.").arg(title));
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
            dlg.setWindowTitle(tr("Extension Diagnostics \u2014 %1").arg(title));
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
        connect(remove, &QPushButton::clicked, this, [this, id = desc.id] {
            applyExtensionAction(id, QStringLiteral("remove"));
        });
    }

    layout->addWidget(extGridHost_);
    layout->addStretch(1);
    scroll->setWidget(center);
    reflowExtensionCards();
    refreshExtensionStates();
    return scroll;
}

void ContentWorkspace::reflowExtensionCards()
{
    if (!extGridLayout_ || extWidgets_.isEmpty())
        return;
    const int cols = (width() >= 900) ? 2 : 1;
    if (cols == lastExtCols_)
        return;
    lastExtCols_ = cols;
    while (extGridLayout_->count() > 0)
        extGridLayout_->takeAt(0);
    for (int i = 0; i < extWidgets_.size(); ++i)
        extGridLayout_->addWidget(extWidgets_[i].card, i / cols, i % cols);
    for (int c = 0; c < cols; ++c)
        extGridLayout_->setColumnStretch(c, 1);
}

void ContentWorkspace::applyExtensionAction(extensions::ExtensionId id, const QString &action)
{
    const bool turnOff = (action == QLatin1String("disable") || action == QLatin1String("remove"));
    if (id == extensions::ExtensionId::AddonManager && turnOff && import_ && import_->busy()) {
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Extensions, "EXT-001",
                            "An extension state change was deferred during active work.");
        if (notify) notify(tr("Wait for the current import operation to finish."));
        return;
    }
    if (id == extensions::ExtensionId::Mcpedl && turnOff && mcpedl_ && mcpedl_->busy()) {
        if (notify) notify(tr("Wait for the current MCPEDL operation to finish."));
        return;
    }
    if (id == extensions::ExtensionId::CurseForge && turnOff && curseforge_ && curseforge_->busy()) {
        if (notify) notify(tr("Wait for the current CurseForge operation to finish."));
        return;
    }

    if (action == QLatin1String("remove")) {
        extensions::ExtensionRegistry::setInstalled(id, false);
        if (id == extensions::ExtensionId::AddonManager && import_) {
            importHost_->layout()->removeWidget(import_);
            import_->deleteLater();
            import_ = nullptr;
        } else if (id == extensions::ExtensionId::Mcpedl && mcpedl_) {
            content::provider::ContentProviderRegistry::instance().unregisterProvider(QStringLiteral("mcpedl"));
            stack_->removeWidget(mcpedl_);
            mcpedl_->deleteLater();
            mcpedl_ = nullptr;
        } else if (id == extensions::ExtensionId::CurseForge && curseforge_) {
            content::provider::ContentProviderRegistry::instance().unregisterProvider(QStringLiteral("curseforge"));
            stack_->removeWidget(curseforge_);
            curseforge_->deleteLater();
            curseforge_ = nullptr;
        }
    } else if (action == QLatin1String("disable")) {
        extensions::ExtensionRegistry::setEnabled(id, false);
        if (id == extensions::ExtensionId::AddonManager && import_) {
            importHost_->layout()->removeWidget(import_);
            import_->deleteLater();
            import_ = nullptr;
        } else if (id == extensions::ExtensionId::Mcpedl) {
            content::provider::ContentProviderRegistry::instance().unregisterProvider(QStringLiteral("mcpedl"));
        } else if (id == extensions::ExtensionId::CurseForge) {
            content::provider::ContentProviderRegistry::instance().unregisterProvider(QStringLiteral("curseforge"));
        }
    } else if (action == QLatin1String("install_only")) {
        // Install Add-on Manager module without auto-enabling (matches Phase 7 extension lifecycle)
        extensions::ExtensionRegistry::setInstalled(id, true);
        extensions::ExtensionRegistry::setEnabled(id, false);
    } else {
        extensions::ExtensionRegistry::setInstalled(id, true);
        extensions::ExtensionRegistry::setEnabled(id, true);
    }

    refreshExtensionStates();
    if (id == extensions::ExtensionId::AddonManager && action != QLatin1String("disable")
        && action != QLatin1String("remove") && !importBar_->isHidden()) {
        ensureSection("import");
    }
    if (id == extensions::ExtensionId::Mcpedl && turnOff && tabs_->currentId() == QLatin1String("mcpedl"))
        openSection(QStringLiteral("extensions"));
    if (id == extensions::ExtensionId::CurseForge && turnOff && tabs_->currentId() == QLatin1String("curseforge"))
        openSection(QStringLiteral("extensions"));
}

void ContentWorkspace::refreshExtensionStates()
{
    for (const auto &item : extWidgets_) {
        const auto st = extensions::ExtensionRegistry::evaluateState(item.id);
        if (item.change) {
            item.change->setText(!st.installed
                ? (item.id == extensions::ExtensionId::AddonManager ? tr("Install") : tr("Install & Enable"))
                : st.enabled ? tr("Disable") : tr("Enable"));
        }
        if (item.remove)
            item.remove->setVisible(st.installed);
        if (item.open)
            item.open->setVisible(st.enabled);
        if (item.settingsBtn)
            item.settingsBtn->setVisible(st.installed);
        if (item.badge) {
            item.badge->setBadge(st.badgeText, healthTone(st.health));
            item.badge->setAppearance(theme_);
        }
        if (item.status)
            item.status->setText(st.statusText);
    }

    const bool mcpedlEnabled = extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::Mcpedl);
    const bool cfEnabled = extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::CurseForge);
    if (tabs_) {
        tabs_->setTabVisible(QStringLiteral("mcpedl"), mcpedlEnabled);
        tabs_->setTabVisible(QStringLiteral("curseforge"), cfEnabled);
    }

    const bool importEnabled = extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::AddonManager);
    if (importDisabled_)
        importDisabled_->setVisible(!importEnabled);
    if (import_)
        import_->setVisible(importEnabled);
}

void ContentWorkspace::ensureSection(const QString &id)
{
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
    } else if (id == "mcpedl" && extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::Mcpedl) && !mcpedl_) {
        mcpedl_ = new AddonPortalPage(AddonPortalPage::PortalKind::Mcpedl, manager_, &inventory_, stack_);
        mcpedl_->setAppearance(theme_, animated_);
        mcpedl_->notify = [this](const QString &text) { if (notify) notify(text); };
        mcpedl_->installSucceeded = [this](const QString &title) { if (addonInstalled) addonInstalled(title); };
        content::provider::ContentProviderRegistry::instance().registerProvider(mcpedl_->providerObject());
        stack_->addWidget(mcpedl_);
    } else if (id == "curseforge" && extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::CurseForge) && !curseforge_) {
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
    } else if (id == "import" && extensions::ExtensionRegistry::isEnabled(extensions::ExtensionId::AddonManager) && !import_) {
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
    const QString targetId = redirectLegacySection(id);
    ensureSection(targetId);
    QWidget *target = extensions_;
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
    if (extServerLabel_) {
        extServerLabel_->setText(server
            ? tr("Target: %1").arg(server->definition().name)
            : tr("Target: None Selected"));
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
    if (importDisabled_) importDisabled_->setAppearance(theme, animated);
    if (plugins_) plugins_->setAppearance(theme, animated);
    if (addons_) addons_->setAppearance(theme, animated);
    if (mcpedl_) mcpedl_->setAppearance(theme, animated);
    if (curseforge_) curseforge_->setAppearance(theme, animated);
    if (compatibility_) compatibility_->setAppearance(theme, animated);
    if (import_) import_->setAppearance(theme, animated);

    if (extHeaderCard_) {
        extHeaderCard_->setStyleSheet(QStringLiteral(
            "QFrame#extHeaderCard { background:%1; border:1px solid %2; border-radius:14px; }")
            .arg(theme.card.name(), theme.border.name()));
    }
    if (extNoticeCard_) {
        extNoticeCard_->setStyleSheet(QStringLiteral(
            "QFrame#extComplianceBanner { background:%1; border:1px solid rgba(%2,%3,%4,0.40); border-radius:14px; }")
            .arg(theme.card.name()).arg(theme.info.red()).arg(theme.info.green()).arg(theme.info.blue()));
    }
    if (extRefreshAllBtn_) extRefreshAllBtn_->setAppearance(theme, animated);

    for (const auto &item : extWidgets_) {
        const QColor accent(item.accentHex);
        if (item.card) {
            item.card->setStyleSheet(QStringLiteral(
                "QFrame#%1 { background:%2; border:1px solid %3; border-radius:14px; }"
                "QFrame#%1:hover { border-color:%4; }")
                .arg(item.card->objectName(), theme.card.name(), theme.border.name(), accent.name()));
            for (auto *lbl : item.card->findChildren<QLabel *>()) {
                if (lbl->property("extTagChip").toBool()) {
                    lbl->setStyleSheet(QStringLiteral(
                        "QLabel { background:%1; border:1px solid %2; border-radius:6px;"
                        " color:%3; padding:2px 7px; font-size:10px; font-weight:600; }")
                        .arg(theme.inset.name(), theme.border.name(), theme.muted.name()));
                }
            }
            for (auto *fr : item.card->findChildren<QFrame *>()) {
                if (fr->property("extSep").toBool())
                    fr->setStyleSheet(QStringLiteral("background:%1;").arg(theme.separator.name()));
            }
        }
        if (item.icon) {
            item.icon->setStyleSheet(QStringLiteral(
                "QLabel { background:rgba(%1,%2,%3,0.16); border:1px solid rgba(%1,%2,%3,0.40); border-radius:12px; }")
                .arg(accent.red()).arg(accent.green()).arg(accent.blue()));
        }
        if (item.versionPill) {
            item.versionPill->setStyleSheet(QStringLiteral(
                "QLabel { background:rgba(%1,%2,%3,0.14); border:1px solid rgba(%1,%2,%3,0.35);"
                " border-radius:999px; color:%4; padding:1px 7px; font-size:10px; font-weight:700; }")
                .arg(accent.red()).arg(accent.green()).arg(accent.blue())
                .arg(theme.light ? accent.darker(130).name() : accent.lighter(120).name()));
        }
        if (item.badge) item.badge->setAppearance(theme);
        if (item.open) {
            Theme btnTheme = theme;
            btnTheme.accent = accent;
            btnTheme.hoverAccent = accent.lighter(112);
            btnTheme.pressed = accent.darker(115);
            btnTheme.onAccent = design::readableTextOn(accent);
            item.open->setAppearance(btnTheme, animated);
        }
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
    reflowExtensionCards();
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
    reflowExtensionCards();
}
