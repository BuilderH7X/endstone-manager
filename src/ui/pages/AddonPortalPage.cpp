#include "ui/pages/AddonPortalPage.hpp"

#include "content/BedrockPacks.hpp"
#include "content/CompatibilityEngine.hpp"
#include "content/ContentInventory.hpp"
#include "content/ContentProvenance.hpp"
#include "content/ImportReview.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QString formatOverlayRating(double r)
{
    if (r <= 0.0)
        return QStringLiteral("4.5");
    return QString::number(r, 'f', r >= 10.0 ? 0 : 1);
}

QString escapeMnemonic(QString text)
{
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

// Minimal wrapping flow layout so quick-search tags and category pills never clip at narrow widths
class ChipFlowLayout final : public QLayout {
public:
    explicit ChipFlowLayout(QWidget *parent = nullptr, int spacing = 6)
        : QLayout(parent), spacing_(spacing)
    {
        setContentsMargins(0, 0, 0, 0);
    }
    ~ChipFlowLayout() override
    {
        while (QLayoutItem *item = takeAt(0))
            delete item;
    }

    void addItem(QLayoutItem *item) override { items_.append(item); }
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem *itemAt(int index) const override { return items_.value(index); }
    QLayoutItem *takeAt(int index) override
    {
        return (index >= 0 && index < items_.size()) ? items_.takeAt(index) : nullptr;
    }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return doLayout(QRect(0, 0, width, 0), true); }
    void setGeometry(const QRect &rect) override
    {
        QLayout::setGeometry(rect);
        doLayout(rect, false);
    }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override
    {
        QSize sz;
        for (const auto *item : items_)
            sz = sz.expandedTo(item->minimumSize());
        const auto m = contentsMargins();
        return sz + QSize(m.left() + m.right(), m.top() + m.bottom());
    }

private:
    int doLayout(const QRect &rect, bool testOnly) const
    {
        const auto m = contentsMargins();
        const QRect eff = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
        int x = eff.x();
        int y = eff.y();
        int lineHeight = 0;
        for (auto *item : items_) {
            const QWidget *wid = item->widget();
            if (wid && wid->isHidden())
                continue;
            const QSize hint = item->sizeHint();
            int nextX = x + hint.width() + spacing_;
            if (nextX - spacing_ > eff.right() && lineHeight > 0) {
                x = eff.x();
                y = y + lineHeight + spacing_;
                nextX = x + hint.width() + spacing_;
                lineHeight = 0;
            }
            if (!testOnly)
                item->setGeometry(QRect(QPoint(x, y), hint));
            x = nextX;
            lineHeight = qMax(lineHeight, hint.height());
        }
        return y + lineHeight - rect.y() + m.bottom();
    }

    QList<QLayoutItem *> items_;
    int spacing_ = 6;
};

QString elidedForWidth(const QString &text, const QFontMetrics &fm, int width)
{
    return fm.elidedText(text, Qt::ElideRight, qMax(60, width));
}

// Custom-painted rounded thumbnail with cover-crop scaling and optional overlay pills (MCPEDL banner style)
class PortalThumbWidget final : public QWidget {
public:
    explicit PortalThumbWidget(bool bannerMode, const QColor &accent, const QColor &bg,
                               const QColor &border, const QColor &muted, QWidget *parent = nullptr)
        : QWidget(parent), bannerMode_(bannerMode), accent_(accent), bg_(bg), border_(border), muted_(muted)
    {
        if (bannerMode_) {
            setFixedHeight(138);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        } else {
            setFixedSize(52, 52);
        }
    }

    void setPixmap(const QPixmap &pm)
    {
        pixmap_ = pm;
        update();
    }

    void setOverlayBadges(const QString &category, const QString &rating, const QString &downloads)
    {
        catText_ = category;
        ratingText_ = rating;
        dlText_ = downloads;
        update();
    }

    void setColors(const QColor &accent, const QColor &bg, const QColor &border, const QColor &muted)
    {
        accent_ = accent;
        bg_ = bg;
        border_ = border;
        muted_ = muted;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QRectF r = rect().adjusted(0.5, 0.5, -0.5, -0.5);
        const qreal rad = bannerMode_ ? 10.0 : 10.0;

        QPainterPath clip;
        clip.addRoundedRect(r, rad, rad);
        p.setClipPath(clip);
        p.fillRect(r, bg_);

        if (!pixmap_.isNull()) {
            const QSizeF src = pixmap_.size();
            const qreal scale = qMax(r.width() / qMax(1.0, src.width()), r.height() / qMax(1.0, src.height()));
            const QSizeF drawn(src.width() * scale, src.height() * scale);
            const QRectF target(r.center().x() - drawn.width() / 2.0,
                                r.center().y() - drawn.height() / 2.0,
                                drawn.width(), drawn.height());
            p.drawPixmap(target, pixmap_, QRectF(pixmap_.rect()));
        } else {
            QColor tint = accent_;
            tint.setAlpha(28);
            p.fillRect(r, tint);
            const int iconSz = bannerMode_ ? 34 : 24;
            const QPixmap ic = interfaceIcon(bannerMode_ ? QStringLiteral("addons") : QStringLiteral("plugins"),
                                             accent_, iconSz).pixmap(iconSz, iconSz);
            p.drawPixmap(qRound(r.center().x() - iconSz / 2.0),
                         qRound(r.center().y() - iconSz / 2.0), ic);
        }

        if (bannerMode_) {
            QFont badgeFont = font();
            badgeFont.setPixelSize(10);
            badgeFont.setWeight(QFont::Bold);
            p.setFont(badgeFont);
            const QFontMetrics fm(badgeFont);

            auto drawPill = [&](const QString &text, const QColor &fg, const QColor &borderCol,
                                bool rightAlign, bool bottomAlign) {
                if (text.isEmpty())
                    return;
                const int padX = 7;
                const int w = fm.horizontalAdvance(text) + padX * 2;
                const int h = 20;
                const qreal x = rightAlign ? (r.right() - 8.0 - w) : (r.left() + 8.0);
                const qreal y = bottomAlign ? (r.bottom() - 8.0 - h) : (r.top() + 8.0);
                const QRectF pill(x, y, w, h);
                p.setBrush(QColor(11, 14, 20, 205));
                QPen bp(borderCol, 1.0);
                p.setPen(bp);
                p.drawRoundedRect(pill, 6.0, 6.0);
                p.setPen(fg);
                p.drawText(pill, Qt::AlignCenter, text);
            };

            QColor catBorder = accent_;
            catBorder.setAlpha(140);
            drawPill(catText_, accent_.lighter(118), catBorder, false, false);
            if (!ratingText_.isEmpty())
                drawPill(QString::fromUtf8("\xE2\x98\x85 ") + ratingText_, QColor("#FBBF24"), QColor(251, 191, 36, 130), true, false);
            if (!dlText_.isEmpty())
                drawPill(QString::fromUtf8("\xE2\x86\x93 ") + dlText_, QColor("#E2E8F0"), QColor(148, 163, 184, 100), true, true);
        }

        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(border_, 1.0));
        p.drawRoundedRect(r, rad, rad);
    }

private:
    bool bannerMode_ = true;
    QColor accent_, bg_, border_, muted_;
    QPixmap pixmap_;
    QString catText_, ratingText_, dlText_;
};

QString tagChipStyle(bool active, const QColor &accent, const Theme &theme)
{
    if (active) {
        return QStringLiteral(
            "QPushButton { background:%1; color:%2; border:1px solid %1; border-radius:8px;"
            " padding:4px 10px; font-size:11px; font-weight:700; }"
            "QPushButton:hover { background:%3; }")
            .arg(accent.name(), design::readableTextOn(accent).name(), accent.lighter(110).name());
    }
    return QStringLiteral(
        "QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:8px;"
        " padding:4px 10px; font-size:11px; font-weight:600; }"
        "QPushButton:hover { background:%4; color:%5; border-color:%6; }")
        .arg(theme.inset.name(), theme.muted.name(), theme.border.name(),
             theme.hover.name(), theme.text.name(), accent.name());
}

QString categoryPillStyle(bool active, bool curseForgeStyle, const QColor &accent, const Theme &theme)
{
    if (active) {
        if (curseForgeStyle) {
            return QStringLiteral(
                "QPushButton { background:rgba(%1,%2,%3,0.18); color:%4; border:1px solid rgba(%1,%2,%3,0.55);"
                " border-radius:9px; padding:5px 12px; font-size:12px; font-weight:700; }")
                .arg(accent.red()).arg(accent.green()).arg(accent.blue()).arg(theme.light ? accent.darker(125).name() : accent.lighter(115).name());
        }
        return QStringLiteral(
            "QPushButton { background:%1; color:%2; border:1px solid %1; border-radius:9px;"
            " padding:5px 12px; font-size:12px; font-weight:700; }")
            .arg(accent.name(), design::readableTextOn(accent).name());
    }
    return QStringLiteral(
        "QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:9px;"
        " padding:5px 12px; font-size:12px; font-weight:600; }"
        "QPushButton:hover { background:%4; color:%5; }")
        .arg(theme.inset.name(), theme.muted.name(), theme.border.name(), theme.hover.name(), theme.text.name());
}

QString sortSegmentStyle(bool active, const QColor &accent, const Theme &theme)
{
    if (active) {
        return QStringLiteral(
            "QPushButton { background:%1; color:%2; border:none; border-radius:7px;"
            " padding:5px 10px; font-size:11px; font-weight:700; }")
            .arg(accent.name(), design::readableTextOn(accent).name());
    }
    return QStringLiteral(
        "QPushButton { background:transparent; color:%1; border:none; border-radius:7px;"
        " padding:5px 10px; font-size:11px; font-weight:600; }"
        "QPushButton:hover { color:%2; background:%3; }")
        .arg(theme.muted.name(), theme.text.name(), theme.hover.name());
}

} // namespace

