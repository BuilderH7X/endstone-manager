#include "ui/pages/WorldPreparation.hpp"
#include "content/Configuration.hpp"
#include "content/PackageArchive.hpp"
#include "server/ServerProcess.hpp"
#include "services/OptimizerIntegration.hpp"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimer>

namespace {
const QString planPath = QStringLiteral("plugins/optimizer/pregeneration.json");

QString tr(const char *text)
{
    return QCoreApplication::translate("WorldPreparation", text);
}

void showOfflinePlan(QWidget *parent, ServerProcess &server)
{
    const QPointer<ServerProcess> target(&server);
    const auto definition = server.definition();
    const auto world = readServerProperties(definition.directory).value("level-name");
    const auto original = content::readConfig(definition.directory, planPath, true);
    const auto metadata = "worlds/" + world + "/level.dat";
    if (!content::safeRelativePath(world) || world.contains('/') || world.contains('\\')
        || !content::pathWithoutLinks(definition.directory, metadata)
        || !QFileInfo(QDir(definition.directory).filePath(metadata)).isFile() || !original.error.isEmpty()) {
        QMessageBox::warning(parent, tr("World preparation"), tr("Verify the active world and its local configuration before preparing a plan."));
        return;
    }
    const auto saved = QJsonDocument::fromJson(original.original).object();
    const auto prior = saved.value("world").toString() == world ? saved : QJsonObject{};
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Experimental world preparation plan"));
    auto *form = new QFormLayout(&dialog);
    auto *worldLabel = new QLabel(world);
    worldLabel->setTextFormat(Qt::PlainText);
    form->addRow(tr("Active world"), worldLabel);
    auto *dimCombo = new QComboBox;
    dimCombo->addItem(tr("Overworld (Supported)"), "overworld");
    dimCombo->addItem(tr("Nether (Unavailable — pending reopen verification)"), "nether");
    dimCombo->addItem(tr("The End (Unavailable — pending reopen verification)"), "the_end");
    if (auto *model = qobject_cast<QStandardItemModel *>(dimCombo->model())) {
        if (auto *nether = model->item(1)) nether->setEnabled(false);
        if (auto *end = model->item(2)) end->setEnabled(false);
    }
    form->addRow(tr("Dimension"), dimCombo);
    auto *durableNote = new QLabel(tr("Durable terrain pregeneration requires world shutdown + reopen verification; temporary loaded chunks alone are insufficient."));
    durableNote->setWordWrap(true);
    form->addRow(durableNote);
    auto *seed = new QLineEdit;
    seed->setMaxLength(20);
    if (prior.value("seed").isDouble()) seed->setText(QString::number(prior.value("seed").toInteger()));
    form->addRow(tr("Exact world seed"), seed);
    struct Field {
        const char *key;
        QString label;
        int minimum, maximum, initial;
        QSpinBox *control = nullptr;
    };
    Field fields[]{
        {"chunk_x", tr("Starting chunk X"), -1000000, 1000000, 0},
        {"chunk_z", tr("Starting chunk Z"), -1000000, 1000000, 0},
        {"width", tr("Width in chunks"), 1, 16, 2},
        {"depth", tr("Depth in chunks"), 1, 16, 2},
        {"disk_budget_mib", tr("Maximum observed free-space loss (MiB)"), 16, 2048, 64},
        {"cpu_percent_one_core", tr("CPU limit (% of one logical core)"), 25, 6400, 100},
        {"mspt_limit", tr("Maximum sampled MSPT"), 10, 48, 40}
    };
    for (auto &field : fields) {
        field.control = new QSpinBox;
        field.control->setRange(field.minimum, field.maximum);
        field.control->setValue(prior.value(QLatin1String(field.key)).toInt(field.initial));
        form->addRow(field.label, field.control);
    }
    auto *status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    form->addRow(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        bool exact = false;
        const auto seedNumber = seed->text().trimmed().toLongLong(&exact);
        if (!exact) {
            status->setText(tr("Enter the exact signed 64-bit seed for this world."));
            return;
        }
        if (!target || target->busy() || readServerProperties(definition.directory).value("level-name") != world) {
            status->setText(tr("The active world or server state changed. Open a fresh plan."));
            return;
        }
        QJsonObject plan{{"world", world}, {"seed", seedNumber}, {"dimension", "overworld"}};
        for (const auto &field : fields) plan.insert(QLatin1String(field.key), field.control->value());
        const auto result = content::commitConfig(definition, planPath, original, QJsonDocument(plan).toJson());
        if (!result.isEmpty()) status->setText(result);
        else dialog.accept();
    });
    dialog.exec();
}

