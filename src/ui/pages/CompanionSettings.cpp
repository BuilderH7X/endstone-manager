#include "ui/pages/CompanionSettings.hpp"
#include "ui/pages/DiagnosticsCenter.hpp"
#include "TelemetryCadence.hpp"
#include "content/ContentTransaction.hpp"
#include "services/CompanionInstaller.hpp"
#include "server/ServerProcess.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>

namespace {
const auto tr = [](const char *value) { return QCoreApplication::translate("CompanionSettings", value); };
}

bool editCompanionSettings(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Companion settings"));
    auto *form = new QFormLayout(&dialog);
    QSettings settings;
    settings.beginGroup("companion");
    const auto check = [&](const char *key, const QString &caption, bool defaultValue) {
        auto *box = new QCheckBox;
        box->setChecked(settings.value(key, defaultValue).toBool());
        form->addRow(caption, box);
        return box;
    };
    const auto spin = [&](const char *key, const QString &caption, int value, int minimum, int maximum) {
        auto *number = new QSpinBox;
        number->setRange(minimum, maximum);
        number->setValue(settings.value(key, value).toInt());
        form->addRow(caption, number);
        return number;
    };
    auto *enabled = check("autoConnect", tr("Connect paired servers on next launch"), true);
    auto *world = check("worlds", tr("Collect player worlds on next launch"), false);
    auto *location = check("locations", tr("Show live player coordinates on next launch"), false);
    auto *chat = check("chat", tr("Save player chat to local activity on next launch"), false);
    auto *audit = check("audit", tr("Record administrative audit history"), true);
    auto *days = spin("historyDays", tr("History retention (days)"), 90, 1, 365);
    auto *tps = spin("tpsWarning", tr("Low TPS warning"), 18, 1, 20);
    auto *mspt = spin("msptWarning", tr("High MSPT warning"), 40, 15, 1000);
    auto *criticalTps = spin("tpsCritical", tr("Critical low TPS"), 15, 1, 20);
    auto *criticalMspt = spin("msptCritical", tr("Critical high MSPT"), 50, 15, 5000);
    auto *ping = spin("pingWarning", tr("Average player ping warning (ms, 0 to disable)"), 150, 0, 60000);
    auto *heartbeat = spin("heartbeatMs", tr("Heartbeat interval (ms)"), 2500, 1000, 5000);
    auto *reconnect = spin("reconnectMs", tr("Maximum reconnect delay (ms)"), 8000, 1000, 30000);
    auto *interval = new QComboBox;
    for (const auto value : telemetry::intervalsMs)
        interval->addItem(tr("%1 ms").arg(value), value);
    const auto requested = telemetry::supportedInterval(settings.value("interval", telemetry::defaultIntervalMs).toInt());
    interval->setCurrentIndex(interval->findData(requested));
    interval->setToolTip(tr("Sets the companion request interval for the next launch. Actual readings follow server ticks and can include averaged engine counters."));
    form->addRow(tr("Game telemetry cadence on next launch"), interval);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) return false;
    settings.setValue("autoConnect", enabled->isChecked());
    settings.setValue("worlds", world->isChecked());
    settings.setValue("locations", location->isChecked());
    settings.setValue("chat", chat->isChecked());
    settings.setValue("audit", audit->isChecked());
    settings.setValue("historyDays", days->value());
    settings.setValue("tpsWarning", tps->value());
    settings.setValue("msptWarning", mspt->value());
    settings.setValue("tpsCritical", qMin(tps->value(), criticalTps->value()));
    settings.setValue("msptCritical", qMax(mspt->value(), criticalMspt->value()));
    settings.setValue("pingWarning", ping->value());
    settings.setValue("heartbeatMs", heartbeat->value());
    settings.setValue("reconnectMs", reconnect->value());
    settings.setValue("interval", interval->currentData());
    return true;
}

QString downloadOfficialCompanion(ServerProcess &server, QWidget *parent)
{
    const QString base = QCoreApplication::applicationDirPath() + "/companion";
    const auto sdk = server.definition().endstone;
    const QDir bundled(sdk == QLatin1String(companionSdk) ? base : base + "/" + sdk);
    const auto library = bundled.filePath(companionFileName);
    const auto hashes = bundled.filePath("SHA256SUMS");
    if (QFileInfo::exists(library) || QFileInfo::exists(hashes)) {
        static const QRegularExpression checksum(QStringLiteral(R"(^([a-f0-9]{64})  endstone_manager_bridge\.(?:dll|so)\s*$)"));
        const auto expected = checksum.match(QString::fromLatin1(content::boundedRead(hashes, 256)));
        if (!expected.hasMatch() || QFileInfo(library).isSymLink() || QFileInfo(hashes).isSymLink())
            return tr("The packaged companion or its verification manifest is incomplete.");
        return installCompanion(server, library, expected.captured(1).toLatin1());
    }
    Q_UNUSED(parent);
    return tr("Place the verified companion package (%1 and SHA256SUMS) under companion/ or use the official bundle.").arg(QLatin1String(companionFileName));
}