AddonPortalPage::AddonPortalPage(PortalKind kind,
                                 ServerManager &manager,
                                 content::ContentInventoryService *inventory,
                                 QWidget *parent)
    : QWidget(parent)
    , kind_(kind)
    , manager_(manager)
    , inventory_(inventory)
    , mcpedl_(kind == PortalKind::Mcpedl ? std::make_shared<content::provider::McpedlProvider>() : nullptr)
    , curseforge_(kind == PortalKind::CurseForge ? std::make_shared<content::provider::CurseForgeProvider>() : nullptr)
    , sortKey_(kind == PortalKind::Mcpedl ? QStringLiteral("latest") : QStringLiteral("newest"))
{
    setObjectName(kind == PortalKind::Mcpedl ? QStringLiteral("mcpedlPortalPage") : QStringLiteral("curseForgePortalPage"));
    setAttribute(Qt::WA_StyledBackground);

    searchDebounce_.setSingleShot(true);
    searchDebounce_.setInterval(300);
    connect(&searchDebounce_, &QTimer::timeout, this, [this] {
        activeQuery_ = searchInput_ ? searchInput_->text().trimmed() : QString{};
        updateQuickTagStyles();
        loadPage(1, false, false);
    });

    resizeDebounce_.setSingleShot(true);
    resizeDebounce_.setInterval(80);
    connect(&resizeDebounce_, &QTimer::timeout, this, [this] {
        const int cols = computeColumnCount();
        if (cols != lastCols_ && !items_.isEmpty())
            renderItems();
    });

    buildUi();
    connect(&manager_, &ServerManager::activeChanged, this, &AddonPortalPage::refreshTargetServer);
    refreshTargetServer();
}

AddonPortalPage::~AddonPortalPage()
{
    cancelActiveInstall();
    if (mcpedl_) mcpedl_->cancel();
    if (curseforge_) curseforge_->cancel();
}

QColor AddonPortalPage::accentColor() const
{
    return kind_ == PortalKind::Mcpedl ? QColor("#10B981") : QColor("#F97316");
}

QString AddonPortalPage::accentName() const
{
    return accentColor().name();
}

std::shared_ptr<content::provider::IContentProvider> AddonPortalPage::providerObject() const
{
    if (mcpedl_) return mcpedl_;
    return curseforge_;
}

void AddonPortalPage::setTransportForTesting(net::AsyncHttpTransport transport)
{
    if (mcpedl_) mcpedl_->setTransportForTesting(std::move(transport));
    if (curseforge_) curseforge_->setTransportForTesting(std::move(transport));
}

bool AddonPortalPage::isSetupPanelVisible() const
{
    return setupPanel_ && !setupPanel_->isHidden();
}

void AddonPortalPage::openFilesModalForFirstItem()
{
    if (!items_.isEmpty())
        openFilesDialog(items_.first());
}

void AddonPortalPage::loadNextPageForTesting()
{
    if (hasMore_ && !loading_ && !loadingMore_)
        loadPage(currentPage_ + 1, true, false);
}

void AddonPortalPage::triggerQuickTagForTesting(const QString &query)
{
    for (const auto &pair : quickTagButtons_) {
        if (pair.first == query) {
            pair.second->click();
            return;
        }
    }
}

