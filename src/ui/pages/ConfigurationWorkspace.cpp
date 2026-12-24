#include "ui/pages/ConfigurationWorkspace.hpp"
#include "content/ContentTransaction.hpp"
#include "content/Worlds.hpp"
#include "server/ServerManager.hpp"
#include "services/NetworkDoctor.hpp"
#include "services/OptimizerIntegration.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/DialogTransition.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "ui/components/ControlFeedback.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/pages/ConfigurationPage.hpp"
#include "ui/pages/GamerulesPage.hpp"
#include "ui/pages/NetworkDoctorDialog.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSyntaxHighlighter>
#include <QTableWidget>
#include <QTextBlock>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace {

class PropertiesHighlighter final : public QSyntaxHighlighter {
public:
    explicit PropertiesHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc) {}

protected:
    void highlightBlock(const QString &text) override
    {
        const auto trimmed = text.trimmed();
        if (trimmed.startsWith('#') || trimmed.startsWith(';')) {
            setFormat(0, text.size(), QColor("#8F9BAD"));
            return;
        }
        const int eq = text.indexOf('=');
        if (eq > 0) {
            setFormat(0, eq, QColor("#68CB82"));
            const QString val = text.sliced(eq + 1).trimmed();
            if (val == QLatin1String("true") || val == QLatin1String("false"))
                setFormat(eq + 1, text.size() - eq - 1, QColor("#699FE9"));
            else {
                bool num = false;
                val.toInt(&num);
                if (num) setFormat(eq + 1, text.size() - eq - 1, QColor("#E2B96B"));
            }
        }
    }
};

class RawCodeEditor final : public QPlainTextEdit {
public:
    explicit RawCodeEditor(QWidget *parent = nullptr) : QPlainTextEdit(parent)
    {
        gutter_ = new Gutter(this);
        connect(this, &QPlainTextEdit::blockCountChanged, this, &RawCodeEditor::updateGutterWidth);
        connect(this, &QPlainTextEdit::updateRequest, this, &RawCodeEditor::updateGutterArea);
        updateGutterWidth(0);
    }

    void setGutterTheme(const Theme &theme)
    {
        bg_ = theme.inset;
        fg_ = theme.muted;
        border_ = theme.border;
        gutter_->update();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QPlainTextEdit::resizeEvent(event);
        const QRect cr = contentsRect();
        gutter_->setGeometry(QRect(cr.left(), cr.top(), gutterWidth(), cr.height()));
    }

private:
    class Gutter final : public QWidget {
    public:
        explicit Gutter(RawCodeEditor *editor) : QWidget(editor), editor_(editor) {}
        QSize sizeHint() const override { return {editor_->gutterWidth(), 0}; }
    protected:
        void paintEvent(QPaintEvent *event) override { editor_->paintGutter(event); }
    private:
        RawCodeEditor *editor_;
    };

    int gutterWidth() const
    {
        int digits = 1;
        int max = (std::max)(1, blockCount());
        while (max >= 10) {
            max /= 10;
            ++digits;
        }
        return 14 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
    }

    void updateGutterWidth(int) { setViewportMargins(gutterWidth(), 0, 0, 0); }

    void updateGutterArea(const QRect &rect, int dy)
    {
        if (dy) gutter_->scroll(0, dy);
        else gutter_->update(0, rect.y(), gutter_->width(), rect.height());
        if (rect.contains(viewport()->rect())) updateGutterWidth(0);
    }

    void paintGutter(QPaintEvent *event)
    {
        QPainter painter(gutter_);
        painter.fillRect(event->rect(), bg_);
        painter.setPen(border_);
        painter.drawLine(gutter_->width() - 1, event->rect().top(), gutter_->width() - 1, event->rect().bottom());
        QTextBlock block = firstVisibleBlock();
        int blockNumber = block.blockNumber();
        int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
        int bottom = top + qRound(blockBoundingRect(block).height());
        painter.setPen(fg_);
        while (block.isValid() && top <= event->rect().bottom()) {
            if (block.isVisible() && bottom >= event->rect().top()) {
                painter.drawText(0, top, gutter_->width() - 6, fontMetrics().height(),
                                 Qt::AlignRight | Qt::AlignVCenter, QString::number(blockNumber + 1));
            }
            block = block.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(block).height());
            ++blockNumber;
        }
    }

    Gutter *gutter_ = nullptr;
    QColor bg_ = QColor("#151C24"), fg_ = QColor("#8F9BAD"), border_ = QColor("#27323F");
};

QString loaderLabel(const ServerDefinition &def)
{
    if (!def.leviLamina.isEmpty())
        return QStringLiteral("LeviLamina %1 · BDS %2").arg(def.leviLamina, def.minecraft.isEmpty() ? QStringLiteral("unknown") : def.minecraft);
    if (!def.endstone.isEmpty())
        return QStringLiteral("Endstone %1 · BDS %2").arg(def.endstone, def.minecraft.isEmpty() ? QStringLiteral("unknown") : def.minecraft);
    return QStringLiteral("Bedrock Dedicated · BDS %1").arg(def.minecraft.isEmpty() ? QStringLiteral("unknown") : def.minecraft);
}

QByteArray preserveLineEndings(const QByteArray &utf8Text, const QByteArray &referenceOriginal)
{
    QByteArray out = utf8Text;
    if (referenceOriginal.contains("\r\n")) {
        out.replace("\r\n", "\n");
        out.replace("\n", "\r\n");
    }
    if (referenceOriginal.startsWith(QByteArray::fromHex("efbbbf")) && !out.startsWith(QByteArray::fromHex("efbbbf")))
        out.prepend(QByteArray::fromHex("efbbbf"));
    return out;
}

} // namespace

ConfigurationWorkspace::ConfigurationWorkspace(ServerManager &manager, QWidget *parent)
    : QWidget(parent), manager_(manager)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 18, 24, 16);
    layout->setSpacing(10);

    header_ = new PageHeader(tr("Configuration"),
        tr("Edit server identity, gameplay mechanics, network & NetherNet settings, performance presets, game rules and raw properties."));
    openFolderButton_ = new ActionButton(tr("Open folder"), "files");
    openFolderButton_->setObjectName("configOpenFolderButton");
    connect(openFolderButton_, &QPushButton::clicked, this, [this] {
        if (auto *server = manager_.active())
            QDesktopServices::openUrl(QUrl::fromLocalFile(server->definition().directory));
    });

    advancedFilesButton_ = new ActionButton(tr("Files…"), "files");
    advancedFilesButton_->setObjectName("openAdvancedFilesButton");
    advancedFilesButton_->setToolTip(tr("Open contextual advanced file browser for this server"));
    connect(advancedFilesButton_, &QPushButton::clicked, this, [this] {
        if (openAdvancedFiles) openAdvancedFiles();
    });

    importExportButton_ = new ActionButton(tr("Import / Export…"), "download");
    importExportButton_->setObjectName("configImportExportButton");
    connect(importExportButton_, &QPushButton::clicked, this, &ConfigurationWorkspace::showImportExportMenu);

    historyButton_ = new ActionButton(tr("History"), "clock");
    historyButton_->setObjectName("configHistoryButton");
    connect(historyButton_, &QPushButton::clicked, this, &ConfigurationWorkspace::openHistoryDialog);

    header_->addAction(openFolderButton_);
    header_->addAction(advancedFilesButton_);
    header_->addAction(importExportButton_);
    header_->addAction(historyButton_);
    layout->addWidget(header_);

    // Consistent workspace reading order (Impeccable layout/operate): header → tabs → search → contextual banners → content.
    tabs_ = new SectionTabs;
    tabs_->setObjectName("configurationSectionTabs");
    tabs_->addTab("general", tr("General"), "configuration", tr("Server identity, active world, difficulty and player capacity"));
    tabs_->addTab("gameplay", tr("Gameplay"), "worlds", tr("Cheats, simulation distances and player mechanics"));
    tabs_->addTab("network", tr("Network"), "servers", tr("UDP ports, Xbox Live auth, LAN and NetherNet settings"));
    tabs_->addTab("performance", tr("Performance"), "performance", tr("Presets, worker threads, packet compression and logs"));
    tabs_->addTab("gamerules", tr("Game Rules"), "gamerules", tr("Live Bedrock Edition game rules for running Endstone servers"));
    tabs_->addTab("advanced", tr("Advanced"), "files", tr("Synchronized raw server.properties editor and plugin configs"));
    tabs_->currentChanged = [this](const QString &id) { switchTab(id); };
    layout->addWidget(tabs_);

    // Search row
    searchInput_ = new QLineEdit;
    searchInput_->setObjectName("configSearchInput");
    searchInput_->setClearButtonEnabled(true);
    searchInput_->setAccessibleName(tr("Search server configuration settings"));
    searchInput_->setPlaceholderText(tr("Search settings by name, property key, or synonym (e.g. max players, public ip, simulation, threads)…"));
    layout->addWidget(searchInput_);

    searchResultsBar_ = new QWidget;
    searchResultsBar_->setObjectName("configSearchResultsBar");
    searchResultsLayout_ = new QHBoxLayout(searchResultsBar_);
    searchResultsLayout_->setContentsMargins(0, 0, 0, 0);
    searchResultsLayout_->setSpacing(6);
    searchResultsBar_->hide();
    layout->addWidget(searchResultsBar_);

    searchTimer_.setSingleShot(true);
    searchTimer_.setInterval(150);
    connect(searchInput_, &QLineEdit::textChanged, this, [this] { searchTimer_.start(); });
    connect(&searchTimer_, &QTimer::timeout, this, &ConfigurationWorkspace::updateSearchResults);

    // Dirty banner
    dirtyBar_ = new QFrame(this);
    dirtyBar_->setObjectName("configDirtyBar");
    auto *dirtyLayout = new QHBoxLayout(dirtyBar_);
    dirtyLayout->setContentsMargins(12, 8, 12, 8);
    dirtyLayout->setSpacing(8);
    dirtyBadge_ = new StatusBadge(tr("0 unsaved"), NoticeTone::Accent, dirtyBar_);
    dirtyText_ = label(tr("Changes apply when saved."), "smallStrong");
    reviewSaveBtn_ = new ActionButton(tr("Save & Apply…"), "configuration", true);
    reviewSaveBtn_->setObjectName("configReviewSaveButton");
    saveRestartBtn_ = new ActionButton(tr("Save & Restart…"), "restart");
    saveRestartBtn_->setObjectName("configSaveRestartButton");
    discardBtn_ = new ActionButton(tr("Cancel / Discard"), "trash");
    discardBtn_->setObjectName("configDiscardButton");
    connect(reviewSaveBtn_, &QPushButton::clicked, this, [this] { openReviewAndSaveDialog(false); });
    connect(saveRestartBtn_, &QPushButton::clicked, this, [this] { openReviewAndSaveDialog(true); });
    connect(discardBtn_, &QPushButton::clicked, this, [this] {
        if (auto *draft = activeDraft()) {
            draft->discardAll();
            syncControlsFromDraft();
            syncRawEditorFromDraft();
            updateDirtyBanner();
            updateNetworkConflictNotice(false);
        }
    });
    dirtyLayout->addWidget(dirtyBadge_);
    dirtyLayout->addWidget(dirtyText_, 1);
    dirtyLayout->addWidget(discardBtn_);
    dirtyLayout->addWidget(saveRestartBtn_);
    dirtyLayout->addWidget(reviewSaveBtn_);
    dirtyBar_->hide();
    layout->addWidget(dirtyBar_);

    restartNotice_ = new InlineNotice(NoticeTone::Warning);
    restartNotice_->setObjectName("configRestartNotice");
    restartNotice_->hide();
    layout->addWidget(restartNotice_);

    externalNotice_ = new InlineNotice(NoticeTone::Warning);
    externalNotice_->setObjectName("configExternalNotice");
    externalNotice_->hide();
    layout->addWidget(externalNotice_);

    stack_ = new QStackedWidget;
    stack_->setObjectName("configurationWorkspaceStack");
    layout->addWidget(stack_, 1);

    watcher_ = new QFileSystemWatcher(this);
    watcherDebounce_.setSingleShot(true);
    watcherDebounce_.setInterval(450);
    connect(watcher_, &QFileSystemWatcher::fileChanged, this, [this] { watcherDebounce_.start(); });
    connect(&watcherDebounce_, &QTimer::timeout, this, &ConfigurationWorkspace::checkExternalModification);

    connect(&manager_, &ServerManager::activeChanged, this, &ConfigurationWorkspace::onServerChanged);
    connect(&manager_, &ServerManager::activityChanged, this, [this] {
        if (auto *srv = manager_.active(); srv && srv->state() == ServerProcess::State::Online)
            pendingRestartChanges_.remove(srv->definition().id);
        updateDirtyBanner();
        updateNetworkConflictNotice(false);
    });

    onServerChanged();
    tabs_->setCurrentId("general", false);
    switchTab("general");
}

