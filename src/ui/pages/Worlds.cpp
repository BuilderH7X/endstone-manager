#include "ui/pages/Worlds.hpp"
#include "content/Configuration.hpp"
#include "ui/animations/AnimationEngine.hpp"
#include "ui/animations/MotionController.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/SoundManager.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLinearGradient>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
const QStringList illustrations{":/artwork/world_overworld.jpg", ":/artwork/world_nether.jpg", ":/artwork/world_end.jpg"};

int artwork(const QString &name)
{
    if (name.contains("nether", Qt::CaseInsensitive)) return 1;
    if (name.contains("the end", Qt::CaseInsensitive)) return 2;
    return 0;
}

class WorldBanner final : public QWidget {
public:
    explicit WorldBanner(QWidget *parent = nullptr) : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(174);
        setToolTip(QObject::tr("Decorative voxel world artwork"));
    }

    QSize sizeHint() const override { return {480, 174}; }
    QSize minimumSizeHint() const override { return {260, 174}; }

    void setWorld(const QString &artPath, const QString &title, const QString &subtitle, bool active, const Theme &theme)
    {
        if (artPath_ != artPath) {
            artPath_ = artPath;
            pixmap_ = QPixmap(artPath);
        }
        title_ = title;
        subtitle_ = subtitle;
        active_ = active;
        theme_ = theme;
        update();
    }

    void setAppearance(const Theme &theme)
    {
        theme_ = theme;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        constexpr double radius = 14.0;
        QPainterPath clip;
        clip.addRoundedRect(bounds, radius, radius);
        p.setClipPath(clip);

        // Cover-crop artwork seamlessly across the entire panel width.
        if (!pixmap_.isNull()) {
            const QSizeF target = bounds.size();
            const QSizeF src = pixmap_.size();
            const double scale = qMax(target.width() / src.width(), target.height() / src.height());
            const double drawW = src.width() * scale;
            const double drawH = src.height() * scale;
            const QRectF dst(bounds.center().x() - drawW * 0.5, bounds.center().y() - drawH * 0.5, drawW, drawH);
            p.drawPixmap(dst, pixmap_, QRectF(0, 0, src.width(), src.height()));
        } else {
            p.fillRect(bounds, theme_.inset);
        }

        // Smooth bottom gradient scrim for legible white text over bright voxel sky/terrain.
        QLinearGradient scrim(bounds.left(), bounds.top() + bounds.height() * 0.15, bounds.left(), bounds.bottom());
        scrim.setColorAt(0.0, QColor(8, 10, 18, 18));
        scrim.setColorAt(0.52, QColor(8, 10, 18, 110));
        scrim.setColorAt(1.0, QColor(8, 10, 18, 224));
        p.fillRect(bounds, scrim);

        // Status pill top-right
        const QString badgeText = active_ ? QObject::tr("Active World") : QObject::tr("Inactive World");
        QFont badgeFont = font();
        badgeFont.setPointSize(9);
        badgeFont.setWeight(QFont::DemiBold);
        p.setFont(badgeFont);
        const QFontMetrics bfm(badgeFont);
        const int bw = bfm.horizontalAdvance(badgeText) + 22;
        const QRectF pill(bounds.right() - bw - 16, bounds.top() + 14, bw, 24);
        QColor pillBg = active_ ? theme_.accent : QColor(15, 20, 32, 190);
        if (active_) pillBg.setAlpha(215);
        p.setPen(QPen(active_ ? QColor(255, 255, 255, 70) : QColor(255, 255, 255, 45), 1.0));
        p.setBrush(pillBg);
        p.drawRoundedRect(pill, 12, 12);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, badgeText);

        // Title & subtitle bottom-left
        QFont titleFont = font();
        titleFont.setPointSize(20);
        titleFont.setWeight(QFont::Bold);
        p.setFont(titleFont);
        const QRectF textArea = bounds.adjusted(20, 0, -20, -18);
        const QFontMetrics tfm(titleFont);
        const QString elidedTitle = tfm.elidedText(title_, Qt::ElideRight, int(textArea.width()));
        p.setPen(Qt::white);
        p.drawText(QRectF(textArea.left(), textArea.bottom() - 52, textArea.width(), 30),
                   Qt::AlignLeft | Qt::AlignBottom, elidedTitle);

        QFont subFont = font();
        subFont.setPointSize(10);
        p.setFont(subFont);
        p.setPen(QColor(226, 232, 240, 225));
        p.drawText(QRectF(textArea.left(), textArea.bottom() - 22, textArea.width(), 20),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(subFont).elidedText(subtitle_, Qt::ElideRight, int(textArea.width())));

        p.setClipping(false);
        p.setPen(QPen(QColor(255, 255, 255, theme_.light ? 25 : 28), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(bounds, radius, radius);
    }

private:
    QString artPath_, title_, subtitle_;
    QPixmap pixmap_;
    bool active_ = false;
    Theme theme_ = Theme::make(false);
};

class ClickableOptionCard final : public QFrame {
public:
    ClickableOptionCard(const QString &title, const QString &desc, ToggleSwitch *toggle,
                        const Theme &theme, QWidget *parent = nullptr)
        : QFrame(parent), toggle_(toggle), theme_(theme)
    {
        setCursor(Qt::PointingHandCursor);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(14, 12, 14, 12);
        row->setSpacing(12);
        auto *textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);
        titleLabel_ = new QLabel(title, this);
        titleLabel_->setTextFormat(Qt::PlainText);
        auto *descLabel = new QLabel(desc, this);
        descLabel->setTextFormat(Qt::PlainText);
        descLabel->setWordWrap(true);
        descLabel->setObjectName(QStringLiteral("caption"));
        textCol->addWidget(titleLabel_);
        textCol->addWidget(descLabel);
        row->addLayout(textCol, 1);
        row->addWidget(toggle_, 0, Qt::AlignVCenter);
        connect(toggle_, &QAbstractButton::toggled, this, [this] { updateVisual(); });
        updateVisual();
    }

    void updateVisual()
    {
        const bool on = toggle_ && toggle_->isChecked();
        const QColor bg = theme_.light
            ? (on ? QColor(QStringLiteral("#F5F3FF")) : QColor(QStringLiteral("#F8FAFC")))
            : (on ? QColor(QStringLiteral("#1B1E2E")) : QColor(QStringLiteral("#131622")));
        const QColor border = on
            ? theme_.accent
            : (theme_.border.isValid() ? theme_.border : QColor(QStringLiteral("#262B3D")));
        QColor activeBorder = border;
        if (on) activeBorder.setAlpha(theme_.light ? 160 : 150);
        setStyleSheet(QStringLiteral(
            "QFrame { background: %1; border: 1px solid %2; border-radius: 12px; }"
            "QLabel { background: transparent; border: none; }")
            .arg(bg.name(),
                 QStringLiteral("rgba(%1,%2,%3,%4)")
                     .arg(activeBorder.red()).arg(activeBorder.green()).arg(activeBorder.blue())
                     .arg(activeBorder.alphaF(), 0, 'f', 2)));
        if (titleLabel_) {
            QFont f = titleLabel_->font();
            f.setWeight(QFont::DemiBold);
            titleLabel_->setFont(f);
        }
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && toggle_ && toggle_->isEnabled()) {
            toggle_->toggle();
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }

private:
    ToggleSwitch *toggle_ = nullptr;
    QLabel *titleLabel_ = nullptr;
    Theme theme_;
};

class SelectableChoiceCard final : public QFrame {
public:
    SelectableChoiceCard(const QString &title, const QString &desc, const Theme &theme,
                         std::function<void()> onClick, QWidget *parent = nullptr)
        : QFrame(parent), theme_(theme), onClick_(std::move(onClick))
    {
        setCursor(Qt::PointingHandCursor);
        auto *col = new QVBoxLayout(this);
        col->setContentsMargins(14, 12, 14, 12);
        col->setSpacing(4);
        auto *top = new QHBoxLayout;
        titleLabel_ = new QLabel(title, this);
        titleLabel_->setTextFormat(Qt::PlainText);
        QFont f = titleLabel_->font();
        f.setWeight(QFont::DemiBold);
        titleLabel_->setFont(f);
        checkLabel_ = new QLabel(QStringLiteral("●"), this);
        top->addWidget(titleLabel_);
        top->addStretch();
        top->addWidget(checkLabel_);
        auto *descLabel = new QLabel(desc, this);
        descLabel->setTextFormat(Qt::PlainText);
        descLabel->setWordWrap(true);
        descLabel->setObjectName(QStringLiteral("caption"));
        col->addLayout(top);
        col->addWidget(descLabel);
        setSelected(false);
    }

