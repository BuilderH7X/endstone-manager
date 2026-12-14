#include "ui/pages/ServerWizard.hpp"
#include <QStandardItemModel>
#include "ui/pages/CompanionSettings.hpp"
#include "services/OptimizerIntegration.hpp"
#include "services/LeviLaminaPlan.hpp"
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QLockFile>
#include <QProgressBar>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace {
QLineEdit *pathField(QFormLayout *form, const QString &title, const QString &value, bool directory, bool editable = true)
{
    auto *edit = new QLineEdit(value);
    edit->setReadOnly(!editable);
    auto *browse = new QPushButton(QObject::tr("Browse"));
    browse->setEnabled(editable);
    auto *row = new QHBoxLayout;
    row->addWidget(edit, 1);
    row->addWidget(browse);
    form->addRow(title, row);
    QObject::connect(browse, &QPushButton::clicked, edit, [edit, directory] {
        const auto path = directory ? QFileDialog::getExistingDirectory(edit, QObject::tr("Choose a server directory"))
                                    : QFileDialog::getOpenFileName(edit, QObject::tr("Choose a file"));
        if (!path.isEmpty())
            edit->setText(QDir::toNativeSeparators(path));
    });
    return edit;
}

QSpinBox *number(int value, int low, int high)
{
    auto *input = new QSpinBox;
    input->setRange(low, high);
    input->setValue(value);
    return input;
}

QScrollArea *formPage(QStackedWidget *stack, QFormLayout **form)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *content = new QWidget;
    content->setObjectName("wizardForm");
    *form = new QFormLayout(content);
    (*form)->setContentsMargins(4, 8, 8, 8);
    (*form)->setHorizontalSpacing(16);
    (*form)->setVerticalSpacing(10);
    (*form)->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    scroll->setWidget(content);
    stack->addWidget(scroll);
    return scroll;
}

QStringList readArguments(const QPlainTextEdit *edit)
{
    auto lines = edit->toPlainText().split('\n');
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines;
}
}

