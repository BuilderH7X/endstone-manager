#include "ui/MainWindow.hpp"
#include "ui/animations/PageTransition.hpp"
#include "ui/components/Controls.hpp"
#include "ui/pages/Dashboard.hpp"
#include "ui/pages/Settings.hpp"

#include <QDialog>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMouseEvent>
#include <QParallelAnimationGroup>
#include <QScrollArea>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>

namespace {
constexpr int resizeGrip = 5;

const char *pageDescriptions[] = {
    "", "", QT_TR_NOOP("Create, import and run local Endstone installations. Planned for Phase 2."),
    QT_TR_NOOP("View and manage connected players. Planned for Phase 5."),
    QT_TR_NOOP("Install and configure Endstone plugins. Planned for Phase 6."),
    QT_TR_NOOP("Edit Bedrock server properties. Planned for Phase 6."),
    QT_TR_NOOP("Manage and transfer Bedrock worlds. Planned for Phase 7."),
    QT_TR_NOOP("Browse and edit server files. Planned for Phase 7."),
    QT_TR_NOOP("Create and restore server backups. Planned for Phase 8."),
    QT_TR_NOOP("Automate server commands, restarts and backups. Planned for Phase 8."), ""
};
static_assert(std::size(pageDescriptions) == static_cast<int>(Page::Count));
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(tr("Endstone Manager"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                   | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setMinimumSize(1010, 620);
    resize(1320, 900);

    shell_ = new QWidget;
    shell_->setObjectName("shell");
    shell_->setMouseTracking(true);
    shell_->installEventFilter(this);
    setCentralWidget(shell_);
    auto *shellLayout = new QVBoxLayout(shell_);
    shellLayout->setContentsMargins(resizeGrip, resizeGrip, resizeGrip, resizeGrip);
    shellLayout->setSpacing(0);
    shellLayout->addWidget(makeTitleBar());
    auto *workspace = new QHBoxLayout;
    workspace->setContentsMargins(0, 0, 0, 0);
    workspace->setSpacing(0);
    sidebar_ = new Sidebar;
    sidebar_->pageRequested = [this](Page page) { navigate(page); };
    workspace->addWidget(sidebar_);
    auto *pageHost = new QWidget;
    pageHost->setObjectName("pageHost");
    auto *pageLayout = new QVBoxLayout(pageHost);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    stack_ = new QStackedWidget;
    stack_->setObjectName("pageStack");
    pageLayout->addWidget(stack_);
    transition_ = new PageTransition(pageHost);
    workspace->addWidget(pageHost, 1);
    shellLayout->addLayout(workspace, 1);
    shellLayout->addWidget(makeStatusBar());

    toast_ = panel("toast");
    toast_->setParent(shell_);
    toast_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *toastLayout = new QHBoxLayout(toast_);
    toastLayout->setContentsMargins(14, 9, 14, 9);
    toastMessage_ = label({});
    toastLayout->addWidget(toastMessage_);
    toast_->hide();
    toastAnimation_.setTargetObject(toast_);
    toastAnimation_.setPropertyName("pos");
    toastAnimation_.setDuration(230);
    toastAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    toastTimer_.setSingleShot(true);
    connect(&toastTimer_, &QTimer::timeout, toast_, &QWidget::hide);
    connect(&server_, &DemoServer::stateChanged, this, &MainWindow::updateStatus);

    navigate(Page::Dashboard);
    applyAppearance();
}

QWidget *MainWindow::makeTitleBar()
{
    auto *bar = new QWidget;
    bar->setObjectName("titleBar");
    bar->setFixedHeight(49);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 5, 0);
    layout->setSpacing(3);
    dragArea_ = new QWidget;
    dragArea_->installEventFilter(this);
    auto *dragLayout = new QHBoxLayout(dragArea_);
    dragLayout->setContentsMargins(13, 0, 0, 0);
    dragLayout->setSpacing(9);
    auto *mark = panel("iconTile");
    mark->setFixedSize(29, 29);
    auto *markLayout = new QHBoxLayout(mark);
    markLayout->setContentsMargins(0, 0, 0, 0);
    logo_ = label({});
    markLayout->addWidget(logo_, 0, Qt::AlignCenter);
    dragLayout->addWidget(mark);
    dragLayout->addWidget(label(tr("Endstone Manager"), "brand"));
    dragLayout->addWidget(label(QStringLiteral("v" ENDSTONE_VERSION), "version"), 0, Qt::AlignVCenter);
    dragLayout->addStretch();
    for (auto *child : dragArea_->findChildren<QWidget *>())
        child->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(dragArea_, 1);

    minimize_ = iconButton("minimize", tr("Minimize"), theme_.muted);
    maximize_ = iconButton("maximize", tr("Maximize"), theme_.muted);
    close_ = iconButton("close", tr("Close"), theme_.muted);
    layout->addWidget(minimize_);
    layout->addWidget(maximize_);
    layout->addWidget(close_);
    connect(minimize_, &QToolButton::clicked, this, &QWidget::showMinimized);
    connect(maximize_, &QToolButton::clicked, this, [this] {
        isMaximized() ? showNormal() : showMaximized();
    });
    connect(close_, &QToolButton::clicked, this, &QWidget::close);
    return bar;
}

QWidget *MainWindow::makeStatusBar()
{
    auto *bar = new QWidget;
    bar->setObjectName("statusBar");
    bar->setFixedHeight(32);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(13, 0, 13, 0);
    layout->setSpacing(7);
    statusDot_ = new StatusDot;
    serverStatus_ = label({}, "caption");
    layout->addWidget(statusDot_);
    layout->addWidget(serverStatus_);
    layout->addSpacing(5);
    layout->addWidget(label(tr("·  Local server"), "caption"));
    layout->addStretch();
    layout->addWidget(label(tr("Demo instance  ·  C++ / Qt 6  ·  v%1").arg(ENDSTONE_VERSION), "caption"));
    return bar;
}

QWidget *MainWindow::makePage(Page page)
{
    if (page == Page::Settings) {
        return new SettingsPage(light_, animated_, [this](bool light) {
            light_ = light;
            settings_.setValue("appearance/light", light);
            applyAppearance();
            showToast(light ? tr("Light theme applied") : tr("Dark theme applied"));
        }, [this](bool animated) {
            animated_ = animated;
            settings_.setValue("appearance/animations", animated);
            applyAppearance();
            showToast(animated ? tr("Animations on") : tr("Reduced motion on"));
        });
    }
    if (page == Page::Dashboard) {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        dashboard_ = new Dashboard(server_);
        dashboard_->setObjectName("pageRoot");
        dashboard_->forceStopRequested = [this] { confirmForceStop(); };
        dashboard_->consoleRequested = [this] { navigate(Page::Console); };
        scroll->setWidget(dashboard_);
        return scroll;
    }

    auto *root = new QWidget;
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(28, 23, 28, 24);
    layout->setSpacing(14);
    layout->addWidget(label(pageTitle(page), "heading"));
    if (page == Page::Console) {
        layout->addWidget(label(tr("Demo console · Phase 3 adds live server output"), "muted"));
        console_ = new ConsolePanel(server_, false);
        console_->setAppearance(theme_);
        layout->addWidget(console_, 1);
    } else {
        auto *card = panel();
        auto *cardLayout = new QHBoxLayout(card);
        cardLayout->setContentsMargins(17, 16, 17, 16);
        auto *description = label(tr(pageDescriptions[static_cast<int>(page)]), "muted");
        description->setWordWrap(true);
        cardLayout->addWidget(description);
        layout->addWidget(card);
        layout->addStretch();
    }
    return root;
}

void MainWindow::navigate(Page page)
{
    auto *&selected = pages_[static_cast<int>(page)];
    if (selected && stack_->currentWidget() == selected)
        return;
    transition_->finish();
    if (!selected) {
        selected = makePage(page);
        selected->setProperty("pageIndex", static_cast<int>(page));
        stack_->addWidget(selected);
    }
    const int direction = page >= page_ ? 1 : -1;
    page_ = page;
    stack_->setCurrentWidget(selected);
    sidebar_->select(page);
    if (animated_ && isVisible())
        transition_->play(stack_->grab(), theme_.background, direction);
}

void MainWindow::applyAppearance()
{
    transition_->finish();
    theme_ = Theme::make(light_);
    theme_.apply(this);
    logo_->setPixmap(interfaceIcon("logo", theme_.accent).pixmap(QSize(21, 21), devicePixelRatioF()));
    setWindowIcon(interfaceIcon("logo", theme_.accent));
    minimize_->setIcon(interfaceIcon("minimize", theme_.muted));
    close_->setIcon(interfaceIcon("close", theme_.muted));
    updateMaximizeButton();
    sidebar_->setAppearance(theme_, animated_);
    dashboard_->setAppearance(theme_, animated_);
    if (console_)
        console_->setAppearance(theme_);
    updateStatus();
}

void MainWindow::updateStatus()
{
    const auto state = server_.state();
    const bool changing = state == DemoServer::State::Starting || state == DemoServer::State::Stopping;
    const auto color = changing ? theme_.warning
        : (state == DemoServer::State::Online ? theme_.accent : theme_.muted);
    statusDot_->setStatus(color, changing && animated_);
    serverStatus_->setText(server_.status());
    sidebar_->setServerStatus(tr("Demo · %1").arg(server_.status()));
}

void MainWindow::updateMaximizeButton()
{
    const bool maximized = isMaximized();
    const QString description = maximized ? tr("Restore window") : tr("Maximize");
    maximize_->setIcon(interfaceIcon(maximized ? "restore" : "maximize", theme_.muted));
    maximize_->setToolTip(description);
    maximize_->setAccessibleName(description);
}

void MainWindow::confirmForceStop()
{
    auto *dialog = new QDialog(this, Qt::Dialog | Qt::FramelessWindowHint);
    dialog->setObjectName("confirmation");
    dialog->setWindowTitle(tr("Force stop demo server"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(14);
    layout->addWidget(label(tr("Force stop demo server?"), "section"));
    layout->addWidget(label(tr("This immediately ends the simulated session."), "muted"));
    auto *actions = new QHBoxLayout;
    auto *cancel = new ActionButton(tr("Cancel"));
    cancel->setObjectName("cancelForceStop");
    auto *confirm = new ActionButton(tr("Force stop"), "force", true);
    confirm->setObjectName("confirmForceStop");
    cancel->setAppearance(theme_, animated_);
    confirm->setAppearance(theme_, animated_);
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(confirm);
    layout->addLayout(actions);
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(confirm, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(dialog, &QDialog::accepted, this, [this] {
        server_.forceStop();
        showToast(tr("Demo server stopped"));
    });
    dialog->open();
    cancel->setFocus();
    cancel->setDefault(true);
    if (animated_) {
        const QPoint center = dialog->pos();
        auto *opacity = new QGraphicsOpacityEffect(dialog);
        dialog->setGraphicsEffect(opacity);
        auto *group = new QParallelAnimationGroup(dialog);
        auto *slide = new QPropertyAnimation(dialog, "pos", group);
        slide->setStartValue(center + QPoint(0, 10));
        slide->setEndValue(center);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->setDuration(165);
        auto *fade = new QPropertyAnimation(opacity, "opacity", group);
        fade->setStartValue(0.4);
        fade->setEndValue(1.0);
        fade->setDuration(165);
        connect(group, &QParallelAnimationGroup::finished, dialog, [dialog] {
            dialog->setGraphicsEffect(nullptr);
        });
        group->start(QAbstractAnimation::DeleteWhenStopped);
    }
}

QPoint MainWindow::toastPosition() const
{
    return {shell_->width() - toast_->width() - 19, shell_->height() - toast_->height() - 48};
}

void MainWindow::showToast(const QString &text)
{
    toastAnimation_.stop();
    toastMessage_->setText(text);
    toast_->adjustSize();
    const QPoint target = toastPosition();
    toast_->move(animated_ ? target + QPoint(0, 13) : target);
    toast_->raise();
    toast_->show();
    if (animated_) {
        toastAnimation_.setStartValue(toast_->pos());
        toastAnimation_.setEndValue(target);
        toastAnimation_.start();
    }
    toastTimer_.start(2400);
}

Qt::Edges MainWindow::resizeEdges(const QPoint &point) const
{
    Qt::Edges edges;
    if (isMaximized())
        return edges;
    if (point.x() < resizeGrip)
        edges |= Qt::LeftEdge;
    else if (point.x() >= shell_->width() - resizeGrip)
        edges |= Qt::RightEdge;
    if (point.y() < resizeGrip)
        edges |= Qt::TopEdge;
    else if (point.y() >= shell_->height() - resizeGrip)
        edges |= Qt::BottomEdge;
    return edges;
}

bool MainWindow::eventFilter(QObject *object, QEvent *event)
{
    if (object == dragArea_ && event->type() == QEvent::MouseButtonDblClick) {
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            maximize_->click();
            return true;
        }
    }
    if (object == dragArea_ && event->type() == QEvent::MouseButtonPress && windowHandle()) {
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
            return windowHandle()->startSystemMove();
    }
    if (object == shell_ && (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress)) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const Qt::Edges edges = resizeEdges(mouse->position().toPoint());
        if (edges && event->type() == QEvent::MouseButtonPress
            && mouse->button() == Qt::LeftButton && windowHandle())
            return windowHandle()->startSystemResize(edges);
        if ((edges.testFlag(Qt::TopEdge) && edges.testFlag(Qt::LeftEdge))
            || (edges.testFlag(Qt::BottomEdge) && edges.testFlag(Qt::RightEdge)))
            shell_->setCursor(Qt::SizeFDiagCursor);
        else if ((edges.testFlag(Qt::TopEdge) && edges.testFlag(Qt::RightEdge))
                 || (edges.testFlag(Qt::BottomEdge) && edges.testFlag(Qt::LeftEdge)))
            shell_->setCursor(Qt::SizeBDiagCursor);
        else if (edges.testFlag(Qt::LeftEdge) || edges.testFlag(Qt::RightEdge))
            shell_->setCursor(Qt::SizeHorCursor);
        else if (edges)
            shell_->setCursor(Qt::SizeVerCursor);
        else
            shell_->unsetCursor();
    }
    return QMainWindow::eventFilter(object, event);
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && shell_ && maximize_) {
        const int margin = isMaximized() ? 0 : resizeGrip;
        shell_->layout()->setContentsMargins(margin, margin, margin, margin);
        updateMaximizeButton();
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (transition_)
        transition_->finish();
    if (toast_ && toast_->isVisible()) {
        toastAnimation_.stop();
        toast_->move(toastPosition());
    }
}
