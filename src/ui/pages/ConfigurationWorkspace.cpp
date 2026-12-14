#include "ui/pages/ConfigurationWorkspace.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ConfigurationPage.hpp"
#include "ui/pages/GamerulesPage.hpp"

#include <QDesktopServices>
#include <QLabel>
#include <QScrollArea>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

ConfigurationWorkspace::ConfigurationWorkspace(ServerManager &manager, QWidget *parent)
    : QWidget(parent), manager_(manager)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    header_ = new PageHeader(tr("Configuration"),
        tr("Review server settings, gameplay rules, network ports and configuration files."));
    openFolderButton_ = new ActionButton(tr("Open server folder"), "files");
    openFolderButton_->setObjectName("configOpenFolderButton");
    connect(openFolderButton_, &QPushButton::clicked, this, [this] {
        if (auto *server = manager_.active())
            QDesktopServices::openUrl(QUrl::fromLocalFile(server->definition().directory));
    });
    advancedFilesButton_ = new ActionButton(tr("Advanced file browser…"), "files");
    advancedFilesButton_->setObjectName("openAdvancedFilesButton");
    connect(advancedFilesButton_, &QPushButton::clicked, this, [this] {
        if (openAdvancedFiles) openAdvancedFiles();
    });
    editPropsButton_ = new ActionButton(tr("Edit server.properties"), "configuration", true);
    editPropsButton_->setObjectName("configEditPropertiesButton");
    connect(editPropsButton_, &QPushButton::clicked, this, [this] {
        ensureSection("advanced");
        if (advanced_) advanced_->edit("server.properties");
        refreshProperties();
    });
    header_->addAction(openFolderButton_);
    header_->addAction(advancedFilesButton_);
    header_->addAction(editPropsButton_);
    layout->addWidget(header_);

    tabs_ = new SectionTabs;
    tabs_->setObjectName("configurationSectionTabs");
    tabs_->addTab("general", tr("General"), "configuration", tr("Server identity, default world, difficulty and player cap"));
    tabs_->addTab("gameplay", tr("Gameplay"), "worlds", tr("Cheats, PvP, view distance and simulation settings"));
    tabs_->addTab("network", tr("Network"), "servers", tr("Ports, Xbox Live authentication and LAN/NetherNet options"));
    tabs_->addTab("performance", tr("Performance"), "performance", tr("Threading, compression and tick settings"));
    tabs_->addTab("gamerules", tr("Game Rules"), "gamerules", tr("Live Minecraft game rules for an online Endstone server"));
    tabs_->addTab("advanced", tr("Advanced"), "files", tr("Full properties editor and plugin configuration files"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    stack_ = new QStackedWidget;
    stack_->setObjectName("configurationWorkspaceStack");
    layout->addWidget(stack_, 1);

    general_ = buildPropertyGroupView("general", tr("General server settings"),
        tr("Core identity, world selection and player capacity from server.properties."),
        {{"server-name", tr("Server name shown in Bedrock clients")},
         {"gamemode", tr("Default game mode (survival, creative, adventure)")},
         {"difficulty", tr("World difficulty (peaceful, easy, normal, hard)")},
         {"max-players", tr("Maximum concurrent players allowed")},
         {"level-name", tr("Active world folder name")}});
    gameplay_ = buildPropertyGroupView("gameplay", tr("Gameplay rules"),
        tr("Player mechanics and world simulation distances."),
        {{"allow-cheats", tr("Allow operator commands and cheats")},
         {"force-gamemode", tr("Reset joining players to the default game mode")},
         {"view-distance", tr("Maximum chunk render distance sent to players")},
         {"tick-distance", tr("Chunk simulation radius around active players")},
         {"player-idle-timeout", tr("Idle minutes before kicking inactive players")}});
    network_ = buildPropertyGroupView("network", tr("Network & connectivity"),
        tr("Bedrock IPv4/IPv6 ports, authentication and discovery settings."),
        {{"server-port", tr("Primary UDP/RakNet IPv4 port (default 19132)")},
         {"server-portv6", tr("IPv6 UDP port (default 19133)")},
         {"online-mode", tr("Require Xbox Live authentication for joining players")},
         {"enable-lan-visibility", tr("Broadcast server on the local network")},
         {"server-authoritative-movement", tr("Server-authoritative movement validation mode")}});
    performance_ = buildPropertyGroupView("performance", tr("Server performance tuning"),
        tr("Threading and packet compression limits from server.properties."),
        {{"max-threads", tr("Maximum worker threads Bedrock Dedicated Server may use (0 = automatic)")},
         {"compression-threshold", tr("Smallest network packet size in bytes before compression applies")},
         {"compression-algorithm", tr("Packet compression codec (zlib or snappy)")},
         {"content-log-file-enabled", tr("Write Bedrock content errors to disk logs")}});

    stack_->addWidget(general_);
    stack_->addWidget(gameplay_);
    stack_->addWidget(network_);
    stack_->addWidget(performance_);

    connect(&manager_, &ServerManager::activeChanged, this, &ConfigurationWorkspace::refreshProperties);
    connect(&manager_, &ServerManager::activityChanged, this, &ConfigurationWorkspace::refreshProperties);

    tabs_->setCurrentId("general", false);
    switchTab("general");
    refreshProperties();
}

QWidget *ConfigurationWorkspace::buildPropertyGroupView(const QString &groupId, const QString &title,
    const QString &subtitle, const QList<QPair<QString, QString>> &keys)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto *page = new QWidget;
    page->setObjectName("pageRoot");
    page->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(10);

    auto *card = new ContentCard(title, subtitle);
    auto *cardLayout = static_cast<QVBoxLayout *>(card->layout());
    GroupWidgets widgets;
    widgets.card = card;

    int insertPos = 2;
    for (const auto &entry : keys) {
        auto *valueLabel = label(QStringLiteral("—"), "smallStrong");
        valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        widgets.valueLabels.append({entry.first, valueLabel});
        cardLayout->insertWidget(insertPos++, new SettingsRow(entry.first, entry.second, valueLabel));
    }

    auto *edit = new ActionButton(tr("Edit in Properties Editor"), "configuration", true);
    connect(edit, &QPushButton::clicked, this, [this] {
        ensureSection("advanced");
        if (advanced_) advanced_->edit("server.properties");
        refreshProperties();
    });
    card->addAction(edit);
    layout->addWidget(card);

    auto *notes = new ExpandableSection(tr("Advanced & Phase 4 friendly controls note"), false);
    notes->bodyLayout()->addWidget(label(
        tr("Use Edit server.properties above for validated structured and raw editing today. "
           "Inline section controls with live restart warnings arrive in Phase 4."),
        "caption"));
    widgets.notes = notes;
    layout->addWidget(notes);
    layout->addStretch();

    groups_.insert(groupId, widgets);
    scroll->setWidget(page);
    return scroll;
}