ServerWizard::ServerWizard(ServerManager &manager, Mode mode, ServerDefinition definition,
                           const Theme &theme, bool animated, QWidget *parent)
    : QDialog(parent), manager_(manager), mode_(mode), definition_(std::move(definition)),
      theme_(theme), animated_(animated)
{
    const QString titles[]{tr("Create server"), tr("Import server"), tr("Edit server"), tr("Duplicate configuration"),
                           tr("Update Endstone")};
    setWindowTitle(titles[static_cast<int>(mode)]);
    setObjectName("confirmation");
    resize(675, 570);
    setMinimumSize(550, 470);
    theme_.apply(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 17, 22, 17);
    layout->setSpacing(10);
    layout->addWidget(label(windowTitle(), "serverName"));
    stepLabel_ = label({}, "caption");
    layout->addWidget(stepLabel_);
    auto *host = new QWidget;
    host->setObjectName("wizardPageHost");
    host->setAttribute(Qt::WA_StyledBackground);
    auto *hostLayout = new QVBoxLayout(host);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    steps_ = new QStackedWidget;
    hostLayout->addWidget(steps_);
    transition_ = new PageTransition(host);
    layout->addWidget(host, 1);
    QFormLayout *info;
    formPage(steps_, &info);
    name_ = new QLineEdit(definition_.name);
    name_->setObjectName("wizardName");
    name_->setMaxLength(80);
    info->addRow(tr("Server name"), name_);
    description_ = new QLineEdit(definition_.description);
    description_->setMaxLength(256);
    info->addRow(tr("Description"), description_);
    icon_ = pathField(info, tr("Server icon"), definition_.icon, false);
    directory_ = pathField(info, tr("Server directory"), definition_.directory, true,
                           mode_ != Mode::Edit && mode_ != Mode::Update);
    directory_->setObjectName("wizardDirectory");
    detected_ = label({}, "muted");
    detected_->setWordWrap(true);
    info->addRow(detected_);
    if (mode_ == Mode::Create) {
        info->setRowVisible(description_, false);
#ifdef Q_OS_LINUX
        const auto suggested = QDir::home().filePath("endstone-servers");
#else
        const auto suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath("Endstone Servers");
#endif
        name_->setText(tr("Bedrock Server"));
        for (int i = 1; i <= 50; ++i) {
            const auto serverName = i == 1 ? tr("Bedrock Server") : tr("Bedrock Server %1").arg(i);
#ifdef Q_OS_LINUX
            const auto path = QDir(suggested).filePath(QStringLiteral("bedrock-%1").arg(i));
#else
            const auto path = QDir(suggested).filePath(serverName);
#endif
            if (QFileInfo::exists(path) || !manager_.validateDirectory(path).isEmpty()) continue;
            name_->setText(serverName);
            directory_->setText(QDir::toNativeSeparators(path));
            break;
        }
        QSet<int> occupied;
        for (const auto *server : manager_.servers()) {
            occupied.insert(server->definition().port);
            occupied.insert(server->definition().ipv6Port);
        }
        while (definition_.port < 65533 && (occupied.contains(definition_.port) || occupied.contains(definition_.ipv6Port))) {
            definition_.port += 2;
            definition_.ipv6Port += 2;
        }
#ifdef Q_OS_WIN
        setupLoader_ = new QComboBox;
        setupLoader_->setObjectName("wizardSetupLoader");
        setupLoader_->addItems({tr("Endstone"), tr("LeviLamina 26.60.14 · Bedrock 1.26.60.6")});
        info->addRow(tr("Quick Setup loader"), setupLoader_);
#endif
        const auto endstoneNotice = tr("Setup downloads portable Python and Endstone. Finish setup and start to fetch Bedrock Dedicated Server inside the app.");
        auto *notice = label(endstoneNotice, "muted");
        notice->setWordWrap(true);
        info->addRow(notice);
        quickOptimizer_ = new QCheckBox(tr("Install Endstone Optimizer with Quick Setup"));
        quickOptimizer_->setToolTip(tr("Adds performance monitoring, diagnostics, and reviewed tuning."));
        info->addRow(quickOptimizer_);
#ifdef Q_OS_WIN
        quickCompanion_ = new QCheckBox(tr("Also install the bundled Windows companion for live telemetry"));
        quickCompanion_->setToolTip(tr("Approve installation of the official Endstone Manager plugin."));
        info->addRow(quickCompanion_);
        connect(setupLoader_, &QComboBox::currentIndexChanged, this, [this, notice, endstoneNotice](int index) {
            const bool levi = index == 1;
            notice->setText(levi ? tr("Configure a new Windows x64 server and review the official Lip installation plan.") : endstoneNotice);
            quickOptimizer_->setVisible(!levi);
            quickCompanion_->setVisible(!levi);
            next_->setVisible(!levi);
            quickInstall_->setText(levi ? tr("Configure LeviLamina") : tr("Download and set up"));
        });
#endif
    }
    if (mode_ == Mode::Import)
        connect(directory_, &QLineEdit::textChanged, this, &ServerWizard::inspectDirectory);

    QFormLayout *version;
    formPage(steps_, &version);
    method_ = new QComboBox;
    method_->setObjectName("wizardMethod");
    method_->addItems({tr("Install from PyPI"), tr("Install official Windows bundle"), tr("Existing executable")});
#ifndef Q_OS_WIN
    if (auto *model = qobject_cast<QStandardItemModel *>(method_->model())) model->item(1)->setEnabled(false);
#endif
    if (mode_ == Mode::Import || mode_ == Mode::Edit || mode_ == Mode::Duplicate)
        method_->setCurrentIndex(2);
    version->addRow(tr("Installation method"), method_);
    release_ = new QComboBox;
    release_->addItem(tr("Loading official releases…"));
    version->addRow(tr("Endstone version"), release_);
    releaseNote_ = label({}, "caption");
    releaseNote_->setWordWrap(true);
    version->addRow(releaseNote_);
    python_ = pathField(version, tr("64-bit Python"), definition_.runtime, false);
    python_->setPlaceholderText(tr("Leave empty to download portable Python"));
    const auto detected = ServerInstaller::endstoneCandidates(definition_.directory);
    executable_ = pathField(version, tr("Launch executable"), definition_.executable.isEmpty() ? detected.value(0) : definition_.executable, false);
    executable_->setObjectName("wizardExecutable");
    arguments_ = new QPlainTextEdit(definition_.arguments.join('\n'));
    arguments_->setObjectName("wizardArguments");
    arguments_->setPlaceholderText(tr("One argument per line. Leave empty for a detected Endstone CLI."));
    arguments_->setFixedHeight(87);
    version->addRow(tr("Launch arguments"), arguments_);
    connect(method_, &QComboBox::currentIndexChanged, this, &ServerWizard::releaseNote);
    connect(release_, &QComboBox::currentIndexChanged, this, &ServerWizard::releaseNote);
    connect(&installer_, &ServerInstaller::releasesReady, this, [this](const QString &error) {
        release_->clear();
        if (error.isEmpty()) {
            release_->addItem(tr("Latest supported stable · %1").arg(installer_.releases().first().version), 0);
            for (qsizetype i = 0; i < installer_.releases().size(); ++i)
                release_->addItem(installer_.releases()[i].version, i);
        } else {
            release_->addItem(tr("Latest stable on PyPI"), -1);
            release_->setToolTip(error);
        }
        releaseNote();
    });
    if (mode_ == Mode::Create || mode_ == Mode::Update)
        installer_.fetchReleases();
    else {
        method_->setEnabled(false);
        release_->clear();
    }
    releaseNote();

    QFormLayout *configure;
    formPage(steps_, &configure);
    const auto addProperty = [&](const char *key, const QString &title, QWidget *field) {
        field->setObjectName("propertyInput");
        properties_.insert(QString::fromLatin1(key), field);
        configure->addRow(title, field);
    };
    const auto current = definition_.directory.isEmpty() ? ServerProperties{} : readServerProperties(definition_.directory);
    addProperty("server-port", tr("IPv4 port"), number(current.value("server-port", QString::number(definition_.port)).toInt(), 1, 65535));
    addProperty("server-portv6", tr("IPv6 port"), number(current.value("server-portv6", QString::number(definition_.ipv6Port)).toInt(), 1, 65535));
    addProperty("max-players", tr("Maximum players"), number(current.value("max-players", "10").toInt(), 1, 65535));
    auto *gameMode = new QComboBox;
    gameMode->addItems({"survival", "creative", "adventure"});
    gameMode->setCurrentText(current.value("gamemode", "survival"));
    addProperty("gamemode", tr("Game mode"), gameMode);
    auto *difficulty = new QComboBox;
    difficulty->addItems({"peaceful", "easy", "normal", "hard"});
    difficulty->setCurrentText(current.value("difficulty", "easy"));
    addProperty("difficulty", tr("Difficulty"), difficulty);
    addProperty("level-name", tr("World name"), new QLineEdit(current.value("level-name", "Bedrock level")));
    addProperty("level-seed", tr("World seed"), new QLineEdit(current.value("level-seed")));
    for (const auto &key : {QString("allow-cheats"), QString("online-mode"), QString("allow-list")}) {
        auto *check = new QCheckBox;
        check->setChecked(current.value(key, key == "online-mode" ? "true" : "false") == "true");
        addProperty(key.toLatin1().constData(), key, check);
    }
    if (mode_ == Mode::Import || mode_ == Mode::Update)
        for (auto *field : properties_)
            field->setEnabled(false);
    configure->addRow(label(tr("Process settings"), "section"));
    auto *recover = new QCheckBox;
    recover->setChecked(definition_.autoRestart);
    settings_["auto"] = recover;
    configure->addRow(tr("Restart after a crash"), recover);
    const auto addSetting = [&](const QString &key, const QString &title, int value, int max) {
        auto *field = number(value, 1, max);
        settings_[key] = field;
        configure->addRow(title, field);
    };
    addSetting("delay", tr("Restart delay (seconds)"), definition_.restartSeconds, 300);
    addSetting("limit", tr("Maximum restart attempts"), definition_.restartLimit, 10);
    addSetting("startup", tr("Startup timeout (seconds)"), definition_.startupSeconds, 3600);
    addSetting("shutdown", tr("Shutdown timeout (seconds)"), definition_.shutdownSeconds, 3600);
    environment_ = new QPlainTextEdit;
    environment_->setPlaceholderText(tr("NAME=value, one per line"));
    environment_->setFixedHeight(68);
    QStringList env;
    for (auto it = definition_.environment.cbegin(); it != definition_.environment.cend(); ++it)
        env.append(it.key() + '=' + it.value());
    environment_->setPlainText(env.join('\n'));
    configure->addRow(tr("Environment"), environment_);

    QFormLayout *installPage;
    formPage(steps_, &installPage);
    progress_ = new QProgressBar;
    progress_->setRange(0, 100);
    installPage->addRow(progress_);
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(500);
    log_->setMinimumHeight(230);
    installPage->addRow(log_);
    applyLeviPlan_ = new ActionButton(tr("Review terms and install…"), "start", true);
    applyLeviPlan_->setAppearance(theme_, animated_);
    applyLeviPlan_->hide();
    installPage->addRow(applyLeviPlan_);
    connect(applyLeviPlan_, &QPushButton::clicked, this, &ServerWizard::installLeviLamina);
    QFormLayout *done;
    formPage(steps_, &done);
    complete_ = label({}, "muted");
    complete_->setWordWrap(true);
    done->addRow(complete_);
    folder_ = new ActionButton(tr("Open server folder"), "files");
    start_ = new ActionButton(tr("Start server"), "start", true);
    auto *companion = new ActionButton(tr("Manage companion…"), "players");
    auto *doneActions = new QHBoxLayout;
    doneActions->addWidget(folder_);
    doneActions->addWidget(companion);
    doneActions->addWidget(start_);
    doneActions->addStretch();
    done->addRow(doneActions);
    connect(folder_, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(definition_.directory));
    });
    connect(companion, &QPushButton::clicked, this, [this] {
        if (auto *server = manager_.find(savedId_)) manageCompanion(*server, this);
    });
    connect(start_, &QPushButton::clicked, this, [this] {
        auto *server = manager_.find(savedId_);
        accept();
        if (server)
            QTimer::singleShot(0, server, &ServerProcess::start);
    });
    message_ = label({}, "muted");
    message_->setWordWrap(true);
    layout->addWidget(message_);
    auto *actions = new QHBoxLayout;
    cancel_ = new ActionButton(tr("Cancel"));
    back_ = new ActionButton(tr("Back"));
    next_ = new ActionButton(tr("Next"), {}, true);
    next_->setObjectName("wizardNext");
    quickInstall_ = new ActionButton(tr("Download and set up"), "start", true);
    quickInstall_->setObjectName("wizardQuickInstall");
    actions->addWidget(cancel_);
    actions->addStretch();
    actions->addWidget(back_);
    actions->addWidget(next_);
    actions->addWidget(quickInstall_);
    layout->addLayout(actions);
    for (auto *button : {cancel_, back_, next_, folder_, start_, companion, quickInstall_})
        button->setAppearance(theme_, animated_);
    connect(cancel_, &QPushButton::clicked, this, &ServerWizard::reject);
    connect(back_, &QPushButton::clicked, this, [this] { changeStep(quick_ ? 0 : qMax(0, steps_->currentIndex() - 1)); });
    connect(next_, &QPushButton::clicked, this, [this] { if (steps_->currentIndex() == 0) quick_ = false; advance(); });
    connect(quickInstall_, &QPushButton::clicked, this, [this] { quick_ = true; advance(); });
    auto *progressMotion = new QVariantAnimation(this);
    progressMotion->setDuration(170);
    progressMotion->setEasingCurve(QEasingCurve::OutCubic);
    connect(progressMotion, &QVariantAnimation::valueChanged, progress_, [this](const QVariant &value) {
        progress_->setValue(value.toInt());
    });
    connect(&installer_, &ServerInstaller::progress, this, [this, progressMotion](int value, const QString &status) {
        progressMotion->stop();
        if (animated_ && progress_->isVisible()) {
            progressMotion->setStartValue(progress_->value());
            progressMotion->setEndValue(value);
            progressMotion->start();
        } else {
            progress_->setValue(value);
        }
        message_->setText(status);
    });
    connect(&installer_, &ServerInstaller::output, this, [this](const QString &chunk) {
        log_->appendPlainText(chunk);
        for (const auto &line : chunk.split('\n', Qt::SkipEmptyParts)) {
            if (auto *server = manager_.find(definition_.id))
                server->record("INSTALL", line.left(4096));
            else
                installationOutput_.append(line.left(4096));
        }
        while (installationOutput_.size() > 500)
            installationOutput_.removeFirst();
    });
    connect(&installer_, &ServerInstaller::complete, this,
        [this](const QString &error, const QString &exe, const QStringList &args, const QString &version, const QString &minecraft) {
            if (auto *server = manager_.find(definition_.id))
                server->setInstalling(false);
            if (!error.isEmpty()) {
                message_->setText(error);
                back_->setEnabled(true);
                return;
            }
            definition_.executable = exe;
            if (method_->currentIndex() != 2 || definition_.arguments.isEmpty())
                definition_.arguments = args;
            definition_.endstone = version;
            definition_.leviLamina.clear();
            if (!minecraft.isEmpty())
                definition_.minecraft = minecraft;
            definition_.runtime = method_->currentIndex() == 2 ? QString{} : QDir::fromNativeSeparators(python_->text().trimmed());
            if (quick_ || (method_->currentIndex() != 2 && definition_.runtime.isEmpty())) {
                auto base = QFileInfo(exe).absoluteDir();
                base.cdUp();
                base.cdUp();
#ifdef Q_OS_WIN
                definition_.runtime = base.filePath("python/python.exe");
#else
                definition_.runtime = base.filePath("python/bin/python3");
#endif
            }
            save(definition_);
        });
    changeStep(0);
}

