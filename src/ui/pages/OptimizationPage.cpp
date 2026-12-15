#include "ui/pages/OptimizationPage.hpp"
#include "ui/pages/WorldPreparation.hpp"
#include "monitoring/MonitoringService.hpp"
#include "content/Configuration.hpp"
#include <QJsonDocument>
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QJsonArray>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
QString reportValue(const QJsonValue &value, int decimals = 0)
{
    return value.isDouble() ? QString::number(value.toDouble(), 'f', decimals) : QObject::tr("Unavailable");
}
}

OptimizationPage::OptimizationPage(ServerManager &manager, MonitoringService &monitor)
    : manager_(manager), monitor_(monitor)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 20, 26, 20);
    layout->addWidget(label(tr("Performance Optimization Center"), "heading"));
    live_ = label({}, "caption");
    live_->setWordWrap(true);
    live_->setTextFormat(Qt::PlainText);
    layout->addWidget(live_);
    auto *scopeNote = label(tr("Scope: Endstone Optimizer provides configuration recommendations, add-on source inspection, pack optimization, and experimental Overworld preparation. Config tuning is not a transparent engine accelerator."), "muted");
    scopeNote->setWordWrap(true);
    layout->addWidget(scopeNote);
    auto *actions = new QHBoxLayout;
    refresh_ = new ActionButton(tr("Read saved report"), "refresh");
    export_ = new ActionButton(tr("Export new advisor report"), "files");
    actions->addWidget(refresh_);
    actions->addWidget(export_);
    worldPreparation_ = new ActionButton(tr("World preparation…"), "worlds");
    actions->addWidget(worldPreparation_);
    connect(worldPreparation_, &QPushButton::clicked, this, [this] {
        if (auto *server = manager_.active()) showWorldPreparation(this, *server);
    });
    actions->addStretch();
    layout->addLayout(actions);
    auto *tools = new QHBoxLayout;
    auto *inspect = new ActionButton(tr("Inspect add-on source…"), "search");
    tools->addWidget(inspect);
    connect(inspect, &QPushButton::clicked, this, [this, inspect] {
        const auto path = QFileDialog::getExistingDirectory(this, tr("Select an authorized loose add-on"));
        if (path.isEmpty()) return;
        QString profile;
        const auto includeProfile = QMessageBox::question(this, tr("Add-on Performance Advisor"),
            tr("Include a saved Optimizer profiling report to show evidence for this pack?"),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
        if (includeProfile == QMessageBox::Cancel) return;
        if (includeProfile == QMessageBox::Yes) {
            profile = QFileDialog::getOpenFileName(this, tr("Select a saved Optimizer profiling report"), {}, tr("JSON report (*.json)"));
            if (profile.isEmpty()) return;
        }
        inspect->setEnabled(false);
        inspect->setText(tr("Inspecting add-on…"));
        auto *worker = new QFutureWatcher<OptimizerToolkitReport>(this);
        connect(worker, &QFutureWatcher<OptimizerToolkitReport>::finished, this, [this, inspect, worker] {
            const auto result = worker->result();
            worker->deleteLater();
            inspect->setEnabled(true);
            inspect->setText(tr("Inspect add-on source…"));
            if (!isVisible()) return;
            QDialog report(this);
            report.setWindowTitle(tr("Add-on Performance Advisor"));
            report.resize(760, 480);
            auto *layout = new QVBoxLayout(&report);
            auto *text = new QPlainTextEdit;
            text->setReadOnly(true);
            if (result.error.isEmpty()) {
                auto *intro = label(tr("Review static source findings and verification steps. In-game measurements require a separate profile."), "caption");
                intro->setWordWrap(true);
                layout->addWidget(intro);
                QStringList findings;
                const auto source = result.data.value("source_findings").toArray();
                findings << tr("Pack %1 · %2 static findings · %3 entity definition files")
                    .arg(result.data.value("pack_id").toString().left(64)).arg(source.size())
                    .arg(result.data.value("entity_definition_files").toInt());
                for (const auto &key : {"compatibility_notes", "limitations"}) {
                    for (const auto &note : result.data.value(QLatin1String(key)).toArray())
                        findings << note.toString().left(400);
                }
                for (const auto &entry : source) {
                    const auto item = entry.toObject();
                    findings << QString{} << tr("%1, line %2 · %3 observed sites")
                        .arg(item.value("file").toString().left(300)).arg(item.value("line").toInt())
                        .arg(item.value("sites_in_file").toInt()) << item.value("excerpt").toString().left(180)
                        << item.value("suggestion").toString().left(400) << item.value("tradeoff").toString().left(400)
                        << item.value("verification").toString().left(400);
                }
                const auto profile = result.data.value("profile_evidence");
                if (profile.isArray()) {
                    findings << QString{} << tr("Matched profiling evidence");
                    if (profile.toArray().isEmpty()) findings << tr("No profiling rows matched this pack UUID.");
                    for (const auto &entry : profile.toArray()) {
                        const auto item = entry.toObject();
                        findings << tr("%1 confidence · %2 samples · sampled delta %3 µs")
                            .arg(item.value("confidence").toString().left(40), reportValue(item.value("samples")),
                                 reportValue(item.value("sampled_delta_us"), 2));
                    }
                }
                text->setPlainText(findings.join('\n'));
            } else {
                text->setPlainText(result.error);
            }
            layout->addWidget(text);
            auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
            connect(buttons, &QDialogButtonBox::rejected, &report, &QDialog::reject);
            layout->addWidget(buttons);
            report.exec();
        });
        worker->setFuture(QtConcurrent::run([path, profile] { return inspectOptimizerPack(path, profile); }));
    });
#ifdef Q_OS_WIN
    auto *bake = new ActionButton(tr("Optimize loose packs…"), "files");
    tools->addWidget(bake);
    connect(bake, &QPushButton::clicked, this, [this, bake] { bakePacks(bake); });
#endif
    auto *compare = new ActionButton(tr("Compare advisor reports…"), "performance");
    tools->addWidget(compare);
    connect(compare, &QPushButton::clicked, this, [this, compare] { compareReports(compare); });
    tools->addStretch();
    layout->addLayout(tools);
    report_ = new QPlainTextEdit;
    report_->setObjectName("optimizationAdvisorReport");
    report_->setReadOnly(true);
    layout->addWidget(report_, 1);
    auto *review = new QHBoxLayout;
    apply_ = new ActionButton(tr("Apply reviewed tuning…"), "configuration");
    profile_ = new QComboBox;
    profile_->setAccessibleName(tr("Optimizer profile"));
    profile_->addItem(tr("Safe"), "safe");
    profile_->addItem(tr("Balanced"), "balanced");
    profile_->addItem(tr("Extreme"), "extreme");
    profileApply_ = new ActionButton(tr("Save profile…"), "configuration");
    review->addWidget(apply_);
    review->addStretch();
    review->addWidget(profile_);
    review->addWidget(profileApply_);
    layout->addLayout(review);
    status_ = label({}, "caption");
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    layout->addWidget(status_);
    connect(refresh_, &QPushButton::clicked, this, &OptimizationPage::refresh);
    connect(export_, &QPushButton::clicked, this, &OptimizationPage::exportAdvisor);
    connect(apply_, &QPushButton::clicked, this, [this] { applyPlan(false); });
    connect(profileApply_, &QPushButton::clicked, this, [this] { applyPlan(true); });
    connect(&manager_, &ServerManager::activeChanged, this, [this] {
        exportTimer_.stop();
        advisor_ = {};
        binaryPresent_ = false;
        report_->clear();
        status_->clear();
        if (isVisible()) refresh();
    });
    connect(&manager_, &ServerManager::activityChanged, this, [this] { if (isVisible()) render(); });
    connect(&monitor_, &MonitoringService::sampled, this, [this] {
        if (isVisible()) {
            const auto *server = manager_.active();
            const auto *data = server ? monitor_.data(server->definition().id) : nullptr;
            const auto *sample = data && server->running() && !data->stopped ? data->latest() : nullptr;
            live_->setText(server ? tr("%1 · live process CPU %2 · working set %3")
                .arg(server->definition().name, sample ? formatPercent(sample->cpu) : tr("Unavailable"),
                     sample ? formatBytes(sample->process.workingSet) : tr("Unavailable")) : tr("Select a managed server."));
        }
    });
    exportTimer_.setInterval(400);
    connect(&exportTimer_, &QTimer::timeout, this, &OptimizationPage::checkExport);
    render();
}

