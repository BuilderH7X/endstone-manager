#include "ui/pages/MonitoringSettings.hpp"
#include "monitoring/MonitoringService.hpp"
#include "server/ServerManager.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

bool editMonitoringSettings(MonitoringService &monitor, ServerManager &manager, const QString &serverId,
                            QWidget *parent)
{
    QDialog dialog(parent);
    const auto tr = [](const char *value) { return QCoreApplication::translate("MonitoringSettings", value); };
    auto *server = manager.find(serverId);
    if (!serverId.isEmpty() && !server)
        return false;
    dialog.setWindowTitle(server ? tr("Resource alerts — %1").arg(server->definition().name)
                                 : tr("Resource monitoring"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto prefs = monitor.preferences();
    QList<std::function<void()>> saveGeneral;
    const auto check = [](QFormLayout *form, const QString &name, bool value) {
        auto *input = new QCheckBox;
        input->setChecked(value);
        form->addRow(name, input);
        return input;
    };
    const auto number = [](QFormLayout *form, const QString &name, int value, int min, int max,
                           const QString &suffix, const QString &disabled = QString()) {
        auto *input = new QSpinBox;
        input->setRange(min, max);
        input->setSuffix(suffix);
        input->setSpecialValueText(disabled);
        input->setValue(value);
        form->addRow(name, input);
        return input;
    };
    if (!server) {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        const auto option = [&](const QString &name, bool &value) {
            auto *input = check(form, name, value);
            saveGeneral.append([input, &value] { value = input->isChecked(); });
        };
        const auto choices = [&](const QString &name, int value, const QList<QPair<QString, int>> &items) {
            auto *input = new QComboBox;
            for (const auto &[title, key] : items)
                input->addItem(title, key);
            input->setCurrentIndex(input->findData(value));
            form->addRow(name, input);
            return input;
        };
        option(tr("Enable monitoring"), prefs.enabled);
        QList<QPair<QString, int>> cadence;
        for (const auto milliseconds : telemetry::intervalsMs)
            cadence.append({tr("%1 ms").arg(milliseconds), milliseconds});
        auto *interval = choices(tr("Resource sample interval"), prefs.interval, cadence);
        interval->setToolTip(tr("Controls CPU, memory and process measurements. Sampling slows while the window is minimized."));
        auto *range = choices(tr("Default graph range"), prefs.range, {
            {tr("60 seconds"), 60}, {tr("5 minutes"), 300}, {tr("15 minutes"), 900}, {tr("1 hour"), 3600}});
        auto *retention = number(form, tr("History retention"), prefs.retentionMinutes, 1, 60, tr(" min"));
        auto *cpu = choices(tr("CPU display"), prefs.coreCpu, {{tr("Share of host capacity"), 0}, {tr("Per logical core"), 1}});
        auto *memory = choices(tr("Memory display"), prefs.privateMemory, {{tr("Working set"), 0}, {tr("Private commit"), 1}});
        option(tr("Scan server storage"), prefs.disk);
        auto *disk = number(form, tr("Storage refresh interval"), prefs.diskSeconds, 15, 3600, tr(" s"));
        option(tr("Show host resources"), prefs.showHost);
        option(tr("Enable manager diagnostics"), prefs.diagnostics);
        option(tr("Enable detailed animation diagnostics"), prefs.animationDiagnostics);
        saveGeneral.append([&prefs, interval, range, retention, cpu, memory, disk] {
            prefs.interval = interval->currentData().toInt();
            prefs.range = range->currentData().toInt();
            prefs.retentionMinutes = retention->value();
            prefs.coreCpu = cpu->currentData().toBool();
            prefs.privateMemory = memory->currentData().toBool();
            prefs.diskSeconds = disk->value();
        });
        tabs->addTab(page, tr("Monitoring"));
    }

    const auto override = server ? MonitoringPreferences::overrideFor(serverId) : std::nullopt;
    const auto limits = override.value_or(prefs.limits);
    auto *alerts = new QWidget;
    auto *alertsLayout = new QVBoxLayout(alerts);
    auto *overrideBox = new QCheckBox(tr("Override default alert thresholds"));
    overrideBox->setChecked(override.has_value());
    if (server)
        alertsLayout->addWidget(overrideBox);
    else
        overrideBox->hide();
    auto *fields = new QWidget;
    auto *form = new QFormLayout(fields);
    auto *enabled = check(form, tr("Enable resource alerts"), limits.enabled);
    auto *cpuLimit = number(form, tr("CPU share of host capacity"), limits.cpu, 1, 100, "%");
    auto *memoryLimit = number(form, tr("Working set"), limits.memoryMiB, 0, 1048576, " MiB", tr("Off"));
    auto *free = number(form, tr("Free volume space"), limits.freeGiB, 0, 1048576, " GiB", tr("Off"));
    auto *size = number(form, tr("Server directory size"), limits.directoryGiB, 0, 1048576, " GiB", tr("Off"));
    auto *ram = number(form, tr("Available host memory"), limits.hostFreeMiB, 0, 1048576, " MiB", tr("Off"));
    auto *duration = number(form, tr("Sustained pressure"), limits.seconds, 1, 3600, " s");
    auto *cooldown = number(form, tr("Notification cooldown"), limits.cooldown, 0, 86400, " s");
    alertsLayout->addWidget(fields);
    alertsLayout->addStretch();
    if (server) {
        fields->setEnabled(overrideBox->isChecked());
        QObject::connect(overrideBox, &QCheckBox::toggled, fields, &QWidget::setEnabled);
    }
    tabs->addTab(alerts, tr("Resource alerts"));

    if (!server) {
        auto *readings = new QLabel;
        readings->setTextInteractionFlags(Qt::TextSelectableByMouse);
        readings->setWordWrap(true);
        readings->setAlignment(Qt::AlignTop);
        const auto refresh = [&, readings] {
            if (!monitor.preferences().diagnostics) {
                readings->setText(tr("Enable manager diagnostics and apply settings to collect measurements."));
                return;
            }
            const auto data = monitor.diagnostics();
            quint64 capture = 0, diskDrops = 0;
            for (const auto *process : manager.servers()) {
                capture += process->captureDrops();
                diskDrops += process->diskStatus().dropped;
            }
            readings->setText(tr("Manager CPU %1\nWorking set %2\nPrivate commit %3\n"
                "Worker %4 ms · sample delivery %5 ms · skipped %6\n"
                "Monitored servers %7 · history sample storage ≈ %8\n"
                "Longest GUI timer interval %9 ms (%10 ms cadence)\nConsole capture drops %11 · logging drops %12")
                .arg(formatPercent(data.cpu), formatBytes(data.manager.workingSet), formatBytes(data.manager.privateCommit))
                .arg(data.workerMs, 0, 'f', 2).arg(data.deliveryMs).arg(data.skipped).arg(data.servers)
                .arg(formatBytes(quint64(data.historyBytes))).arg(data.longestGuiIntervalMs)
                .arg(monitor.preferences().animationDiagnostics ? 16 : 100).arg(capture).arg(diskDrops));
        };
        QObject::connect(&monitor, &MonitoringService::sampled, readings, refresh);
        refresh();
        auto *page = new QWidget;
        auto *column = new QVBoxLayout(page);
        column->addWidget(readings);
        column->addStretch();
        tabs->addTab(page, tr("Diagnostics"));
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.setMinimumWidth(520);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    const ResourceLimits updated{enabled->isChecked(), cpuLimit->value(), memoryLimit->value(), free->value(),
        size->value(), ram->value(), duration->value(), cooldown->value()};
    if (!serverId.isEmpty())
        MonitoringPreferences::saveOverride(serverId, overrideBox->isChecked() ? std::optional(updated) : std::nullopt);
    else {
        for (const auto &save : saveGeneral)
            save();
        prefs.limits = updated;
        prefs.save();
    }
    monitor.reload();
    return true;
}