void ServerWizard::releaseNote()
{
    const bool existing = method_->currentIndex() == 2;
    const int index = release_->currentData().isValid() ? release_->currentData().toInt() : -1;
    const auto choice = installer_.releases().value(index);
    release_->setEnabled(!existing);
    python_->setEnabled(!existing);
    executable_->setEnabled(existing);
    arguments_->setEnabled(existing);
    if (existing)
        releaseNote_->setText(tr("For a custom launcher, enter each argument separately. Imports preserve all server files."));
    else if (method_->currentIndex() == 1 && choice.bundle.isEmpty())
        releaseNote_->setText(tr("This release has no supported checksummed Windows bundle."));
    else
        releaseNote_->setText(choice.minecraft.isEmpty()
            ? tr("Minecraft version is confirmed by Endstone when the server starts.")
            : tr("Compatible Minecraft version: %1").arg(choice.minecraft));
}

void ServerWizard::inspectDirectory()
{
    const auto path = canonicalServerPath(directory_->text());
    if (!QFileInfo(path).isDir())
        return;
    const QDir dir(path);
    const auto properties = readServerProperties(path);
    const auto tools = ServerInstaller::endstoneCandidates(path);
    const auto scripts = dir.entryList({"*.cmd", "*.bat", "*.ps1", "*.sh"}, QDir::Files);
    const int worlds = QDir(dir.filePath("worlds")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size();
    const int plugins = QDir(dir.filePath("plugins")).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).size();
    QFile version(dir.filePath("version.txt"));
    definition_.minecraft.clear();
    definition_.endstone.clear();
    if (version.open(QIODevice::ReadOnly))
        definition_.minecraft = QString::fromUtf8(version.readLine(256)).trimmed();
    const auto lastLogs = QDir(dir.filePath("logs")).entryList(QDir::Files, QDir::Time);
    QFile lastLog(QDir(dir.filePath("logs")).filePath(lastLogs.value(0)));
    if (!lastLogs.isEmpty() && lastLog.open(QIODevice::ReadOnly)) {
        static const QRegularExpression versions(QStringLiteral(
            R"(This server is running Endstone version: ([^\s]+) \(Minecraft: ([^)]+)\))"));
        const auto match = versions.match(QString::fromUtf8(lastLog.read(128 * 1024)));
        if (match.hasMatch()) {
            definition_.endstone = match.captured(1);
            if (definition_.minecraft.isEmpty())
                definition_.minecraft = match.captured(2);
        }
    }
    detected_->setText(tr("Detected %1 properties, %2 world folders, %3 plugin entries.\nLaunch scripts: %4\nLatest log: %5")
        .arg(properties.size()).arg(worlds).arg(plugins)
        .arg(scripts.isEmpty() ? tr("none") : scripts.join(", "), lastLogs.value(0, tr("none"))));
    const auto leviLamina = ServerInstaller::leviLaminaVersion(path);
    if (!leviLamina.isEmpty())
        detected_->setText(detected_->text() + "\n" + tr("Detected LeviLamina %1 files for Windows x64.").arg(leviLamina));
    if (name_->text().isEmpty())
        name_->setText(properties.value("server-name", dir.dirName()));
    auto suggested = tools.value(0);
#ifdef Q_OS_WIN
    if (!leviLamina.isEmpty() && suggested.isEmpty())
        suggested = dir.filePath("bedrock_server_mod.exe");
#endif
    if (executable_->text().isEmpty() || executable_->text() == suggestedExecutable_)
        executable_->setText(suggested);
    suggestedExecutable_ = suggested;
    qobject_cast<QSpinBox *>(properties_["server-port"])->setValue(properties.value("server-port", "19132").toInt());
    qobject_cast<QSpinBox *>(properties_["server-portv6"])->setValue(properties.value("server-portv6", "19133").toInt());
}