void AddonPortalPage::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 4, 2, 4);
    root->setSpacing(10);

    // Header Banner Card (responsive 2-row reflow on narrow windows)
    headerCard_ = new QFrame(this);
    headerCard_->setObjectName(QStringLiteral("portalHeaderCard"));
    auto *hLay = new QBoxLayout(QBoxLayout::LeftToRight, headerCard_);
    hLay->setObjectName(QStringLiteral("portalHeaderBox"));
    hLay->setContentsMargins(14, 12, 14, 12);
    hLay->setSpacing(12);

    auto *leftGroup = new QHBoxLayout();
    leftGroup->setContentsMargins(0, 0, 0, 0);
    leftGroup->setSpacing(12);

    headerIcon_ = new QLabel(headerCard_);
    headerIcon_->setFixedSize(44, 44);
    headerIcon_->setAlignment(Qt::AlignCenter);
    leftGroup->addWidget(headerIcon_, 0, Qt::AlignTop);

    auto *titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(3);
    auto *titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(8);

    headerTitle_ = new QLabel(kind_ == PortalKind::Mcpedl
        ? tr("MCPEDL ADD-ONS PORTAL") : tr("CURSEFORGE BEDROCK"), headerCard_);
    headerTitle_->setObjectName(QStringLiteral("portalHeaderTitle"));
    QFont tf = headerTitle_->font();
    tf.setPixelSize(16);
    tf.setWeight(QFont::Black);
    headerTitle_->setFont(tf);
    titleRow->addWidget(headerTitle_);

    extBadge_ = new StatusBadge(tr("Extension"), NoticeTone::Accent, headerCard_);
    liveBadge_ = new StatusBadge(tr("Real-Time Sync"), NoticeTone::Accent, headerCard_);
    titleRow->addWidget(extBadge_);
    titleRow->addWidget(liveBadge_);
    titleRow->addStretch();
    titleCol->addLayout(titleRow);

    headerSubtitle_ = new QLabel(kind_ == PortalKind::Mcpedl
        ? tr("Discover, browse, and safely install community-created Minecraft Bedrock add-ons directly into your server.")
        : tr("Explore Minecraft Bedrock add-ons, worlds, texture packs, and scripts — no API key required."),
        headerCard_);
    headerSubtitle_->setWordWrap(true);
    headerSubtitle_->setObjectName(QStringLiteral("caption"));
    titleCol->addWidget(headerSubtitle_);
    leftGroup->addLayout(titleCol, 1);
    hLay->addLayout(leftGroup, 1);

    auto *rightRow = new QHBoxLayout();
    rightRow->setContentsMargins(0, 0, 0, 0);
    rightRow->setSpacing(8);

    serverPill_ = new QFrame(headerCard_);
    serverPill_->setObjectName(QStringLiteral("portalServerPill"));
    auto *spLay = new QHBoxLayout(serverPill_);
    spLay->setContentsMargins(10, 5, 10, 5);
    spLay->setSpacing(5);
    auto *spLbl = label(tr("Target:"), "caption", serverPill_);
    serverPillValue_ = new QLabel(tr("None Selected"), serverPill_);
    serverPillValue_->setMaximumWidth(160);
    QFont svf = serverPillValue_->font();
    svf.setWeight(QFont::Bold);
    serverPillValue_->setFont(svf);
    spLay->addWidget(spLbl);
    spLay->addWidget(serverPillValue_);
    rightRow->addWidget(serverPill_);

    if (kind_ == PortalKind::CurseForge) {
        apiKeyBtn_ = new ActionButton(tr("API Key"), "settings");
        apiKeyBtn_->setObjectName(QStringLiteral("cfApiKeyHeaderButton"));
        connect(apiKeyBtn_, &QPushButton::clicked, this, &AddonPortalPage::openApiKeySettings);
        rightRow->addWidget(apiKeyBtn_);
    }

    syncBtn_ = new ActionButton(tr("Check Updates & Sync"), "restart");
    syncBtn_->setObjectName(QStringLiteral("portalSyncButton"));
    syncBtn_->setToolTip(tr("Purge cached listings and fetch fresh results live from upstream."));
    connect(syncBtn_, &QPushButton::clicked, this, [this] { reloadLive(true); });
    rightRow->addWidget(syncBtn_);

    refreshBtn_ = new ActionButton(tr("Refresh"), "restart");
    refreshBtn_->setObjectName(QStringLiteral("portalRefreshButton"));
    connect(refreshBtn_, &QPushButton::clicked, this, [this] { reloadLive(false); });
    rightRow->addWidget(refreshBtn_);
    rightRow->addStretch();

    hLay->addLayout(rightRow);
    root->addWidget(headerCard_);

    // CurseForge inline BYO API key setup panel
    if (kind_ == PortalKind::CurseForge) {
        buildSetupPanel(this);
        root->addWidget(setupPanel_);
    }

    // Download progress banner
    downloadBanner_ = new QFrame(this);
    downloadBanner_->setObjectName(QStringLiteral("portalDownloadBanner"));
    auto *dbLay = new QHBoxLayout(downloadBanner_);
    dbLay->setContentsMargins(12, 8, 12, 8);
    dbLay->setSpacing(10);
    downloadLabel_ = new QLabel(tr("Downloading package…"), downloadBanner_);
    downloadLabel_->setWordWrap(true);
    downloadProgress_ = new QProgressBar(downloadBanner_);
    downloadProgress_->setRange(0, 100);
    downloadProgress_->setMaximumWidth(240);
    downloadProgress_->setFixedHeight(8);
    downloadProgress_->setTextVisible(false);
    cancelDownloadBtn_ = new ActionButton(tr("Cancel"), "close");
    connect(cancelDownloadBtn_, &QPushButton::clicked, this, &AddonPortalPage::cancelActiveInstall);
    dbLay->addWidget(downloadLabel_, 1);
    dbLay->addWidget(downloadProgress_);
    dbLay->addWidget(cancelDownloadBtn_);
    downloadBanner_->hide();
    root->addWidget(downloadBanner_);

    // Control Bar Card (Search, Sort, Quick Tags, Category Pills, Result Count)
    controlBar_ = new QFrame(this);
    controlBar_->setObjectName(QStringLiteral("portalControlBar"));
    auto *cbLay = new QVBoxLayout(controlBar_);
    cbLay->setContentsMargins(12, 10, 12, 10);
    cbLay->setSpacing(9);

    auto *searchRow = new QHBoxLayout();
    searchRow->setContentsMargins(0, 0, 0, 0);
    searchRow->setSpacing(8);

    searchInput_ = new QLineEdit(controlBar_);
    searchInput_->setObjectName(QStringLiteral("portalSearchInput"));
    searchInput_->setMinimumHeight(34);
    searchInput_->setPlaceholderText(kind_ == PortalKind::Mcpedl
        ? tr("Search MCPEDL for furniture, backpacks, guns, zombies, shaders...")
        : tr("Search CurseForge Bedrock add-ons, texture packs, or worlds (e.g. Bare Bones, Actions & Stuff)..."));
    connect(searchInput_, &QLineEdit::textChanged, this, [this](const QString &txt) {
        if (clearSearchBtn_)
            clearSearchBtn_->setVisible(!txt.isEmpty());
        searchDebounce_.start();
    });
    connect(searchInput_, &QLineEdit::returnPressed, this, [this] {
        searchDebounce_.stop();
        activeQuery_ = searchInput_->text().trimmed();
        updateQuickTagStyles();
        loadPage(1, false, false);
    });
    searchRow->addWidget(searchInput_, 1);

    clearSearchBtn_ = new QPushButton(tr("Clear"), controlBar_);
    clearSearchBtn_->setObjectName(QStringLiteral("portalClearSearch"));
    clearSearchBtn_->setCursor(Qt::PointingHandCursor);
    clearSearchBtn_->setMinimumHeight(32);
    clearSearchBtn_->hide();
    connect(clearSearchBtn_, &QPushButton::clicked, this, [this] {
        searchDebounce_.stop();
        searchInput_->clear();
        activeQuery_.clear();
        updateQuickTagStyles();
        loadPage(1, false, false);
    });
    searchRow->addWidget(clearSearchBtn_);

    searchBtn_ = new ActionButton(tr("Search"), "search", true);
    searchBtn_->setObjectName(QStringLiteral("portalSearchButton"));
    connect(searchBtn_, &QPushButton::clicked, this, [this] {
        searchDebounce_.stop();
        activeQuery_ = searchInput_->text().trimmed();
        updateQuickTagStyles();
        loadPage(1, false, false);
    });
    searchRow->addWidget(searchBtn_);

    if (kind_ == PortalKind::Mcpedl) {
        searchRow->addWidget(label(tr("Sort by:"), "caption", controlBar_));
        mcpedlSortCombo_ = new QComboBox(controlBar_);
        mcpedlSortCombo_->setObjectName(QStringLiteral("mcpedlSortCombo"));
        mcpedlSortCombo_->setMinimumHeight(32);
        mcpedlSortCombo_->addItem(tr("Latest Uploads"), QStringLiteral("latest"));
        mcpedlSortCombo_->addItem(tr("Most Popular (All Time)"), QStringLiteral("popular"));
        mcpedlSortCombo_->addItem(tr("Trending (This Week)"), QStringLiteral("popular-week"));
        mcpedlSortCombo_->addItem(tr("Top Rated (This Month)"), QStringLiteral("popular-month"));
        connect(mcpedlSortCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
            sortKey_ = mcpedlSortCombo_->currentData().toString();
            loadPage(1, false, false);
        });
        searchRow->addWidget(mcpedlSortCombo_);
    } else {
        auto *seg = new QFrame(controlBar_);
        seg->setObjectName(QStringLiteral("cfSortSegment"));
        auto *segLay = new QHBoxLayout(seg);
        segLay->setContentsMargins(3, 3, 3, 3);
        segLay->setSpacing(2);
        const QList<QPair<QString, QString>> sorts{
            {QStringLiteral("newest"), tr("Newest Uploads")},
            {QStringLiteral("popular"), tr("Most Popular")},
            {QStringLiteral("downloads"), tr("Downloads")}
        };
        for (const auto &s : sorts) {
            auto *btn = new QPushButton(s.second, seg);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setObjectName(QStringLiteral("cfSort_%1").arg(s.first));
            connect(btn, &QPushButton::clicked, this, [this, key = s.first] {
                sortKey_ = key;
                updateSortStyles();
                loadPage(1, false, false);
            });
            segLay->addWidget(btn);
            cfSortButtons_.append({s.first, btn});
        }
        searchRow->addWidget(seg);
    }
    cbLay->addLayout(searchRow);

    // Quick search tag chips row (wrapping ChipFlowLayout avoids narrow-width clipping)
    quickTagsRow_ = new QWidget(controlBar_);
    auto *qtLay = new ChipFlowLayout(quickTagsRow_, 6);
    auto *popLbl = label(tr("Popular:"), "caption", quickTagsRow_);
    popLbl->setMinimumHeight(24);
    qtLay->addWidget(popLbl);
    const QList<QPair<QString, QString>> tags = (kind_ == PortalKind::Mcpedl)
        ? QList<QPair<QString, QString>>{
            {QStringLiteral("furniture"), tr("Furniture")},
            {QStringLiteral("backpack"), tr("Backpacks")},
            {QStringLiteral("weapon"), tr("Weapons & Armor")},
            {QStringLiteral("guns"), tr("Guns & Firearms")},
            {QStringLiteral("zombie"), tr("Zombies Survival")},
            {QStringLiteral("pokemon"), tr("Pok\u00e9drock")},
            {QStringLiteral("shader"), tr("Shaders")},
            {QStringLiteral("vehicle"), tr("Cars & Vehicles")},
            {QStringLiteral("skyblock"), tr("SkyBlock")}
        }
        : QList<QPair<QString, QString>>{
            {QStringLiteral("Bare Bones"), tr("Bare Bones")},
            {QStringLiteral("Actions & Stuff"), tr("Actions & Stuff")},
            {QStringLiteral("furniture"), tr("Furniture")},
            {QStringLiteral("backpack"), tr("Backpacks")},
            {QStringLiteral("shader"), tr("Shaders")},
            {QStringLiteral("dynamic light"), tr("Dynamic Light")},
            {QStringLiteral("survival"), tr("Survival")}
        };
    for (const auto &t : tags) {
        auto *btn = new QPushButton(escapeMnemonic(t.second), quickTagsRow_);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setObjectName(QStringLiteral("quickTag_%1").arg(t.first));
        connect(btn, &QPushButton::clicked, this, [this, q = t.first] {
            searchDebounce_.stop();
            const bool isActive = (activeQuery_.compare(q, Qt::CaseInsensitive) == 0);
            activeQuery_ = isActive ? QString{} : q;
            searchInput_->blockSignals(true);
            searchInput_->setText(activeQuery_);
            searchInput_->blockSignals(false);
            clearSearchBtn_->setVisible(!activeQuery_.isEmpty());
            updateQuickTagStyles();
            loadPage(1, false, false);
        });
        qtLay->addWidget(btn);
        quickTagButtons_.append({t.first, btn});
    }
    cbLay->addWidget(quickTagsRow_);

    // Category pills + result count row
    auto *catRow = new QHBoxLayout();
    catRow->setContentsMargins(0, 0, 0, 0);
    catRow->setSpacing(6);
    const QList<QPair<QString, QString>> cats = (kind_ == PortalKind::Mcpedl)
        ? QList<QPair<QString, QString>>{
            {QStringLiteral("all"), tr("All Add-Ons")},
            {QStringLiteral("addons"), tr("Add-Ons")},
            {QStringLiteral("texture-packs"), tr("Texture Packs")},
            {QStringLiteral("maps"), tr("Maps & Worlds")},
            {QStringLiteral("scripts"), tr("Scripts")}
        }
        : QList<QPair<QString, QString>>{
            {QStringLiteral("all"), tr("All")},
            {QStringLiteral("addons"), tr("Add-Ons")},
            {QStringLiteral("texture-packs"), tr("Texture Packs")},
            {QStringLiteral("maps"), tr("Worlds")},
            {QStringLiteral("scripts"), tr("Scripts")}
        };
    for (const auto &c : cats) {
        auto *btn = new QPushButton(escapeMnemonic(c.second), controlBar_);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setObjectName(QStringLiteral("portalCat_%1").arg(c.first));
        connect(btn, &QPushButton::clicked, this, [this, slug = c.first] {
            if (category_ == slug)
                return;
            category_ = slug;
            updateCategoryStyles();
            loadPage(1, false, false);
        });
        catRow->addWidget(btn);
        categoryButtons_.append({c.first, btn});
    }
    catRow->addStretch();
    resultCountLabel_ = label({}, "caption", controlBar_);
    resultCountLabel_->setObjectName(QStringLiteral("portalResultCount"));
    catRow->addWidget(resultCountLabel_);
    cbLay->addLayout(catRow);

    root->addWidget(controlBar_);

    // Error / Offline notice (hidden while CurseForge inline setup panel is visible)
    errorNotice_ = new InlineNotice(NoticeTone::Warning, this);
    errorNotice_->setObjectName(QStringLiteral("portalErrorNotice"));
    errorNotice_->hide();
    root->addWidget(errorNotice_);

    // Scrollable grid host
    scrollArea_ = new QScrollArea(this);
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea_->setFrameShape(QFrame::NoFrame);
    scrollArea_->viewport()->setAutoFillBackground(false);

    auto *scrollContent = new QWidget(scrollArea_);
    scrollContent->setObjectName(QStringLiteral("portalScrollContent"));
    auto *scLay = new QVBoxLayout(scrollContent);
    scLay->setContentsMargins(0, 2, 4, 8);
    scLay->setSpacing(12);

    skeletonHost_ = new QWidget(scrollContent);
    skeletonGrid_ = new QGridLayout(skeletonHost_);
    skeletonGrid_->setContentsMargins(0, 0, 0, 0);
    skeletonGrid_->setSpacing(12);
    for (int i = 0; i < 6; ++i) {
        auto *sk = new SkeletonCard(kind_ == PortalKind::Mcpedl ? 250 : 185, skeletonHost_);
        skeletons_.append(sk);
        skeletonGrid_->addWidget(sk, i / 3, i % 3);
    }
    skeletonHost_->hide();
    scLay->addWidget(skeletonHost_);

    gridHost_ = new QWidget(scrollContent);
    gridHost_->setObjectName(QStringLiteral("portalCardsGrid"));
    gridLayout_ = new QGridLayout(gridHost_);
    gridLayout_->setContentsMargins(0, 0, 0, 0);
    gridLayout_->setSpacing(12);
    scLay->addWidget(gridHost_);

    emptyState_ = new EmptyState(kind_ == PortalKind::Mcpedl ? QStringLiteral("catalogue") : QStringLiteral("plugins"),
        tr("No community packs matched your query"),
        tr("Try clearing your search keyword or switching categories to explore more Bedrock add-ons."),
        scrollContent);
    emptyState_->setPrimaryAction(tr("Clear Filters"), "reset", [this] {
        searchDebounce_.stop();
        searchInput_->clear();
        activeQuery_.clear();
        category_ = QStringLiteral("all");
        clearSearchBtn_->hide();
        updateQuickTagStyles();
        updateCategoryStyles();
        loadPage(1, false, false);
    });
    emptyState_->hide();
    scLay->addWidget(emptyState_);

    // Remote Pagination footer
    footerBar_ = new QWidget(scrollContent);
    auto *ftLay = new QHBoxLayout(footerBar_);
    ftLay->setContentsMargins(0, 6, 0, 6);
    ftLay->addStretch();
    loadMoreBtn_ = new ActionButton(tr("Load More Add-Ons"), "download");
    loadMoreBtn_->setObjectName(QStringLiteral("portalLoadMoreButton"));
    connect(loadMoreBtn_, &QPushButton::clicked, this, [this] {
        if (!loading_ && !loadingMore_ && hasMore_)
            loadPage(currentPage_ + 1, true, false);
    });
    ftLay->addWidget(loadMoreBtn_);
    allLoadedLabel_ = label(tr("All available add-ons loaded"), "caption", footerBar_);
    allLoadedLabel_->hide();
    ftLay->addWidget(allLoadedLabel_);
    ftLay->addStretch();
    footerBar_->hide();
    scLay->addWidget(footerBar_);
    scLay->addStretch(1);

    scrollArea_->setWidget(scrollContent);
    root->addWidget(scrollArea_, 1);

    setAppearance(theme_, animated_);
    updateSetupVisibility();
}

