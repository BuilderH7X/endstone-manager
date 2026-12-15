#pragma once

#include "server/ServerManager.hpp"
#include "services/NetworkDoctor.hpp"
#include "ui/themes/Theme.hpp"

#include <QDialog>
#include <functional>

class ActionButton;
class ContentCard;
class ExpandableSection;
class InlineNotice;
class PageHeader;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;

class NetworkDoctorDialog final : public QDialog {
public:
    NetworkDoctorDialog(ServerManager &manager,
                        const ServerDefinition &targetServer,
                        const ServerProperties &propertiesOverride,
                        const Theme &theme,
                        bool animated,
                        QWidget *parent = nullptr);

    void setHostingModeForTesting(network::HostingMode mode);
    void runDiagnosticsNow(bool probeSockets = false, bool resolveDns = false);
    const network::NetworkDiagnosticReport &report() const { return report_; }

    // Optional callback when invoked from ServerWizard before files are written to disk.
    std::function<void(const ServerProperties &)> applyPropertiesOverride;
    std::function<void(const QString &)> notify;

private:
    void populateReport();
    void applyNetherNetFix();
    void runFirewallAction(bool removeRule);
    void copyReportSummary();

    ServerManager &manager_;
    ServerDefinition server_;
    ServerProperties properties_;
    bool hasPropertiesOverride_ = false;
    Theme theme_;
    bool animated_;

    network::DdnsConfig ddns_;
    QString ddnsToken_;
    QString discoveredPublicIp_;
    network::NetworkDiagnosticReport report_;

    PageHeader *header_ = nullptr;
    InlineNotice *summaryNotice_ = nullptr;
    QComboBox *hostingModeCombo_ = nullptr;
    QLineEdit *publicIpEdit_ = nullptr;
    QLineEdit *wanIpEdit_ = nullptr;
    QLineEdit *ddnsHostEdit_ = nullptr;
    QLineEdit *ddnsTokenEdit_ = nullptr;
    QCheckBox *ddnsMonitorCheck_ = nullptr;
    QLabel *ddnsStatusLabel_ = nullptr;
    QTableWidget *checksTable_ = nullptr;
    ActionButton *runCheckBtn_ = nullptr;
    ActionButton *detectIpBtn_ = nullptr;
    ActionButton *applyNetherNetBtn_ = nullptr;
    ActionButton *saveDdnsBtn_ = nullptr;
    ActionButton *updateDuckBtn_ = nullptr;
    ActionButton *firewallBtn_ = nullptr;
    ActionButton *removeFirewallBtn_ = nullptr;
    ActionButton *copyReportBtn_ = nullptr;
    ContentCard *firewallCard_ = nullptr;
    ExpandableSection *troubleshootSection_ = nullptr;
};