    void setSelected(bool selected)
    {
        const QColor bg = theme_.light
            ? (selected ? QColor(QStringLiteral("#F5F3FF")) : QColor(QStringLiteral("#F8FAFC")))
            : (selected ? QColor(QStringLiteral("#1D1F30")) : QColor(QStringLiteral("#131622")));
        const QColor border = selected ? theme_.accent : theme_.border;
        setStyleSheet(QStringLiteral(
            "QFrame { background: %1; border: %2px solid %3; border-radius: 12px; }"
            "QLabel { background: transparent; border: none; }")
            .arg(bg.name())
            .arg(selected ? 2 : 1)
            .arg(border.name()));
        checkLabel_->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;")
            .arg(selected ? theme_.accent.name() : QStringLiteral("transparent")));
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && onClick_) {
            onClick_();
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }

private:
    QLabel *titleLabel_ = nullptr;
    QLabel *checkLabel_ = nullptr;
    Theme theme_;
    std::function<void()> onClick_;
};
}

WorldsPage::WorldsPage(ServerManager &manager) : manager_(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 6, 4, 10);
    layout->setSpacing(8);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addWidget(label(tr("Worlds"), "section"));
    actions->addSpacing(6);
    const auto button = [this, actions](const QString &name, const auto &callback) {
        auto *control = new QPushButton(name);
        actions->addWidget(control);
        connect(control, &QPushButton::clicked, this, callback);
    };
    button(tr("Create world"), [this] { create(); });
    button(tr("Import world"), [this] { importWorld(); });
    button(tr("Refresh"), [this] { refresh(); });
    actions->addStretch();
    layout->addLayout(actions);
    auto *split = new QSplitter;
    split->setChildrenCollapsible(false);
    list_ = new QListWidget;
    list_->setAccessibleName(tr("Bedrock worlds"));
    list_->setIconSize({76, 48});
    list_->setMinimumWidth(250);
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    split->addWidget(list_);

    auto *card = panel();
    auto *cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(16, 16, 16, 16);
    cardLay->setSpacing(12);

    // Empty state shown when no world is selected
    emptyView_ = new QWidget(card);
    auto *emptyLay = new QVBoxLayout(emptyView_);
    emptyLay->setAlignment(Qt::AlignCenter);
    emptyLay->setSpacing(10);
    emptyPicture_ = label({}, nullptr, emptyView_);
    emptyPicture_->setAlignment(Qt::AlignCenter);
    emptyArtwork(emptyPicture_, "worlds", true);
    auto *emptyTitle = label(tr("No world selected"), "section", emptyView_);
    emptyTitle->setAlignment(Qt::AlignCenter);
    auto *emptySub = label(tr("Select a Bedrock world from the list, or create or import one to manage its options."), "caption", emptyView_);
    emptySub->setWordWrap(true);
    emptySub->setAlignment(Qt::AlignCenter);
    emptyLay->addWidget(emptyPicture_);
    emptyLay->addWidget(emptyTitle);
    emptyLay->addWidget(emptySub);
    cardLay->addWidget(emptyView_, 1);

    // Rich full-panel content shown when a world is selected
    detailContent_ = new QWidget(card);
    auto *detail = new QVBoxLayout(detailContent_);
    detail->setContentsMargins(0, 0, 0, 0);
    detail->setSpacing(12);

    banner_ = new WorldBanner(detailContent_);
    detail->addWidget(banner_);

    // 2x3 organized KPI stat tiles filling the width evenly
    auto *statsGrid = new QGridLayout;
    statsGrid->setHorizontalSpacing(10);
    statsGrid->setVerticalSpacing(10);
    const QStringList statLabels{
        tr("Storage"), tr("Behavior Packs"), tr("Resource Packs"),
        tr("Safety Snapshots"), tr("Game Mode"), tr("Difficulty")
    };
    for (int i = 0; i < 6; ++i) {
        auto *tile = new QFrame(detailContent_);
        tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        tile->setMinimumHeight(68);
        auto *tLay = new QVBoxLayout(tile);
        tLay->setContentsMargins(14, 12, 14, 12);
        tLay->setSpacing(4);
        auto *cap = label(statLabels[i], "caption", tile);
        auto *val = label(QStringLiteral("—"), "section", tile);
        val->setTextFormat(Qt::PlainText);
        tLay->addWidget(cap);
        tLay->addWidget(val);
        statCards_[i] = tile;
        statValues_[i] = val;
        statsGrid->addWidget(tile, i / 3, i % 3);
        statsGrid->setColumnStretch(i % 3, 1);
    }
    detail->addLayout(statsGrid);

    // Structured location & metadata card
    detailsCard_ = new QFrame(detailContent_);
    auto *dcLay = new QHBoxLayout(detailsCard_);
    dcLay->setContentsMargins(16, 14, 16, 14);
    dcLay->setSpacing(16);

    auto *dirTextCol = new QVBoxLayout;
    dirTextCol->setSpacing(2);
    dirTextCol->addWidget(label(tr("World Folder"), "caption", detailsCard_));
    dirValue_ = label(QStringLiteral("—"), nullptr, detailsCard_);
    dirValue_->setTextFormat(Qt::PlainText);
    dirValue_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dirTextCol->addWidget(dirValue_);
    dcLay->addLayout(dirTextCol, 1);

    auto *modCol = new QVBoxLayout;
    modCol->setSpacing(2);
    modCol->addWidget(label(tr("Last Modified"), "caption", detailsCard_));
    modValue_ = label(QStringLiteral("—"), nullptr, detailsCard_);
    modValue_->setTextFormat(Qt::PlainText);
    modCol->addWidget(modValue_);
    dcLay->addLayout(modCol, 1);

    inlineOpenFolderBtn_ = new ActionButton(tr("Open folder"), QStringLiteral("files"));
    dcLay->addWidget(inlineOpenFolderBtn_, 0, Qt::AlignVCenter);
    detail->addWidget(detailsCard_);

    warningNotice_ = new InlineNotice(NoticeTone::Warning, detailContent_);
    warningNotice_->hide();
    detail->addWidget(warningNotice_);

    detail->addStretch(1);

    // Bottom-anchored full-width action deck
    auto *primaryRow = new QHBoxLayout;
    primaryRow->setSpacing(10);
    optionsBtn_ = new ActionButton(tr("World Options"), QStringLiteral("settings"), true);
    optionsBtn_->setObjectName(QStringLiteral("worldOptionsButton"));
    optionsBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    packsBtn_ = new ActionButton(tr("Manage world packs"), QStringLiteral("plugins"));
    packsBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    activateBtn_ = new ActionButton(tr("Activate world"), QStringLiteral("worlds"));
    activateBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    primaryRow->addWidget(optionsBtn_, 1);
    primaryRow->addWidget(packsBtn_, 1);
    primaryRow->addWidget(activateBtn_, 1);
    detail->addLayout(primaryRow);

    auto *secondaryRow = new QHBoxLayout;
    secondaryRow->setSpacing(10);
    snapshotBtn_ = new ActionButton(tr("Create snapshot"), QStringLiteral("backups"));
    snapshotBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    exportBtn_ = new ActionButton(tr("Export archive"), QStringLiteral("files"));
    exportBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    actionsBtn_ = new ActionButton(tr("More actions…"));
    actionsBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    secondaryRow->addWidget(snapshotBtn_, 1);
    secondaryRow->addWidget(exportBtn_, 1);
    secondaryRow->addWidget(actionsBtn_, 1);
    detail->addLayout(secondaryRow);

    detailContent_->hide();
    cardLay->addWidget(detailContent_, 1);

    split->addWidget(card);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({320, 680});
    layout->addWidget(split, 1);
    status_ = label({}, "caption");
    layout->addWidget(status_);

    const auto currentWorld = [this]() -> const content::BedrockWorld * {
        const int r = list_->currentRow();
        return (r >= 0 && r < worlds_.size()) ? &worlds_[r] : nullptr;
    };
    const auto openCurrentFolder = [this, currentWorld] {
        if (const auto *w = currentWorld(); w && manager_.active()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(
                QDir(manager_.active()->definition().directory).filePath("worlds/" + w->directory)));
        }
    };

    connect(list_, &QListWidget::currentRowChanged, this, &WorldsPage::details);
    connect(list_, &QListWidget::customContextMenuRequested, this, &WorldsPage::menu);
    connect(optionsBtn_, &QPushButton::clicked, this, [this, currentWorld] {
        if (const auto *w = currentWorld()) openWorldOptions(*w);
    });
    connect(packsBtn_, &QPushButton::clicked, this, [this, currentWorld] {
        if (const auto *w = currentWorld(); w && managePacks) managePacks(w->directory);
    });
    connect(activateBtn_, &QPushButton::clicked, this, [this, currentWorld] {
        const auto *w = currentWorld();
        if (!w || w->active || !manager_.active() || busy()) return;
        const auto server = manager_.active()->definition();
        const auto review = tr("Behavior Packs %1 · Resource Packs %2").arg(w->behaviors).arg(w->resources);
        const auto warnings = content::worldPackWarnings(server, w->directory);
        switchTo(w->directory, warnings.isEmpty() ? review : review + '\n' + warnings.mid(0, 8).join('\n'));
    });
    connect(snapshotBtn_, &QPushButton::clicked, this, [this, currentWorld] {
        if (const auto *w = currentWorld(); w && !busy()) operation(content::WorldAction::Snapshot, w->directory);
    });
    connect(exportBtn_, &QPushButton::clicked, this, [this, currentWorld] {
        const auto *w = currentWorld();
        if (!w || !manager_.active() || busy()) return;
        const auto server = manager_.active()->definition();
        const auto external = content::worldPackWarnings(server, w->directory, true);
        if (!external.isEmpty() && QMessageBox::question(this, tr("External pack references"),
            tr("The exported world needs packs supplied separately. Continue?\n%1").arg(external.mid(0, 8).join('\n'))) != QMessageBox::Yes) return;
        const auto path = QFileDialog::getSaveFileName(this, tr("Export world"), w->directory + ".mcworld",
            tr("Bedrock world (*.mcworld);;ZIP archive (*.zip)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty()) operation(content::WorldAction::Export, w->directory, path);
    });
    connect(inlineOpenFolderBtn_, &QPushButton::clicked, this, openCurrentFolder);
    connect(actionsBtn_, &QPushButton::clicked, this, [this] {
        if (actionsBtn_) menu(list_->viewport()->mapFromGlobal(actionsBtn_->mapToGlobal(QPoint(0, actionsBtn_->height()))));
    });
    connect(&manager_, &ServerManager::activeChanged, this, [this] { if (isVisible()) refresh(); });
    updateDetailStyles();
}

void WorldsPage::updateDetailStyles()
{
    const QColor bg = theme_.light ? QColor(QStringLiteral("#F8FAFC")) : QColor(QStringLiteral("#131622"));
    const QColor border = theme_.border.isValid() ? theme_.border : QColor(QStringLiteral("#262B3D"));
    const QString tileCss = QStringLiteral(
        "QFrame { background: %1; border: 1px solid %2; border-radius: 11px; }"
        "QLabel { background: transparent; border: none; }")
        .arg(bg.name(), border.name());
    for (QFrame *tile : statCards_) {
        if (tile) tile->setStyleSheet(tileCss);
    }
    if (detailsCard_) detailsCard_->setStyleSheet(tileCss);
}

void WorldsPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    updateDetailStyles();
    if (auto *b = static_cast<WorldBanner *>(banner_)) b->setAppearance(theme);
    if (warningNotice_) warningNotice_->setAppearance(theme, animated);
    for (ActionButton *btn : {optionsBtn_, packsBtn_, activateBtn_, snapshotBtn_, exportBtn_, actionsBtn_, inlineOpenFolderBtn_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
}

void WorldsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void WorldsPage::refresh()
{
    if (scan_) scan_->store(true);
    const int request = ++request_;
    const auto *server = manager_.active();
    if (!server) {
        worlds_.clear();
        list_->clear();
        status_->setText(tr("Select a managed server."));
        details();
        return;
    }
    const auto def = server->definition();
    status_->setText(tr("Discovering Bedrock worlds…"));
    scan_ = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<QList<content::BedrockWorld>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request] {
        if (request == request_) {
            const auto old = worlds_.value(list_->currentRow()).directory;
            worlds_ = watcher->result();
            const QSignalBlocker blocker(list_);
            list_->clear();
            int selected = 0;
            for (int i = 0; i < worlds_.size(); ++i) {
                const auto &world = worlds_[i];
                auto *item = new QListWidgetItem(QIcon(bundledArtwork(illustrations[artwork(world.name)], {76, 48}, devicePixelRatioF())),
                    world.name + '\n' + (world.active ? tr("Configured active world") : tr("Inactive world"))
                        + "  ·  " + formatBytes(world.size), list_);
                item->setSizeHint({210, 60});
                if (world.directory == old) selected = i;
            }
            if (!worlds_.isEmpty()) list_->setCurrentRow(selected);
            status_->setText(worlds_.isEmpty() ? tr("No generated Bedrock worlds found.") : tr("%1 worlds").arg(worlds_.size()));
            details();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([def, flag = scan_] { return content::discoverWorlds(def, flag.get()); }));
}

void WorldsPage::details()
{
    const int index = list_->currentRow();
    const bool hasSelection = index >= 0 && index < worlds_.size();
    if (emptyView_) emptyView_->setVisible(!hasSelection);
    if (detailContent_) detailContent_->setVisible(hasSelection);
    if (!hasSelection)
        return;

    const auto &world = worlds_[index];
    const QString modifiedStr = world.modified.isValid()
        ? world.modified.toLocalTime().toString(QStringLiteral("MMM d, yyyy · HH:mm"))
        : QStringLiteral("—");
    if (auto *b = static_cast<WorldBanner *>(banner_)) {
        b->setWorld(illustrations[artwork(world.name)], world.name,
                    tr("Directory: %1").arg(world.directory), world.active, theme_);
    }
    const auto cap = [](const QString &s) {
        if (s.isEmpty()) return QStringLiteral("—");
        return s.left(1).toUpper() + s.mid(1);
    };
    statValues_[0]->setText(formatBytes(world.size));
    statValues_[1]->setText(QString::number(world.behaviors));
    statValues_[2]->setText(QString::number(world.resources));
    statValues_[3]->setText(QString::number(world.snapshots));
    statValues_[4]->setText(cap(world.gameMode));
    statValues_[5]->setText(cap(world.difficulty));
    dirValue_->setText(QStringLiteral("worlds/%1").arg(world.directory));
    modValue_->setText(modifiedStr);

    if (warningNotice_) {
        if (!world.warning.isEmpty()) {
            warningNotice_->setNotice(NoticeTone::Warning, tr("World warning"), world.warning);
            warningNotice_->show();
        } else {
            warningNotice_->hide();
        }
    }

    if (activateBtn_) {
        activateBtn_->setEnabled(!world.active);
        activateBtn_->setText(world.active ? tr("Active world") : tr("Activate world"));
    }
    for (ActionButton *btn : {optionsBtn_, packsBtn_, snapshotBtn_, exportBtn_, actionsBtn_, inlineOpenFolderBtn_}) {
        if (btn) btn->setEnabled(true);
    }

    if (isVisible() && detailContent_
        && MotionController::instance().shouldAnimateWidget(detailContent_, MotionController::Scope::MicroInteraction)) {
        AnimationEngine::instance().fade(banner_, 0.78, 1.0, MotionController::Scope::MicroInteraction, 190, QStringLiteral("worldPreviewFade"));
    }
}

void WorldsPage::operation(content::WorldAction action, const QString &world, const QString &argument,
                           const ServerProperties &settings, bool start)
{
    if (busy() || !manager_.active()) return;
    const auto def = manager_.active()->definition();
    const auto flag = cancel_ = std::make_shared<std::atomic_bool>(false);
    auto *progress = new QProgressDialog(tr("Working with Bedrock world data…"), tr("Cancel"), 0, 0, this);
    progress->setMinimumDuration(200);
    connect(progress, &QProgressDialog::canceled, this, [flag] { flag->store(true); });
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, progress, def, start, flag, world, action] {
        const auto error = watcher->result();
        watcher->deleteLater();
        progress->deleteLater();
        cancel_.reset();
        refresh();
        if (!error.isEmpty()) {
            if (!flag->load()) SoundManager::feedback(this, "notifications/error");
            QMessageBox::warning(this, tr("World operation"), error);
            return;
        }
        SoundManager::feedback(this, action == content::WorldAction::Activate ? "files/world_switch" : "files/world_transfer");
        if (auto *server = manager_.find(def.id); server && start) {
            status_->setText(tr("Starting the server with %1…").arg(world));
            auto connection = std::make_shared<QMetaObject::Connection>();
            *connection = connect(server, &ServerProcess::stateChanged, this, [this, server, connection, world] {
                if (server->state() != ServerProcess::State::Online && server->state() != ServerProcess::State::Error
                    && server->state() != ServerProcess::State::Crashed) return;
                disconnect(*connection);
                refresh();
                if (server->state() != ServerProcess::State::Online
                    || readServerProperties(server->definition().directory).value("level-name") != world)
                    QMessageBox::warning(this, tr("World startup"), tr("The new world configuration was saved. Check Console for the server startup result."));
            });
            server->start();
        }
    });
    watcher->setFuture(QtConcurrent::run([def, action, world, argument, settings, flag] {
        return content::changeWorld(def, action, world, argument, settings, flag.get());
    }));
}