void AddonPortalPage::buildSetupPanel(QWidget *parent)
{
    setupPanel_ = new QFrame(parent);
    setupPanel_->setObjectName(QStringLiteral("cfApiKeySetupPanel"));
    auto *lay = new QVBoxLayout(setupPanel_);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(10);

    auto *title = new QLabel(tr("CurseForge Connection & Optional Personal API Key"), setupPanel_);
    QFont tf = title->font();
    tf.setPixelSize(14);
    tf.setWeight(QFont::Bold);
    title->setFont(tf);
    lay->addWidget(title);

    auto *desc = new QLabel(
        tr("The built-in CurseForge Bedrock gateway works automatically with zero setup and keeps API credentials off GitHub and out of the app binary. Optionally paste your own personal key from console.curseforge.com below to connect directly using your own quota."),
        setupPanel_);
    desc->setWordWrap(true);
    desc->setObjectName(QStringLiteral("caption"));
    lay->addWidget(desc);

    auto *inputRow = new QHBoxLayout();
    inputRow->setSpacing(8);
    apiKeyInput_ = new QLineEdit(setupPanel_);
    apiKeyInput_->setObjectName(QStringLiteral("cfApiKeyInput"));
    apiKeyInput_->setEchoMode(QLineEdit::Password);
    apiKeyInput_->setMinimumHeight(34);
    apiKeyInput_->setPlaceholderText(tr("Optional personal CurseForge API key (stored locally)"));
    apiKeyInput_->setText(content::provider::CurseForgeProvider::configuredApiKey());
    inputRow->addWidget(apiKeyInput_, 1);

    apiKeyToggle_ = new QPushButton(tr("Show"), setupPanel_);
    apiKeyToggle_->setCursor(Qt::PointingHandCursor);
    apiKeyToggle_->setMinimumHeight(34);
    connect(apiKeyToggle_, &QPushButton::clicked, this, [this] {
        const bool masked = (apiKeyInput_->echoMode() == QLineEdit::Password);
        apiKeyInput_->setEchoMode(masked ? QLineEdit::Normal : QLineEdit::Password);
        apiKeyToggle_->setText(masked ? tr("Hide") : tr("Show"));
    });
    inputRow->addWidget(apiKeyToggle_);
    lay->addLayout(inputRow);

    auto *btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);
    testKeyBtn_ = new ActionButton(tr("Test Connection"), "check");
    testKeyBtn_->setObjectName(QStringLiteral("cfTestKeyButton"));
    connect(testKeyBtn_, &QPushButton::clicked, this, &AddonPortalPage::testApiKeyConnection);
    saveKeyBtn_ = new ActionButton(tr("Save & Connect"), "plugins", true);
    saveKeyBtn_->setObjectName(QStringLiteral("cfSaveKeyButton"));
    connect(saveKeyBtn_, &QPushButton::clicked, this, &AddonPortalPage::saveAndConnectApiKey);
    getKeyBtn_ = new ActionButton(tr("Get API Key…"), "worlds");
    connect(getKeyBtn_, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://console.curseforge.com/")));
    });
    clearKeyBtn_ = new ActionButton(tr("Use Built-In Gateway"), "trash");
    clearKeyBtn_->setVariant(ActionButton::Variant::Destructive);
    connect(clearKeyBtn_, &QPushButton::clicked, this, [this] {
        content::provider::CurseForgeProvider::clearApiKey();
        apiKeyInput_->clear();
        forceShowSetup_ = false;
        updateSetupVisibility();
        reloadLive(true);
        if (setupStatusLabel_)
            setupStatusLabel_->setText(tr("Personal key cleared. Switched back to built-in gateway."));
    });
    btnRow->addWidget(saveKeyBtn_);
    btnRow->addWidget(testKeyBtn_);
    btnRow->addWidget(getKeyBtn_);
    btnRow->addWidget(clearKeyBtn_);
    btnRow->addStretch();
    lay->addLayout(btnRow);

    setupStatusLabel_ = label({}, "caption", setupPanel_);
    setupStatusLabel_->setWordWrap(true);
    lay->addWidget(setupStatusLabel_);
}

void AddonPortalPage::updateSetupVisibility()
{
    if (kind_ != PortalKind::CurseForge)
        return;
    const bool ready = content::provider::CurseForgeProvider::isReady();
    const bool hasKey = content::provider::CurseForgeProvider::hasApiKey();
    const bool showSetup = !ready || forceShowSetup_;
    if (setupPanel_)
        setupPanel_->setVisible(showSetup);
    if (clearKeyBtn_)
        clearKeyBtn_->setVisible(hasKey);
    if (apiKeyBtn_)
        apiKeyBtn_->setVisible(ready && !forceShowSetup_);
    // Avoid duplicate error banner, loading skeletons, quick tags, and Load More while setup panel is open
    if (showSetup) {
        hideErrorNotice();
        renderSkeletons(false);
        if (quickTagsRow_) quickTagsRow_->hide();
        if (emptyState_) emptyState_->hide();
        if (footerBar_) footerBar_->hide();
        if (controlBar_) controlBar_->setVisible(ready);
        if (gridHost_) gridHost_->setVisible(ready && !items_.isEmpty());
    } else {
        if (controlBar_) controlBar_->show();
        if (quickTagsRow_) quickTagsRow_->show();
        if (gridHost_) gridHost_->show();
    }
}

void AddonPortalPage::openApiKeySettings()
{
    if (kind_ != PortalKind::CurseForge)
        return;
    forceShowSetup_ = true;
    if (apiKeyInput_)
        apiKeyInput_->setText(content::provider::CurseForgeProvider::configuredApiKey());
    if (setupStatusLabel_)
        setupStatusLabel_->clear();
    updateSetupVisibility();
}

void AddonPortalPage::testApiKeyConnection()
{
    if (!curseforge_ || !apiKeyInput_)
        return;
    const QString key = apiKeyInput_->text().trimmed();
    testKeyBtn_->setLoading(true);
    setupStatusLabel_->setText(tr("Testing connection to CurseForge Bedrock API v1…"));
    curseforge_->testConnection(key, this, [this](bool ok, const QString &message) {
        testKeyBtn_->setLoading(false);
        setupStatusLabel_->setText(ok ? tr("Connected! %1").arg(message) : message);
        setupStatusLabel_->setStyleSheet(QStringLiteral("color:%1; font-weight:600;")
            .arg(ok ? QStringLiteral("#10B981") : theme_.error.name()));
    });
}

void AddonPortalPage::saveAndConnectApiKey()
{
    if (!curseforge_ || !apiKeyInput_)
        return;
    const QString key = apiKeyInput_->text().trimmed();
    if (key.isEmpty()) {
        setupStatusLabel_->setText(tr("Paste a valid CurseForge x-api-key first."));
        setupStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(theme_.error.name()));
        return;
    }
    content::provider::CurseForgeProvider::saveApiKey(key);
    forceShowSetup_ = false;
    updateSetupVisibility();
    reloadLive(true);
    if (notify)
        notify(tr("CurseForge API key saved locally. Loading Bedrock packs…"));
}

void AddonPortalPage::refreshTargetServer()
{
    if (!serverPillValue_)
        return;
    const auto *s = manager_.active();
    serverPillValue_->setText(s ? s->definition().name : tr("None Selected"));
    serverPillValue_->setToolTip(s ? s->definition().directory : tr("Select or create a server first."));
}