content::ConfigDraft *ConfigurationWorkspace::activeDraft()
{
    if (activeServerId_.isEmpty()) return nullptr;
    auto it = drafts_.find(activeServerId_);
    return it != drafts_.end() ? &it.value() : nullptr;
}

const content::ConfigDraft *ConfigurationWorkspace::activeDraft() const
{
    if (activeServerId_.isEmpty()) return nullptr;
    auto it = drafts_.constFind(activeServerId_);
    return it != drafts_.constEnd() ? &it.value() : nullptr;
}

void ConfigurationWorkspace::onServerChanged()
{
    auto *server = manager_.active();
    activeServerId_ = server ? server->definition().id : QString{};
    schema_ = server ? content::serverPropertySchema(server->definition())
                     : content::serverPropertySchemaForVersion(QString{}, QString{});
    knownWorlds_.clear();
    if (server) {
        for (const auto &w : content::discoverWorlds(server->definition()))
            knownWorlds_.append(w.directory);
    }
    loadOrSelectDraftForActive();
    updateWatcher();

    // Update header
    const bool hasServer = server != nullptr;
    openFolderButton_->setEnabled(hasServer);
    advancedFilesButton_->setEnabled(hasServer);
    importExportButton_->setEnabled(hasServer);
    historyButton_->setEnabled(hasServer);
    header_->setContextBadge(server ? QStringLiteral("%1 · %2").arg(server->definition().name, loaderLabel(server->definition()))
                                    : tr("No server selected"),
                             server ? NoticeTone::Accent : NoticeTone::Muted);

    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
    updateSearchResults();
}

void ConfigurationWorkspace::loadOrSelectDraftForActive()
{
    auto *server = manager_.active();
    if (!server) return;
    const auto &def = server->definition();
    const auto diskFile = content::readConfig(def.directory, QStringLiteral("server.properties"), true);
    auto it = drafts_.find(def.id);
    if (it == drafts_.end() || !it->isLoaded()) {
        content::ConfigDraft draft;
        draft.load(def, diskFile);
        drafts_.insert(def.id, draft);
        externalChangedServers_.remove(def.id);
    } else if (diskFile.original != it->originalFile().original && !it->hasUnsavedChanges()) {
        // Silently refresh untouched drafts when disk changed cleanly while switched away
        it->load(def, diskFile);
        externalChangedServers_.remove(def.id);
    } else if (diskFile.original != it->originalFile().original) {
        externalChangedServers_.insert(def.id);
    }
}

