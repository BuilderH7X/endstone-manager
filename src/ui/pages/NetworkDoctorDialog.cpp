#include "ui/pages/NetworkDoctorDialog.hpp"
#include "content/ConfigSchema.hpp"
#include "content/Configuration.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QScrollArea>
#include <QTableWidget>
#include <QVBoxLayout>

NetworkDoctorDialog::NetworkDoctorDialog(ServerManager &manager,
                                         const ServerDefinition &targetServer,
                                         const ServerProperties &propertiesOverride,
                                         const Theme &theme,
                                         bool animated,
                                         QWidget *parent)
    : QDialog(parent),
      manager_(manager),
      server_(targetServer),
      properties_(propertiesOverride.isEmpty() ? readServerProperties(targetServer.directory) : propertiesOverride),
      hasPropertiesOverride_(!propertiesOverride.isEmpty()),
      theme_(theme),
      animated_(animated)
{
    setObjectName("networkDoctorDialog");
    dialogs::DialogTransition::attach(this, dialogs::Profile::Diagnostics);
    setWindowTitle(tr("Network Doctor · %1").arg(server_.name.isEmpty() ? tr("New Server") : server_.name));
    resize(920, 760);
    setMinimumSize(700, 560);
    theme_.apply(this);

    if (!server_.id.isEmpty()) {
        ddns_ = network::loadDdnsConfig(server_.id, {}, &ddnsToken_);
        discoveredPublicIp_ = ddns_.lastIp;
    }

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 16, 20, 16);
    outer->setSpacing(10);

    header_ = new PageHeader(tr("Network Doctor"),
        tr("Diagnose local interfaces, UDP ports, Windows/Linux firewalls, NetherNet server-public-ip, NAT/CGNAT and DDNS readiness."));
    header_->setContextBadge(server_.name.isEmpty() ? tr("Setup draft") : server_.name, NoticeTone::Accent);
    copyReportBtn_ = new ActionButton(tr("Copy summary"), "files");
    copyReportBtn_->setObjectName("networkDoctorCopySummary");
    connect(copyReportBtn_, &QPushButton::clicked, this, &NetworkDoctorDialog::copyReportSummary);
    header_->addAction(copyReportBtn_);
    outer->addWidget(header_);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    body->setObjectName("wizardForm");
    auto *lay = new QVBoxLayout(body);
    lay->setContentsMargins(4, 4, 8, 8);
    lay->setSpacing(8);

    summaryNotice_ = new InlineNotice(NoticeTone::Info);
    summaryNotice_->setObjectName("networkDoctorSummaryNotice");
    lay->addWidget(summaryNotice_);

    // Controls card
    auto *controlsCard = new ContentCard(tr("Hosting mode & opt-in network inputs"),
        tr("Select how players will connect. Local-only servers never trigger public IP lookup or firewall prompts."));
    auto *cLay = static_cast<QVBoxLayout *>(controlsCard->layout());
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(6);

    hostingModeCombo_ = new QComboBox;
    hostingModeCombo_->setObjectName("networkDoctorHostingMode");
    hostingModeCombo_->addItem(tr("Local computer only (localhost / 127.0.0.1)"), int(network::HostingMode::LocalOnly));
    hostingModeCombo_->addItem(tr("Local network (LAN / Home Wi-Fi)"), int(network::HostingMode::Lan));
    hostingModeCombo_->addItem(tr("Internet hosting (Remote Bedrock players)"), int(network::HostingMode::Internet));
    const QString initialTransport = properties_.value(QStringLiteral("transport"), QStringLiteral("raknet"));
    hostingModeCombo_->setCurrentIndex(initialTransport == QLatin1String("nethernet") || !ddns_.hostname.isEmpty() ? 2 : 1);
    connect(hostingModeCombo_, &QComboBox::currentIndexChanged, this, [this] {
        runDiagnosticsNow(false, false);
    });
    form->addRow(tr("Hosting mode"), hostingModeCombo_);

    auto *pubRow = new QHBoxLayout;
    publicIpEdit_ = new QLineEdit(properties_.value(QStringLiteral("server-public-ip"), discoveredPublicIp_));
    publicIpEdit_->setObjectName("networkDoctorPublicIp");
    publicIpEdit_->setPlaceholderText(tr("Optional literal public IPv4 (opt-in Detect or enter manually)"));
    detectIpBtn_ = new ActionButton(tr("Detect public IP"), "search");
    detectIpBtn_->setObjectName("networkDoctorDetectIp");
    connect(detectIpBtn_, &QPushButton::clicked, this, [this] {
        detectIpBtn_->setEnabled(false);
        detectIpBtn_->setText(tr("Detecting…"));
        network::fetchPublicIpAsync(this, [this](const QString &ip, const QString &err) {
            detectIpBtn_->setEnabled(true);
            detectIpBtn_->setText(tr("Detect public IP"));
            if (!err.isEmpty()) {
                QMessageBox::warning(this, tr("Public IP lookup failed"), err);
                return;
            }
            discoveredPublicIp_ = ip;
            if (publicIpEdit_->text().trimmed().isEmpty())
                publicIpEdit_->setText(ip);
            runDiagnosticsNow(false, false);
        });
    });
    pubRow->addWidget(publicIpEdit_, 1);
    pubRow->addWidget(detectIpBtn_);
    form->addRow(tr("Public IPv4"), pubRow);

    wanIpEdit_ = new QLineEdit;
    wanIpEdit_->setObjectName("networkDoctorWanIp");
    wanIpEdit_->setPlaceholderText(tr("Optional router WAN IP (to detect CGNAT / double NAT)"));
    form->addRow(tr("Router WAN IP"), wanIpEdit_);

    ddnsHostEdit_ = new QLineEdit(ddns_.hostname);
    ddnsHostEdit_->setObjectName("networkDoctorDdnsHost");
    ddnsHostEdit_->setPlaceholderText(tr("Optional DuckDNS / DDNS hostname (e.g. yourname.duckdns.org)"));
    form->addRow(tr("DDNS hostname"), ddnsHostEdit_);

    auto *ddnsAuthRow = new QHBoxLayout;
    ddnsTokenEdit_ = new QLineEdit(ddnsToken_);
    ddnsTokenEdit_->setObjectName("networkDoctorDdnsToken");
    ddnsTokenEdit_->setEchoMode(QLineEdit::Password);
    ddnsTokenEdit_->setPlaceholderText(tr("Optional DuckDNS token (stored locally with DPAPI / 0600, never logged)"));
    ddnsMonitorCheck_ = new QCheckBox(tr("Watch IP changes"));
    ddnsMonitorCheck_->setChecked(ddns_.monitorChanges);
    saveDdnsBtn_ = new ActionButton(tr("Save DDNS"), "configuration");
    updateDuckBtn_ = new ActionButton(tr("Update DuckDNS"), "restart");
    ddnsAuthRow->addWidget(ddnsTokenEdit_, 1);
    ddnsAuthRow->addWidget(ddnsMonitorCheck_);
    ddnsAuthRow->addWidget(saveDdnsBtn_);
    ddnsAuthRow->addWidget(updateDuckBtn_);
    form->addRow(tr("DuckDNS auth"), ddnsAuthRow);

    ddnsStatusLabel_ = label(ddns_.lastUpdated.isValid()
        ? tr("Last DuckDNS update: %1 (%2)").arg(ddns_.lastUpdated.toString(Qt::ISODate), ddns_.lastIp)
        : tr("DDNS tokens stay encrypted/local and are redacted from diagnostic logs."), "caption");
    ddnsStatusLabel_->setWordWrap(true);
    form->addRow(QString{}, ddnsStatusLabel_);

    connect(saveDdnsBtn_, &QPushButton::clicked, this, [this] {
        ddns_.hostname = ddnsHostEdit_->text().trimmed();
        ddns_.enabled = !ddns_.hostname.isEmpty();
        ddns_.monitorChanges = ddnsMonitorCheck_->isChecked();
        ddnsToken_ = ddnsTokenEdit_->text().trimmed();
        if (server_.id.isEmpty()) {
            ddnsStatusLabel_->setText(tr("DDNS settings will be stored after the server is registered."));
            return;
        }
        const QString err = network::saveDdnsConfig(server_.id, ddns_, ddnsToken_);
        ddnsStatusLabel_->setText(err.isEmpty() ? tr("Saved local DDNS configuration securely.") : err);
        runDiagnosticsNow(false, true);
    });

    connect(updateDuckBtn_, &QPushButton::clicked, this, [this] {
        updateDuckBtn_->setEnabled(false);
        const QString host = ddnsHostEdit_->text().trimmed();
        const QString tok = ddnsTokenEdit_->text().trimmed();
        const QString ipOverride = publicIpEdit_->text().trimmed();
        network::updateDuckDnsAsync(host, tok, ipOverride, this, [this, host, tok, ipOverride](bool ok, const QString &msg) {
            updateDuckBtn_->setEnabled(true);
            ddnsStatusLabel_->setText(msg);
            if (ok) {
                ddns_.hostname = host;
                ddns_.enabled = true;
                ddns_.lastUpdated = QDateTime::currentDateTimeUtc();
                if (!ipOverride.isEmpty()) ddns_.lastIp = ipOverride;
                ddnsToken_ = tok;
                if (!server_.id.isEmpty())
                    network::saveDdnsConfig(server_.id, ddns_, ddnsToken_);
                runDiagnosticsNow(false, true);
            }
        });
    });

    cLay->insertLayout(2, form);

    runCheckBtn_ = new ActionButton(tr("Run Network Doctor"), "restart", true);
    runCheckBtn_->setObjectName("networkDoctorRunButton");
    connect(runCheckBtn_, &QPushButton::clicked, this, [this] { runDiagnosticsNow(true, true); });
    controlsCard->addAction(runCheckBtn_);

    applyNetherNetBtn_ = new ActionButton(tr("Apply NetherNet public IP fix…"), "configuration");
    applyNetherNetBtn_->setObjectName("networkDoctorApplyNetherNet");
    connect(applyNetherNetBtn_, &QPushButton::clicked, this, &NetworkDoctorDialog::applyNetherNetFix);
    controlsCard->addAction(applyNetherNetBtn_);
    lay->addWidget(controlsCard);

    // Results table
    checksTable_ = new QTableWidget(0, 4);
    checksTable_->setObjectName("networkDoctorTable");
    checksTable_->setHorizontalHeaderLabels({tr("Status"), tr("Check"), tr("Finding & Evidence"), tr("Recommended Action")});
    checksTable_->verticalHeader()->setVisible(false);
    checksTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    checksTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    checksTable_->setWordWrap(true);
    checksTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    checksTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    checksTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    checksTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    checksTable_->setMinimumHeight(245);
    lay->addWidget(checksTable_);

    // Firewall & Router guidance card
    const auto fwPlan =