void AddonPortalPage::reloadLive(bool forceRefresh)
{
    if (forceRefresh) {
        if (mcpedl_) mcpedl_->clearCache();
        if (curseforge_) curseforge_->clearCache();
    }
    if (kind_ == PortalKind::CurseForge && !content::provider::CurseForgeProvider::isReady()) {
        updateSetupVisibility();
        return;
    }
    loadPage(1, false, forceRefresh);
}

void AddonPortalPage::showErrorNotice(const content::provider::ProviderError &err)
{
    if (isSetupPanelVisible())
        return;
    const NoticeTone tone = (err.code == content::provider::ProviderErrorCode::AuthRequired)
        ? NoticeTone::Error : NoticeTone::Warning;
    const QString title = (err.code == content::provider::ProviderErrorCode::Offline)
        ? tr("Offline — Could Not Reach Provider")
        : (err.code == content::provider::ProviderErrorCode::AuthRequired)
            ? tr("API Key Required or Rejected")
            : (err.code == content::provider::ProviderErrorCode::RateLimited)
                ? tr("Rate Limit Reached")
                : tr("Unable to Load Listings");
    errorNotice_->setNotice(tone, title, net::redactCredentials(err.message));
    if (err.code == content::provider::ProviderErrorCode::AuthRequired && kind_ == PortalKind::CurseForge) {
        errorNotice_->setActions(tr("Configure API Key"), [this] { openApiKeySettings(); },
                                 tr("Retry"), [this] { loadPage(1, false, true); });
    } else {
        errorNotice_->setActions(tr("Retry"), [this] { loadPage(1, false, true); });
    }
    errorNotice_->setAppearance(theme_, animated_);
    errorNotice_->show();
}

void AddonPortalPage::hideErrorNotice()
{
    if (errorNotice_)
        errorNotice_->hide();
}

void AddonPortalPage::renderSkeletons(bool show)
{
    if (!skeletonHost_)
        return;
    if (show && !isSetupPanelVisible()) {
        const int cols = computeColumnCount();
        for (int i = 0; i < skeletons_.size(); ++i) {
            skeletonGrid_->removeWidget(skeletons_[i]);
            skeletonGrid_->addWidget(skeletons_[i], i / cols, i % cols);
            skeletons_[i]->setAppearance(theme_);
        }
        skeletonHost_->show();
        gridHost_->hide();
        emptyState_->hide();
        footerBar_->hide();
    } else {
        skeletonHost_->hide();
    }
}

void AddonPortalPage::loadPage(int page, bool append, bool forceRefresh)
{
    if (kind_ == PortalKind::CurseForge && !content::provider::CurseForgeProvider::isReady()) {
        updateSetupVisibility();
        return;
    }
    if (append) {
        loadingMore_ = true;
        if (loadMoreBtn_) loadMoreBtn_->setLoading(true);
    } else {
        // Cancel any superseded request and guarantee header controls stay interactive after completion/reset.
        if (mcpedl_) mcpedl_->cancel();
        if (curseforge_) curseforge_->cancel();
        loading_ = true;
        hideErrorNotice();
        renderSkeletons(true);
    }
    if (syncBtn_) syncBtn_->setEnabled(true);
    if (refreshBtn_) refreshBtn_->setEnabled(true);

    content::provider::PortalQuery q;
    q.text = activeQuery_;
    q.category = category_;
    q.sort = sortKey_;
    q.page = qMax(1, page);
    q.pageSize = 24;
    q.forceRefresh = forceRefresh;

    auto onDone = [this, append, page](const content::provider::PortalResult &res) {
        loading_ = false;
        loadingMore_ = false;
        if (loadMoreBtn_) loadMoreBtn_->setLoading(false);
        if (syncBtn_) syncBtn_->setEnabled(true);
        if (refreshBtn_) refreshBtn_->setEnabled(true);
        renderSkeletons(false);

        if (res.error.isError()) {
            if (!append) {
                items_.clear();
                totalCount_ = 0;
                hasMore_ = false;
                renderItems();
            }
            if (res.error.code == content::provider::ProviderErrorCode::AuthRequired
                && kind_ == PortalKind::CurseForge) {
                forceShowSetup_ = true;
                updateSetupVisibility();
                if (setupStatusLabel_) {
                    setupStatusLabel_->setText(res.error.message);
                    setupStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(theme_.error.name()));
                }
            } else {
                showErrorNotice(res.error);
            }
            updateFooterState();
            return;
        }

        hideErrorNotice();
        if (append) {
            QSet<QString> existing;
            for (const auto &it : items_)
                existing.insert((it.slug.isEmpty() ? it.itemId : it.slug).toLower());
            int added = 0;
            for (auto it : res.items) {
                const QString k = (it.slug.isEmpty() ? it.itemId : it.slug).toLower();
                if (existing.contains(k))
                    continue;
                existing.insert(k);
                it.installed = installedKeys_.contains(k);
                items_.append(std::move(it));
                ++added;
            }
            hasMore_ = res.hasMore && added > 0;
        } else {
            items_.clear();
            QSet<QString> seen;
            for (auto it : res.items) {
                const QString k = (it.slug.isEmpty() ? it.itemId : it.slug).toLower();
                if (seen.contains(k))
                    continue;
                seen.insert(k);
                it.installed = installedKeys_.contains(k);
                items_.append(std::move(it));
            }
            hasMore_ = res.hasMore;
        }
        currentPage_ = qMax(page, res.page);
        totalCount_ = qMax(res.totalCount, static_cast<int>(items_.size()));
        renderItems();
        updateFooterState();
    };

    if (mcpedl_)
        mcpedl_->searchPortal(q, this, std::move(onDone));
    else if (curseforge_)
        curseforge_->searchPortal(q, this, std::move(onDone));
}

int AddonPortalPage::computeColumnCount() const
{
    const int w = scrollArea_ ? scrollArea_->viewport()->width() : width();
    if (kind_ == PortalKind::Mcpedl && w >= 1220)
        return 4;
    if (w >= 900)
        return 3;
    if (w >= 560)
        return 2;
    return 1;
}