void ServerWizard::changeStep(int index)
{
    const QStringList titles{tr("Server information"), tr("Endstone installation"), tr("Server configuration"),
                             tr("Installation and validation"), tr("Server ready")};
    const int before = steps_->currentIndex();
    transition_->finish();
    const auto pixels = qreal(steps_->width()) * steps_->height() * devicePixelRatioF() * devicePixelRatioF();
    QPixmap outgoing;
    if (animated_ && isVisible() && before != index && pixels <= 4500000)
        outgoing = steps_->grab();
    steps_->setCurrentIndex(index);
    if (index != 3) applyLeviPlan_->hide();
    stepLabel_->setText(tr("Step %1 of 5 · %2").arg(index + 1).arg(titles[index]));
    const bool create = mode_ == Mode::Create;
    if (create && (quick_ || index == 0))
        stepLabel_->setText(index == 0 ? tr("Choose a name and folder") : titles[index]);
    message_->clear();
    back_->setVisible(index > 0 && index < 4);
    back_->setEnabled(index < 3);
    next_->setVisible(index != 3 && !(index == 0 && setupLoader_ && setupLoader_->currentIndex() == 1));
    const bool leviSetup = quick_ && setupLoader_ && setupLoader_->currentIndex() == 1;
    next_->setText(index == 4 ? tr("Return to servers") : (index == 2 ? (leviSetup ? tr("Preview setup") : tr("Apply"))
        : (index == 0 && create ? tr("Advanced setup") : tr("Next"))));
    quickInstall_->setVisible(create && index == 0);
    if (create && index == 0) quickInstall_->setDefault(true);
    cancel_->setVisible(index < 4);
    transition_->play(outgoing, index > before ? 1 : -1);
}