#ifdef Q_OS_WIN
        network::buildWindowsFirewallPlan(server_, properties_);
#else
        network::buildLinuxFirewallGuidance(server_, properties_);
#endif
    firewallCard_ = new ContentCard(tr("Firewall & port forwarding plan"),
        fwPlan.error.isEmpty() ? fwPlan.summary : fwPlan.error);
    auto *fwLay = static_cast<QVBoxLayout *>(firewallCard_->layout());
    if (!fwPlan.manualCommands.isEmpty()) {
        auto *cmdLabel = label(fwPlan.manualCommands.join('\n'), "caption");
        cmdLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        cmdLabel->setWordWrap(true);
        fwLay->insertWidget(2, cmdLabel);
    }
    firewallBtn_ = new ActionButton(
#ifdef Q_OS_WIN
        tr("Review & apply Windows Firewall rule…")
#else
        tr("Copy Linux firewall commands")
#endif
        , "servers");
    firewallBtn_->setObjectName("networkDoctorFirewallButton");
    connect(firewallBtn_, &QPushButton::clicked, this, [this] { runFirewallAction(false); });
    firewallCard_->addAction(firewallBtn_);

#ifdef Q_OS_WIN
    removeFirewallBtn_ = new ActionButton(tr("Remove Manager rule…"), "trash");
    connect(removeFirewallBtn_, &QPushButton::clicked, this, [this] { runFirewallAction(true); });
    firewallCard_->addAction(removeFirewallBtn_);