void WorldsPage::create()
{
    if (!manager_.active() || busy()) return;
    QDialog wizard(this);
    wizard.setWindowTitle(tr("Configure a new Bedrock world"));
    auto *form = new QFormLayout(&wizard);
    auto *name = new QLineEdit;
    auto *seed = new QLineEdit;
    auto *mode = new QComboBox;
    auto *difficulty = new QComboBox;
    mode->addItems({"survival","creative","adventure"});
    difficulty->addItems({"easy","normal","hard","peaceful"});
    form->addRow(tr("World directory"), name);
    form->addRow(tr("Seed"), seed);
    form->addRow(tr("Game mode"), mode);
    form->addRow(tr("Difficulty"), difficulty);
    auto *notice = label(tr("Bedrock generates the world when the server next starts. Manage add-ons after the first start."), "caption");
    notice->setWordWrap(true);
    notice->setMinimumWidth(340);
    form->addRow(notice);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &wizard, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &wizard, &QDialog::reject);
    if (wizard.exec() != QDialog::Accepted || name->text().isEmpty()) return;
    const auto response = QMessageBox::question(this, tr("Generate world now?"),
        tr("Start the server immediately after saving the new world configuration?"), QMessageBox::Yes | QMessageBox::No);
    operation(content::WorldAction::ConfigureNew, name->text(), {},
        {{"level-seed", seed->text()}, {"gamemode", mode->currentText()}, {"difficulty", difficulty->currentText()}},
        response == QMessageBox::Yes);
}