QWidget *ConfigurationWorkspace::buildControlRow(const content::PropertySpec &spec, QWidget *parentSection)
{
    Q_UNUSED(parentSection);
    ControlBinding binding;
    binding.spec = spec;

    auto *controlWrap = new QWidget;
    auto *rowBox = new QHBoxLayout(controlWrap);
    rowBox->setContentsMargins(0, 0, 0, 0);
    rowBox->setSpacing(6);

    QWidget *editor = nullptr;

    if (spec.key == QLatin1String("level-name")) {
        auto *combo = new QComboBox;
        combo->setEditable(true);
        combo->setInsertPolicy(QComboBox::NoInsert);
        combo->setMinimumWidth(190);
        combo->setObjectName(QStringLiteral("prop_%1").arg(spec.key));
        connect(combo, &QComboBox::currentTextChanged, this, [this, key = spec.key](const QString &val) {
            if (updatingUi_) return;
            if (auto *d = activeDraft()) {
                d->setProperty(key, val);
                syncRawEditorFromDraft();
                updateDirtyBanner();
            }
        });
        binding.applyToUi = [this, combo](const QString &val) {
            combo->blockSignals(true);
            const QString current = combo->currentText();
            combo->clear();
            combo->addItem(QStringLiteral("Bedrock level"));
            for (const auto &w : knownWorlds_) {
                if (combo->findText(w) < 0) combo->addItem(w);
            }
            if (!val.isEmpty() && combo->findText(val) < 0) combo->addItem(val);
            combo->setCurrentText(val.isEmpty() ? current : val);
            combo->blockSignals(false);
        };
        binding.setEnabled = [combo](bool on) { combo->setEnabled(on); };
        editor = combo;
        rowBox->addWidget(combo, 1);

        auto *worldsBtn = new ActionButton(tr("Worlds…"), "worlds");
        worldsBtn->setToolTip(tr("Manage world folders and backups in Worlds & Backups"));
        connect(worldsBtn, &QPushButton::clicked, this, [this] { if (openWorlds) openWorlds(); });
        sectionButtons_.append(worldsBtn);
        rowBox->addWidget(worldsBtn);
    } else if (spec.type == content::PropertyType::Boolean) {
        auto *check = new QCheckBox(tr("Enabled"));
        check->setObjectName(QStringLiteral("prop_%1").arg(spec.key));
        connect(check, &QCheckBox::toggled, this, [this, spec, check](bool checked) {
            if (updatingUi_) return;
            if (spec.key == QLatin1String("online-mode") && !checked) {
                const bool interactive = qEnvironmentVariable("QT_QPA_PLATFORM") != QLatin1String("offscreen");
                if (interactive) {
                    const auto res = QMessageBox::warning(this, tr("Disable Xbox Live authentication?"),
                        tr("Disabling online-mode lets unauthenticated Bedrock clients connect and disables allowlist enforcement. "
                           "Do not turn this off just to work around a firewall or NetherNet IP issue.\n\nDisable online-mode anyway?"),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                    if (res != QMessageBox::Yes) {
                        updatingUi_ = true;
                        check->setChecked(true);
                        updatingUi_ = false;
                        return;
                    }
                }
            }
            if (auto *d = activeDraft()) {
                d->setProperty(spec.key, checked ? QStringLiteral("true") : QStringLiteral("false"));
                syncRawEditorFromDraft();
                updateDirtyBanner();
                updateNetworkConflictNotice(false);
            }
        });
        binding.applyToUi = [check](const QString &val) { check->setChecked(val.trimmed().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0); };
        binding.setEnabled = [check](bool on) { check->setEnabled(on); };
        editor = check;
        rowBox->addWidget(check);
    } else if (spec.type == content::PropertyType::Enumeration) {
        auto *combo = new QComboBox;
        combo->setMinimumWidth(180);
        combo->setObjectName(QStringLiteral("prop_%1").arg(spec.key));
        combo->addItems(spec.allowedValues);
        connect(combo, &QComboBox::currentTextChanged, this, [this, spec](const QString &val) {
            if (updatingUi_) return;
            if (auto *d = activeDraft()) {
                d->setProperty(spec.key, val);
                syncRawEditorFromDraft();
                updateDirtyBanner();
                if (spec.category == content::PropertyCategory::Network) updateNetworkConflictNotice(false);
            }
        });
        binding.applyToUi = [combo, spec](const QString &val) {
            if (!val.isEmpty() && combo->findText(val) < 0) combo->addItem(val);
            combo->setCurrentText(val.isEmpty() ? spec.defaultValue : val);
        };
        binding.setEnabled = [combo](bool on) { combo->setEnabled(on); };
        editor = combo;
        rowBox->addWidget(combo);
    } else if (spec.type == content::PropertyType::Integer || spec.type == content::PropertyType::Port) {
        auto *spin = new QSpinBox;
        spin->setMinimumWidth(110);
        spin->setObjectName(QStringLiteral("prop_%1").arg(spec.key));
        spin->setRange(spec.hasBounds ? int(spec.minValue) : 0, spec.hasBounds ? int(spec.maxValue) : 65535);
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, spec](int val) {
            if (updatingUi_) return;
            if (auto *d = activeDraft()) {
                d->setProperty(spec.key, QString::number(val));
                syncRawEditorFromDraft();
                updateDirtyBanner();
                if (spec.category == content::PropertyCategory::Network) updateNetworkConflictNotice(false);
            }
        });
        binding.applyToUi = [spin, spec](const QString &val) {
            bool ok = false;
            const int parsed = val.toInt(&ok);
            spin->setValue(ok ? parsed : spec.defaultValue.toInt());
        };
        binding.setEnabled = [spin](bool on) { spin->setEnabled(on); };
        editor = spin;
        rowBox->addWidget(spin);
    } else {
        auto *edit = new QLineEdit;
        edit->setMinimumWidth(210);
        edit->setObjectName(QStringLiteral("prop_%1").arg(spec.key));
        if (spec.key == QLatin1String("server-ip"))
            edit->setPlaceholderText(tr("Leave blank for all local interfaces (0.0.0.0)"));
        else if (spec.key == QLatin1String("server-public-ip"))
            edit->setPlaceholderText(tr("Literal IPv4/IPv6 for external NetherNet (never DuckDNS hostname)"));
        else if (spec.key == QLatin1String("server-udp-ports"))
            edit->setPlaceholderText(tr("e.g. 19132 or 19132-19134"));
        else if (spec.key == QLatin1String("level-seed"))
            edit->setPlaceholderText(tr("Optional seed for newly created worlds only"));

        connect(edit, &QLineEdit::textChanged, this, [this, spec](const QString &val) {
            if (updatingUi_) return;
            if (auto *d = activeDraft()) {
                d->setProperty(spec.key, val);
                syncRawEditorFromDraft();
                updateDirtyBanner();
                if (spec.category == content::PropertyCategory::Network) updateNetworkConflictNotice(false);
            }
        });
        binding.applyToUi = [edit](const QString &val) { edit->setText(val); };
        binding.setEnabled = [edit](bool on) { edit->setEnabled(on); };
        editor = edit;
        rowBox->addWidget(edit, 1);
    }

    if (spec.key == QLatin1String("allow-list")) {
        auto *playersBtn = new ActionButton(tr("Allowlist / Players…"), "players");
        connect(playersBtn, &QPushButton::clicked, this, [this] { if (openPlayers) openPlayers(); });
        sectionButtons_.append(playersBtn);
        rowBox->addWidget(playersBtn);
    }

    auto *resetBtn = new ActionButton(tr("Reset"), "restart");
    resetBtn->setToolTip(tr("Reset %1 to default (%2)").arg(spec.key, spec.defaultValue.isEmpty() ? tr("empty") : spec.defaultValue));
    connect(resetBtn, &QPushButton::clicked, this, [this, spec] {
        if (auto *d = activeDraft()) {
            d->resetProperty(spec.key, schema_);
            syncControlsFromDraft();
            syncRawEditorFromDraft();
            updateDirtyBanner();
            updateNetworkConflictNotice(false);
        }
    });
    sectionButtons_.append(resetBtn);
    rowBox->addWidget(resetBtn);

    if (editor) {
        editor->setAccessibleName(spec.title);
        editor->setToolTip(tr("%1\nProperty key: %2\nDefault: %3").arg(
            spec.description, spec.key, spec.defaultValue.isEmpty() ? tr("(blank)") : spec.defaultValue));
    }

    const QString fullExplanation = QStringLiteral("[%1] %2%3")
        .arg(spec.key, spec.description, spec.performanceNote.isEmpty() ? QString{} : QStringLiteral(" %1").arg(spec.performanceNote));
    auto *rowWidget = new SettingsRow(spec.title, fullExplanation, controlWrap);
    rowWidget->setObjectName(QStringLiteral("row_%1").arg(spec.key));

    auto *holder = new QWidget;
    auto *holderLay = new QVBoxLayout(holder);
    holderLay->setContentsMargins(0, 0, 0, 0);
    holderLay->setSpacing(2);
    holderLay->addWidget(rowWidget);
    auto *errLbl = label({}, "caption");
    errLbl->setStyleSheet(QStringLiteral("color: #E07070;"));
    errLbl->hide();
    holderLay->addWidget(errLbl);

    binding.widget = editor;
    binding.rowContainer = holder;
    binding.errorLabel = errLbl;
    bindings_.insert(spec.key, binding);
    return holder;
}

QWidget *ConfigurationWorkspace::buildSchemaSection(const QString &sectionId,
                                                     const QString &title,
                                                     const QString &subtitle,
                                                     content::PropertyCategory category,
                                                     bool includePresets,
                                                     bool includeNetworkChecks)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);

    auto *page = new QWidget;
    page->setObjectName("pageRoot");
    page->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(10);

    if (includeNetworkChecks) {
        networkRuntimeInfo_ = label({}, "caption");
        networkRuntimeInfo_->setWordWrap(true);
        layout->addWidget(networkRuntimeInfo_);

        networkConflictNotice_ = new InlineNotice(NoticeTone::Info);
        networkConflictNotice_->setObjectName("configNetworkConflictNotice");
        layout->addWidget(networkConflictNotice_);
    }

    if (includePresets) {
        auto *presetCard = new ContentCard(tr("Performance presets & Optimizer advisor"),
            tr("Preview every proposed server.properties adjustment before applying it to your draft."));
        presetCard->setObjectName("configPresetsCard");
        sectionCards_.append(presetCard);
        auto *presetLayout = static_cast<QVBoxLayout *>(presetCard->layout());

        optimizerAdvisorLabel_ = label(tr("Checking Endstone Optimizer advisor status…"), "caption");
        optimizerAdvisorLabel_->setWordWrap(true);
        presetLayout->insertWidget(2, optimizerAdvisorLabel_);

        presetButtons_.clear();
        const ServerDefinition emptyDef;
        for (const auto &preset : content::performancePresets(emptyDef)) {
            auto *btn = new ActionButton(preset.name, "performance");
            btn->setObjectName(QStringLiteral("preset_%1").arg(preset.id));
            btn->setToolTip(preset.description);
            connect(btn, &QPushButton::clicked, this, [this, presetId = preset.id] {
                if (auto *srv = manager_.active()) {
                    for (const auto &p : content::performancePresets(srv->definition())) {
                        if (p.id == presetId) { openPresetPreview(p); return; }
                    }
                }
            });
            presetCard->addAction(btn);
            presetButtons_.append(btn);
            sectionButtons_.append(btn);
        }

        auto *optBtn = new ActionButton(tr("Apply Optimizer Advisor…"), "performance", true);
        optBtn->setObjectName("preset_optimizer");
        connect(optBtn, &QPushButton::clicked, this, [this] {
            auto *srv = manager_.active();
            if (!srv) return;
            for (const auto &p : content::performancePresets(srv->definition())) {
                if (p.id == QLatin1String("optimizer")) { openPresetPreview(p); return; }
            }
            QMessageBox::information(this, tr("No Optimizer Advisor report"),
                tr("Run Endstone Optimizer on this server first, or open Performance -> Optimization to generate a hardware advisor report."));
        });
        presetCard->addAction(optBtn);
        sectionButtons_.append(optBtn);

        auto *openOpt = new ActionButton(tr("Open Optimizer…"), "performance");
        connect(openOpt, &QPushButton::clicked, this, [this] { if (openOptimization) openOptimization(); });
        presetCard->addAction(openOpt);
        sectionButtons_.append(openOpt);

        layout->addWidget(presetCard);
    }

    auto *mainCard = new ContentCard(title, subtitle);
    mainCard->setObjectName(QStringLiteral("configCard_%1").arg(sectionId));
    sectionCards_.append(mainCard);
    auto *cardLayout = static_cast<QVBoxLayout *>(mainCard->layout());
    int insertPos = 2;

    if (includeNetworkChecks) {
        externalHostingCheck_ = new QCheckBox(tr("Accept external internet connections (NetherNet / remote clients)"));
        externalHostingCheck_->setObjectName("configExternalHostingCheck");
        externalHostingCheck_->setToolTip(tr("Warn when transport is nethernet and advertised server-public-ip is left blank. Local LAN-only hosts can leave this unchecked."));
        connect(externalHostingCheck_, &QCheckBox::toggled, this, [this](bool) { updateNetworkConflictNotice(false); });
        cardLayout->insertWidget(insertPos++, externalHostingCheck_);
    }

    QList<content::PropertySpec> advSpecs;
    const auto allSchema = content::serverPropertySchemaForVersion(QString{}, QString{});
    for (const auto &spec : allSchema) {
        if (spec.category != category) continue;
        if (spec.advanced) {
            advSpecs.append(spec);
        } else {
            cardLayout->insertWidget(insertPos++, buildControlRow(spec, page));
        }
    }

    if (includeNetworkChecks) {
        auto *probeBtn = new ActionButton(tr("Check live UDP ports"), "restart");
        probeBtn->setObjectName("configProbePortsButton");
        connect(probeBtn, &QPushButton::clicked, this, [this] { updateNetworkConflictNotice(true); });
        mainCard->addAction(probeBtn);
        sectionButtons_.append(probeBtn);

        auto *doctorBtn = new ActionButton(tr("Open Network Doctor…"), "search");
        doctorBtn->setObjectName("configOpenNetworkDoctorButton");
        connect(doctorBtn, &QPushButton::clicked, this, [this] {
            auto *srv = manager_.active();
            auto *d = activeDraft();
            if (!srv || !d) return;
            auto *dialog = new NetworkDoctorDialog(manager_, srv->definition(), content::properties(d->rawBytes()), theme_, animated_, this);
            dialog->notify = notify;
            dialog->applyPropertiesOverride = [this](const ServerProperties &updated) {
                if (auto *draft = activeDraft()) {
                    draft->setProperties(updated);
                    syncControlsFromDraft();
                    syncRawEditorFromDraft();
                    updateDirtyBanner();
                    updateNetworkConflictNotice(false);
                }
            };
            dialog->exec();
            dialog->deleteLater();
        });
        mainCard->addAction(doctorBtn);
        sectionButtons_.append(doctorBtn);

        auto *fwNote = label(tr("Note: editing server.properties does not configure your router port forwarding or Windows/Linux firewall rules. Use Network Doctor for guided setup."), "caption");
        fwNote->setWordWrap(true);
        cardLayout->insertWidget(insertPos++, fwNote);
    }

    auto *resetCat = new ActionButton(tr("Reset category defaults"), "restart");
    resetCat->setObjectName(QStringLiteral("resetCat_%1").arg(sectionId));
    connect(resetCat, &QPushButton::clicked, this, [this, category] { applyResetCategory(category); });
    mainCard->addAction(resetCat);
    sectionButtons_.append(resetCat);

    layout->addWidget(mainCard);

    if (!advSpecs.isEmpty()) {
        auto *advExpander = new ExpandableSection(tr("Advanced %1 settings").arg(content::categoryDisplayName(category)), false);
        advExpander->setObjectName(QStringLiteral("advSection_%1").arg(sectionId));
        for (const auto &spec : advSpecs)
            advExpander->bodyLayout()->addWidget(buildControlRow(spec, page));
        sectionExpanders_.append(advExpander);
        layout->addWidget(advExpander);
    }

    layout->addStretch();
    scroll->setWidget(page);
    return scroll;
}