void ConfigurationWorkspace::ensureSection(const QString &id)
{
    if (id == "gamerules" && !gamerules_) {
        gamerules_ = new GamerulesPage(manager_);
        stack_->addWidget(gamerules_);
    } else if (id == "advanced" && !advanced_) {
        advanced_ = new ConfigurationPage(manager_);
        advanced_->openGamerules = [this] { openSection("gamerules"); };
        stack_->addWidget(advanced_);
    }
}

void ConfigurationWorkspace::switchTab(const QString &id)
{
    ensureSection(id);
    if (id == "gameplay") stack_->setCurrentWidget(gameplay_);
    else if (id == "network") stack_->setCurrentWidget(network_);
    else if (id == "performance") stack_->setCurrentWidget(performance_);
    else if (id == "gamerules" && gamerules_) stack_->setCurrentWidget(gamerules_);
    else if (id == "advanced" && advanced_) stack_->setCurrentWidget(advanced_);
    else stack_->setCurrentWidget(general_);
    refreshProperties();
}

void ConfigurationWorkspace::openSection(const QString &section)
{
    tabs_->setCurrentId(section, false);
    switchTab(section);
}

void ConfigurationWorkspace::openPluginFile()
{
    ensureSection("advanced");
    openSection("advanced");
    if (advanced_)
        advanced_->openPluginFile();
}

QString ConfigurationWorkspace::currentSection() const
{
    return tabs_->currentId();
}

void ConfigurationWorkspace::refreshProperties()
{
    auto *server = manager_.active();
    const bool hasServer = server != nullptr;
    openFolderButton_->setEnabled(hasServer);
    advancedFilesButton_->setEnabled(hasServer);
    editPropsButton_->setEnabled(hasServer);

    if (!server) {
        header_->setContextBadge(tr("No server selected"), NoticeTone::Muted);
        for (const auto &group : groups_) {
            for (const auto &row : group.valueLabels)
                row.second->setText(QStringLiteral("—"));
        }
        return;
    }

    const auto &def = server->definition();
    header_->setContextBadge(def.name, NoticeTone::Accent);
    const auto props = readServerProperties(def.directory);
    for (const auto &group : groups_) {
        for (const auto &row : group.valueLabels) {
            const auto val = props.value(row.first);
            row.second->setText(val.isEmpty() ? tr("(default)") : val);
        }
    }
}

void ConfigurationWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (tabs_) tabs_->setAppearance(theme);
    for (auto *button : {openFolderButton_, advancedFilesButton_, editPropsButton_})
        if (button) button->setAppearance(theme, animated);
    for (const auto &group : groups_) {
        if (group.card) group.card->setAppearance(theme);
        if (group.notes) group.notes->setAppearance(theme);
    }
}

void ConfigurationWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshProperties();
}