void WorldsPage::importWorld()
{
    if (!manager_.active() || busy()) return;
    const auto type = QMessageBox::question(this, tr("Import Bedrock world"),
        tr("Import a .mcworld or ZIP archive? Choose No for an unpacked folder."),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (type == QMessageBox::Cancel) return;
    const auto source = type == QMessageBox::Yes
        ? QFileDialog::getOpenFileName(this, tr("Import world archive"), {}, tr("Bedrock worlds (*.mcworld *.zip)"))
        : QFileDialog::getExistingDirectory(this, tr("Import world folder"));
    if (source.isEmpty()) return;
    bool accepted = false;
    const auto name = QInputDialog::getText(this, tr("World destination"), tr("New world directory"), QLineEdit::Normal,
        QFileInfo(source).completeBaseName(), &accepted);
    if (accepted) operation(content::WorldAction::Import, name, source);
}

void WorldsPage::switchTo(const QString &world, const QString &review)
{
    auto *server = manager_.active();
    if (!server || busy()) return;
    const bool running = server->running();
    if (QMessageBox::question(this, tr("Activate world"), tr("Set the server's level-name to %1?\n%2\n%3")
        .arg(world, review, running ? tr("The server will stop gracefully first.") : tr("The prior world is saved in the recovery journal."))) != QMessageBox::Yes)
        return;
    const bool start = QMessageBox::question(this, tr("Start after activation?"),
        tr("Start the server after the active world configuration is saved?")) == QMessageBox::Yes;
    if (!running) { operation(content::WorldAction::Activate, world, {}, {}, start); return; }
    const auto id = server->definition().id;
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(server, &ServerProcess::stateChanged, this, [this, server, connection, id, world, start] {
        if (server->state() != ServerProcess::State::Offline) return;
        disconnect(*connection);
        if (manager_.active() && manager_.active()->definition().id == id)
            operation(content::WorldAction::Activate, world, {}, {}, start);
    });
    server->stop();
}

void WorldsPage::menu(const QPoint &position)
{
    const int row = list_->currentRow();
    if (row < 0 || row >= worlds_.size() || !manager_.active() || busy()) return;
    const auto server = manager_.active()->definition();
    const auto world = worlds_[row];
    using A = content::WorldAction;
    QMenu actions;
    actions.addAction(tr("World Options…"), this, [&] { openWorldOptions(world); });
    actions.addSeparator();
    actions.addAction(tr("Activate"), this, [&] {
        const auto review = tr("Behavior Packs %1 · Resource Packs %2").arg(world.behaviors).arg(world.resources);
        const auto warnings = content::worldPackWarnings(server, world.directory);
        switchTo(world.directory, warnings.isEmpty() ? review : review + '\n' + warnings.mid(0, 8).join('\n'));
    })->setEnabled(!world.active);
    const auto named = [&](const QString &title, A action) {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, title, tr("New directory name"), QLineEdit::Normal, {}, &accepted);
        if (accepted) operation(action, world.directory, name);
    };
    actions.addAction(tr("Duplicate"), this, [&] { named(tr("Duplicate world"), A::Duplicate); });
    actions.addAction(tr("Rename"), this, [&] { named(tr("Rename world"), A::Rename); });
    actions.addAction(tr("Export archive"), this, [&] {
        const auto external = content::worldPackWarnings(server, world.directory, true);
        if (!external.isEmpty() && QMessageBox::question(this, tr("External pack references"),
            tr("The exported world needs packs supplied separately. Continue?\n%1").arg(external.mid(0, 8).join('\n'))) != QMessageBox::Yes) return;
        const auto path = QFileDialog::getSaveFileName(this, tr("Export world"), world.directory + ".mcworld",
            tr("Bedrock world (*.mcworld);;ZIP archive (*.zip)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty()) operation(A::Export, world.directory, path);
    });
    actions.addAction(tr("Export as folder"), this, [&] {
        const auto parent = QFileDialog::getExistingDirectory(this, tr("Export outside server"));
        if (!parent.isEmpty()) operation(A::Export, world.directory, QDir(parent).filePath(world.directory));
    });
    actions.addAction(tr("Create safety snapshot"), this, [&] { operation(A::Snapshot, world.directory); });
    actions.addAction(tr("Restore snapshot"), this, [&] {
        bool accepted = false;
        const auto snapshot = QInputDialog::getItem(this, tr("Restore world snapshot"), tr("Snapshot UTC"),
            content::worldSnapshots(server, world.directory), 0, false, &accepted);
        if (accepted && QMessageBox::question(this, tr("Restore snapshot"),
            tr("Replace the selected world's current data? The current data goes into the recovery journal.")) == QMessageBox::Yes)
            operation(A::Restore, world.directory, snapshot);
    })->setEnabled(world.snapshots > 0);
    actions.addAction(tr("Open folder"), this, [&] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir(server.directory).filePath("worlds/" + world.directory)));
    });
    actions.addAction(tr("Delete world"), this, [&] {
        if (QMessageBox::question(this, tr("Delete world"), tr("Move %1 to the recovery journal?").arg(world.name)) == QMessageBox::Yes)
            operation(A::Remove, world.directory);
    })->setEnabled(!world.active);
    actions.exec(list_->viewport()->mapToGlobal(position));
}