QWidget *ConfigurationWorkspace::buildAdvancedSection()
{
    auto *page = new QWidget;
    page->setObjectName("pageRoot");
    page->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 6, 2, 12);
    layout->setSpacing(8);

    duplicateNotice_ = new InlineNotice(NoticeTone::Warning);
    duplicateNotice_->setObjectName("configDuplicateNotice");
    duplicateNotice_->hide();
    layout->addWidget(duplicateNotice_);

    auto *tools = new QHBoxLayout;
    tools->setSpacing(6);
    rawFindInput_ = new QLineEdit;
    rawFindInput_->setObjectName("configRawFindInput");
    rawFindInput_->setPlaceholderText(tr("Find text or property key in raw server.properties…"));
    auto *findNext = new ActionButton(tr("Find next"), "search");
    auto *replaceAll = new ActionButton(tr("Replace…"), "configuration");
    auto *copyMasked = new ActionButton(tr("Copy masked"), "files");
    auto *pluginBtn = new ActionButton(tr("Plugin config…"), "plugins");
    pluginBtn->setObjectName("configOpenPluginFileButton");
    auto *filesBtn = new ActionButton(tr("All server files…"), "files");
    rawCursorLabel_ = label(tr("Line 1 · col 1"), "caption");

    connect(findNext, &QPushButton::clicked, this, [this] {
        if (!rawEditor_ || rawFindInput_->text().isEmpty()) return;
        if (!rawEditor_->find(rawFindInput_->text())) {
            rawEditor_->moveCursor(QTextCursor::Start);
            rawEditor_->find(rawFindInput_->text());
        }
    });
    connect(replaceAll, &QPushButton::clicked, this, [this] {
        if (!rawEditor_ || rawFindInput_->text().isEmpty()) return;
        bool ok = false;
        const auto rep = QInputDialog::getText(this, tr("Replace all matches"),
            tr("Replace \"%1\" with:").arg(rawFindInput_->text()), QLineEdit::Normal, {}, &ok);
        if (!ok) return;
        auto cur = rawEditor_->textCursor();
        cur.beginEditBlock();
        cur.select(QTextCursor::Document);
        cur.insertText(rawEditor_->toPlainText().replace(rawFindInput_->text(), rep));
        cur.endEditBlock();
    });
    connect(copyMasked, &QPushButton::clicked, this, [this] {
        if (auto *d = activeDraft()) {
            QApplication::clipboard()->setText(content::maskedPreview(d->rawBytes()));
            if (notify) notify(tr("Copied configuration with sensitive credential lines masked."));
        }
    });
    connect(pluginBtn, &QPushButton::clicked, this, [this] { openPluginFile(); });
    connect(filesBtn, &QPushButton::clicked, this, [this] { if (openAdvancedFiles) openAdvancedFiles(); });

    for (auto *btn : {findNext, replaceAll, copyMasked, pluginBtn, filesBtn})
        sectionButtons_.append(btn);

    tools->addWidget(rawFindInput_, 1);
    tools->addWidget(findNext);
    tools->addWidget(replaceAll);
    tools->addWidget(copyMasked);
    tools->addWidget(pluginBtn);
    tools->addWidget(filesBtn);
    tools->addWidget(rawCursorLabel_);
    layout->addLayout(tools);

    auto *editor = new RawCodeEditor;
    editor->setObjectName("configRawEditor");
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    editor->setGutterTheme(theme_);
    new PropertiesHighlighter(editor->document());
    rawEditor_ = editor;
    updateRawGutterTheme_ = [editor](const Theme &t) { editor->setGutterTheme(t); };

    connect(rawEditor_, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        if (!rawEditor_ || !rawCursorLabel_) return;
        const auto cur = rawEditor_->textCursor();
        rawCursorLabel_->setText(tr("Line %1 · col %2").arg(cur.blockNumber() + 1).arg(cur.positionInBlock() + 1));
    });
    connect(rawEditor_, &QPlainTextEdit::textChanged, this, [this] {
        if (updatingUi_ || !rawEditor_) return;
        auto *d = activeDraft();
        if (!d) return;
        const QByteArray bytes = preserveLineEndings(rawEditor_->toPlainText().toUtf8(), d->originalFile().original);
        d->setRawBytes(bytes);
        if (d->rawParseError().isEmpty()) {
            syncControlsFromDraft();
        }
        updateDirtyBanner();
        updateNetworkConflictNotice(false);
    });

    layout->addWidget(rawEditor_, 1);

    rawValidationLabel_ = label(tr("Comments, blank lines, unknown properties, BOM and CRLF/LF line endings are preserved."), "caption");
    rawValidationLabel_->setWordWrap(true);
    layout->addWidget(rawValidationLabel_);

    if (!pluginHelper_) pluginHelper_ = new ConfigurationPage(manager_);
    return page;
}

void ConfigurationWorkspace::ensureSection(const QString &id)
{
    if (id == QLatin1String("general") && !generalScroll_) {
        generalScroll_ = static_cast<QScrollArea *>(buildSchemaSection(QStringLiteral("general"),
            tr("General server settings"),
            tr("Server identity, world selection and player permissions stored in server.properties."),
            content::PropertyCategory::General, false, false));
        stack_->addWidget(generalScroll_);
    } else if (id == QLatin1String("gameplay") && !gameplayScroll_) {
        gameplayScroll_ = static_cast<QScrollArea *>(buildSchemaSection(QStringLiteral("gameplay"),
            tr("Gameplay & simulation mechanics"),
            tr("Adjust player mechanics, distances, cheats and pack enforcement."),
            content::PropertyCategory::Gameplay, false, false));
        stack_->addWidget(gameplayScroll_);
    } else if (id == QLatin1String("network") && !networkScroll_) {
        networkScroll_ = static_cast<QScrollArea *>(buildSchemaSection(QStringLiteral("network"),
            tr("Network, Xbox Live auth & NetherNet"),
            tr("Configure UDP ports, online authentication, LAN discovery and NetherNet advertised public IP."),
            content::PropertyCategory::Network, false, true));
        stack_->addWidget(networkScroll_);
    } else if (id == QLatin1String("performance") && !performanceScroll_) {
        performanceScroll_ = static_cast<QScrollArea *>(buildSchemaSection(QStringLiteral("performance"),
            tr("Performance, compression & threading"),
            tr("Adjust BDS thread workers, view/tick limits and packet compression codecs."),
            content::PropertyCategory::Performance, true, false));
        stack_->addWidget(performanceScroll_);
    } else if (id == QLatin1String("gamerules") && !gamerules_) {
        gamerules_ = new GamerulesPage(manager_);
        gamerules_->setAppearance(theme_, animated_);
        gamerules_->startServer = [this] {
            if (auto *srv = manager_.active(); srv && srv->canStart()) srv->start();
        };
        stack_->addWidget(gamerules_);
    } else if (id == QLatin1String("advanced") && !advancedHost_) {
        advancedHost_ = buildAdvancedSection();
        stack_->addWidget(advancedHost_);
    }
}