#endif
    lay->addWidget(firewallCard_);

    // Expandable troubleshooting guide
    troubleshootSection_ = new ExpandableSection(tr("Minecraft Bedrock connection troubleshooting guide"), false);
    troubleshootSection_->bodyLayout()->addWidget(label(
        tr("1. Localhost works but external internet fails (NetherNet): Verify transport=nethernet and set server-public-ip to your literal IPv4 address (leave server-ip blank). Never place a DuckDNS domain inside server-public-ip.\n"
           "2. Router & CGNAT: A passing TCP test or DNS lookup never proves UDP reachability. Forward UDP ports 19132/19133 to this PC's LAN IP, and verify router WAN matches your public IP.\n"
           "3. Xbox Live errors: Never disable online-mode to bypass a firewall or NAT issue — keep online-mode=true and sign in with distinct Microsoft accounts per client."),
        "caption"));
    lay->addWidget(troubleshootSection_);

    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(closeBox);

    header_->setAppearance(theme_);
    summaryNotice_->setAppearance(theme_, animated_);
    controlsCard->setAppearance(theme_);
    firewallCard_->setAppearance(theme_);
    troubleshootSection_->setAppearance(theme_);
    for (auto *btn : {copyReportBtn_, detectIpBtn_, saveDdnsBtn_, updateDuckBtn_, runCheckBtn_,
                      applyNetherNetBtn_, firewallBtn_, removeFirewallBtn_}) {
        if (btn) btn->setAppearance(theme_, animated_);
    }

    runDiagnosticsNow(false, false);
}