void manageCompanion(ServerProcess &server, QWidget *parent)
{
    const QPointer<ServerProcess> selected(&server);
    const auto def = server.definition();
    const auto installation = inspectCompanion(def);
    const bool installed = installation == CompanionInstallation::Verified;
    const bool enabled = companionEnabled(def);
    QString companionMsg = tr("%1\n%2\n%3\nUse the bridge that matches the server ABI. Endstone 0.11.17 pairs with Bedrock 26.70 and 0.11.18 pairs with Bedrock 26.71.")
        .arg(def.name, companionInstallationStatus(installation), server.companion().status());
    if (server.companion().state() == CompanionConnection::State::Connected) {
        companionMsg += tr("\nProtocol v%1 · Loader: %2 %3 · BDS: %4 · Companion: %5")
            .arg(server.companion().protocolVersion())
            .arg(server.companion().peerLoader().isEmpty() ? tr("endstone") : server.companion().peerLoader(),
                 server.companion().peerLoaderVersion(),
                 server.companion().peerBdsVersion(),
                 server.companion().peerCompanionVersion().isEmpty() ? QStringLiteral("bundled") : server.companion().peerCompanionVersion());
    } else if (!def.leviLamina.isEmpty()) {
        companionMsg += tr("\nNative LeviLamina companion builds live in levilamina-companion/ and target BDS 1.26.60.6 SDK headers.");
    }
    QMessageBox window(QMessageBox::Information, tr("Endstone Manager companion"), companionMsg, QMessageBox::Close, parent);
    window.setTextFormat(Qt::PlainText);
    auto *install = window.addButton(installed ? tr("Update bridge…") : tr("Install bridge…"), QMessageBox::ActionRole);
    auto *download = window.addButton(tr("Install official bridge…"), QMessageBox::ActionRole);
    download->setEnabled(!server.busy() && companionSdkSupported(def.endstone));
    auto *remove = window.addButton(tr("Remove DLL"), QMessageBox::DestructiveRole);
    auto *toggle = window.addButton(enabled ? tr("Disable connection") : tr("Enable connection"), QMessageBox::ActionRole);
    auto *directory = window.addButton(tr("Open plugins folder"), QMessageBox::ActionRole);
    auto *repair = window.addButton(tr("Retry connection"), QMessageBox::ActionRole);
    auto *diagnostics = window.addButton(tr("View diagnostics"), QMessageBox::ActionRole);
    repair->setEnabled(server.companion().canRetry());
    install->setEnabled(!server.busy());
    remove->setEnabled(!server.busy() && installed);
    toggle->setEnabled(installed);
    directory->setEnabled(QFileInfo(QFileInfo(companionPath(def)).absolutePath()).isDir());
    window.exec();
    if (!selected) return;
    QString result;
    if (window.clickedButton() == repair) {
        selected->companion().retry();
        return;
    }
    if (window.clickedButton() == diagnostics) {
        showDiagnosticsCenter(parent);
        return;
    }
    if (window.clickedButton() == directory) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(companionPath(def)).absolutePath()));
        return;
    }
    if (window.clickedButton() == toggle) {
        setCompanionEnabled(selected->definition(), !enabled);
        QMessageBox::information(parent, tr("Companion"), tr("The connection preference applies on the next launch."));
        return;
    }
    if (window.clickedButton() == download) {
        if (QMessageBox::question(parent, tr("Install companion bridge"),
            tr("Install the verified release artifact and allow it to run with %1?").arg(def.name)) != QMessageBox::Yes || !selected) return;
        result = downloadOfficialCompanion(*selected, parent);
    } else
    if (window.clickedButton() == install) {
        const auto path = QFileDialog::getOpenFileName(parent, tr("Select a trusted companion build"),
                                                      {}, tr("Endstone manager bridge (%1)").arg(companionFileName));
        if (path.isEmpty() || !selected) return;
        bool confirmed = false;
        const auto hash = QInputDialog::getText(parent, tr("Verify and install the companion"),
            tr("Enter the SHA-256 from the trusted build or release to approve installing this DLL on %1.").arg(def.name),
            QLineEdit::Normal, {}, &confirmed);
        if (!confirmed || !selected) return;
        result = installCompanion(*selected, path, hash.trimmed().toLatin1());
    } else if (window.clickedButton() == remove) {
        if (QMessageBox::question(parent, tr("Remove companion"), tr("Remove the companion DLL from %1?").arg(def.name),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes || !selected) return;
        result = removeCompanion(*selected);
    } else return;
    if (result.isEmpty()) QMessageBox::information(parent, tr("Companion"), tr("The companion changes apply on the next launch."));
    else QMessageBox::warning(parent, tr("Companion"), result);
}