void AddonPortalPage::renderItems()
{
    if (!gridLayout_)
        return;
    while (QLayoutItem *li = gridLayout_->takeAt(0)) {
        if (QWidget *w = li->widget())
            w->deleteLater();
        delete li;
    }

    if (isSetupPanelVisible()) {
        gridHost_->hide();
        emptyState_->hide();
        footerBar_->hide();
        return;
    }

    if (items_.isEmpty()) {
        gridHost_->hide();
        if (!loading_ && errorNotice_->isHidden())
            emptyState_->show();
        updateFooterState();
        return;
    }

    emptyState_->hide();
    gridHost_->show();

    const int cols = computeColumnCount();
    lastCols_ = cols;
    const QColor accent = accentColor();
    const QString borderCol = theme_.border.name();
    const QString cardBg = theme_.card.name();
    const QString hoverBorder = accent.name();
    const QString cardStyle = QStringLiteral(
        "QFrame#portalItemCard { background:%1; border:1px solid %2; border-radius:14px; }"
        "QFrame#portalItemCard:hover { border-color:%3; }")
        .arg(cardBg, borderCol, hoverBorder);

    for (int i = 0; i < items_.size(); ++i) {
        const auto &item = items_[i];
        auto *card = new QFrame(gridHost_);
        card->setObjectName(QStringLiteral("portalItemCard"));
        card->setStyleSheet(cardStyle);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(12, 12, 12, 12);
        cl->setSpacing(8);

        if (kind_ == PortalKind::Mcpedl) {
            // MCPEDL banner card layout
            auto *thumb = new PortalThumbWidget(true, accent, theme_.inset, theme_.border, theme_.muted, card);
            thumb->setOverlayBadges(item.categoryLabel, formatOverlayRating(item.rating), item.downloadsFormatted);
            cl->addWidget(thumb);
            if (item.thumbnailUrl.isValid() && !item.thumbnailUrl.isEmpty()) {
                QPointer<PortalThumbWidget> tp(thumb);
                content::provider::ThumbnailCache::instance().fetch(
                    item.thumbnailUrl, QSize(320, 140), thumb,
                    [tp](const QPixmap &pm) { if (tp && !pm.isNull()) tp->setPixmap(pm); });
            }

            auto *titleLbl = new QLabel(item.title, card);
            titleLbl->setToolTip(item.title);
            titleLbl->setTextFormat(Qt::PlainText);
            titleLbl->setWordWrap(true);
            QFont tf = titleLbl->font();
            tf.setPixelSize(13);
            tf.setWeight(QFont::ExtraBold);
            titleLbl->setFont(tf);
            cl->addWidget(titleLbl);

            auto *metaLbl = new QLabel(
                item.updatedDate.isEmpty()
                    ? tr("by %1").arg(item.author)
                    : tr("by %1  \u00b7  %2").arg(item.author, item.updatedDate),
                card);
            metaLbl->setTextFormat(Qt::PlainText);
            metaLbl->setWordWrap(true); // Prevents date clipping on narrow cards
            metaLbl->setObjectName(QStringLiteral("caption"));
            cl->addWidget(metaLbl);
        } else {
            // CurseForge compact icon header card layout
            auto *topRow = new QHBoxLayout();
            topRow->setSpacing(10);
            auto *thumb = new PortalThumbWidget(false, accent, theme_.inset, theme_.border, theme_.muted, card);
            topRow->addWidget(thumb, 0, Qt::AlignTop);
            if (item.thumbnailUrl.isValid() && !item.thumbnailUrl.isEmpty()) {
                QPointer<PortalThumbWidget> tp(thumb);
                content::provider::ThumbnailCache::instance().fetch(
                    item.thumbnailUrl, QSize(64, 64), thumb,
                    [tp](const QPixmap &pm) { if (tp && !pm.isNull()) tp->setPixmap(pm); });
            }

            auto *infoCol = new QVBoxLayout();
            infoCol->setSpacing(2);
            auto *titleLbl = new QLabel(item.title, card);
            titleLbl->setToolTip(item.title);
            titleLbl->setTextFormat(Qt::PlainText);
            titleLbl->setWordWrap(true);
            QFont tf = titleLbl->font();
            tf.setPixelSize(13);
            tf.setWeight(QFont::ExtraBold);
            titleLbl->setFont(tf);
            infoCol->addWidget(titleLbl);

            auto *subLbl = new QLabel(
                QStringLiteral("%1  \u2022  %2").arg(item.author, item.version.isEmpty() ? tr("Latest") : item.version),
                card);
            subLbl->setTextFormat(Qt::PlainText);
            subLbl->setWordWrap(true);
            subLbl->setObjectName(QStringLiteral("caption"));
            infoCol->addWidget(subLbl);
            topRow->addLayout(infoCol, 1);

            auto *dlPill = new QLabel(item.downloadsFormatted, card);
            dlPill->setStyleSheet(QStringLiteral(
                "QLabel { background:%1; border:1px solid %2; border-radius:999px; color:%3;"
                " padding:2px 8px; font-size:10px; font-weight:700; }")
                .arg(theme_.inset.name(), theme_.border.name(), theme_.text.name()));
            topRow->addWidget(dlPill, 0, Qt::AlignTop);
            cl->addLayout(topRow);
        }

        const QString summaryText = item.summary.isEmpty() ? item.title : item.summary;
        auto *summaryLbl = new QLabel(summaryText.left(180), card);
        summaryLbl->setTextFormat(Qt::PlainText);
        summaryLbl->setWordWrap(true);
        summaryLbl->setObjectName(QStringLiteral("caption"));
        summaryLbl->setMaximumHeight(42);
        cl->addWidget(summaryLbl);

        if (kind_ == PortalKind::CurseForge) {
            auto *statsLbl = new QLabel(
                QStringLiteral("%1  \u2022  %2").arg(
                    item.updatedDate.isEmpty() ? tr("Recently updated") : item.updatedDate,
                    item.sizeFormatted.isEmpty() ? tr("Ready") : item.sizeFormatted),
                card);
            statsLbl->setTextFormat(Qt::PlainText);
            statsLbl->setWordWrap(true);
            statsLbl->setObjectName(QStringLiteral("caption"));
            cl->addWidget(statsLbl);

            if (!item.tags.isEmpty()) {
                auto *tagRow = new QHBoxLayout();
                tagRow->setSpacing(4);
                const int maxTags = qMin(3, static_cast<int>(item.tags.size()));
                for (int t = 0; t < maxTags; ++t) {
                    auto *chip = new QLabel(elidedForWidth(item.tags[t], fontMetrics(), 90), card);
                    chip->setStyleSheet(QStringLiteral(
                        "QLabel { background:%1; border:1px solid %2; border-radius:5px;"
                        " color:%3; padding:1px 6px; font-size:10px; }")
                        .arg(theme_.inset.name(), theme_.border.name(), theme_.muted.name()));
                    tagRow->addWidget(chip);
                }
                tagRow->addStretch();
                cl->addLayout(tagRow);
            }
        }

        cl->addStretch(1);

        // Separator & Footer Actions
        auto *sep = new QFrame(card);
        sep->setFrameShape(QFrame::HLine);
        sep->setFixedHeight(1);
        sep->setStyleSheet(QStringLiteral("background:%1;").arg(theme_.separator.name()));
        cl->addWidget(sep);

        auto *footer = new QHBoxLayout();
        footer->setSpacing(6);
        const bool canDirect = !item.externalOnly && !item.primaryFile.downloadUrl.isEmpty();
        const QString primaryText = item.installed
            ? tr("Installed")
            : (canDirect ? tr("Install")
                : (kind_ == PortalKind::CurseForge ? tr("Open on CurseForge") : tr("Open Page")));
        auto *installBtn = new ActionButton(primaryText, canDirect ? QStringLiteral("download") : QStringLiteral("worlds"), true);
        installBtn->setObjectName(QStringLiteral("portalInstallBtn_%1").arg(i));
        Theme btnTheme = theme_;
        if (canDirect && !item.installed) {
            btnTheme.accent = accent;
            btnTheme.hoverAccent = accent.lighter(112);
            btnTheme.pressed = accent.darker(115);
            btnTheme.onAccent = design::readableTextOn(accent);
        }
        installBtn->setAppearance(btnTheme, animated_);
        if (item.installed)
            installBtn->setVariant(ActionButton::Variant::Success);
        connect(installBtn, &QPushButton::clicked, this, [this, item, canDirect] {
            if (canDirect) {
                startInstallFlow(item, item.primaryFile);
            } else if (item.pageUrl.isValid() && content::provider::isSafeHttpsUrl(item.pageUrl)) {
                QDesktopServices::openUrl(item.pageUrl);
            } else {
                openFilesDialog(item);
            }
        });
        footer->addWidget(installBtn, 1);

        auto *filesBtn = new ActionButton(tr("Files"), "files");
        filesBtn->setObjectName(QStringLiteral("portalFilesBtn_%1").arg(i));
        filesBtn->setToolTip(tr("View available files and pick individual packs"));
        filesBtn->setAppearance(theme_, animated_);
        connect(filesBtn, &QPushButton::clicked, this, [this, item] { openFilesDialog(item); });
        footer->addWidget(filesBtn);
        cl->addLayout(footer);

        gridLayout_->addWidget(card, i / cols, i % cols);
    }

    for (int c = 0; c < cols; ++c)
        gridLayout_->setColumnStretch(c, 1);
    updateFooterState();
}

void AddonPortalPage::updateFooterState()
{
    if (!resultCountLabel_ || !footerBar_)
        return;
    if (items_.isEmpty()) {
        resultCountLabel_->clear();
        footerBar_->hide();
        return;
    }
    if (!activeQuery_.isEmpty()) {
        const int shownTotal = totalCount_ > 0 ? totalCount_ : items_.size();
        resultCountLabel_->setText(tr("%1 %2 for \u201c%3\u201d")
            .arg(shownTotal).arg(shownTotal == 1 ? tr("result") : tr("results"), activeQuery_));
    } else if (totalCount_ > items_.size()) {
        resultCountLabel_->setText(tr("Showing %1 of %2 community uploads").arg(items_.size()).arg(totalCount_));
    } else {
        resultCountLabel_->setText(tr("Showing %1 community uploads").arg(items_.size()));
    }

    if (!isSetupPanelVisible()) {
        footerBar_->show();
        loadMoreBtn_->setVisible(hasMore_);
        allLoadedLabel_->setVisible(!hasMore_);
    }
}

