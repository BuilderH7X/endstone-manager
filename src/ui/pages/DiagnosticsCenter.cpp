#include "ui/pages/DiagnosticsCenter.hpp"
#include "services/Diagnostics.hpp"
#include "ui/animations/DialogTransition.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QTableView>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QString tr(const char *message) { return QCoreApplication::translate("DiagnosticsCenter", message); }
}

void showDiagnosticsCenter(QWidget *parent, std::function<QString()> overview)
{
    const auto *diagnostics = Diagnostics::active();
    if (!diagnostics) return;
    if (auto *existing = parent->findChild<QDialog *>("diagnosticsCenter", Qt::FindDirectChildrenOnly)) {
        existing->activateWindow();
        existing->raise();
        return;
    }
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("diagnosticsCenter");
    dialogs::DialogTransition::attach(dialog, dialogs::Profile::Diagnostics);
    dialog->setWindowTitle(tr("Diagnostics Center"));
    dialog->resize(960, 560);
    auto *layout = new QVBoxLayout(dialog);
    auto *status = new QLabel;
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *metrics = new QLabel;
    metrics->setTextFormat(Qt::PlainText);
    metrics->setWordWrap(true);
    metrics->setVisible(bool(overview));
    layout->addWidget(metrics);
    if (diagnostics->recoveredSession() || Diagnostics::safeMode()) {
        auto *session = new QLabel(Diagnostics::safeMode()
            ? tr("Safe Mode is active. Automatic maintenance and optional effects are suspended.")
            : tr("The previous session ended unexpectedly. Review operations in the Backup and Scheduler pages."));
        session->setWordWrap(true);
        layout->addWidget(session);
    }
    auto *filters = new QHBoxLayout;
    auto *search = new QLineEdit;
    search->setObjectName("diagnosticsSearch");
    search->setPlaceholderText(tr("Search diagnostic events"));
    auto *level = new QComboBox;
    level->setAccessibleName(tr("Severity"));
    level->addItem(tr("All severities"));
    for (int i = 0; i <= static_cast<int>(Diagnostics::Level::Fatal); ++i)
        level->addItem(Diagnostics::name(static_cast<Diagnostics::Level>(i)));
    auto *component = new QComboBox;
    component->setAccessibleName(tr("Component"));
    component->addItem(tr("All components"));
    for (int i = 0; i <= static_cast<int>(Diagnostics::Area::Qt); ++i)
        component->addItem(Diagnostics::name(static_cast<Diagnostics::Area>(i)));
    auto *sections = new QTabBar;
    sections->addTab(tr("Live diagnostics"));
    sections->addTab(tr("Server lifecycle"));
    sections->addTab(tr("Companion"));
    sections->addTab(tr("Performance"));
    sections->addTab(tr("Audio"));
    sections->addTab(tr("Recovery and maintenance"));
    sections->addTab(tr("Setup"));
    sections->addTab(tr("Downloads"));
    sections->addTab(tr("Extensions"));
    const QList<int> areaByTab{0, 1 + int(Diagnostics::Area::Server), 1 + int(Diagnostics::Area::Companion),
        1 + int(Diagnostics::Area::Monitoring), 1 + int(Diagnostics::Area::Audio), 1 + int(Diagnostics::Area::Maintenance),
        1 + int(Diagnostics::Area::Setup), 1 + int(Diagnostics::Area::Downloads), 1 + int(Diagnostics::Area::Extensions)};
    QObject::connect(sections, &QTabBar::currentChanged, component, [component, areaByTab](int index) {
        component->setCurrentIndex(areaByTab.value(index));
    });
    layout->addWidget(sections);
    auto *pause = new QCheckBox(tr("Pause"));
    auto *follow = new QCheckBox(tr("Auto-scroll"));
    follow->setChecked(true);
    filters->addWidget(search, 1);
    filters->addWidget(level);
    filters->addWidget(component);
    filters->addWidget(pause);
    filters->addWidget(follow);
    layout->addLayout(filters);
    auto *table = new QTableView;
    auto *model = new QStandardItemModel(table);
    model->setHorizontalHeaderLabels({tr("Time"), tr("Severity"), tr("Component"), tr("Code"), tr("Event")});
    auto *components = new QSortFilterProxyModel(table);
    components->setSourceModel(model);
    components->setFilterKeyColumn(2);
    auto *severity = new QSortFilterProxyModel(table);
    severity->setSourceModel(components);
    severity->setFilterKeyColumn(1);
    auto *proxy = new QSortFilterProxyModel(table);
    proxy->setSourceModel(severity);
    proxy->setFilterKeyColumn(-1);
    proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    table->setModel(proxy);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 155);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table, 1);
    auto *actions = new QHBoxLayout;
    auto *copy = new QPushButton(tr("Copy selected event"));
    auto *clear = new QPushButton(tr("Clear view"));
    auto *trace = new QPushButton(tr("Enable tracing for 15 minutes"));
    auto *bundle = new QPushButton(tr("Export support bundle"));
    actions->addWidget(copy);
    actions->addWidget(clear);
    actions->addWidget(trace);
    actions->addStretch();
    actions->addWidget(bundle);
    layout->addLayout(actions);
    QObject::connect(trace, &QPushButton::clicked, dialog, [trace] {
        Diagnostics::setDeveloperMode(true, 15);
        Diagnostics::record(Diagnostics::Level::Debug, Diagnostics::Area::Application, "APP-005",
                            "A 15-minute developer tracing session started.");
        trace->setText(tr("Tracing enabled for 15 minutes"));
    });
    QObject::connect(search, &QLineEdit::textChanged, proxy, &QSortFilterProxyModel::setFilterFixedString);
    QObject::connect(level, &QComboBox::currentIndexChanged, severity, [=](int i) {
        severity->setFilterFixedString(i ? level->itemText(i) : QString{});
    });
    QObject::connect(component, &QComboBox::currentIndexChanged, components, [=](int i) {
        components->setFilterFixedString(i ? component->itemText(i) : QString{});
    });
    QObject::connect(copy, &QPushButton::clicked, dialog, [=] {
        if (!table->currentIndex().isValid()) return;
        QStringList items;
        for (int i = 0; i < model->columnCount(); ++i) items.append(table->currentIndex().siblingAtColumn(i).data().toString());
        QApplication::clipboard()->setText(items.join("  "));
    });
    auto *timer = new QTimer(dialog);
    const auto cursor = std::make_shared<quint64>(0);
    QObject::connect(clear, &QPushButton::clicked, dialog, [=] {
        *cursor = diagnostics->snapshot().sequence;
        model->removeRows(0, model->rowCount());
    });
    const auto refresh = [=] {
        if (overview) metrics->setText(overview());
        const auto data = diagnostics->snapshot();
        int warnings = 0, errors = 0;
        for (const auto &entry : data.events) {
            warnings += entry.level == Diagnostics::Level::Warning;
            errors += entry.level >= Diagnostics::Level::Error;
            if (entry.sequence <= *cursor) continue;
            QString message = entry.message;
            if (entry.durationMs >= 0) message += tr(" · %1 ms").arg(entry.durationMs);
            model->appendRow({new QStandardItem(entry.time.toLocalTime().toString("yyyy-MM-dd HH:mm:ss")),
                              new QStandardItem(Diagnostics::name(entry.level)),
                              new QStandardItem(Diagnostics::name(entry.area)), new QStandardItem(entry.code),
                              new QStandardItem(message)});
        }
        *cursor = data.sequence;
        const auto excess = model->rowCount() - 2048;
        if (excess > 0) model->removeRows(0, excess);
        status->setText(tr("%1 warnings  ·  %2 errors  ·  %3 pending  ·  %4 dropped  ·  %5 disk failures")
            .arg(warnings).arg(errors).arg(data.pending).arg(data.dropped).arg(data.diskFailures));
        if (follow->isChecked()) table->scrollToBottom();
    };
    QObject::connect(timer, &QTimer::timeout, dialog, [=] { if (!pause->isChecked()) refresh(); });
    QObject::connect(table, &QTableView::doubleClicked, dialog, [=](const QModelIndex &index) {
        QStringList details;
        for (int i = 0; i < model->columnCount(); ++i) {
            details << proxy->headerData(i, Qt::Horizontal).toString() + "  " + index.siblingAtColumn(i).data().toString();
        }
        QMessageBox box(QMessageBox::Information, tr("Diagnostic event"), details.join('\n'), QMessageBox::Ok, dialog);
        box.setTextFormat(Qt::PlainText);
        box.exec();
    });
    timer->start(600);
    refresh();

    QObject::connect(bundle, &QPushButton::clicked, dialog, [=] {
        QDialog preview(dialog);
        preview.setObjectName("diagnosticsBundle");
        preview.setWindowTitle(tr("Support bundle contents"));
        QVBoxLayout form(&preview);
        QLabel description(tr("Choose which files to include in the local ZIP."));
        QCheckBox system(tr("Application version, Qt version and operating system"));
        QCheckBox events(tr("Recent diagnostic codes, time, severity and duration"));
        system.setChecked(true);
        events.setChecked(true);
        QPushButton save(tr("Choose destination"));
        form.addWidget(&description);
        form.addWidget(&system);
        form.addWidget(&events);
        form.addWidget(&save);
        QObject::connect(&save, &QPushButton::clicked, &preview, &QDialog::accept);
        if (preview.exec() != QDialog::Accepted) return;
        const auto path = QFileDialog::getSaveFileName(dialog, tr("Export support bundle"), "endstone-support.zip",
            tr("ZIP archive (*.zip)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty()) return;
        const auto error = diagnostics->exportBundle(path, system.isChecked(), events.isChecked());
        if (!error.isEmpty()) QMessageBox::warning(dialog, tr("Support bundle"), error);
        else status->setText(tr("Support bundle saved locally."));
    });
    dialog->show();
}