void OptimizationPage::compareReports(ActionButton *button)
{
    const auto format = tr("Advisor JSON report (*.json)");
    const auto baseline = QFileDialog::getOpenFileName(this, tr("Select the baseline advisor report"), {}, format);
    if (baseline.isEmpty()) return;
    const auto current = QFileDialog::getOpenFileName(this, tr("Select the current advisor report"), {}, format);
    if (current.isEmpty()) return;
    button->setEnabled(false);
    button->setText(tr("Comparing reports…"));
    auto *worker = new QFutureWatcher<OptimizerToolkitReport>(this);
    connect(worker, &QFutureWatcher<OptimizerToolkitReport>::finished, this, [this, worker, button] {
        const auto result = worker->result();
        worker->deleteLater();
        button->setText(tr("Compare advisor reports…"));
        button->setEnabled(true);
        if (!isVisible()) return;
        QStringList lines;
        if (!result.error.isEmpty()) {
            lines << result.error;
        } else if (!result.data.value("metadata_match").toBool()) {
            lines << tr("The Toolkit found different report conditions or insufficient observations.");
            for (const auto &entry : result.data.value("differences").toArray())
                lines << entry.toString().left(80).replace('_', ' ');
        } else {
            const auto metrics = result.data.value("metrics").toObject();
            const QMap<QString, QString> names{{"sampled_mspt_mean", tr("Sampled MSPT")},
                {"working_set_bytes", tr("Working set (bytes)")}, {"private_commit_bytes", tr("Private commit (bytes)")},
                {"optimizer_callback_mean_us", tr("Mean Optimizer callback (µs)")}};
            lines << tr("Compare equivalent workloads, worlds and pack versions before drawing a conclusion.");
            for (auto it = names.constBegin(); it != names.constEnd(); ++it) {
                const auto row = metrics.value(it.key()).toObject();
                lines << tr("%1 · baseline %2 · current %3 · change %4")
                    .arg(it.value(), reportValue(row.value("baseline"), 2), reportValue(row.value("current"), 2),
                         reportValue(row.value("delta"), 2));
                if (row.value("review").toBool()) lines << tr("Review this change against an equivalent workload.");
            }
        }
        QMessageBox dialog(result.error.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
            tr("Advisor report comparison"), lines.join('\n'), QMessageBox::Ok, this);
        dialog.setTextFormat(Qt::PlainText);
        dialog.exec();
    });
    worker->setFuture(QtConcurrent::run([baseline, current] { return compareOptimizerReports(baseline, current); }));
}