void AddonPortalPage::openFilesDialog(const content::provider::PortalItem &item)
{
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setObjectName(QStringLiteral("portalFilesDialog"));
    dlg->setWindowTitle(tr("Available Files \u2014 %1").arg(item.title));
    dlg->resize(560, 420);

    auto *layout = new QVBoxLayout(dlg);
    layout->setContentsMargins(16, 16, 16, 14);
    layout->setSpacing(10);

    auto *hdr = new QLabel(item.title, dlg);
    QFont hf = hdr->font();
    hf.setPixelSize(15);
    hf.setWeight(QFont::Bold);
    hdr->setFont(hf);
    hdr->setWordWrap(true);
    layout->addWidget(hdr);

    auto *sub = label(tr("Select an individual pack file to inspect, compatibility-scan, and install safely."), "caption", dlg);
    sub->setWordWrap(true);
    layout->addWidget(sub);

    auto *listScroll = new QScrollArea(dlg);
    listScroll->setWidgetResizable(true);
    listScroll->setFrameShape(QFrame::NoFrame);
    auto *listHost = new QWidget(listScroll);
    auto *listLay = new QVBoxLayout(listHost);
    listLay->setContentsMargins(0, 0, 4, 0);
    listLay->setSpacing(8);
    listScroll->setWidget(listHost);
    layout->addWidget(listScroll, 1);

    auto *statusLbl = label(tr("Fetching available files…"), "caption", dlg);
    layout->addWidget(statusLbl);

    auto *btnRow = new QHBoxLayout();
    auto *installAllBtn = new ActionButton(tr("Install All Files"), "download", true);
    installAllBtn->setObjectName(QStringLiteral("portalInstallAllFilesButton"));
    Theme modalBtnTheme = theme_;
    modalBtnTheme.accent = accentColor();
    modalBtnTheme.hoverAccent = accentColor().lighter(112);
    modalBtnTheme.pressed = accentColor().darker(115);
    modalBtnTheme.onAccent = design::readableTextOn(accentColor());
    installAllBtn->setAppearance(modalBtnTheme, animated_);
    installAllBtn->hide();
    auto *closeBtn = new ActionButton(tr("Close"));
    closeBtn->setAppearance(theme_, animated_);
    connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::reject);
    btnRow->addWidget(closeBtn);
    btnRow->addStretch();
    btnRow->addWidget(installAllBtn);
    layout->addLayout(btnRow);

    QPointer<QDialog> dlgPtr(dlg);
    QPointer<QWidget> listHostPtr(listHost);
    QPointer<QLabel> statusPtr(statusLbl);
    QPointer<ActionButton> installAllPtr(installAllBtn);

    auto populate = [this, item, dlgPtr, listHostPtr, listLay, statusPtr, installAllPtr](
                        const QList<content::provider::PortalFile> &files,
                        const content::provider::ProviderError &err) {
        if (!dlgPtr || !listHostPtr)
            return;
        if (err.isError()) {
            statusPtr->setText(net::redactCredentials(err.message));
            return;
        }
        if (files.isEmpty()) {
            statusPtr->setText(tr("No direct sub-files were listed for this release."));
            return;
        }
        statusPtr->setText(tr("%1 file(s) available.").arg(files.size()));
        QList<content::provider::PortalFile> directFiles;
        for (const auto &f : files) {
            if (!f.externalOnly && !f.downloadUrl.isEmpty())
                directFiles.append(f);

            auto *row = new QFrame(listHostPtr);
            row->setObjectName(QStringLiteral("portalFileRow"));
            row->setStyleSheet(QStringLiteral(
                "QFrame#portalFileRow { background:%1; border:1px solid %2; border-radius:10px; }")
                .arg(theme_.inset.name(), theme_.border.name()));
            auto *rl = new QHBoxLayout(row);
            rl->setContentsMargins(12, 10, 12, 10);
            rl->setSpacing(10);

            auto *col = new QVBoxLayout();
            col->setSpacing(2);
            auto *nameLbl = new QLabel(f.name.isEmpty() ? f.fileName : f.name, row);
            nameLbl->setTextFormat(Qt::PlainText);
            nameLbl->setWordWrap(true);
            nameLbl->setStyleSheet(QStringLiteral("background:transparent; border:none;"));
            QFont nf = nameLbl->font();
            nf.setWeight(QFont::Bold);
            nameLbl->setFont(nf);
            col->addWidget(nameLbl);

            QStringList metaParts{f.fileType.toUpper()};
            if (!f.releaseType.isEmpty()) metaParts.append(f.releaseType);
            if (!f.sizeFormatted.isEmpty()) metaParts.append(f.sizeFormatted);
            if (!f.updatedDate.isEmpty()) metaParts.append(f.updatedDate);
            auto *metaLbl = label(metaParts.join(QStringLiteral(" \u2022 ")), "caption", row);
            metaLbl->setStyleSheet(QStringLiteral("background:transparent; border:none;"));
            col->addWidget(metaLbl);
            rl->addLayout(col, 1);

            const bool canDirect = !f.externalOnly && !f.downloadUrl.isEmpty();
            auto *act = new ActionButton(canDirect ? tr("Install") : tr("Open Page"),
                                         canDirect ? QStringLiteral("download") : QStringLiteral("worlds"), true);
            Theme actTheme = theme_;
            if (canDirect) {
                actTheme.accent = accentColor();
                actTheme.hoverAccent = accentColor().lighter(112);
                actTheme.pressed = accentColor().darker(115);
                actTheme.onAccent = design::readableTextOn(accentColor());
            }
            act->setAppearance(actTheme, animated_);
            connect(act, &QPushButton::clicked, dlgPtr, [this, item, f, canDirect] {
                if (canDirect)
                    startInstallFlow(item, f);
                else if (f.externalPageUrl.isValid() && content::provider::isSafeHttpsUrl(f.externalPageUrl))
                    QDesktopServices::openUrl(f.externalPageUrl);
            });
            rl->addWidget(act);
            listLay->addWidget(row);
        }
        listLay->addStretch(1);

        if (directFiles.size() > 1) {
            installAllPtr->show();
            connect(installAllPtr, &QPushButton::clicked, dlgPtr, [this, item, directFiles, installAllPtr] {
                installAllPtr->setEnabled(false);
                auto idx = std::make_shared<int>(0);
                auto next = std::make_shared<std::function<void()>>();
                *next = [this, item, directFiles, idx, next, installAllPtr] {
                    if (*idx >= directFiles.size()) {
                        if (installAllPtr) installAllPtr->setEnabled(true);
                        return;
                    }
                    const auto f = directFiles[(*idx)++];
                    startInstallFlow(item, f, [next, installAllPtr](bool ok) {
                        if (ok) {
                            (*next)();
                        } else if (installAllPtr) {
                            installAllPtr->setEnabled(true);
                        }
                    });
                };
                (*next)();
            });
        }
    };

    if (mcpedl_)
        mcpedl_->fetchFiles(item, dlg, populate);
    else if (curseforge_)
        curseforge_->fetchFiles(item, dlg, populate);

    dlg->show();
}

void AddonPortalPage::startInstallFlow(const content::provider::PortalItem &item,
                                       const content::provider::PortalFile &file,
                                       std::function<void(bool)> onFinished)
{
    auto *server = manager_.active();
    if (!server) {
        QMessageBox::information(this, tr("No Target Server"),
                                 tr("Select or create a server first before installing add-ons."));
        if (onFinished) onFinished(false);
        return;
    }
    if (server->state() != ServerProcess::State::Offline) {
        QMessageBox::warning(this, tr("Server Running"),
                             tr("Stop %1 before installing packs or worlds so files are not modified while live.")
                                 .arg(server->definition().name));
        if (onFinished) onFinished(false);
        return;
    }
    if (!content::provider::isSafeHttpsUrl(file.downloadUrl)) {
        QMessageBox::warning(this, tr("Blocked Download URL"),
                             tr("This download link was rejected because it is not a safe HTTPS URL."));
        if (onFinished) onFinished(false);
        return;
    }

    const QStringList worlds = content::listWorlds(server->definition().directory);
    QDialog confirmDlg(this);
    confirmDlg.setWindowTitle(tr("Confirm Add-On Installation"));
    confirmDlg.resize(480, 290);
    auto *dl = new QVBoxLayout(&confirmDlg);
    dl->setSpacing(10);

    auto *msg = new QLabel(
        tr("Install <b>%1</b> onto <b>%2</b>?<br><br>"
           "<b>File:</b> %3%4<br>"
           "<b>Source:</b> %5 (%6)<br>"
           "<span style='font-size:11px'>Endstone Manager downloads into a temporary staging folder, runs static "
           "Compatibility Engine checks, and installs transactionally with rollback. "
           "SHA-256 verification (when supplied) confirms download integrity only — not author trustworthiness.</span>")
            .arg(item.title.toHtmlEscaped(),
                 server->definition().name.toHtmlEscaped(),
                 file.fileName.toHtmlEscaped(),
                 file.sizeFormatted.isEmpty() ? QString{} : QStringLiteral(" (%1)").arg(file.sizeFormatted.toHtmlEscaped()),
                 (kind_ == PortalKind::Mcpedl ? QStringLiteral("MCPEDL") : QStringLiteral("CurseForge")),
                 file.downloadUrl.host().toHtmlEscaped()),
        &confirmDlg);
    msg->setWordWrap(true);
    dl->addWidget(msg);

    QCheckBox *activateCheck = nullptr;
    QComboBox *worldCombo = nullptr;
    if (!worlds.isEmpty() && item.contentKind != QLatin1String("world")) {
        activateCheck = new QCheckBox(tr("Activate packs immediately in world:"), &confirmDlg);
        activateCheck->setChecked(true);
        worldCombo = new QComboBox(&confirmDlg);
        worldCombo->addItems(worlds);
        auto *wRow = new QHBoxLayout();
        wRow->addWidget(activateCheck);
        wRow->addWidget(worldCombo, 1);
        dl->addLayout(wRow);
    }

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Cancel, &confirmDlg);
    auto *okBtn = bb->addButton(tr("Download & Install"), QDialogButtonBox::AcceptRole);
    connect(okBtn, &QPushButton::clicked, &confirmDlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &confirmDlg, &QDialog::reject);
    dl->addWidget(bb);
    if (confirmDlg.exec() != QDialog::Accepted) {
        if (onFinished) onFinished(false);
        return;
    }

    const QString activateWorld = (activateCheck && activateCheck->isChecked() && worldCombo)
        ? worldCombo->currentText() : QString{};
    const ServerDefinition serverDef = server->definition();

    auto tmpDir = std::make_shared<QTemporaryDir>();
    if (!tmpDir->isValid()) {
        if (notify) notify(tr("Could not create temporary staging directory."));
        if (onFinished) onFinished(false);
        return;
    }
    const QString destPath = QDir(tmpDir->path()).filePath(content::provider::safeFileName(file.fileName));
    installing_ = true;
    installCancel_ = std::make_shared<std::atomic_bool>(false);
    setDownloadBanner(true, tr("Downloading %1…").arg(file.fileName), 0);

    content::provider::downloadHttpsFileAsync(
        file.downloadUrl, destPath, content::provider::kMaxPackageDownloadBytes,
        file.expectedSha256Hex, installCancel_, this,
        [this, name = file.fileName](const content::provider::DownloadProgress &p) {
            const int pct = p.totalBytes > 0 ? static_cast<int>((p.receivedBytes * 100) / p.totalBytes) : -1;
            const QString txt = p.totalBytes > 0
                ? tr("Downloading %1 (%2 / %3)…").arg(name,
                    content::provider::formatFileSize(p.receivedBytes),
                    content::provider::formatFileSize(p.totalBytes))
                : tr("Downloading %1 (%2)…").arg(name, content::provider::formatFileSize(p.receivedBytes));
            setDownloadBanner(true, txt, pct);
        },
        [this, tmpDir, item, file, activateWorld, serverDef, onFinished](const content::provider::FileDownloadResult &res) {
            setDownloadBanner(false);
            installing_ = false;
            if (res.cancelled) {
                if (notify) notify(tr("Download cancelled."));
                if (onFinished) onFinished(false);
                return;
            }
            if (!res.error.isEmpty()) {
                QMessageBox::warning(this, tr("Download Failed"), net::redactCredentials(res.error));
                if (onFinished) onFinished(false);
                return;
            }
            finishInstall(item, file, res.localPath, res.sha256Hex, res.hashVerified, activateWorld, serverDef, onFinished);
        });
}