ServerProperties ServerWizard::properties() const
{
    ServerProperties result{{"server-name", name_->text().trimmed()}};
    for (auto it = properties_.cbegin(); it != properties_.cend(); ++it) {
        if (const auto *number = qobject_cast<QSpinBox *>(it.value()))
            result[it.key()] = QString::number(number->value());
        else if (const auto *combo = qobject_cast<QComboBox *>(it.value()))
            result[it.key()] = combo->currentText();
        else if (const auto *check = qobject_cast<QCheckBox *>(it.value()))
            result[it.key()] = check->isChecked() ? "true" : "false";
        else
            result[it.key()] = qobject_cast<QLineEdit *>(it.value())->text();
    }
    return result;
}

void ServerWizard::advance()
{
    const int step = steps_->currentIndex();
    if (step == 0) {
        const auto path = directory_->isReadOnly() ? definition_.directory : canonicalServerPath(directory_->text());
        const auto error = manager_.validateDirectory(path, definition_.id);
        if (!error.isEmpty() || name_->text().trimmed().isEmpty()) {
            message_->setText(error.isEmpty() ? tr("Enter a server name.") : error);
            return;
        }
        const QFileInfo info(path);
        const bool newServer = mode_ == Mode::Create || mode_ == Mode::Duplicate;
        if ((!newServer && !info.isDir()) || (newServer && info.exists()
            && (!info.isDir() || !QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty()))) {
            message_->setText(newServer ? tr("Choose an empty or new directory.") : tr("Select an existing server directory."));
            return;
        }
        leviPrepared_ = false;
        definition_.directory = path;
        definition_.name = name_->text().trimmed();
        definition_.description = description_->text().trimmed();
        definition_.icon = QDir::fromNativeSeparators(icon_->text().trimmed());
        if (mode_ == Mode::Import)
            inspectDirectory();
        if (executable_->text().isEmpty())
            executable_->setText(ServerInstaller::endstoneCandidates(path).value(0));
        if (quick_) {
            if (setupLoader_ && setupLoader_->currentIndex() == 1) {
                changeStep(2);
                return;
            }
            changeStep(3);
            install();
            return;
        }
    } else if (step == 1) {
        if (method_->currentIndex() == 2) {
            const QFileInfo file(executable_->text().trimmed());
            if (!file.isAbsolute() || !file.isFile()) {
                message_->setText(tr("Select an existing launch executable."));
                return;
            }
        } else if ((!python_->text().trimmed().isEmpty() && !QFileInfo(python_->text().trimmed()).isFile()) || release_->currentIndex() < 0
                   || (method_->currentIndex() == 1 && installer_.releases().value(release_->currentData().toInt()).bundle.isEmpty())) {
            message_->setText(tr("Choose an available release and a valid Python executable, or leave Python empty."));
            return;
        }
    } else if (step == 2) {
        if (mode_ != Mode::Import && mode_ != Mode::Update) {
            const auto error = checkServerProperties(properties());
            if (!error.isEmpty()) {
                message_->setText(error);
                return;
            }
        }
        QMap<QString, QString> environment;
        static const QRegularExpression validName(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
        for (const auto &line : environment_->toPlainText().split('\n', Qt::SkipEmptyParts)) {
            const int equal = line.indexOf('=');
            const auto name = line.left(equal).trimmed();
            if (equal < 1 || !validName.match(name).hasMatch()) {
                message_->setText(tr("Use NAME=value for each environment entry."));
                return;
            }
            environment[name] = line.mid(equal + 1);
        }
        definition_.environment = std::move(environment);
        definition_.startupSeconds = qobject_cast<QSpinBox *>(settings_["startup"])->value();
        definition_.shutdownSeconds = qobject_cast<QSpinBox *>(settings_["shutdown"])->value();
        definition_.restartSeconds = qobject_cast<QSpinBox *>(settings_["delay"])->value();
        definition_.restartLimit = qobject_cast<QSpinBox *>(settings_["limit"])->value();
        definition_.autoRestart = qobject_cast<QCheckBox *>(settings_["auto"])->isChecked();
        changeStep(3);
        if (quick_ && setupLoader_ && setupLoader_->currentIndex() == 1) previewLeviLamina();
        else install();
        return;
    } else if (step == 4) {
        accept();
        return;
    }
    changeStep(step + 1);
}

void ServerWizard::previewLeviLamina()
{
    progress_->setRange(0, 0);
    log_->clear();
    message_->setText(tr("Resolving the pinned Windows setup with verified Lip…"));
    const auto cache = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("runtimes");
    auto *worker = new QFutureWatcher<LeviLaminaPlan>(this);
    connect(worker, &QFutureWatcher<LeviLaminaPlan>::finished, this, [this, worker] {
        const auto plan = worker->result();
        worker->deleteLater();
        progress_->setRange(0, 100);
        progress_->setValue(plan.error.isEmpty() ? 100 : 0);
        log_->setPlainText(plan.packages.join('\n'));
        message_->setText(plan.error.isEmpty()
            ? tr("Plan verified. The selected server folder is untouched.") : plan.error);
        back_->setEnabled(true);
        applyLeviPlan_->setVisible(plan.error.isEmpty());
    });
    worker->setFuture(QtConcurrent::run([cache] { return previewLeviLaminaSetup(cache); }));
}

void ServerWizard::installLeviLamina()
{
    QMessageBox terms(QMessageBox::Question, tr("Minecraft server terms"), {}, QMessageBox::Cancel, this);
    terms.setTextFormat(Qt::RichText);
    terms.setText(tr("Lip will install Bedrock Dedicated Server 1.26.60.6 and LeviLamina 26.60.14. "
                     "To proceed, accept the <a href=\"https://www.minecraft.net/eula\">Minecraft EULA</a> "
                     "and <a href=\"https://go.microsoft.com/fwlink/?LinkId=521839\">Microsoft Privacy Policy</a>."));
    terms.setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    const auto *approve = terms.addButton(tr("Accept and install"), QMessageBox::AcceptRole);
    terms.setDefaultButton(QMessageBox::Cancel);
    terms.exec();
    if (terms.clickedButton() != approve) return;
    optionalInstallRunning_ = true;
    applyLeviPlan_->hide();
    back_->setEnabled(false);
    cancel_->setEnabled(false);
    progress_->setRange(0, 0);
    message_->setText(tr("Installing and verifying the reviewed Windows server in a temporary folder…"));
    const auto cache = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("runtimes");
    const auto folder = definition_.directory;
    const auto configuration = properties();
    auto *worker = new QFutureWatcher<QString>(this);
    connect(worker, &QFutureWatcher<QString>::finished, this, [this, worker] {
        const auto error = worker->result();
        worker->deleteLater();
        optionalInstallRunning_ = false;
        cancel_->setEnabled(true);
        progress_->setRange(0, 100);
        if (!error.isEmpty()) {
            message_->setText(error);
            back_->setEnabled(true);
            return;
        }
        progress_->setValue(100);
        definition_.endstone.clear();
        definition_.leviLamina = "26.60.14";
        definition_.minecraft = "1.26.60.6";
        definition_.executable = QDir(definition_.directory).filePath("bedrock_server_mod.exe");
        leviPrepared_ = true;
        save(definition_);
    });
    worker->setFuture(QtConcurrent::run([cache, folder, configuration] {
        return installLeviLaminaSetup(cache, folder, configuration, true);
    }));
}

void ServerWizard::install()
{
    log_->clear();
    installationOutput_.clear();
    progress_->setValue(0);
    if (quick_) {
        method_->setCurrentIndex(0);
        installer_.install(ServerInstaller::Method::Pip, ServerInstaller::recommendedRelease(), {});
        return;
    }
    if (mode_ == Mode::Edit || mode_ == Mode::Import || mode_ == Mode::Duplicate
        || (method_->currentIndex() == 2 && !readArguments(arguments_).isEmpty())) {
        const auto previousExecutable = definition_.executable;
        definition_.executable = QDir::fromNativeSeparators(executable_->text().trimmed());
        definition_.arguments = readArguments(arguments_);
        if (previousExecutable != definition_.executable)
            definition_.runtime.clear();
        if (serverPathKey(definition_.executable)
            == serverPathKey(QDir(definition_.directory).filePath("bedrock_server_mod.exe"))) {
#ifdef Q_OS_WIN
            definition_.leviLamina = ServerInstaller::leviLaminaVersion(definition_.directory);
            if (definition_.leviLamina.isEmpty()) {
                message_->setText(tr("The LeviLamina manifest or required server files are missing or invalid."));
                back_->setEnabled(true);
                return;
            }
            definition_.endstone.clear();
            definition_.runtime.clear();
            save(definition_);
#else
            message_->setText(tr("This LeviLamina executable requires native Windows x64."));
            back_->setEnabled(true);
#endif
            return;
        }
        definition_.leviLamina.clear();
        if (definition_.arguments.isEmpty()) {
            const auto cli = QFileInfo(definition_.executable).completeBaseName();
            if (cli.compare("endstone", Qt::CaseInsensitive) != 0) {
                message_->setText(tr("Set launch arguments for this executable. For Python, enter -m, endstone, --server-folder, ., and --no-interactive on separate lines."));
                back_->setEnabled(true);
                return;
            }
            installer_.install(ServerInstaller::Method::Existing, {}, {}, definition_.executable);
            return;
        }
        save(definition_);
        return;
    }
    const auto method = static_cast<ServerInstaller::Method>(method_->currentIndex());
    if (auto *server = manager_.find(definition_.id))
        server->setInstalling(true);
    installer_.install(method, release_->currentData().isValid()
        ? installer_.releases().value(release_->currentData().toInt()) : ServerInstaller::Release{},
        python_->text(), executable_->text());
}

void ServerWizard::save(ServerDefinition definition)
{
    const auto fail = [this](const QString &error) {
        message_->setText(error);
        back_->setEnabled(true);
    };
    const bool writesProperties = mode_ != Mode::Import && mode_ != Mode::Update && !leviPrepared_;
    if (ServerManager::directoryInUse(definition.directory) && writesProperties)
        return fail(tr("Stop the existing Bedrock process before writing server configuration."));
    if (writesProperties) {
        if (!QDir().mkpath(definition.directory))
            return fail(tr("Unable to create the server directory."));
        QLockFile lock(QDir(definition.directory).filePath(".endstone-manager.lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock())
            return fail(tr("The server directory is in use."));
        const auto entries = QDir(definition.directory).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        if ((mode_ == Mode::Create || mode_ == Mode::Duplicate)
            && entries != QStringList{QStringLiteral(".endstone-manager.lock")})
            return fail(tr("The server directory is no longer empty."));
        const auto error = writeServerProperties(definition.directory, properties());
        if (!error.isEmpty())
            return fail(error);
    }
    const auto values = readServerProperties(definition.directory);
    definition.address = values.value("server-ip");
    definition.port = values.value("server-port", QString::number(definition.port)).toInt();
    definition.ipv6Port = values.value("server-portv6", QString::number(definition.ipv6Port)).toInt();
    const auto error = manager_.store(definition, &savedId_);
    if (!error.isEmpty())
        return fail(error);
    if (auto *server = manager_.find(savedId_))
        for (const auto &line : installationOutput_)
            server->record("INSTALL", line);
    definition_ = std::move(definition);
    complete_->setText(tr("%1\n%2\n%3\n%4").arg(definition_.name, versionSummary(definition_),
        definition_.addressWithPort(), QDir::toNativeSeparators(definition_.directory)));
    if (quick_ && !leviPrepared_) {
        complete_->setText(complete_->text() + "\n\n" + tr("Finish setup and start. Endstone will offer to download Bedrock Dedicated Server when needed."));
        start_->setText(tr("Finish setup and start"));
        if (quickOptimizer_ && quickOptimizer_->isChecked()) {
            optionalInstallRunning_ = true;
            message_->setText(tr("Downloading and verifying Endstone Optimizer…"));
            const auto result = downloadOptimizer(definition_);
            optionalInstallRunning_ = false;
            complete_->setText(complete_->text() + "\n" + (result.isEmpty()
                ? tr("Endstone Optimizer verified and installed.")
                : tr("Optimizer installation failed. %1").arg(result)));
        }
        if (quickCompanion_ && quickCompanion_->isChecked()) {
            if (auto *server = manager_.find(savedId_)) {
                const auto result = downloadOfficialCompanion(*server, this);
                complete_->setText(complete_->text() + "\n" + (result.isEmpty() ? tr("Windows companion verified and installed.") : result));
            }
        }
    }
    if (leviPrepared_) start_->setText(tr("Start LeviLamina server"));
    completing_ = true;
    changeStep(4);
}

void ServerWizard::reject()
{
    if (optionalInstallRunning_)
        return;
    if (installer_.busy()) {
        installer_.cancel();
        return;
    }
    if (completing_)
        accept();
    else
        QDialog::reject();
}
