#include "ui/components/Sidebar.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/Artwork.hpp"

#include <QCoreApplication>
#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int expandedWidth = 220;
constexpr int collapsedWidth = 62;
constexpr int rowHeight = 33;
constexpr const char *titles[] = {"Dashboard", "Console", "Servers", "Players", "Plugins",
    "Add-ons", "Server Performance", "Configuration", "Worlds", "Files", "Backups", "Scheduler", "Settings", "Import Center", "Extensions", "LeviMC Catalogue", "Optimization Center", "Game Rules"};
constexpr const char *icons[] = {"dashboard", "console", "servers", "players", "plugins",
    "addons", "performance", "configuration", "worlds", "files", "backups", "scheduler", "settings", "download", "extensions", "catalogue", "optimization", "gamerules"};
static_assert(std::size(titles) == static_cast<int>(Page::Count));
static_assert(std::size(icons) == std::size(titles));

class NavigationButton final : public QToolButton {
public:
    using QToolButton::QToolButton;

    void setAppearance(const Theme &theme, bool selected, const QString &iconName)
    {
        const QColor nextText = selected ? theme.accent : theme.text;
        const QColor nextIcon = selected ? theme.accent : theme.muted;
        if (textColor_ == nextText && iconColor_ == nextIcon && !icon().isNull())
            return;
        textColor_ = nextText;
        iconColor_ = nextIcon;
        setIcon(interfaceIcon(iconName, nextIcon));
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || hasFocus()) {
            QColor tint = palette().color(QPalette::WindowText);
            tint.setAlpha(hasFocus() ? 23 : 12);
            painter.setPen(Qt::NoPen);
            painter.setBrush(tint);
            painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 7, 7);
        }
        icon().paint(&painter, 10, (height() - 20) / 2, 20, 20);
        painter.setPen(textColor_);
        painter.drawText(rect().adjusted(41, 0, 0, 0), Qt::AlignVCenter, text());
    }

private:
    QColor textColor_;
    QColor iconColor_;
};
}

QString pageTitle(Page page)
{
    return QCoreApplication::translate("Navigation", titles[static_cast<int>(page)]);
}

QString pageIcon(Page page)
{
    return QString::fromLatin1(icons[static_cast<int>(page)]);
}

Sidebar::Sidebar(QWidget *parent) : QWidget(parent), contents_(new QWidget(this)),
    indicator_(new QWidget(contents_)), widthAnimation_(this, "minimumWidth"),
    indicatorAnimation_(indicator_, "geometry")
{
    setObjectName("sidebar");
    setAttribute(Qt::WA_StyledBackground);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setFixedWidth(expandedWidth);
    contents_->setFixedWidth(expandedWidth - 1);
    artwork_ = new ArtworkBackdrop(":/artwork/sidebar_voxel_cave.jpg", true, contents_);
    artwork_->setAttribute(Qt::WA_TransparentForMouseEvents);
    indicator_->setAttribute(Qt::WA_TransparentForMouseEvents);
    indicator_->lower();
    artwork_->lower();
    indicatorAnimation_.setDuration(200);
    indicatorAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    widthAnimation_.setDuration(245);
    widthAnimation_.setEasingCurve(QEasingCurve::InOutCubic);
    connect(&widthAnimation_, &QPropertyAnimation::valueChanged, this, [this](const QVariant &value) {
        setFixedWidth(value.toInt());
    });

    auto *layout = new QVBoxLayout(contents_);
    layout->setContentsMargins(11, 10, 11, 12);
    layout->setSpacing(3);
    toggle_ = iconButton("chevron", tr("Collapse sidebar"), theme_.muted);
    toggle_->setObjectName("sidebarToggle");
    connect(toggle_, &QToolButton::clicked, this, [this] { setExpanded(!expanded_); });
    auto *header = new QHBoxLayout;
    header->addWidget(toggle_);
    header->addWidget(label(tr("Workspace"), "caption"));
    header->addStretch();
    layout->addLayout(header);
    layout->addSpacing(8);
    for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
        const auto page = static_cast<Page>(i);
        auto *button = new NavigationButton;
        buttons_[i] = button;
        button->setObjectName(pageIcon(page) + "Nav");
        button->setText(pageTitle(page));
        button->setAccessibleName(pageTitle(page));
        button->setFixedHeight(rowHeight);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setCheckable(true);
        button->setAutoExclusive(true);
        connect(button, &QToolButton::clicked, this, [this, page] {
            if (pageRequested)
                pageRequested(page);
        });
        layout->addWidget(button);
    }
    layout->addStretch();

    layout->addWidget(label(tr("Quick Switch"), "caption"));
    auto *serverCard = panel("serverCard");
    auto *server = new QHBoxLayout(serverCard);
    server->setContentsMargins(5, 5, 5, 5);
    server->setSpacing(10);
    auto *tile = panel("iconTile");
    tile->setFixedSize(30, 30);
    auto *tileLayout = new QHBoxLayout(tile);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    serverIcon_ = label({});
    tileLayout->addWidget(serverIcon_, 0, Qt::AlignCenter);
    server->addWidget(tile);
    auto *serverLabels = new QVBoxLayout;
    serverLabels->setSpacing(2);
    serverName_ = label(tr("No server selected"), "smallStrong");
    serverName_->setMaximumWidth(108);
    serverLabels->addWidget(serverName_);
    serverStatus_ = label(tr("Offline"), "caption");
    serverLabels->addWidget(serverStatus_);
    server->addLayout(serverLabels, 1);
    switcher_ = iconButton("chevron", tr("Switch managed server"), theme_.muted);
    connect(switcher_, &QToolButton::clicked, this, [this] {
        if (serverRequested) serverRequested(switcher_->mapToGlobal(QPoint(0, switcher_->height())));
    });
    server->addWidget(switcher_);
    layout->addWidget(serverCard);
    setAppearance(theme_, true);
}