void ConfigurationWorkspace::switchTab(const QString &id)
{
    ensureSection(id);
    QWidget *target = generalScroll_;
    if (id == QLatin1String("gameplay") && gameplayScroll_) target = gameplayScroll_;
    else if (id == QLatin1String("network") && networkScroll_) target = networkScroll_;
    else if (id == QLatin1String("performance") && performanceScroll_) target = performanceScroll_;
    else if (id == QLatin1String("gamerules") && gamerules_) target = gamerules_;
    else if (id == QLatin1String("advanced") && advancedHost_) target = advancedHost_;
    if (target)
        PageTransition::transitionTo(stack_, target, animated_, MotionController::Scope::PageTransition,
                                     design::motion::workspaceTab().distancePx);

    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
}

void ConfigurationWorkspace::openSection(const QString &section)
{
    tabs_->setCurrentId(section, false);
    if (tabs_->currentId() == section)
        switchTab(section);
}

void ConfigurationWorkspace::openPluginFile(const QString &relativePath)
{
    if (!pluginHelper_) pluginHelper_ = new ConfigurationPage(manager_);
    if (!relativePath.isEmpty()) pluginHelper_->edit(relativePath);
    else pluginHelper_->openPluginFile();
}

QString ConfigurationWorkspace::currentSection() const
{
    return tabs_->currentId();
}

void ConfigurationWorkspace::syncControlsFromDraft()
{
    updatingUi_ = true;
    const auto *d = activeDraft();
    const auto *srv = manager_.active();
    const bool hasServer = srv != nullptr && d != nullptr;
    const QString bdsVer = srv ? srv->definition().minecraft : QString{};
    const QString loader = srv ? content::loaderKeyForServer(srv->definition()) : QString{};

    for (auto it = bindings_.begin(); it != bindings_.end(); ++it) {
        auto &b = it.value();
        const bool supported = !hasServer || content::isPropertySupported(b.spec, bdsVer, loader);
        if (b.rowContainer) b.rowContainer->setVisible(supported);
        b.setEnabled(hasServer && supported);
        if (d) {
            const QString val = d->propertyValue(b.spec.key, b.spec.defaultValue);
            b.applyToUi(val);
            const QString err = content::validatePropertyValue(b.spec, val);
            if (b.errorLabel) {
                b.errorLabel->setText(err);
                b.errorLabel->setVisible(!err.isEmpty());
            }
            controls::setValidationState(b.widget, err.isEmpty() ? QString{} : QStringLiteral("error"));
        } else {
            if (b.errorLabel) b.errorLabel->hide();
            controls::setValidationState(b.widget, {});
        }
    }

    if (optimizerAdvisorLabel_) {
        if (!srv) {
            optimizerAdvisorLabel_->setText(tr("Select an Endstone server to check advisor reports."));
        } else {
            const auto report = latestOptimizerAdvisor(srv->definition());
            optimizerAdvisorLabel_->setText(report.file.isEmpty()
                ? tr("No hardware advisor report detected under plugins/optimizer/reports/. Standard presets remain available.")
                : tr("Latest advisor report found (%1). Click Apply Optimizer Advisor to inspect its exact changes.").arg(QFileInfo(report.file).fileName()));
        }
    }

    if (networkRuntimeInfo_) {
        networkRuntimeInfo_->setText(srv
            ? tr("Active runtime: %1 · Only runtime-supported transports and options are shown.").arg(loaderLabel(srv->definition()))
            : tr("Select a server to inspect loader and Bedrock version network support."));
    }
    updatingUi_ = false;
}

void ConfigurationWorkspace::syncRawEditorFromDraft()
{
    if (!rawEditor_) return;
    updatingUi_ = true;
    const auto *d = activeDraft();
    rawEditor_->setEnabled(d != nullptr);
    if (d) {
        const QString text = QString::fromUtf8(d->rawBytes());
        if (rawEditor_->toPlainText() != text) {
            const int pos = rawEditor_->textCursor().position();
            rawEditor_->setPlainText(text);
            auto cur = rawEditor_->textCursor();
            cur.setPosition((std::min)(pos, int(text.size())));
            rawEditor_->setTextCursor(cur);
        }
    } else {
        rawEditor_->clear();
    }
    updatingUi_ = false;
}