void NetworkDoctorDialog::setHostingModeForTesting(network::HostingMode mode)
{
    const int idx = hostingModeCombo_->findData(int(mode));
    if (idx >= 0) hostingModeCombo_->setCurrentIndex(idx);
}

void NetworkDoctorDialog::runDiagnosticsNow(bool probeSockets, bool resolveDns)
{
    const auto mode = static_cast<network::HostingMode>(hostingModeCombo_->currentData().toInt());
    ddns_.hostname = ddnsHostEdit_->text().trimmed();
    const QString pubInput = publicIpEdit_->text().trimmed();
    if (!pubInput.isEmpty()) discoveredPublicIp_ = pubInput;

    // Evaluate against active server properties (or current form public ip suggestion)
    report_ = network::diagnoseServerNetwork(server_, properties_, manager_.servers(), mode, ddns_,
        discoveredPublicIp_, wanIpEdit_->text().trimmed(), probeSockets, resolveDns);
    // Keep automated showcase screenshots free of host ISP / personal IPv6 prefixes.
    if (qEnvironmentVariableIsSet("ENDSTONE_TEST_SCREENSHOTS")) {
        const QString origV4 = report_.localIpv4.join(QStringLiteral(", "));
        const QString origV6 = report_.localIpv6.join(QStringLiteral(", "));
        report_.localIpv4 = {QStringLiteral("192.168.1.25")};
        report_.localIpv6 = {QStringLiteral("2001:db8::25")};
        for (auto &c : report_.checks) {
            if (c.id == QLatin1String("local_interfaces")) {
                c.detail = tr("LAN IPv4: 192.168.1.25 | IPv6: 2001:db8::25 (sample showcase address)");
            } else {
                if (!origV4.isEmpty()) c.detail.replace(origV4, QStringLiteral("192.168.1.25"));
                if (!origV6.isEmpty()) c.detail.replace(origV6, QStringLiteral("2001:db8::25"));
            }
        }
    }
    populateReport();
}

void NetworkDoctorDialog::populateReport()
{
    int fails = 0, warns = 0;
    for (const auto &c : report_.checks) {
        if (c.status == network::CheckStatus::Fail) ++fails;
        else if (c.status == network::CheckStatus::Warning) ++warns;
    }

    if (fails > 0) {
        summaryNotice_->setNotice(NoticeTone::Error,
            tr("%1 network blocker(s) and %2 warning(s) detected").arg(fails).arg(warns),
            tr("Review highlighted rows below before expecting remote Bedrock players to connect."));
    } else if (warns > 0) {
        summaryNotice_->setNotice(NoticeTone::Warning,
            tr("Setup mostly ready · %1 warning(s)").arg(warns),
            tr("Check any NAT, DDNS or port warnings below."));
    } else {
        summaryNotice_->setNotice(NoticeTone::Accent,
            tr("Local network configuration checks passed"),
            tr("External internet play still requires testing from outside your local network."));
    }

    checksTable_->setRowCount(report_.checks.size());
    for (int i = 0; i < report_.checks.size(); ++i) {
        const auto &c = report_.checks.at(i);
        checksTable_->setItem(i, 0, new QTableWidgetItem(network::checkStatusLabel(c.status)));
        checksTable_->setItem(i, 1, new QTableWidgetItem(c.title));
        checksTable_->setItem(i, 2, new QTableWidgetItem(c.detail));
        checksTable_->setItem(i, 3, new QTableWidgetItem(c.remediation.isEmpty() ? QStringLiteral("—") : c.remediation));
    }
    checksTable_->resizeRowsToContents();

    const QString candidateIp = !publicIpEdit_->text().trimmed().isEmpty() ? publicIpEdit_->text().trimmed() : discoveredPublicIp_;
    applyNetherNetBtn_->setEnabled(!candidateIp.isEmpty() && content::isValidLiteralIp(candidateIp));
}