void Sidebar::select(Page page)
{
    selected_ = page;
    auto *button = buttons_[static_cast<int>(page)];
    button->setChecked(true);
    for (int i = 0; i < static_cast<int>(Page::Count); ++i) {
        const auto item = static_cast<Page>(i);
        static_cast<NavigationButton *>(buttons_[i])->setAppearance(theme_, item == page, pageIcon(item));
    }
    const QRect target = button->geometry();
    indicatorAnimation_.stop();
    if (!animated_ || !indicatorPlaced_) {
        indicator_->setGeometry(target);
    } else if (indicator_->geometry() != target) {
        indicatorAnimation_.setStartValue(indicator_->geometry());
        indicatorAnimation_.setEndValue(target);
        indicatorAnimation_.start();
    }
    indicatorPlaced_ = true;
}

void Sidebar::setPageAvailable(Page page, bool available)
{
    buttons_[static_cast<int>(page)]->setVisible(available);
    contents_->layout()->activate();
    indicatorPlaced_ = false;
    select(selected_);
}

void Sidebar::setExpanded(bool expanded)
{
    expanded_ = expanded;
    widthAnimation_.stop();
    const int target = expanded ? expandedWidth : collapsedWidth;
    if (animated_ && width() != target) {
        widthAnimation_.setStartValue(width());
        widthAnimation_.setEndValue(target);
        widthAnimation_.start();
    } else {
        setFixedWidth(target);
    }

    const QString description = expanded ? tr("Collapse sidebar") : tr("Expand sidebar");
    toggle_->setToolTip(description);
    toggle_->setAccessibleName(description);
    QPixmap arrow = interfaceIcon("chevron", theme_.muted).pixmap(QSize(18, 18), devicePixelRatioF());
    if (!expanded)
        arrow = arrow.transformed(QTransform().rotate(180));
    toggle_->setIcon(QIcon(arrow));
    for (auto *button : buttons_)
        button->setToolTip(expanded ? QString{} : button->text());
}

void Sidebar::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    const auto fill = theme.gradients ? QString("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %1,stop:1 %2)")
        .arg(theme.selection.name(), theme.sidebar.name()) : theme.selection.name();
    indicator_->setStyleSheet(QString("background: %1; border: 1px solid %2; border-radius: 7px;").arg(fill, theme.accent.name()));
    const QSettings settings;
    artwork_->setAppearance(theme, settings.value("appearance/artwork", true).toBool()
        && settings.value("appearance/sidebarArtwork", true).toBool() && !settings.value("appearance/lowResource", false).toBool());
    auto icon = bundledArtwork(":/artwork/server_default.png", {23, 23}, devicePixelRatioF());
    serverIcon_->setPixmap(icon.isNull() ? interfaceIcon("servers", theme.accent).pixmap(QSize(17, 17), devicePixelRatioF()) : icon);
    switcher_->setIcon(interfaceIcon("chevron", theme.muted));
    setExpanded(expanded_);
    select(selected_);
}

void Sidebar::setServerStatus(const QString &name, const QString &status)
{
    serverName_->setTextFormat(Qt::PlainText);
    serverName_->setText(serverName_->fontMetrics().elidedText(name, Qt::ElideRight, 108));
    serverName_->setToolTip(name);
    serverStatus_->setText(status);
}

void Sidebar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    artwork_->setGeometry(contents_->rect());
    if (contents_->height() != height()) {
        contents_->setFixedHeight(height());
        artwork_->setGeometry(contents_->rect());
        contents_->layout()->activate();
        indicatorPlaced_ = false;
        select(selected_);
    }
}