void WorldsPage::openWorldOptions(const content::BedrockWorld &world)
{
    auto *server = manager_.active();
    if (!server) return;
    const ServerDefinition def = server->definition();
    const bool isRunning = server->running();

    const content::ConfigFile cfg = content::readConfig(def.directory, QStringLiteral("server.properties"), true);
    if (!cfg.error.isEmpty()) {
        QMessageBox::warning(this, tr("World Options"), cfg.error);
        return;
    }
    const ServerProperties props = content::properties(cfg.original);
    const auto propStr = [&props](const char *k, const QString &fallback = {}) {
        return props.value(QLatin1String(k), fallback);
    };
    const auto propBool = [&props](const char *k, bool fallback) {
        const QString v = props.value(QLatin1String(k)).trimmed().toLower();
        if (v == QLatin1String("true")) return true;
        if (v == QLatin1String("false")) return false;
        return fallback;
    };
    const auto propInt = [&props](const char *k, int fallback) {
        bool ok = false;
        const int v = props.value(QLatin1String(k)).toInt(&ok);
        return ok ? v : fallback;
    };

    const QString ruleKeyPrefix = QStringLiteral("worldOptions/%1/%2/").arg(def.id, world.directory);
    QSettings appSettings;
    const auto ruleBool = [&appSettings, &ruleKeyPrefix](const char *k, bool fallback) {
        return appSettings.value(ruleKeyPrefix + QLatin1String(k), fallback).toBool();
    };
    const int initialSleepPct = qBound(0, appSettings.value(ruleKeyPrefix + QStringLiteral("playerssleepingpercentage"), 100).toInt(), 100);
    const int initialTickSpeed = qBound(0, appSettings.value(ruleKeyPrefix + QStringLiteral("randomtickspeed"), 1).toInt(), 4096);

    QDialog dlg(this);
    dlg.setObjectName(QStringLiteral("worldOptionsDialog"));
    dlg.setWindowTitle(tr("World Options — %1").arg(world.name));
    dlg.resize(860, 720);
    dlg.setMinimumSize(680, 500);
    theme_.apply(&dlg);

    auto *root = new QVBoxLayout(&dlg);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(12);

    // Header
    auto *headerRow = new QHBoxLayout;
    auto *titleCol = new QVBoxLayout;
    titleCol->setSpacing(2);
    auto *hdrTitle = label(tr("World Options — %1").arg(world.name), "heading", &dlg);
    hdrTitle->setTextFormat(Qt::PlainText);
    auto *hdrSub = label(world.active ? tr("Active world · server.properties & game rules")
                                      : tr("World %1 · server.properties applies to the server").arg(world.directory),
                         "caption", &dlg);
    titleCol->addWidget(hdrTitle);
    titleCol->addWidget(hdrSub);
    headerRow->addLayout(titleCol, 1);
    auto *badge = new StatusBadge(isRunning ? tr("Server running") : tr("Server stopped"),
                                  isRunning ? NoticeTone::Warning : NoticeTone::Accent, &dlg);
    badge->setAppearance(theme_);
    headerRow->addWidget(badge, 0, Qt::AlignVCenter);
    root->addLayout(headerRow);

    if (isRunning) {
        auto *warn = new InlineNotice(NoticeTone::Warning, &dlg);
        warn->setNotice(NoticeTone::Warning, tr("Server is running"),
                        tr("Stop the server to edit server.properties safely. Gamerule toggles apply live."));
        warn->setAppearance(theme_, animated_);
        root->addWidget(warn);
    }

    auto *tabs = new SectionTabs(&dlg);
    tabs->setObjectName(QStringLiteral("worldOptionsTabs"));
    tabs->addTab(QStringLiteral("gameplay"), tr("Gameplay"), QStringLiteral("players"));
    tabs->addTab(QStringLiteral("generation"), tr("Generation"), QStringLiteral("worlds"));
    tabs->addTab(QStringLiteral("network"), tr("Network"), QStringLiteral("servers"));
    tabs->addTab(QStringLiteral("mechanics"), tr("Mechanics"), QStringLiteral("performance"));
    tabs->setAppearance(theme_);
    root->addWidget(tabs);

    auto *stack = new QStackedWidget(&dlg);
    stack->setObjectName(QStringLiteral("worldOptionsStack"));
    root->addWidget(stack, 1);

    const auto makeScrollTab = [&stack]() {
        auto *scroll = new QScrollArea(stack);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        auto *inner = new QWidget(scroll);
        inner->setObjectName(QStringLiteral("pageRoot"));
        inner->setAttribute(Qt::WA_StyledBackground);
        auto *lay = new QVBoxLayout(inner);
        lay->setContentsMargins(2, 6, 6, 12);
        lay->setSpacing(12);
        scroll->setWidget(inner);
        stack->addWidget(scroll);
        return std::pair{inner, lay};
    };

    const auto makeCard = [this](const QString &title, QWidget *parent) {
        auto *card = panel("card", parent);
        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(16, 14, 16, 14);
        lay->setSpacing(12);
        lay->addWidget(label(title, "section", card));
        Q_UNUSED(this);
        return std::pair{card, lay};
    };

    const auto makeToggle = [this](bool initial, QWidget *parent, bool enabled = true) {
        auto *sw = new ToggleSwitch(initial, parent);
        sw->setAppearance(theme_);
        sw->setEnabled(enabled);
        return sw;
    };

    // ─── TAB 1: GAMEPLAY ───
    auto [gpInner, gpLay] = makeScrollTab();
    auto [coreCard, coreLay] = makeCard(tr("Core Game Parameters"), gpInner);
    auto *coreGrid = new QGridLayout;
    coreGrid->setHorizontalSpacing(14);
    coreGrid->setVerticalSpacing(6);

    auto *modeCombo = new QComboBox(coreCard);
    modeCombo->addItems({QStringLiteral("survival"), QStringLiteral("creative"), QStringLiteral("adventure")});
    modeCombo->setCurrentText(propStr("gamemode", QStringLiteral("survival")));
    modeCombo->setEnabled(!isRunning);

    auto *diffCombo = new QComboBox(coreCard);
    diffCombo->addItems({QStringLiteral("peaceful"), QStringLiteral("easy"), QStringLiteral("normal"), QStringLiteral("hard")});
    diffCombo->setCurrentText(propStr("difficulty", QStringLiteral("easy")));
    diffCombo->setEnabled(!isRunning);

    auto *permCombo = new QComboBox(coreCard);
    permCombo->addItem(tr("Visitor (Read-Only)"), QStringLiteral("visitor"));
    permCombo->addItem(tr("Member (Standard)"), QStringLiteral("member"));
    permCombo->addItem(tr("Operator (Admin)"), QStringLiteral("operator"));
    permCombo->setCurrentIndex(qMax(0, permCombo->findData(propStr("default-player-permission-level", QStringLiteral("member")))));
    permCombo->setEnabled(!isRunning);

    coreGrid->addWidget(label(tr("Game Mode"), "caption", coreCard), 0, 0);
    coreGrid->addWidget(label(tr("Difficulty"), "caption", coreCard), 0, 1);
    coreGrid->addWidget(label(tr("Default Player Role"), "caption", coreCard), 0, 2);
    coreGrid->addWidget(modeCombo, 1, 0);
    coreGrid->addWidget(diffCombo, 1, 1);
    coreGrid->addWidget(permCombo, 1, 2);
    coreLay->addLayout(coreGrid);
    gpLay->addWidget(coreCard);

    // Players Sleeping % Card
    auto [sleepCard, sleepLay] = makeCard(tr("Players Sleeping Percentage"), gpInner);
    auto *sleepTop = new QHBoxLayout;
    auto *sleepVal = label(QStringLiteral("%1%").arg(initialSleepPct), "section", sleepCard);
    auto *sleepHint = label(initialSleepPct == 0 ? tr("Any single player skips night")
                            : initialSleepPct == 100 ? tr("All players must sleep")
                            : tr("%1% of online players must sleep").arg(initialSleepPct),
                            "caption", sleepCard);
    sleepTop->addWidget(sleepHint, 1);
    sleepTop->addWidget(sleepVal);
    sleepLay->addLayout(sleepTop);

    auto *sleepSlider = new QSlider(Qt::Horizontal, sleepCard);
    sleepSlider->setObjectName(QStringLiteral("worldSleepingSlider"));
    sleepSlider->setRange(0, 100);
    sleepSlider->setSingleStep(5);
    sleepSlider->setPageStep(25);
    sleepSlider->setValue(initialSleepPct);
    sleepLay->addWidget(sleepSlider);

    auto *presetRow = new QHBoxLayout;
    presetRow->setSpacing(8);
    QList<QPushButton *> sleepPresets;
    const QList<std::pair<int, QString>> presets{{0, tr("0% — Any Player")}, {25, QStringLiteral("25%")},
                                                 {50, tr("50% — Half")}, {100, tr("100% — All Players")}};
    const auto syncSleepUi = [this, sleepVal, sleepHint, &sleepPresets, presets](int pct) {
        sleepVal->setText(QStringLiteral("%1%").arg(pct));
        sleepHint->setText(pct == 0 ? tr("Any single player skips night")
                           : pct == 100 ? tr("All players must sleep")
                           : tr("%1% of online players must sleep").arg(pct));
        for (int i = 0; i < sleepPresets.size(); ++i) {
            const bool active = presets[i].first == pct;
            if (auto *ab = dynamic_cast<ActionButton *>(sleepPresets[i]))
                ab->setVariant(active ? ActionButton::Variant::Primary : ActionButton::Variant::Secondary);
        }
    };
    for (const auto &[val, text] : presets) {
        auto *btn = new ActionButton(text);
        btn->setAppearance(theme_, animated_);
        sleepPresets.append(btn);
        presetRow->addWidget(btn);
        connect(btn, &QPushButton::clicked, &dlg, [sleepSlider, val] { sleepSlider->setValue(val); });
    }
    presetRow->addStretch();
    sleepLay->addLayout(presetRow);
    connect(sleepSlider, &QSlider::valueChanged, &dlg, syncSleepUi);
    syncSleepUi(initialSleepPct);
    gpLay->addWidget(sleepCard);

    // Gameplay Rules & Permissions (2-col LeviLamina card grid)
    auto [rulesCard, rulesLay] = makeCard(tr("Gameplay Rules & Permissions"), gpInner);
    auto *rulesGrid = new QGridLayout;
    rulesGrid->setHorizontalSpacing(10);
    rulesGrid->setVerticalSpacing(10);
    auto *swForceMode = makeToggle(propBool("force-gamemode", false), rulesCard, !isRunning);
    auto *swCheats = makeToggle(propBool("allow-cheats", false), rulesCard, !isRunning);
    auto *swPvp = makeToggle(ruleBool("pvp", true), rulesCard);
    auto *swCoords = makeToggle(ruleBool("showcoordinates", true), rulesCard);
    auto *swMobGrief = makeToggle(ruleBool("mobgriefing", true), rulesCard);
    auto *swNatRegen = makeToggle(ruleBool("naturalregeneration", true), rulesCard);
    auto *swKeepInv = makeToggle(ruleBool("keepinventory", false), rulesCard);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Force Gamemode"), tr("Reset joining players to the world default gamemode"), swForceMode, theme_, rulesCard), 0, 0);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Allow Cheats"), tr("Enable operator commands and cheats in server.properties"), swCheats, theme_, rulesCard), 0, 1);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Player vs Player (PvP)"), tr("Allow combat and damage between players"), swPvp, theme_, rulesCard), 1, 0);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Show Coordinates"), tr("Display XYZ position on the HUD for all players"), swCoords, theme_, rulesCard), 1, 1);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Mob Griefing"), tr("Allow creepers, endermen, and mobs to alter blocks"), swMobGrief, theme_, rulesCard), 2, 0);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Natural Regeneration"), tr("Players regenerate health naturally when full"), swNatRegen, theme_, rulesCard), 2, 1);
    rulesGrid->addWidget(new ClickableOptionCard(tr("Keep Inventory on Death"), tr("Retain items and XP when players die"), swKeepInv, theme_, rulesCard), 3, 0);
    rulesLay->addLayout(rulesGrid);
    gpLay->addWidget(rulesCard);
    gpLay->addStretch();

    // ─── TAB 2: GENERATION ───
    auto [genInner, genLay] = makeScrollTab();
    auto [idCard, idLay] = makeCard(tr("World Identity & Seed"), genInner);
    auto *idGrid = new QGridLayout;
    idGrid->setHorizontalSpacing(14);
    idGrid->setVerticalSpacing(6);
    auto *levelNameEdit = new QLineEdit(propStr("level-name", world.directory), idCard);
    levelNameEdit->setEnabled(!isRunning);
    auto *levelSeedEdit = new QLineEdit(propStr("level-seed"), idCard);
    levelSeedEdit->setPlaceholderText(tr("Leave blank for random seed"));
    levelSeedEdit->setEnabled(!isRunning);
    idGrid->addWidget(label(tr("Active World Directory (level-name)"), "caption", idCard), 0, 0);
    idGrid->addWidget(label(tr("World Seed (level-seed)"), "caption", idCard), 0, 1);
    idGrid->addWidget(levelNameEdit, 1, 0);
    idGrid->addWidget(levelSeedEdit, 1, 1);
    idLay->addLayout(idGrid);
    genLay->addWidget(idCard);

    auto [typeCard, typeLay] = makeCard(tr("World Type (level-type)"), genInner);
    auto *typeRow = new QHBoxLayout;
    typeRow->setSpacing(10);
    QString selectedLevelType = propStr("level-type", QStringLiteral("DEFAULT")).toUpper();
    if (selectedLevelType != QLatin1String("FLAT") && selectedLevelType != QLatin1String("LEGACY"))
        selectedLevelType = QStringLiteral("DEFAULT");
    QList<std::pair<QString, SelectableChoiceCard *>> typeCards;
    const auto refreshTypeCards = [&typeCards, &selectedLevelType] {
        for (const auto &[id, c] : typeCards)
            c->setSelected(id == selectedLevelType);
    };
    for (const auto &[id, title, desc] : QList<std::tuple<QString, QString, QString>>{
             {QStringLiteral("DEFAULT"), tr("Default"), tr("Infinite terrain, biomes, and caves")},
             {QStringLiteral("FLAT"), tr("Flat"), tr("Completely flat bedrock plane")},
             {QStringLiteral("LEGACY"), tr("Legacy"), tr("Classic limited boundary world")}}) {
        auto *card = new SelectableChoiceCard(title, desc, theme_, [&selectedLevelType, id, &refreshTypeCards, isRunning] {
            if (isRunning) return;
            selectedLevelType = id;
            refreshTypeCards();
        }, typeCard);
        card->setEnabled(!isRunning);
        typeCards.append({id, card});
        typeRow->addWidget(card, 1);
    }
    refreshTypeCards();
    typeLay->addLayout(typeRow);
    genLay->addWidget(typeCard);
    genLay->addStretch();

    // ─── TAB 3: NETWORK ───
    auto [netInner, netLay] = makeScrollTab();
    auto [tpCard, tpLay] = makeCard(tr("Network Transport Protocol"), netInner);
    auto *tpRow = new QHBoxLayout;
    tpRow->setSpacing(10);
    QString selectedTransport = propStr("transport", QStringLiteral("raknet")).toLower();
    if (selectedTransport != QLatin1String("nethernet")) selectedTransport = QStringLiteral("raknet");
    QList<std::pair<QString, SelectableChoiceCard *>> tpCards;
    const auto refreshTpCards = [&tpCards, &selectedTransport] {
        for (const auto &[id, c] : tpCards)
            c->setSelected(id == selectedTransport);
    };
    for (const auto &[id, title, desc] : QList<std::tuple<QString, QString, QString>>{
             {QStringLiteral("raknet"), tr("RakNet (UDP) — Recommended"), tr("Standard Bedrock UDP networking for all clients and LAN.")},
             {QStringLiteral("nethernet"), tr("NetherNet (WebRTC)"), tr("Experimental WebRTC transport; may affect LAN discovery.")}}) {
        auto *card = new SelectableChoiceCard(title, desc, theme_, [&selectedTransport, id, &refreshTpCards, isRunning] {
            if (isRunning) return;
            selectedTransport = id;
            refreshTpCards();
        }, tpCard);
        card->setEnabled(!isRunning);
        tpCards.append({id, card});
        tpRow->addWidget(card, 1);
    }
    refreshTpCards();
    tpLay->addLayout(tpRow);
    netLay->addWidget(tpCard);

    auto [limCard, limLay] = makeCard(tr("Connection Limits"), netInner);
    auto *limGrid = new QGridLayout;
    limGrid->setHorizontalSpacing(14);
    limGrid->setVerticalSpacing(6);
    auto *portSpin = new QSpinBox(limCard);
    portSpin->setRange(1024, 65535);
    portSpin->setValue(qBound(1024, propInt("server-port", 19132), 65535));
    portSpin->setEnabled(!isRunning);
    auto *maxPlayersSpin = new QSpinBox(limCard);
    maxPlayersSpin->setRange(1, 1000);
    maxPlayersSpin->setValue(qBound(1, propInt("max-players", 10), 1000));
    maxPlayersSpin->setEnabled(!isRunning);
    limGrid->addWidget(label(tr("Server Port (IPv4)"), "caption", limCard), 0, 0);
    limGrid->addWidget(label(tr("Max Players"), "caption", limCard), 0, 1);
    limGrid->addWidget(portSpin, 1, 0);
    limGrid->addWidget(maxPlayersSpin, 1, 1);
    limLay->addLayout(limGrid);
    netLay->addWidget(limCard);

    auto [authCard, authLay] = makeCard(tr("Authentication & Access Control"), netInner);
    auto *authGrid = new QGridLayout;
    authGrid->setHorizontalSpacing(10);
    authGrid->setVerticalSpacing(10);
    auto *swOnline = makeToggle(propBool("online-mode", true), authCard, !isRunning);
    auto *swAllowList = makeToggle(propBool("allow-list", false), authCard, !isRunning);
    auto *swLan = makeToggle(propBool("enable-lan-visibility", true), authCard, !isRunning);
    authGrid->addWidget(new ClickableOptionCard(tr("Online Mode (Xbox Auth)"), tr("Verify players with Microsoft Xbox Live"), swOnline, theme_, authCard), 0, 0);
    authGrid->addWidget(new ClickableOptionCard(tr("Enforce Allow List"), tr("Only players in allowlist.json may join"), swAllowList, theme_, authCard), 0, 1);
    authGrid->addWidget(new ClickableOptionCard(tr("LAN Visibility"), tr("Advertise server on local network discovery"), swLan, theme_, authCard), 1, 0);
    authLay->addLayout(authGrid);
    netLay->addWidget(authCard);
    netLay->addStretch();

    // ─── TAB 4: MECHANICS ───
    auto [mecInner, mecLay] = makeScrollTab();
    auto [simCard, simLay] = makeCard(tr("Simulation Limits & Distances"), mecInner);
    auto *simGrid = new QGridLayout;
    simGrid->setHorizontalSpacing(12);
    simGrid->setVerticalSpacing(6);
    auto *viewDistSpin = new QSpinBox(simCard);
    viewDistSpin->setRange(5, 64);
    viewDistSpin->setValue(qBound(5, propInt("view-distance", 32), 64));
    viewDistSpin->setEnabled(!isRunning);
    auto *tickDistSpin = new QSpinBox(simCard);
    tickDistSpin->setRange(4, 12);
    tickDistSpin->setValue(qBound(4, propInt("tick-distance", 4), 12));
    tickDistSpin->setEnabled(!isRunning);
    auto *idleSpin = new QSpinBox(simCard);
    idleSpin->setRange(0, 1440);
    idleSpin->setValue(qBound(0, propInt("player-idle-timeout", 30), 1440));
    idleSpin->setEnabled(!isRunning);
    auto *threadsSpin = new QSpinBox(simCard);
    threadsSpin->setRange(0, 1024);
    threadsSpin->setValue(qBound(0, propInt("max-threads", 8), 1024));
    threadsSpin->setEnabled(!isRunning);
    simGrid->addWidget(label(tr("View Distance"), "caption", simCard), 0, 0);
    simGrid->addWidget(label(tr("Tick Distance"), "caption", simCard), 0, 1);
    simGrid->addWidget(label(tr("Idle Timeout (min)"), "caption", simCard), 0, 2);
    simGrid->addWidget(label(tr("Max Threads"), "caption", simCard), 0, 3);
    simGrid->addWidget(viewDistSpin, 1, 0);
    simGrid->addWidget(tickDistSpin, 1, 1);
    simGrid->addWidget(idleSpin, 1, 2);
    simGrid->addWidget(threadsSpin, 1, 3);
    simLay->addLayout(simGrid);
    mecLay->addWidget(simCard);

    auto [chatSpeedCard, chatSpeedLay] = makeCard(tr("Tick Speed & Chat"), mecInner);
    auto *csGrid = new QGridLayout;
    csGrid->setHorizontalSpacing(14);
    csGrid->setVerticalSpacing(6);
    auto *tickSpeedSpin = new QSpinBox(chatSpeedCard);
    tickSpeedSpin->setRange(0, 4096);
    tickSpeedSpin->setValue(initialTickSpeed);
    auto *chatCombo = new QComboBox(chatSpeedCard);
    chatCombo->addItem(tr("None (Standard Chat)"), QStringLiteral("None"));
    chatCombo->addItem(tr("Dropped (Hidden)"), QStringLiteral("Dropped"));
    chatCombo->addItem(tr("Disabled (Muted)"), QStringLiteral("Disabled"));
    chatCombo->setCurrentIndex(qMax(0, chatCombo->findData(propStr("chat-restriction", QStringLiteral("None")))));
    chatCombo->setEnabled(!isRunning);
    auto *authMoveCombo = new QComboBox(chatSpeedCard);
    authMoveCombo->addItems({QStringLiteral("server-auth"), QStringLiteral("server-auth-with-rewind"), QStringLiteral("client-auth")});
    authMoveCombo->setCurrentText(propStr("server-authoritative-movement", QStringLiteral("server-auth")));
    authMoveCombo->setEnabled(!isRunning);
    csGrid->addWidget(label(tr("Random Tick Speed"), "caption", chatSpeedCard), 0, 0);
    csGrid->addWidget(label(tr("Chat Restriction"), "caption", chatSpeedCard), 0, 1);
    csGrid->addWidget(label(tr("Movement Authority"), "caption", chatSpeedCard), 0, 2);
    csGrid->addWidget(tickSpeedSpin, 1, 0);
    csGrid->addWidget(chatCombo, 1, 1);
    csGrid->addWidget(authMoveCombo, 1, 2);
    chatSpeedLay->addLayout(csGrid);
    mecLay->addWidget(chatSpeedCard);

    auto [engCard, engLay] = makeCard(tr("Simulation & Engine Rules"), mecInner);
    auto *engGrid = new QGridLayout;
    engGrid->setHorizontalSpacing(10);
    engGrid->setVerticalSpacing(10);
    auto *swWeather = makeToggle(ruleBool("doweathercycle", true), engCard);
    auto *swDaylight = makeToggle(ruleBool("dodaylightcycle", true), engCard);
    auto *swClientGen = makeToggle(propBool("client-side-chunk-generation-enabled", true), engCard, !isRunning);
    auto *swHashes = makeToggle(propBool("block-network-ids-are-hashes", true), engCard, !isRunning);
    auto *swBlockBreak = makeToggle(propBool("server-authoritative-block-breaking", false), engCard, !isRunning);
    auto *swReqPack = makeToggle(propBool("texturepack-required", false), engCard, !isRunning);
    auto *swContentLog = makeToggle(propBool("content-log-file-enabled", false), engCard, !isRunning);
    auto *swTelemetry = makeToggle(propBool("emit-server-telemetry", false), engCard, !isRunning);
    engGrid->addWidget(new ClickableOptionCard(tr("Weather Cycle"), tr("Enable rain, thunder, and snow transitions"), swWeather, theme_, engCard), 0, 0);
    engGrid->addWidget(new ClickableOptionCard(tr("Daylight Cycle"), tr("Advance world time between day and night"), swDaylight, theme_, engCard), 0, 1);
    engGrid->addWidget(new ClickableOptionCard(tr("Client-Side Chunk Gen"), tr("Offload initial chunk mesh work to clients"), swClientGen, theme_, engCard), 1, 0);
    engGrid->addWidget(new ClickableOptionCard(tr("Block Network ID Hashes"), tr("Use hash-based block IDs over the network"), swHashes, theme_, engCard), 1, 1);
    engGrid->addWidget(new ClickableOptionCard(tr("Server Auth Block Breaking"), tr("Validate block break timing server-side"), swBlockBreak, theme_, engCard), 2, 0);
    engGrid->addWidget(new ClickableOptionCard(tr("Require Resource Packs"), tr("Players must download packs before joining"), swReqPack, theme_, engCard), 2, 1);
    engGrid->addWidget(new ClickableOptionCard(tr("Content Log File"), tr("Write pack and script errors to disk"), swContentLog, theme_, engCard), 3, 0);
    engGrid->addWidget(new ClickableOptionCard(tr("Suppress Telemetry Notice"), tr("Sets emit-server-telemetry in server.properties"), swTelemetry, theme_, engCard), 3, 1);
    engLay->addLayout(engGrid);
    mecLay->addWidget(engCard);
    mecLay->addStretch();

    tabs->currentChanged = [this, stack](const QString &id) {
        int idx = 0;
        if (id == QLatin1String("generation")) idx = 1;
        else if (id == QLatin1String("network")) idx = 2;
        else if (id == QLatin1String("mechanics")) idx = 3;
        if (auto *target = stack->widget(idx)) {
            PageTransition::transitionTo(stack, target, animated_,
                                         MotionController::Scope::PageTransition,
                                         design::motion::workspaceTab().distancePx);
        }
    };
    tabs->setCurrentId(QStringLiteral("gameplay"), false);

    // Footer
    auto *footer = new QHBoxLayout;
    footer->setSpacing(10);
    auto *saveNote = label(isRunning ? tr("Applies gamerules live to the running server.")
                                     : tr("Saves server.properties atomically."),
                           "caption", &dlg);
    footer->addWidget(saveNote, 1);
    auto *cancelBtn = new ActionButton(tr("Cancel"));
    cancelBtn->setAppearance(theme_, animated_);
    auto *saveBtn = new ActionButton(isRunning ? tr("Apply Live Rules") : tr("Save Options"),
                                     QString{}, true);
    saveBtn->setObjectName(QStringLiteral("worldOptionsSaveButton"));
    saveBtn->setAppearance(theme_, animated_);
    footer->addWidget(cancelBtn);
    footer->addWidget(saveBtn);
    root->addLayout(footer);

    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, &dlg, [&] {
        // Persist gamerule preferences per server/world.
        const QList<std::pair<QString, QString>> liveRules{
            {QStringLiteral("playerssleepingpercentage"), QString::number(sleepSlider->value())},
            {QStringLiteral("pvp"), swPvp->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("showcoordinates"), swCoords->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("mobgriefing"), swMobGrief->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("naturalregeneration"), swNatRegen->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("keepinventory"), swKeepInv->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("doweathercycle"), swWeather->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("dodaylightcycle"), swDaylight->isChecked() ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("randomtickspeed"), QString::number(tickSpeedSpin->value())},
        };
        for (const auto &[k, v] : liveRules)
            appSettings.setValue(ruleKeyPrefix + k, v == QLatin1String("true") ? QVariant(true)
                                 : (v == QLatin1String("false") ? QVariant(false) : QVariant(v.toInt())));

        if (isRunning) {
            if (auto *live = manager_.find(def.id); live && live->running()) {
                for (const auto &[k, v] : liveRules)
                    live->submitCommand(QStringLiteral("gamerule %1 %2").arg(k, v));
            }
            status_->setText(tr("Applied %1 live gamerules to %2.").arg(liveRules.size()).arg(world.name));
            dlg.accept();
            return;
        }

        const auto tf = [](bool v) { return v ? QStringLiteral("true") : QStringLiteral("false"); };
        ServerProperties changes{
            {QStringLiteral("gamemode"), modeCombo->currentText()},
            {QStringLiteral("difficulty"), diffCombo->currentText()},
            {QStringLiteral("default-player-permission-level"), permCombo->currentData().toString()},
            {QStringLiteral("force-gamemode"), tf(swForceMode->isChecked())},
            {QStringLiteral("allow-cheats"), tf(swCheats->isChecked())},
            {QStringLiteral("level-name"), levelNameEdit->text().trimmed().isEmpty() ? world.directory : levelNameEdit->text().trimmed()},
            {QStringLiteral("level-seed"), levelSeedEdit->text().trimmed()},
            {QStringLiteral("level-type"), selectedLevelType},
            {QStringLiteral("transport"), selectedTransport},
            {QStringLiteral("server-port"), QString::number(portSpin->value())},
            {QStringLiteral("max-players"), QString::number(maxPlayersSpin->value())},
            {QStringLiteral("online-mode"), tf(swOnline->isChecked())},
            {QStringLiteral("allow-list"), tf(swAllowList->isChecked())},
            {QStringLiteral("enable-lan-visibility"), tf(swLan->isChecked())},
            {QStringLiteral("view-distance"), QString::number(viewDistSpin->value())},
            {QStringLiteral("tick-distance"), QString::number(tickDistSpin->value())},
            {QStringLiteral("player-idle-timeout"), QString::number(idleSpin->value())},
            {QStringLiteral("max-threads"), QString::number(threadsSpin->value())},
            {QStringLiteral("chat-restriction"), chatCombo->currentData().toString()},
            {QStringLiteral("server-authoritative-movement"), authMoveCombo->currentText()},
            {QStringLiteral("client-side-chunk-generation-enabled"), tf(swClientGen->isChecked())},
            {QStringLiteral("block-network-ids-are-hashes"), tf(swHashes->isChecked())},
            {QStringLiteral("server-authoritative-block-breaking"), tf(swBlockBreak->isChecked())},
            {QStringLiteral("texturepack-required"), tf(swReqPack->isChecked())},
            {QStringLiteral("content-log-file-enabled"), tf(swContentLog->isChecked())},
            {QStringLiteral("emit-server-telemetry"), tf(swTelemetry->isChecked())},
        };
        const QByteArray updated = content::patchProperties(cfg.original, changes);
        if (const QString err = content::commitConfig(def, QStringLiteral("server.properties"), cfg, updated);
            !err.isEmpty()) {
            QMessageBox::warning(&dlg, tr("World Options"), err);
            return;
        }
        status_->setText(tr("Saved world options to server.properties."));
        refresh();
        dlg.accept();
    });

    dlg.exec();
}