void ConfigurationWorkspace::updateDirtyBanner()
{
    const auto *d = activeDraft();
    auto *srv = manager_.active();
    const bool hasChanges = d && d->hasUnsavedChanges();
    const QString parseErr = d ? d->rawParseError() : QString{};
    const bool wasHidden = dirtyBar_->isHidden();
    const bool shouldShow = hasChanges || !parseErr.isEmpty();
    dirtyBar_->setVisible(shouldShow);
    if (shouldShow && wasHidden && isVisible() && animated_
        && MotionController::instance().shouldAnimateWidget(dirtyBar_, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().fade(dirtyBar_, 0.0, 1.0, MotionController::Scope::MicroInteraction, 160, QStringLiteral("dirtyBarIn"));
    }
    if (rawEditor_)
        controls::setValidationState(rawEditor_, parseErr.isEmpty() ? QString{} : QStringLiteral("error"));

    if (dirtyBar_->isVisible()) {
        const int count = d ? d->dirtyCount(schema_) : 0;
        dirtyBadge_->setBadge(parseErr.isEmpty() ? tr("%1 unsaved").arg(count) : tr("Validation error"),
                              parseErr.isEmpty() ? NoticeTone::Accent : NoticeTone::Error);
        dirtyText_->setText(parseErr.isEmpty()
            ? tr("%1 modified setting(s) pending in draft for %2.").arg(count).arg(srv ? srv->definition().name : tr("server"))
            : parseErr);
        reviewSaveBtn_->setEnabled(parseErr.isEmpty() && srv && !savingInProgress_);
        saveRestartBtn_->setEnabled(parseErr.isEmpty() && srv && srv->canRestart() && !savingInProgress_);
        discardBtn_->setEnabled(hasChanges && !savingInProgress_);
    }

    const bool pendingRestart = srv && pendingRestartChanges_.contains(srv->definition().id);
    restartNotice_->setVisible(pendingRestart);
    if (pendingRestart && srv) {
        const int count = pendingRestartChanges_.value(srv->definition().id).size();
        restartNotice_->setNotice(NoticeTone::Warning, tr("Restart required for %1").arg(srv->definition().name),
            tr("%1 saved configuration change(s) are written to server.properties and take effect on the next server restart.").arg(count));
        restartNotice_->setActions(srv->canRestart() ? tr("Restart server now…") : QString{}, [this, srv] {
            if (!srv || !srv->canRestart()) return;
            const auto players = srv->companion().onlinePlayers();
            const auto msg = (players && *players > 0)
                ? tr("%1 currently has %2 connected player(s). Gracefully restart now?").arg(srv->definition().name).arg(*players)
                : tr("Gracefully restart %1 to apply saved configuration changes?").arg(srv->definition().name);
            if (QMessageBox::question(this, tr("Restart server"), msg, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                srv->restart();
                pendingRestartChanges_.remove(srv->definition().id);
                updateDirtyBanner();
            }
        });
    }

    const bool extChanged = srv && externalChangedServers_.contains(srv->definition().id);
    externalNotice_->setVisible(extChanged);
    if (extChanged && srv) {
        externalNotice_->setNotice(NoticeTone::Warning, tr("External modification detected"),
            tr("server.properties on disk was modified outside Endstone Manager. Your unsaved draft is preserved."));
        externalNotice_->setActions(tr("Reload from disk"), [this] {
            if (auto *s = manager_.active()) {
                const auto disk = content::readConfig(s->definition().directory, QStringLiteral("server.properties"), true);
                if (auto *draft = activeDraft()) {
                    draft->load(s->definition(), disk);
                    externalChangedServers_.remove(s->definition().id);
                    syncControlsFromDraft();
                    syncRawEditorFromDraft();
                    updateDirtyBanner();
                    updateNetworkConflictNotice(false);
                }
            }
        }, tr("Keep draft"), [this] {
            if (auto *s = manager_.active()) {
                externalChangedServers_.remove(s->definition().id);
                updateDirtyBanner();
            }
        });
    }

    if (duplicateNotice_ && d) {
        const auto dups = d->duplicateKeys();
        duplicateNotice_->setVisible(!dups.isEmpty());
        if (!dups.isEmpty()) {
            QStringList names;
            for (const auto &dup : dups) names.append(dup.key);
            duplicateNotice_->setNotice(NoticeTone::Warning, tr("Duplicate property keys detected"),
                tr("Multiple active lines exist for: %1. Resolve duplicates cleanly before saving so intent is unambiguous.").arg(names.join(QStringLiteral(", "))));
            duplicateNotice_->setActions(tr("Resolve duplicates…"), [this] { resolveDuplicatesDialog(); });
        }
    }

    if (rawValidationLabel_ && d) {
        rawValidationLabel_->setText(parseErr.isEmpty()
            ? tr("Syntax valid · Comments, blank lines, unknown properties, BOM and line endings are preserved.")
            : parseErr);
    }
}

void ConfigurationWorkspace::updateNetworkConflictNotice(bool probeSockets)
{
    if (!networkConflictNotice_) return;
    const auto *srv = manager_.active();
    const auto *d = activeDraft();
    if (!srv || !d) {
        networkConflictNotice_->setNotice(NoticeTone::Muted, tr("No active server"),
            tr("Select a managed server to run port conflict and NetherNet configuration checks."));
        networkConflictNotice_->clearActions();
        return;
    }

    const auto props = content::properties(d->rawBytes());
    const bool extHost = externalHostingCheck_ && externalHostingCheck_->isChecked();
    const auto findings = content::checkPortConflicts(srv->definition(), props, manager_.servers(), extHost, probeSockets);
    if (findings.isEmpty()) {
        networkConflictNotice_->setNotice(NoticeTone::Accent, tr("Network settings look healthy"),
            tr("No port overlaps or missing NetherNet public address issues detected across registered servers."));
        networkConflictNotice_->clearActions();
        return;
    }

    auto maxTone = NoticeTone::Info;
    QStringList lines;
    for (const auto &f : findings) {
        lines.append(QStringLiteral("• %1").arg(f.message));
        if (f.severity == content::PortConflictFinding::Severity::ConfirmedActive)
            maxTone = NoticeTone::Error;
        else if (f.severity == content::PortConflictFinding::Severity::PotentialOffline && maxTone != NoticeTone::Error)
            maxTone = NoticeTone::Warning;
    }
    networkConflictNotice_->setNotice(maxTone, tr("Network & NetherNet diagnostics (%1)").arg(findings.size()), lines.join('\n'));
    networkConflictNotice_->clearActions();
}

void ConfigurationWorkspace::updateSearchResults()
{
    lastSearchMatches_.clear();
    while (QLayoutItem *item = searchResultsLayout_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const QString query = searchInput_->text().trimmed();
    if (query.isEmpty()) {
        searchResultsBar_->hide();
        return;
    }

    lastSearchMatches_ = content::searchSchema(schema_, query);
    if (lastSearchMatches_.isEmpty()) {
        searchResultsLayout_->addWidget(label(tr("No matching server.properties keys found for \"%1\".").arg(query), "caption"));
        searchResultsLayout_->addStretch();
        searchResultsBar_->show();
        return;
    }

    const int shown = (std::min)(8, int(lastSearchMatches_.size()));
    for (int i = 0; i < shown; ++i) {
        const auto &spec = lastSearchMatches_.at(i);
        auto *chip = new ActionButton(QStringLiteral("%1 (%2) · %3").arg(spec.title, spec.key, content::categoryDisplayName(spec.category)));
        chip->setAppearance(theme_, animated_);
        connect(chip, &QPushButton::clicked, this, [this, key = spec.key] { navigateToSetting(key); });
        searchResultsLayout_->addWidget(chip);
    }
    searchResultsLayout_->addStretch();
    searchResultsBar_->show();
}

void ConfigurationWorkspace::navigateToSetting(const QString &key)
{
    for (const auto &spec : schema_) {
        if (spec.key != key) continue;
        QString tab = QStringLiteral("general");
        if (spec.category == content::PropertyCategory::Gameplay) tab = QStringLiteral("gameplay");
        else if (spec.category == content::PropertyCategory::Network) tab = QStringLiteral("network");
        else if (spec.category == content::PropertyCategory::Performance) tab = QStringLiteral("performance");
        openSection(tab);
        if (bindings_.contains(key)) {
            const auto &b = bindings_.value(key);
            if (spec.advanced) {
                for (auto *exp : sectionExpanders_) {
                    if (exp && exp->isAncestorOf(b.rowContainer)) exp->setExpanded(true);
                }
            }
            if (b.widget) b.widget->setFocus();
        }
        return;
    }
}

void ConfigurationWorkspace::updateWatcher()
{
    if (!watcher_) return;
    const auto files = watcher_->files();
    if (!files.isEmpty()) watcher_->removePaths(files);
    if (!isVisible()) return;
    if (auto *srv = manager_.active()) {
        const QString path = QDir(srv->definition().directory).filePath(QStringLiteral("server.properties"));
        if (QFileInfo::exists(path) && !QFileInfo(path).isSymLink())
            watcher_->addPath(path);
    }
}

void ConfigurationWorkspace::checkExternalModification()
{
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d || savingInProgress_) return;
    const auto disk = content::readConfig(srv->definition().directory, QStringLiteral("server.properties"), true);
    if (disk.exists != d->originalFile().exists || disk.original != d->originalFile().original) {
        if (!d->hasUnsavedChanges()) {
            d->load(srv->definition(), disk);
            externalChangedServers_.remove(srv->definition().id);
            syncControlsFromDraft();
            syncRawEditorFromDraft();
        } else {
            externalChangedServers_.insert(srv->definition().id);
        }
        updateDirtyBanner();
    }
    updateWatcher();
}

void ConfigurationWorkspace::openReviewAndSaveDialog(bool restartAfterSave)
{
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d) return;
    if (!d->rawParseError().isEmpty()) {
        QMessageBox::warning(this, tr("Fix validation errors"), d->rawParseError());
        return;
    }
    if (!d->duplicateKeys().isEmpty()) {
        resolveDuplicatesDialog();
        return;
    }
    if (!d->hasUnsavedChanges()) return;

    const auto diff = d->computeDiff(schema_);
    const auto conflicts = content::checkPortConflicts(srv->definition(), content::properties(d->rawBytes()),
        manager_.servers(), externalHostingCheck_ && externalHostingCheck_->isChecked(), true);

    QDialog dialog(this);
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Confirmation);
    dialog.setWindowTitle(tr("Review configuration changes · %1").arg(srv->definition().name));
    dialog.resize(840, 520);
    auto *layout = new QVBoxLayout(&dialog);

    if (!conflicts.isEmpty()) {
        QStringList msg;
        for (const auto &c : conflicts) msg.append(c.message);
        auto *warn = new InlineNotice(NoticeTone::Warning);
        warn->setNotice(NoticeTone::Warning, tr("Port & network checks"), msg.join('\n'));
        warn->setAppearance(theme_, false);
        layout->addWidget(warn);
    }

    auto *table = new QTableWidget(diff.size(), 6);
    table->setHorizontalHeaderLabels({tr("Apply"), tr("Category / Setting"), tr("Property Key"), tr("Before"), tr("After"), tr("Notes")});
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);

    QList<QCheckBox *> checks;
    for (int i = 0; i < diff.size(); ++i) {
        const auto &entry = diff.at(i);
        auto *chk = new QCheckBox;
        chk->setChecked(true);
        checks.append(chk);
        table->setCellWidget(i, 0, chk);
        table->setItem(i, 1, new QTableWidgetItem(QStringLiteral("%1 · %2").arg(content::categoryDisplayName(entry.category), entry.title)));
        table->setItem(i, 2, new QTableWidgetItem(entry.key));
        table->setItem(i, 3, new QTableWidgetItem(entry.beforeValue));
        table->setItem(i, 4, new QTableWidgetItem(entry.afterValue));
        QString note = entry.restartRequirement == content::RestartRequirement::NewWorldOnly
            ? tr("Applies to new worlds only")
            : tr("Applies on restart");
        if (!entry.securityNote.isEmpty()) note += QStringLiteral(" · ") + entry.securityNote;
        if (!entry.validationError.isEmpty()) note = entry.validationError;
        table->setItem(i, 5, new QTableWidgetItem(note));
    }
    layout->addWidget(table, 1);

    if (diff.isEmpty()) {
        layout->addWidget(label(tr("Formatting, comment, or whitespace-only change in raw server.properties."), "caption"));
    }

    const auto statusMsg = srv->busy() && !restartAfterSave
        ? tr("Note: %1 is currently running. Saved changes will write safely if unmodified on disk, or use Save & Restart.").arg(srv->definition().name)
        : tr("Writes atomically via ContentTransaction with rollback history.");
    auto *hint = label(statusMsg, "caption");
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    if (restartAfterSave) {
        if (auto *btn = buttons->button(QDialogButtonBox::Save)) btn->setText(tr("Save && Restart"));
    }
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) return;

    QByteArray toCommit = d->rawBytes();
    QStringList committedKeys;
    if (!diff.isEmpty()) {
        ServerProperties revertedChanges;
        QSet<QString> dropNewKeys;
        const auto origProps = content::properties(d->originalFile().original);
        for (int i = 0; i < diff.size(); ++i) {
            const auto &key = diff.at(i).key;
            if (checks.at(i)->isChecked()) {
                committedKeys.append(key);
            } else if (origProps.contains(key)) {
                revertedChanges.insert(key, origProps.value(key));
            } else {
                dropNewKeys.insert(key);
            }
        }
        if (!revertedChanges.isEmpty())
            toCommit = content::patchProperties(toCommit, revertedChanges);
        if (!dropNewKeys.isEmpty()) {
            const auto lines = QString::fromUtf8(toCommit).split('\n');
            QStringList kept;
            kept.reserve(lines.size());
            for (const auto &line : lines) {
                const auto trimmed = line.trimmed();
                const int eq = line.indexOf('=');
                if (!trimmed.startsWith('#') && !trimmed.startsWith(';') && eq > 0 && dropNewKeys.contains(line.left(eq).trimmed()))
                    continue;
                kept.append(line);
            }
            toCommit = kept.join('\n').toUtf8();
        }
    }

    const QString err = executeSaveCommit(srv->definition(), d->originalFile(), toCommit, committedKeys, restartAfterSave);
    if (!err.isEmpty())
        QMessageBox::warning(this, tr("Save failed"), err);
}