#ifdef Q_OS_WIN
void OptimizationPage::bakePacks(ActionButton *button)
{
    const auto *server = manager_.active();
    const auto directory = server ? server->definition().directory : QString{};
    const auto input = QFileDialog::getExistingDirectory(this, tr("Select a directory containing only loose pack folders"));
    if (input.isEmpty()) return;
    const auto bedrock = QFileDialog::getOpenFileName(this, tr("Select verified Windows Bedrock 1.26.70.3"), directory,
        tr("Bedrock Dedicated Server (bedrock_server.exe)"));
    if (bedrock.isEmpty()) return;
    const auto output = QFileDialog::getSaveFileName(this, tr("Name a new output workspace"), {}, {},
        nullptr, QFileDialog::DontConfirmOverwrite);
    if (output.isEmpty()) return;
    QMessageBox review(QMessageBox::Question, tr("Review pack optimization"),
        tr("Build BRARCHIVE copies from %1 in %2?\n\nThe Toolkit verifies the selected Bedrock executable and the original pack hashes. Clients need Bedrock 1.26.40 or newer. Validate the output on an isolated server before installing it.")
            .arg(QDir::toNativeSeparators(input), QDir::toNativeSeparators(output)),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    review.setTextFormat(Qt::PlainText);
    review.setDefaultButton(QMessageBox::Cancel);
    if (review.exec() != QMessageBox::Yes) return;
    button->setEnabled(false);
    button->setText(tr("Optimizing packs…"));
    auto *worker = new QFutureWatcher<OptimizerToolkitReport>(this);
    connect(worker, &QFutureWatcher<OptimizerToolkitReport>::finished, this, [this, worker, button, output] {
        const auto result = worker->result();
        worker->deleteLater();
        button->setEnabled(true);
        button->setText(tr("Optimize loose packs…"));
        if (!isVisible()) return;
        auto message = result.error;
        if (message.isEmpty()) {
            const auto original = result.data.value("original_files").toObject();
            const auto baked = result.data.value("optimized_files").toObject();
            const auto bytes = [](const QJsonObject &files) {
                quint64 total = 0;
                for (const auto &file : files) total += qMax<qint64>(0, file.toObject().value("bytes").toInteger());
                return total;
            };
            message = tr("Original: %1 files · %2\nOutput: %3 files · %4\n\nVerified output: %5\nHash inventory: %6\n\nReview and validate these copies before installing.")
                .arg(original.size()).arg(formatBytes(bytes(original))).arg(baked.size()).arg(formatBytes(bytes(baked)))
                .arg(QDir::toNativeSeparators(QDir(output).filePath("output")),
                     QDir::toNativeSeparators(QDir(output).filePath("result.json")));
        }
        QMessageBox summary(result.error.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
            tr("Pack optimization"), message, QMessageBox::Ok, this);
        summary.setTextFormat(Qt::PlainText);
        summary.exec();
    });
    worker->setFuture(QtConcurrent::run([bedrock, input, output] { return bakeOptimizerPacks(bedrock, input, output); }));
}
#endif

void OptimizationPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void OptimizationPage::refresh()
{
    if (refreshing_) return;
    const auto *active = manager_.active();
    if (!active) { advisor_ = {}; render(); return; }
    const auto server = active->definition();
    refreshing_ = true;
    render();
    struct Result { OptimizerAdvisorExport report; bool installed; QString profile; QStringList leviInventory; };
    auto *worker = new QFutureWatcher<Result>(this);
    connect(worker, &QFutureWatcher<Result>::finished, this, [this, worker, server] {
        const auto result = worker->result();
        worker->deleteLater();
        refreshing_ = false;
        const auto *now = manager_.active();
        if (now && now->definition().id != server.id) { refresh(); return; }
        if (now) {
            advisor_ = result.report;
            binaryPresent_ = result.installed;
            if (const int index = profile_->findData(result.profile); index >= 0) profile_->setCurrentIndex(index);
        }
        if (!exportTimer_.isActive())
            status_->setText(advisor_.file.isEmpty() ? tr("No verified local advisor export is available.")
                                                    : tr("Saved report from %1").arg(advisor_.modified.toLocalTime().toString("yyyy-MM-dd HH:mm:ss")));
        QStringList details;
        if (!advisor_.data.isEmpty()) {
            const auto advisor = advisor_.data.value("advisor").toObject();
            const auto evidence = advisor.value("evidence").toObject();
            const auto optimization = advisor_.data.value("optimization").toObject();
            const auto parallel = optimization.value("parallel").toObject();
            const auto topology = evidence.value("topology").toObject();
            details << tr("Optimizer %1 · profile %2 · %3").arg(advisor_.data.value("plugin").toString().left(32),
                advisor_.data.value("profile").toString().left(32), advisor.value("state").toString().left(48));
            details << tr("Sampled TPS %1 · sampled MSPT %2").arg(reportValue(evidence.value("sampled_tps_mean"), 2),
                reportValue(evidence.value("sampled_mspt_mean"), 3));
            details << tr("Observed bottleneck: %1").arg(advisor.value("bottleneck").toString(tr("Unavailable")).left(64));
            details << tr("\nCPU topology and worker evidence");
            details << tr("Process CPU (% of one logical core) %1 · main-thread CPU %2")
                .arg(reportValue(evidence.value("process_cpu_percent_one_core"), 2), reportValue(evidence.value("main_thread_cpu"), 2));
            details << tr("OS physical cores %1 · logical processors %2 · processor groups %3 · NUMA nodes %4")
                .arg(reportValue(topology.value("os_physical")), reportValue(topology.value("os_online_logical")),
                     reportValue(topology.value("processor_groups")), reportValue(topology.value("numa_nodes")));
            details << tr("Startup affinity · physical cores %1 · logical processors %2 · efficiency classes %3")
                .arg(reportValue(topology.value("startup_affinity_physical")), reportValue(topology.value("startup_affinity_logical")),
                     reportValue(topology.value("efficiency_classes")));
            details << tr("Stock BDS worker activity %1 · engine worker budget %2")
                .arg(reportValue(evidence.value("worker_activity"), 2), reportValue(parallel.value("engine_worker_budget")));
            details << tr("Reported working-set bytes %1 · private commit bytes %2")
                .arg(reportValue(evidence.value("working_set_bytes")), reportValue(evidence.value("private_commit_bytes")));
            details << tr("Active engine modules %1 · Optimizer-created workers %2")
                .arg(reportValue(optimization.value("active_engine_modules")), reportValue(parallel.value("optimizer_workers")));
            const auto nativeHooks = optimization.value("native_hook_conflicts").toObject();
            details << tr("Native hook targets owned by Optimizer: %1").arg(reportValue(nativeHooks.value("owned_targets")));
            if (nativeHooks.value("third_party_detection").isNull() || !nativeHooks.contains("third_party_detection"))
                details << tr("Third-party hook overlap has no verified result.");
            const auto findings = advisor.value("findings").toArray();
            for (qsizetype i = 0; i < qMin<qsizetype>(8, findings.size()); ++i) {
                const auto item = findings.at(i).toObject();
                details << tr("%1 · %2").arg(item.value("recommendation").toString().left(320),
                                             item.value("confidence").toString().left(80));
            }
            const auto changes = advisor_.data.value("tuning").toObject().value("recommendations").toArray();
            for (qsizetype i = 0; i < qMin<qsizetype>(changes.size(), 3); ++i) {
                const auto item = changes.at(i).toObject();
                details << tr("\n%1 · %2 → %3").arg(item.value("property").toString().left(60),
                    reportValue(item.value("original")), reportValue(item.value("proposed")))
                    << item.value("reason").toString().left(280) << item.value("tradeoff").toString().left(280);
            }
        } else if (now && !result.leviInventory.isEmpty()) {
            details << result.leviInventory;
        } else {
            details << tr("Export an advisor report from a running compatible server with Endstone Optimizer installed.");
        }
        report_->setPlainText(details.join('\n'));
        render();
    });
    worker->setFuture(QtConcurrent::run([server] {
        const bool installed = optimizerBinaryPresent(server);
        const auto config = installed ? content::readConfig(server.directory, "plugins/optimizer/config.json") : content::ConfigFile{};
        const auto root = QJsonDocument::fromJson(config.original).object();
        return Result{latestOptimizerAdvisor(server), installed, root.value("general").toObject().value("profile").toString(),
            leviOptimizerInventory(server)};
    }));
}

void OptimizationPage::render()
{
    const auto *server = manager_.active();
    const bool supported = server && optimizerRuntimeSupported(server->definition());
    const bool offline = supported && binaryPresent_ && !server->busy() && !applying_ && !refreshing_;
    refresh_->setEnabled(server && !refreshing_ && !applying_ && !exportTimer_.isActive());
    export_->setEnabled(supported && binaryPresent_ && server->state() == ServerProcess::State::Online
        && !exportTimer_.isActive() && !refreshing_);
    worldPreparation_->setEnabled(supported && binaryPresent_ && !refreshing_ && !applying_
        && (!server->busy() || server->state() == ServerProcess::State::Online));
    worldPreparation_->setText(server && server->state() == ServerProcess::State::Online
        ? tr("World preparation controls…") : tr("World preparation plan…"));
    profile_->setEnabled(offline);
    profileApply_->setEnabled(offline);
    apply_->setEnabled(offline && advisor_.data.value("plugin").toString() == "1.0.0"
        && !advisor_.data.value("tuning").toObject().value("recommendations").toArray().isEmpty());
}

void OptimizationPage::exportAdvisor()
{
    auto *server = manager_.active();
    if (!server || !export_->isEnabled()) return;
    exportSequence_ = server->sequence();
    if (!server->submitCommand("eo advisor export")) {
        status_->setText(tr("The server console could not send the export command."));
        return;
    }
    exportServer_ = server;
    exportSession_ = server->session();
    exportWait_.start();
    exportTimer_.start();
    status_->setText(tr("Waiting for the server to finish the new export…"));
    render();
}

void OptimizationPage::checkExport()
{
    const auto *server = exportServer_.data();
    if (!server || server != manager_.active() || server->session() != exportSession_ || !server->running()) {
        exportTimer_.stop();
        status_->setText(tr("The server session changed before the report was ready."));
        render();
        return;
    }
    for (auto item = server->logs().rbegin(); item != server->logs().rend() && (*item)->sequence > exportSequence_; ++item) {
        const auto &log = **item;
        if (log.source != "OUT" || log.session != exportSession_ || log.category == LogCategory::Chat
            || !log.message.contains("[BENCHMARK-003] Report ready: advisor-")) continue;
        exportTimer_.stop();
        refresh();
        return;
    }
    if (exportWait_.elapsed() > 15000) {
        exportTimer_.stop();
        status_->setText(tr("The server did not confirm a new advisor report. Check its console."));
        render();
    }
}

void OptimizationPage::applyPlan(bool profile)
{
    const auto *active = manager_.active();
    if (!active || active->busy() || applying_ || refreshing_ || (profile ? !profileApply_->isEnabled() : !apply_->isEnabled())) return;
    const auto server = active->definition();
    const auto selected = profile_->currentData().toString();
    QMessageBox dialog(QMessageBox::Question, profile ? tr("Change Optimizer profile") : tr("Apply reviewed tuning"),
        profile ? tr("Save the %1 profile for %2? The server will use it on the next start.").arg(profile_->currentText(), server.name)
                : tr("Apply the settings listed in the saved advisor report to %1? The existing configuration is backed up first.").arg(server.name),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    dialog.setTextFormat(Qt::PlainText);
    dialog.setDefaultButton(QMessageBox::Cancel);
    if (dialog.exec() != QMessageBox::Yes) return;
    const auto *current = manager_.active();
    if (!current || current->definition().id != server.id || current->busy()) {
        status_->setText(tr("The selected server changed or started while you reviewed the settings."));
        return;
    }
    applying_ = true;
    render();
    auto *worker = new QFutureWatcher<QString>(this);
    connect(worker, &QFutureWatcher<QString>::finished, this, [this, worker] {
        const auto error = worker->result();
        worker->deleteLater();
        applying_ = false;
        status_->setText(error.isEmpty() ? tr("Configuration saved with rollback history. Changes apply on the next start.") : error);
        render();
    });
    worker->setFuture(QtConcurrent::run([server, advisor = advisor_, profile, selected] {
        return profile ? setOptimizerProfile(server, selected) : applyOptimizerTuning(server, advisor);
    }));
}