void showRuntime(QWidget *parent, ServerProcess &server)
{
    const QPointer<ServerProcess> target(&server);
    const auto session = server.session();
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Experimental world preparation"));
    dialog.setObjectName("worldPreparationRuntime");
    auto *form = new QFormLayout(&dialog);
    auto *intro = new QLabel(tr("Optimizer observes loaded Overworld targets. Use an empty server during a maintenance window with a verified backup. Progress does not establish durable terrain generation."));
    intro->setWordWrap(true);
    form->addRow(intro);
    auto *status = new QLabel(tr("Read status to check the running operation."));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setObjectName("worldPreparationStatus");
    form->addRow(status);
    auto *actions = new QHBoxLayout;
    form->addRow(actions);
    QTimer timeout;
    timeout.setSingleShot(true);
    quint64 sequence = server.sequence();
    bool waiting = false;
    const auto available = [&] {
        return target && target->session() == session && target->state() == ServerProcess::State::Online;
    };
    const auto finish = [&](const QString &text) {
        timeout.stop();
        waiting = false;
        status->setText(text);
    };
    QObject::connect(&timeout, &QTimer::timeout, &dialog, [&] {
        finish(tr("The server didn’t confirm this command. Check its console."));
    });
    QObject::connect(&server, &ServerProcess::logsChanged, &dialog, [&] {
        if (!waiting || !available()) return;
        for (auto item = server.logs().rbegin(); item != server.logs().rend() && (*item)->sequence > sequence; ++item) {
            const auto &entry = **item;
            if (entry.session != session || entry.source != "OUT" || entry.category == LogCategory::Chat) continue;
            auto text = ServerProcess::bedrockMessage(terminalText(entry.raw, false, false).text);
            if (text.startsWith("[Server] ")) text.remove(0, 9);
            if (text.startsWith("Pregeneration operation rejected:") || text.startsWith("Pregeneration requires ")
                || text.startsWith("World preparation operation rejected:") || text.startsWith("World preparation requires ")) {
                finish(text.left(380));
                return;
            }
            if (!text.startsWith('{') || text.size() > 4096) continue;
            const auto data = QJsonDocument::fromJson(text.toUtf8()).object();
            const int sv = data.value("schema_version").toInt();
            const bool v2 = (sv == 2 && data.value("subsystem").toString() == "chunkize_world_preparation");
            const bool v1 = (sv == 1 && data.value("experimental").toBool() && data.value("dimension") == "overworld");
            if ((!v1 && !v2) || !data.value("state").isString()
                || !data.value("loaded_targets_observed").isDouble() || !data.value("targets").isDouble()) continue;
            const QString pauseReason = v2 ? data.value("pause_reason").toString("none") : QStringLiteral("n/a");
            const QString stage = v2 ? data.value("persistence_stage").toString("planned") : QStringLiteral("loaded_observed");
            finish(tr("%1 · %2 / %3 loaded targets observed · pause: %4 · stage: %5 · Gate B: open")
                .arg(data.value("state").toString().replace('_', ' ').left(70))
                .arg(data.value("loaded_targets_observed").toInt()).arg(data.value("targets").toInt())
                .arg(pauseReason, stage));
            return;
        }
    });
    const QList<QPair<QString, QString>> commands{{tr("Read status"), "status"}, {tr("Start…"), "start"},
        {tr("Pause"), "pause"}, {tr("Resume"), "resume"}, {tr("Cancel operation"), "cancel"}};
    for (const auto &[label, action] : commands) {
        auto *button = new QPushButton(label);
        button->setObjectName("worldPreparation_" + action);
        actions->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, action] {
            if (!available() || waiting) return;
            if (action == "start" || action == "resume") {
                const auto approved = QMessageBox::question(&dialog, tr("Confirm world preparation"),
                    tr("Proceed on the active world? Restore your verified offline backup to undo generated terrain."),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                if (approved != QMessageBox::Yes || !available()) return;
            }
            sequence = target->sequence();
            const auto command = "eo pregenerate " + action + (action == "start" ? " confirm" : "");
            if (!target->submitCommand(command)) {
                finish(tr("The server did not accept the console request."));
                return;
            }
            waiting = true;
            status->setText(tr("Waiting for Optimizer to report the result…"));
            timeout.start(3500);
        });
    }
    QObject::connect(&server, &ServerProcess::stateChanged, &dialog, [&] {
        if (!available()) {
            for (int i = 0; i < actions->count(); ++i) actions->itemAt(i)->widget()->setEnabled(false);
            finish(tr("The server session ended. Reopen this window after starting the server."));
        }
    });
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *credit = new QLabel(tr("Chunkize was originally created by ozz (ozorical) — MIT License. Special thanks to ozz for providing Chunkize free for everyone! Gate B remains OPEN (durable_generation_verified: null)."));
    credit->setWordWrap(true);
    form->addRow(credit);
    form->addRow(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}
}

void showWorldPreparation(QWidget *parent, ServerProcess &server)
{
    if (!optimizerRuntimeSupported(server.definition()) || !optimizerBinaryPresent(server.definition())) return;
    if (server.state() == ServerProcess::State::Online) showRuntime(parent, server);
    else if (!server.busy()) showOfflinePlan(parent, server);
}