QString ConfigurationWorkspace::executeSaveCommit(const ServerDefinition &server,
                                                  const content::ConfigFile &original,
                                                  const QByteArray &updated,
                                                  const QStringList &changedKeys,
                                                  bool restartAfterSave)
{
    savingInProgress_ = true;
    if (reviewSaveBtn_) reviewSaveBtn_->setLoading(true);
    updateDirtyBanner();

    const QString err = content::commitConfig(server, QStringLiteral("server.properties"), original, updated);
    savingInProgress_ = false;
    if (reviewSaveBtn_) reviewSaveBtn_->setLoading(false);
    if (!err.isEmpty()) {
        updateDirtyBanner();
        return err;
    }

    content::recordConfigRevision(server.directory, server, QStringLiteral("server.properties"),
        changedKeys, original.original, QStringLiteral("Saved"),
        restartAfterSave ? QStringLiteral("Restart requested") : QStringLiteral("Pending restart"));

    // Update ServerDefinition cached ports when changed
    const auto savedProps = content::properties(updated);
    const int p4 = savedProps.value(QStringLiteral("server-port"), QString::number(server.port)).toInt();
    const int p6 = savedProps.value(QStringLiteral("server-portv6"), QString::number(server.ipv6Port)).toInt();
    if (p4 > 0 && p6 > 0 && (p4 != server.port || p6 != server.ipv6Port)) {
        auto updatedDef = server;
        updatedDef.port = p4;
        updatedDef.ipv6Port = p6;
        manager_.store(updatedDef);
    }

    const auto diskFile = content::readConfig(server.directory, QStringLiteral("server.properties"), true);
    if (drafts_.contains(server.id)) {
        auto &d = drafts_[server.id];
        if (updated == d.rawBytes()) {
            d.load(server, diskFile);
        } else {
            // Re-base original while preserving any unchecked changes in draft
            content::ConfigFile rebased = diskFile;
            const QByteArray currentDraft = d.rawBytes();
            d.load(server, rebased);
            d.setRawBytes(currentDraft);
        }
    }
    externalChangedServers_.remove(server.id);

    if (restartAfterSave) {
        if (auto *srv = manager_.find(server.id); srv && srv->canRestart()) {
            const auto players = srv->companion().onlinePlayers();
            const int playerCount = players.value_or(0);
            const bool skipPrompt = qEnvironmentVariable("QT_QPA_PLATFORM") == QLatin1String("offscreen");
            if (skipPrompt || playerCount == 0
                || QMessageBox::question(this, tr("Confirm restart"),
                       tr("%1 player(s) are connected. Restart %2 now?").arg(playerCount).arg(server.name),
                       QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                srv->restart();
                pendingRestartChanges_.remove(server.id);
            } else {
                ServerProperties merged = pendingRestartChanges_.value(server.id);
                for (const auto &k : changedKeys) merged.insert(k, savedProps.value(k));
                pendingRestartChanges_.insert(server.id, merged);
            }
        }
    } else {
        if (auto *srv = manager_.find(server.id); srv && srv->state() == ServerProcess::State::Online) {
            ServerProperties merged = pendingRestartChanges_.value(server.id);
            for (const auto &k : changedKeys) merged.insert(k, savedProps.value(k));
            pendingRestartChanges_.insert(server.id, merged);
        }
    }

    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
    updateWatcher();
    SoundManager::feedback(this, "content/saved");
    if (notify) notify(tr("Saved server.properties for %1.").arg(server.name));
    return {};
}

void ConfigurationWorkspace::openPresetPreview(const content::ConfigPreset &preset)
{
    auto *d = activeDraft();
    auto *srv = manager_.active();
    if (!d || !srv) return;

    QDialog dialog(this);
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Utility);
    dialog.setWindowTitle(tr("Apply preset: %1").arg(preset.name));
    dialog.resize(620, 420);
    auto *lay = new QVBoxLayout(&dialog);
    auto *desc = label(QStringLiteral("%1\nSource: %2").arg(preset.description, preset.sourceNote), "caption");
    desc->setWordWrap(true);
    lay->addWidget(desc);

    auto *tbl = new QTableWidget(preset.values.size(), 3);
    tbl->setHorizontalHeaderLabels({tr("Property"), tr("Current draft"), tr("Preset value")});
    tbl->verticalHeader()->setVisible(false);
    tbl->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    int r = 0;
    for (auto it = preset.values.cbegin(); it != preset.values.cend(); ++it, ++r) {
        tbl->setItem(r, 0, new QTableWidgetItem(it.key()));
        tbl->setItem(r, 1, new QTableWidgetItem(d->propertyValue(it.key(), tr("(default)"))));
        tbl->setItem(r, 2, new QTableWidgetItem(it.value()));
    }
    lay->addWidget(tbl, 1);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    connect(btns->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    lay->addWidget(btns);

    if (dialog.exec() != QDialog::Accepted) return;
    d->setProperties(preset.values);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
}

void ConfigurationWorkspace::resolveDuplicatesDialog()
{
    auto *d = activeDraft();
    if (!d || d->duplicateKeys().isEmpty()) return;

    QDialog dialog(this);
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Utility);
    dialog.setWindowTitle(tr("Resolve duplicate keys in server.properties"));
    dialog.resize(620, 380);
    auto *lay = new QVBoxLayout(&dialog);
    auto *hint = label(tr("Choose which value to retain for each duplicated key. Comments and unrelated keys stay intact."), "caption");
    hint->setWordWrap(true);
    lay->addWidget(hint);

    QList<QPair<QString, QComboBox *>> choices;
    for (const auto &dup : d->duplicateKeys()) {
        auto *row = new QHBoxLayout;
        row->addWidget(label(QStringLiteral("%1 (lines %2)").arg(dup.key).arg(dup.lineNumbers.size()), "smallStrong"));
        auto *combo = new QComboBox;
        for (const auto &v : dup.values) combo->addItem(v);
        if (!dup.values.isEmpty()) combo->setCurrentIndex(dup.values.size() - 1);
        row->addWidget(combo, 1);
        lay->addLayout(row);
        choices.append({dup.key, combo});
    }
    lay->addStretch();

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(btns, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    lay->addWidget(btns);
    if (dialog.exec() != QDialog::Accepted) return;

    QMap<QString, QString> resolved;
    for (const auto &c : choices) resolved.insert(c.first, c.second->currentText());
    d->resolveDuplicates(resolved);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
}

void ConfigurationWorkspace::applyResetCategory(content::PropertyCategory category)
{
    auto *d = activeDraft();
    if (!d) return;
    if (qEnvironmentVariable("QT_QPA_PLATFORM") != QLatin1String("offscreen")) {
        if (QMessageBox::question(this, tr("Reset category defaults"),
                tr("Preview reset: restore %1 settings to Bedrock defaults? Unknown keys and other categories stay untouched.")
                    .arg(content::categoryDisplayName(category)),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
    }
    d->resetCategory(category, schema_);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
}

void ConfigurationWorkspace::openHistoryDialog()
{
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d) return;
    const auto revisions = content::loadConfigHistory(srv->definition().directory);

    QDialog dialog(this);
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Utility);
    dialog.setWindowTitle(tr("Configuration revision history · %1").arg(srv->definition().name));
    dialog.resize(720, 440);
    auto *lay = new QVBoxLayout(&dialog);
    if (revisions.isEmpty()) {
        lay->addWidget(label(tr("No saved configuration revisions recorded yet for this server."), "caption"));
        auto *closeBtns = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(closeBtns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        lay->addWidget(closeBtns);
        dialog.exec();
        return;
    }

    auto *tbl = new QTableWidget(revisions.size(), 4);
    tbl->setHorizontalHeaderLabels({tr("Timestamp (UTC)"), tr("Revision"), tr("Changed keys"), tr("Status")});
    tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
    tbl->setSelectionMode(QAbstractItemView::SingleSelection);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->verticalHeader()->setVisible(false);
    tbl->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for (int i = 0; i < revisions.size(); ++i) {
        const auto &rev = revisions.at(i);
        tbl->setItem(i, 0, new QTableWidgetItem(rev.timestamp.toString(Qt::ISODate)));
        tbl->setItem(i, 1, new QTableWidgetItem(rev.id));
        tbl->setItem(i, 2, new QTableWidgetItem(rev.summary));
        tbl->setItem(i, 3, new QTableWidgetItem(rev.status));
    }
    tbl->selectRow(0);
    lay->addWidget(tbl, 1);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::RestoreDefaults | QDialogButtonBox::Close);
    if (auto *rBtn = btns->button(QDialogButtonBox::RestoreDefaults)) rBtn->setText(tr("Preview & Restore…"));
    connect(btns->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    lay->addWidget(btns);

    if (dialog.exec() != QDialog::Accepted || tbl->currentRow() < 0) return;
    const auto &chosen = revisions.at(tbl->currentRow());
    QString err;
    const QByteArray bytes = content::readConfigRevisionBytes(srv->definition().directory, chosen.id, &err);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, tr("Revision unavailable"), err);
        return;
    }
    d->setRawBytes(bytes);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    openReviewAndSaveDialog(false);
}

