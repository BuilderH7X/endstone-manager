#include "ui/pages/UpdateCenter.hpp"
#include "content/Plugins.hpp"
#include "server/ServerProcess.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/ServerInstaller.hpp"
#include "ui/pages/ReleaseInfo.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
QString tr(const char *message)
{
    return QCoreApplication::translate("UpdateCenter", message);
}

QStringList inspectVersions(const ServerDefinition &definition)
{
    const auto unavailable = tr("Unavailable");
    const auto version = [&](const QString &value) { return value.isEmpty() ? unavailable : value; };
    QStringList lines{tr("Bedrock Dedicated Server %1").arg(version(definition.minecraft))};
    if (definition.leviLamina.isEmpty()) {
        const auto recommended = ServerInstaller::recommendedRelease();
        lines << tr("Endstone %1 · Manager’s tested setup target %2 with Bedrock %3")
            .arg(version(definition.endstone), recommended.version, recommended.minecraft);
#ifdef Q_OS_WIN
        lines << companionInstallationStatus(inspectCompanion(definition));
#endif
        const auto stable = optimizerRuntimeSupported(definition)
            ? tr("compatible with the configured runtime") : tr("requires Endstone 0.11.17 and Bedrock 26.70");
        lines << tr("Endstone Optimizer v1.0.0 · %1 · %2").arg(stable,
            optimizerBinaryPresent(definition) ? tr("native file present, see package version below") : tr("native file absent"));
    } else {
        lines << tr("LeviLamina %1 · review proposed update dependencies in the Mods page through Lip.")
            .arg(definition.leviLamina);
    }
    const auto plugins = content::installedPlugins(definition, {});
    if (!plugins.isEmpty()) lines << QString{} << tr("Installed packages");
    for (const auto &entry : plugins) {
        lines << tr("%1 · %2 · %3").arg(entry.name, version(entry.version), entry.error.isEmpty() ? entry.status : entry.error);
        if (!entry.requiresPlugins.isEmpty()) lines << tr("Requires %1").arg(entry.requiresPlugins.join(", "));
    }
    return lines;
}
}

void showUpdateCenter(QWidget *parent, ServerProcess *server, std::function<void()> openServers,
                      std::function<void()> openPackages, std::function<void()> openExtensions)
{
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Update Center"));
    dialog->resize(760, 520);
    auto *layout = new QVBoxLayout(dialog);
    auto *heading = new QLabel(tr("Endstone Manager %1").arg(QCoreApplication::applicationVersion()));
    layout->addWidget(heading);
    auto *manager = new QPushButton(tr("Check official Manager releases"));
    layout->addWidget(manager, 0, Qt::AlignLeft);
    QObject::connect(manager, &QPushButton::clicked, dialog, [dialog] { checkForAppUpdates(dialog, true); });
    auto *details = new QPlainTextEdit;
    details->setReadOnly(true);
    layout->addWidget(details, 1);
    auto *notes = new QLabel(tr("Back up before runtime or package updates. Stop the server for installation. Review release notes, verified sources and dependency changes in the relevant workflow."));
    notes->setWordWrap(true);
    layout->addWidget(notes);
    auto *actions = new QHBoxLayout;
    layout->addLayout(actions);
    const auto action = [&](const QString &title, const std::function<void()> &open) {
        auto *button = new QPushButton(title);
        actions->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, dialog, [dialog, open] {
            dialog->accept();
            open();
        });
    };
    action(tr("Servers and runtime setup"), openServers);
    action(tr("Plugins and mods"), openPackages);
    action(tr("Bundled extensions"), openExtensions);
    actions->addStretch();
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    if (server) {
        const auto definition = server->definition();
        details->setPlainText(tr("Reviewing installed versions for %1…").arg(definition.name));
        auto *worker = new QFutureWatcher<QStringList>(dialog);
        QObject::connect(worker, &QFutureWatcher<QStringList>::finished, dialog, [worker, details, definition] {
            auto lines = worker->result();
            worker->deleteLater();
            lines.prepend(definition.name);
            details->setPlainText(lines.join('\n'));
        });
        worker->setFuture(QtConcurrent::run([definition] { return inspectVersions(definition); }));
    } else {
        details->setPlainText(tr("Select a managed server to review its runtime and installed packages."));
    }
    dialog->open();
}