void AddonPortalPage::finishInstall(const content::provider::PortalItem &item,
                                    const content::provider::PortalFile &file,
                                    const QString &localPath,
                                    const QByteArray &sha256Hex,
                                    bool hashVerified,
                                    const QString &activateWorld,
                                    const ServerDefinition &server,
                                    std::function<void(bool)> onFinished)
{
    const auto scanReport = content::provider::scanDownloadedArchive(localPath, server);
    if (scanReport.status == content::compat::CompatibilityStatus::Incompatible) {
        QStringList issueLines;
        for (const auto &iss : scanReport.issues) {
            if (issueLines.size() < 6)
                issueLines.append(QStringLiteral("\u2022 %1").arg(iss.title));
        }
        const auto choice = QMessageBox::warning(
            this,
            tr("Compatibility Warning"),
            tr("Static compatibility checks flagged %1 as potentially incompatible:\n%2\n\nContinue inspecting and importing?")
                .arg(file.fileName, issueLines.isEmpty() ? scanReport.summary : issueLines.join('\n')),
            QMessageBox::Cancel | QMessageBox::Yes, QMessageBox::Cancel);
        if (choice != QMessageBox::Yes) {
            if (onFinished) onFinished(false);
            return;
        }
    }

    const content::ImportReview review = content::inspectImport(localPath, server);
    if (!review.error.isEmpty() || review.kind == content::ImportReview::Kind::Unknown) {
        QMessageBox::warning(this, tr("Package Inspection Failed"),
                             review.error.isEmpty() ? tr("The downloaded archive is not a supported Bedrock package.") : review.error);
        if (onFinished) onFinished(false);
        return;
    }

    const QString applyErr = content::applyImport(review, server, activateWorld);
    if (!applyErr.isEmpty()) {
        QMessageBox::warning(this, tr("Installation Failed"), applyErr);
        if (onFinished) onFinished(false);
        return;
    }

    // Record provenance receipt for every installed pack/world
    const QString providerKey = (kind_ == PortalKind::Mcpedl) ? QStringLiteral("mcpedl") : QStringLiteral("curseforge");
    if (review.kind == content::ImportReview::Kind::Packs && !review.packs.packs.isEmpty()) {
        QStringList uuids;
        for (const auto &p : review.packs.packs)
            if (!p.uuid.isEmpty()) uuids.append(p.uuid);
        for (const auto &p : review.packs.packs) {
            content::ProvenanceReceipt r;
            r.providerKey = providerKey;
            r.listingId = item.itemId;
            r.title = item.title;
            r.version = p.version.isEmpty() ? item.version : p.version;
            r.manifestUuid = p.uuid;
            r.packageId = file.id;
            r.installMethod = QStringLiteral("marketplace");
            r.targetServerId = server.id;
            r.relatedPackIds = uuids;
            r.installedPath = p.path;
            r.downloadUrl = file.downloadUrl.toString();
            r.publisherSha256 = file.expectedSha256Hex;
            r.installedSha256 = sha256Hex;
            r.publisherHashVerified = hashVerified;
            r.installedAt = QDateTime::currentDateTimeUtc();
            content::recordProvenanceReceipt(server.directory, r);
        }
    } else {
        content::ProvenanceReceipt r;
        r.providerKey = providerKey;
        r.listingId = item.itemId;
        r.title = item.title;
        r.version = item.version;
        r.packageId = file.id;
        r.installMethod = QStringLiteral("marketplace");
        r.targetServerId = server.id;
        r.installedPath = review.worldDirectory;
        r.downloadUrl = file.downloadUrl.toString();
        r.publisherSha256 = file.expectedSha256Hex;
        r.installedSha256 = sha256Hex;
        r.publisherHashVerified = hashVerified;
        r.installedAt = QDateTime::currentDateTimeUtc();
        content::recordProvenanceReceipt(server.directory, r);
    }

    if (inventory_)
        inventory_->invalidate(server.id);

    const QString key = (item.slug.isEmpty() ? item.itemId : item.slug).toLower();
    installedKeys_.insert(key);
    for (auto &it : items_) {
        if ((it.slug.isEmpty() ? it.itemId : it.slug).toLower() == key)
            it.installed = true;
    }
    renderItems();
    if (notify) {
        notify(tr("Installed %1 into %2.").arg(file.name.isEmpty() ? item.title : file.name, server.name));
    }
    if (installSucceeded)
        installSucceeded(file.name.isEmpty() ? item.title : file.name);
    if (onFinished) onFinished(true);
}

void AddonPortalPage::setDownloadBanner(bool visible, const QString &text, int percent)
{
    if (!downloadBanner_)
        return;
    downloadBanner_->setVisible(visible);
    if (!visible)
        return;
    downloadLabel_->setText(text);
    if (percent < 0) {
        downloadProgress_->setRange(0, 0);
    } else {
        downloadProgress_->setRange(0, 100);
        downloadProgress_->setValue(qBound(0, percent, 100));
    }
}

void AddonPortalPage::cancelActiveInstall()
{
    if (installCancel_)
        installCancel_->store(true);
}

void AddonPortalPage::updateCategoryStyles()
{
    const QColor accent = accentColor();
    for (const auto &c : categoryButtons_)
        c.second->setStyleSheet(categoryPillStyle(category_ == c.first, kind_ == PortalKind::CurseForge, accent, theme_));
}

void AddonPortalPage::updateSortStyles()
{
    const QColor accent = accentColor();
    for (const auto &s : cfSortButtons_)
        s.second->setStyleSheet(sortSegmentStyle(sortKey_ == s.first, accent, theme_));
}

void AddonPortalPage::updateQuickTagStyles()
{
    const QColor accent = accentColor();
    for (const auto &t : quickTagButtons_)
        t.second->setStyleSheet(tagChipStyle(activeQuery_.compare(t.first, Qt::CaseInsensitive) == 0, accent, theme_));
}

void AddonPortalPage::updateHeaderContext()
{
    const QColor accent = accentColor();
    if (headerIcon_) {
        const QString icon = (kind_ == PortalKind::Mcpedl) ? QStringLiteral("catalogue") : QStringLiteral("plugins");
        headerIcon_->setPixmap(interfaceIcon(icon, accent, 24).pixmap(24, 24));
        headerIcon_->setStyleSheet(QStringLiteral(
            "QLabel { background:rgba(%1,%2,%3,0.16); border:1px solid rgba(%1,%2,%3,0.40); border-radius:12px; }")
            .arg(accent.red()).arg(accent.green()).arg(accent.blue()));
    }
    if (headerCard_) {
        headerCard_->setStyleSheet(QStringLiteral(
            "QFrame#portalHeaderCard { background:%1; border:1px solid %2; border-radius:14px; }")
            .arg(theme_.card.name(), theme_.border.name()));
    }
    if (serverPill_) {
        serverPill_->setStyleSheet(QStringLiteral(
            "QFrame#portalServerPill { background:%1; border:1px solid %2; border-radius:10px; }")
            .arg(theme_.inset.name(), theme_.border.name()));
    }
    if (controlBar_) {
        controlBar_->setStyleSheet(QStringLiteral(
            "QFrame#portalControlBar { background:%1; border:1px solid %2; border-radius:14px; }")
            .arg(theme_.card.name(), theme_.border.name()));
    }
    if (setupPanel_) {
        setupPanel_->setStyleSheet(QStringLiteral(
            "QFrame#cfApiKeySetupPanel { background:%1; border:1px solid rgba(%2,%3,%4,0.45); border-radius:14px; }")
            .arg(theme_.card.name()).arg(accent.red()).arg(accent.green()).arg(accent.blue()));
    }
    if (downloadBanner_) {
        downloadBanner_->setStyleSheet(QStringLiteral(
            "QFrame#portalDownloadBanner { background:%1; border:1px solid %2; border-radius:12px; }")
            .arg(theme_.card.name(), accent.name()));
    }
}

void AddonPortalPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    updateHeaderContext();
    if (extBadge_) extBadge_->setAppearance(theme);
    if (liveBadge_) liveBadge_->setAppearance(theme);
    if (syncBtn_) syncBtn_->setAppearance(theme, animated);
    if (refreshBtn_) refreshBtn_->setAppearance(theme, animated);
    if (apiKeyBtn_) apiKeyBtn_->setAppearance(theme, animated);
    if (searchBtn_) searchBtn_->setAppearance(theme, animated);
    if (loadMoreBtn_) loadMoreBtn_->setAppearance(theme, animated);
    if (cancelDownloadBtn_) cancelDownloadBtn_->setAppearance(theme, animated);
    if (testKeyBtn_) testKeyBtn_->setAppearance(theme, animated);
    if (saveKeyBtn_) saveKeyBtn_->setAppearance(theme, animated);
    if (getKeyBtn_) getKeyBtn_->setAppearance(theme, animated);
    if (clearKeyBtn_) clearKeyBtn_->setAppearance(theme, animated);
    if (emptyState_) emptyState_->setAppearance(theme, animated);
    if (errorNotice_) errorNotice_->setAppearance(theme, animated);
    for (auto *sk : skeletons_)
        sk->setAppearance(theme);
    if (clearSearchBtn_) {
        clearSearchBtn_->setStyleSheet(QStringLiteral(
            "QPushButton { background:%1; color:%2; border:1px solid %3; border-radius:8px; padding:4px 10px; font-weight:600; }"
            "QPushButton:hover { color:%4; background:%5; }")
            .arg(theme.inset.name(), theme.muted.name(), theme.border.name(), theme.text.name(), theme.hover.name()));
    }
    updateCategoryStyles();
    updateSortStyles();
    updateQuickTagStyles();
    renderItems();
}

void AddonPortalPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshTargetServer();
    updateSetupVisibility();
    if (!firstShown_) {
        firstShown_ = true;
        if (kind_ == PortalKind::Mcpedl || content::provider::CurseForgeProvider::hasApiKey())
            loadPage(1, false, false);
    }
}

void AddonPortalPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (headerCard_) {
        if (auto *box = headerCard_->findChild<QBoxLayout *>(QStringLiteral("portalHeaderBox"))) {
            const auto desired = (width() < 980) ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
            if (box->direction() != desired)
                box->setDirection(desired);
        }
    }
    resizeDebounce_.start();
}