void ConfigurationWorkspace::showImportExportMenu()
{
    auto *srv = manager_.active();
    if (!srv) return;
    QMenu menu(this);
    menu.setObjectName("configImportExportMenu");
    menu.addAction(tr("Export complete server.properties (masked secrets)…"), this, [this] {
        auto *d = activeDraft();
        if (!d) return;
        const QString path = QFileDialog::getSaveFileName(this, tr("Export server.properties"),
            QDir::homePath() + "/server.properties", tr("Properties (*.properties)"));
        if (!path.isEmpty()) content::saveBytes(path, content::exportProperties(*d, {}, false));
    });
    menu.addAction(tr("Export selected settings…"), this, &ConfigurationWorkspace::exportSelectedDialog);
    menu.addAction(tr("Import server.properties into draft…"), this, &ConfigurationWorkspace::importPropertiesFromFile);
    menu.addAction(tr("Copy settings from another registered server…"), this, &ConfigurationWorkspace::copyFromOtherServer);
    menu.addSeparator();
    menu.addAction(tr("Open Advanced file browser…"), this, [this] { if (openAdvancedFiles) openAdvancedFiles(); });
    menu.exec(importExportButton_->mapToGlobal(QPoint(0, importExportButton_->height())));
}

void ConfigurationWorkspace::exportSelectedDialog()
{
    auto *d = activeDraft();
    if (!d) return;
    QDialog dialog(this);
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Utility);
    dialog.setWindowTitle(tr("Export selected settings"));
    dialog.resize(460, 420);
    auto *lay = new QVBoxLayout(&dialog);
    QList<QPair<QString, QCheckBox *>> boxes;
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *inner = new QWidget;
    auto *inLay = new QVBoxLayout(inner);
    for (const auto &spec : schema_) {
        if (content::isSensitiveKeyName(spec.key)) continue;
        auto *cb = new QCheckBox(QStringLiteral("%1 (%2)").arg(spec.title, spec.key));
        cb->setChecked(true);
        inLay->addWidget(cb);
        boxes.append({spec.key, cb});
    }
    inLay->addStretch();
    scroll->setWidget(inner);
    lay->addWidget(scroll, 1);
    auto *btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(btns, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    lay->addWidget(btns);
    if (dialog.exec() != QDialog::Accepted) return;

    QStringList keys;
    for (const auto &b : boxes) if (b.second->isChecked()) keys.append(b.first);
    const QString path = QFileDialog::getSaveFileName(this, tr("Save selected properties"),
        QDir::homePath() + "/selected.properties", tr("Properties (*.properties)"));
    if (!path.isEmpty()) content::saveBytes(path, content::exportProperties(*d, keys, false));
}

void ConfigurationWorkspace::importPropertiesFromFile()
{
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Import server.properties"),
        srv->definition().directory, tr("Properties (*.properties *.txt)"));
    if (path.isEmpty()) return;
    const QByteArray bytes = content::boundedRead(path, 2 * 1024 * 1024);
    const auto plan = content::planImportProperties(bytes, srv->definition());
    if (!plan.error.isEmpty()) {
        QMessageBox::warning(this, tr("Import rejected"), plan.error);
        return;
    }
    const QString skipped = plan.skippedProtectedKeys.isEmpty() ? tr("None") : plan.skippedProtectedKeys.join(QStringLiteral(", "));
    const QString warnText = plan.warnings.isEmpty() ? QString{} : (plan.warnings.join('\n') + "\n\n");
    if (QMessageBox::question(this, tr("Review imported properties"),
            tr("%1Apply %2 imported properties into your unsaved draft?\nProtected/target-specific keys kept unchanged: %3")
                .arg(warnText).arg(plan.proposed.size()).arg(skipped),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    d->setProperties(plan.proposed);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
}

void ConfigurationWorkspace::copyFromOtherServer()
{
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d) return;
    QList<ServerProcess *> others;
    QStringList labels;
    for (auto *candidate : manager_.servers()) {
        if (!candidate || candidate->definition().id == srv->definition().id) continue;
        others.append(candidate);
        labels.append(QStringLiteral("%1 (%2)").arg(candidate->definition().name, loaderLabel(candidate->definition())));
    }
    if (others.isEmpty()) {
        QMessageBox::information(this, tr("No other servers"), tr("Register another server first to copy compatible settings."));
        return;
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Copy settings from server"),
        tr("Source server (ports, IP addresses, world name and secrets stay preserved):"), labels, 0, false, &ok);
    if (!ok) return;
    const int idx = labels.indexOf(chosen);
    if (idx < 0) return;
    const auto &srcDef = others.at(idx)->definition();
    const auto srcFile = content::readConfig(srcDef.directory, QStringLiteral("server.properties"), false);
    if (!srcFile.error.isEmpty()) {
        QMessageBox::warning(this, tr("Copy failed"), srcFile.error);
        return;
    }
    const auto plan = content::planImportProperties(srcFile.original, srv->definition(),
        content::loaderKeyForServer(srcDef), srcDef.minecraft);
    if (!plan.error.isEmpty()) {
        QMessageBox::warning(this, tr("Copy rejected"), plan.error);
        return;
    }
    d->setProperties(plan.proposed);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
}

bool ConfigurationWorkspace::hasUnsavedChanges() const
{
    for (auto it = drafts_.cbegin(); it != drafts_.cend(); ++it) {
        if (it.value().hasUnsavedChanges()) return true;
    }
    return false;
}

bool ConfigurationWorkspace::confirmBeforeClose(QWidget *parent)
{
    if (!hasUnsavedChanges()) return true;
    if (qEnvironmentVariable("QT_QPA_PLATFORM") == QLatin1String("offscreen")) return true;
    const auto res = QMessageBox::warning(parent ? parent : this, tr("Unsaved server configuration"),
        tr("You have unsaved configuration draft changes. Exit and discard unsaved changes?"),
        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
    return res == QMessageBox::Discard;
}

void ConfigurationWorkspace::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (header_) header_->setAppearance(theme);
    if (tabs_) tabs_->setAppearance(theme);
    if (dirtyBadge_) dirtyBadge_->setAppearance(theme);
    for (auto *btn : {openFolderButton_, advancedFilesButton_, importExportButton_, historyButton_, reviewSaveBtn_, saveRestartBtn_, discardBtn_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
    for (auto *btn : sectionButtons_) if (btn) btn->setAppearance(theme, animated);
    for (auto *notice : {restartNotice_, externalNotice_, networkConflictNotice_, duplicateNotice_}) {
        if (notice) notice->setAppearance(theme, animated);
    }
    for (auto *card : sectionCards_) if (card) card->setAppearance(theme);
    for (auto *exp : sectionExpanders_) if (exp) exp->setAppearance(theme);
    if (gamerules_) gamerules_->setAppearance(theme, animated);
    if (updateRawGutterTheme_) updateRawGutterTheme_(theme);
}

void ConfigurationWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    loadOrSelectDraftForActive();
    updateWatcher();
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
}

void ConfigurationWorkspace::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (watcher_) {
        const auto files = watcher_->files();
        if (!files.isEmpty()) watcher_->removePaths(files);
    }
    watcherDebounce_.stop();
}

void ConfigurationWorkspace::searchForTesting(const QString &query)
{
    searchInput_->setText(query);
    updateSearchResults();
}

bool ConfigurationWorkspace::setPropertyForTesting(const QString &key, const QString &value)
{
    auto *d = activeDraft();
    if (!d) return false;
    d->setProperty(key, value);
    syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
    return true;
}

bool ConfigurationWorkspace::setRawTextForTesting(const QByteArray &bytes)
{
    auto *d = activeDraft();
    if (!d) return false;
    d->setRawBytes(bytes);
    if (d->rawParseError().isEmpty()) syncControlsFromDraft();
    syncRawEditorFromDraft();
    updateDirtyBanner();
    updateNetworkConflictNotice(false);
    return true;
}

int ConfigurationWorkspace::draftDirtyCountForTesting() const
{
    const auto *d = activeDraft();
    return d ? d->dirtyCount(schema_) : 0;
}

QString ConfigurationWorkspace::draftPropertyForTesting(const QString &key) const
{
    const auto *d = activeDraft();
    return d ? d->propertyValue(key) : QString{};
}

QString ConfigurationWorkspace::conflictSummaryForTesting() const
{
    const auto *srv = manager_.active();
    const auto *d = activeDraft();
    if (!srv || !d) return {};
    const auto findings = content::checkPortConflicts(srv->definition(), content::properties(d->rawBytes()),
        manager_.servers(), externalHostingCheck_ && externalHostingCheck_->isChecked(), false);
    QStringList lines;
    for (const auto &f : findings) lines.append(f.message);
    return lines.join('\n');
}

QString ConfigurationWorkspace::reviewAndCommitForTesting(bool autoAccept)
{
    if (!autoAccept) return QStringLiteral("Cancelled");
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d) return QStringLiteral("No server selected.");
    if (!d->rawParseError().isEmpty()) return d->rawParseError();
    const auto diff = d->computeDiff(schema_);
    QStringList keys;
    for (const auto &entry : diff) keys.append(entry.key);
    return executeSaveCommit(srv->definition(), d->originalFile(), d->rawBytes(), keys, false);
}

void ConfigurationWorkspace::simulateExternalChangeForTesting(const QByteArray &diskBytes)
{
    auto *srv = manager_.active();
    auto *d = activeDraft();
    if (!srv || !d) return;
    content::saveBytes(QDir(srv->definition().directory).filePath(QStringLiteral("server.properties")), diskBytes);
    checkExternalModification();
}
