#include "ui/pages/CompanionSettings.hpp"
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
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>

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
    for (const int value : {500, 1000, 2000, 5000})
        interval->addItem(tr("%1 ms").arg(value), value);
    interval->setCurrentIndex(qMax(0, interval->findData(settings.value("interval", 1000).toInt())));
    form->addRow(tr("Telemetry cadence on next launch"), interval);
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
#ifndef Q_OS_WIN
    Q_UNUSED(server);
    Q_UNUSED(parent);
    return tr("The native companion currently supports Windows.");
#else
    constexpr qint64 size = 610816;
    constexpr char sha256[] = "00471f0ac65db43d5c81296b4f6d4d44fdc58064c541dcb3790203756924c50f";
    const QDir bundled(QCoreApplication::applicationDirPath() + "/companion");
    const auto library = bundled.filePath(companionFileName);
    const auto hashes = bundled.filePath("SHA256SUMS");
    if (QFileInfo::exists(library) || QFileInfo::exists(hashes)) {
        static const QRegularExpression checksum(QStringLiteral(R"(^([a-f0-9]{64})  endstone_manager_bridge\.dll\s*$)"));
        const auto expected = checksum.match(QString::fromLatin1(content::boundedRead(hashes, 256)));
        if (!expected.hasMatch() || QFileInfo(library).isSymLink() || QFileInfo(hashes).isSymLink())
            return tr("The packaged companion or its verification manifest is incomplete.");
        return installCompanion(server, library, expected.captured(1).toLatin1());
    }
    const QPointer<ServerProcess> selected(&server);
    QNetworkAccessManager network;
    QNetworkRequest request(QUrl("https://github.com/BuilderH7X/endstone-manager/releases/download/v0.6.0-preview.1/endstone_manager_bridge.dll"));
    request.setHeader(QNetworkRequest::UserAgentHeader, "EndstoneManager");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(35000);
    auto *reply = network.get(request);
    QProgressDialog progress(tr("Downloading verified companion…"), tr("Cancel"), 0, int(size), parent);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(100);
    QEventLoop loop;
    QByteArray bytes;
    const auto receive = [&] {
        bytes.append(reply->read(size + 1 - bytes.size()));
        if (bytes.size() > size && reply->isRunning()) reply->abort();
    };
    QObject::connect(&progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::downloadProgress, &progress, [&](qint64 received, qint64) {
        progress.setValue(int(qMin(received, size - 1)));
    });
    QObject::connect(reply, &QIODevice::readyRead, &loop, receive);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    timeout.start(120000);
    if (!reply->isFinished()) loop.exec();
    receive();
    if (!selected || reply->error() != QNetworkReply::NoError || bytes.size() != size)
        return tr("Could not download the companion: %1").arg(reply->errorString());
    QTemporaryDir stage;
    if (!stage.isValid() || !content::saveBytes(stage.filePath(companionFileName), bytes))
        return tr("Could not stage the downloaded companion.");
    return installCompanion(*selected, stage.filePath(companionFileName), QByteArray(sha256));
#endif
}

void manageCompanion(ServerProcess &server, QWidget *parent)
{
    const QPointer<ServerProcess> selected(&server);
    const auto def = server.definition();
    const bool installed = companionInstalled(def);
    const bool enabled = companionEnabled(def);
    QMessageBox window(QMessageBox::Information, tr("Endstone Manager companion"),
        tr("%1 · %2\nCompatible with Endstone 0.11.16 and Bedrock 26.65. Changes apply on the next server launch.")
            .arg(def.name, installed ? tr("Verified DLL installed") : tr("No verified DLL installed")),
        QMessageBox::Close, parent);
    window.setTextFormat(Qt::PlainText);
    auto *install = window.addButton(installed ? tr("Update DLL…") : tr("Install DLL…"), QMessageBox::ActionRole);
#ifdef Q_OS_WIN
    auto *download = window.addButton(tr("Install official DLL…"), QMessageBox::ActionRole);
    download->setEnabled(!server.busy() && def.endstone == QLatin1String(companionSdk));
#endif
    auto *remove = window.addButton(tr("Remove DLL"), QMessageBox::DestructiveRole);
    auto *toggle = window.addButton(enabled ? tr("Disable connection") : tr("Enable connection"), QMessageBox::ActionRole);
    auto *directory = window.addButton(tr("Open plugins folder"), QMessageBox::ActionRole);
    install->setEnabled(!server.busy());
    remove->setEnabled(!server.busy() && installed);
    toggle->setEnabled(installed);
    directory->setEnabled(QFileInfo(QFileInfo(companionPath(def)).absolutePath()).isDir());
    window.exec();
    if (!selected) return;
    QString result;
    if (window.clickedButton() == directory) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(companionPath(def)).absolutePath()));
        return;
    }
    if (window.clickedButton() == toggle) {
        setCompanionEnabled(selected->definition(), !enabled);
        QMessageBox::information(parent, tr("Companion"), tr("The connection preference applies on the next launch."));
        return;
    }
#ifdef Q_OS_WIN
    if (window.clickedButton() == download) {
        if (QMessageBox::question(parent, tr("Install Windows companion"),
            tr("Install the verified release artifact and allow it to run with %1?").arg(def.name)) != QMessageBox::Yes || !selected) return;
        result = downloadOfficialCompanion(*selected, parent);
    } else
#endif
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