void NetworkDoctorDialog::applyNetherNetFix()
{
    const QString ip = !publicIpEdit_->text().trimmed().isEmpty() ? publicIpEdit_->text().trimmed() : discoveredPublicIp_;
    if (ip.isEmpty() || !content::isValidLiteralIp(ip)) {
        QMessageBox::warning(this, tr("Valid public IP required"),
            tr("Enter or detect a literal public IPv4/IPv6 address (never a hostname) first."));
        return;
    }

    const auto recommended = network::buildNetherNetRecommendation(properties_, ip);
    if (QMessageBox::question(this, tr("Review NetherNet update"),
            tr("Update server.properties with:\n\ntransport=nethernet\nserver-public-ip=%1\nserver-udp-ports=%2\n\nExisting unrelated properties and comments are preserved.")
                .arg(ip, recommended.value(QStringLiteral("server-udp-ports"))),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    properties_ = recommended;
    if (applyPropertiesOverride) {
        applyPropertiesOverride(properties_);
    } else if (!server_.directory.isEmpty()) {
        const auto orig = content::readConfig(server_.directory, QStringLiteral("server.properties"), true);
        if (!orig.error.isEmpty()) {
            QMessageBox::warning(this, tr("Read failed"), orig.error);
            return;
        }
        const QByteArray patched = content::patchProperties(orig.original, {
            {QStringLiteral("transport"), QStringLiteral("nethernet")},
            {QStringLiteral("server-public-ip"), ip},
            {QStringLiteral("server-udp-ports"), recommended.value(QStringLiteral("server-udp-ports"))}
        });
        const QString err = content::commitConfig(server_, QStringLiteral("server.properties"), orig, patched);
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Save failed"), err);
            return;
        }
        if (notify) notify(tr("Applied NetherNet public IP configuration (%1). Restart server to apply.").arg(ip));
    }
    runDiagnosticsNow(false, false);
}

void NetworkDoctorDialog::runFirewallAction(bool removeRule)
{
#ifdef Q_OS_WIN
    const auto plan = network::buildWindowsFirewallPlan(server_, properties_);
    if (!plan.error.isEmpty()) {
        QMessageBox::warning(this, tr("Firewall plan unavailable"), plan.error);
        return;
    }
    const QString actionDesc = removeRule
        ? tr("Remove Manager-owned firewall rule \"%1\"?").arg(plan.ruleName)
        : tr("Apply Windows Defender Firewall rule?\n\nRule: %1\nProtocol: UDP (%2, %3)\nProgram: %4\n\nWindows will prompt for Administrator permission (UAC).")
              .arg(plan.ruleName).arg(plan.localPort).arg(plan.localIpv6Port).arg(plan.executablePath);
    if (QMessageBox::question(this, tr("Confirm firewall action"), actionDesc, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return;
    const QString err = network::applyWindowsFirewallPlanElevated(plan, removeRule);
    if (!err.isEmpty())
        QMessageBox::warning(this, tr("Firewall update did not complete"), err);
    else if (notify)
        notify(removeRule ? tr("Removed Windows Firewall rule %1.").arg(plan.ruleName) : tr("Applied Windows Firewall rule %1.").arg(plan.ruleName));
#else
    Q_UNUSED(removeRule);
    const auto plan = network::buildLinuxFirewallGuidance(server_, properties_);
    QApplication::clipboard()->setText(plan.manualCommands.join('\n'));
    if (notify) notify(tr("Copied Linux firewall commands to clipboard."));
#endif
}

void NetworkDoctorDialog::copyReportSummary()
{
    const QString redacted = network::redactNetworkSecrets(report_.plainTextSummary(), ddnsToken_);
    QApplication::clipboard()->setText(redacted);
    if (notify) notify(tr("Copied Network Doctor summary to clipboard."));
}
