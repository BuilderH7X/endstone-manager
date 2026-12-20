#include "ui/pages/UpdateCenter.hpp"
#include "content/Plugins.hpp"
#include "server/ServerProcess.hpp"
#include "services/CompanionInstaller.hpp"
#include "services/LipManager.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/ServerInstaller.hpp"
#include "services/UpdateRegistry.hpp"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
QString tr(const char *message)
{
    return QCoreApplication::translate("UpdateCenter", message);
}

QList<UpdateEntry> inspectServerUpdatesFull(const ServerDefinition &definition)
{
    QList<LipInstalledPackage> lips;
    if (!definition.leviLamina.isEmpty() && !definition.directory.isEmpty())
        lips = listInstalledLipPackages(definition.directory);
    return inspectServerUpdates(definition, lips);
}
}

void showUpdateCenter(QWidget *parent, ServerProcess *server, std::function<void()> openServers,
                      std::function<void()> openPackages, std::function<void()> openExtensions,
                      std::function<void()> openUpdates)
{
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Update Center"));
    dialog->resize(880, 580);
    auto *layout = new QVBoxLayout(dialog);
    auto *topRow = new QHBoxLayout;
    auto *heading = new QLabel(tr("Endstone Manager %1").arg(QCoreApplication::applicationVersion()));
    topRow->addWidget(heading, 1);
    auto *categoryFilter = new QComboBox;
    categoryFilter->addItem(tr("All update categories"), -1);
    for (int i = 0; i <= static_cast<int>(UpdateCategory::MarketplaceAddon); ++i)
        categoryFilter->addItem(updateCategoryLabel(static_cast<UpdateCategory>(i)), i);
    topRow->addWidget(categoryFilter);
    auto *manager = new QPushButton(tr("Check official Manager releases"));
    topRow->addWidget(manager);
    layout->addLayout(topRow);
    QObject::connect(manager, &QPushButton::clicked, dialog, [dialog, openUpdates = std::move(openUpdates)] {
        dialog->accept();
        openUpdates();
    });

    auto *table = new QTableWidget(0, 6);
    table->setHorizontalHeaderLabels({tr("Component"), tr("Category"), tr("Installed"), tr("Available / Target"), tr("Compatibility"), tr("Notes")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    layout->addWidget(table, 1);

    auto *details = new QPlainTextEdit;
    details->setReadOnly(true);
    details->setMaximumHeight(110);
    layout->addWidget(details);

    auto *notes = new QLabel(tr("Back up before runtime or package updates. Stop the server for installation. Incompatible runtime updates require explicit review."));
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

    auto allEntries = std::make_shared<QList<UpdateEntry>>();
    const auto repopulate = [table, categoryFilter, allEntries]() {
        const int want = categoryFilter->currentData().toInt();
        QList<UpdateEntry> shown;
        for (const auto &e : *allEntries) {
            if (want < 0 || static_cast<int>(e.category) == want)
                shown.append(e);
        }
        table->setRowCount(shown.size());
        for (int r = 0; r < shown.size(); ++r) {
            const auto &e = shown[r];
            table->setItem(r, 0, new QTableWidgetItem(e.itemName));
            table->setItem(r, 1, new QTableWidgetItem(e.categoryLabel));
            table->setItem(r, 2, new QTableWidgetItem(e.installedVersion));
            table->setItem(r, 3, new QTableWidgetItem(e.availableVersion));
            table->setItem(r, 4, new QTableWidgetItem(e.compatibility));
            table->setItem(r, 5, new QTableWidgetItem(e.changelogSummary));
        }
    };
    QObject::connect(categoryFilter, &QComboBox::currentIndexChanged, dialog, repopulate);

    if (server) {
        const auto definition = server->definition();
        details->setPlainText(tr("Inspecting unified update status for %1…").arg(definition.name));
        auto *worker = new QFutureWatcher<QList<UpdateEntry>>(dialog);
        QObject::connect(worker, &QFutureWatcher<QList<UpdateEntry>>::finished, dialog, [worker, details, definition, allEntries, repopulate] {
            *allEntries = worker->result();
            worker->deleteLater();
            repopulate();
            details->setPlainText(tr("Loaded %1 update entries across runtimes, companions, Optimizer, Lip mods, plugins, and Marketplace receipts for %2.")
                .arg(allEntries->size()).arg(definition.name));
        });
        worker->setFuture(QtConcurrent::run([definition] { return inspectServerUpdatesFull(definition); }));
    } else {
        *allEntries = inspectServerUpdates(ServerDefinition{});
        repopulate();
        details->setPlainText(tr("Select a managed server to review runtime, companion, plugin, and Marketplace updates."));
    }
    dialog->open();
}

