#include "services/WindowWatchdog.hpp"
#include "services/Diagnostics.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QMenu>
#include <QWidget>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
#ifdef Q_OS_WIN
struct EnumWindowsState {
    DWORD pid = 0;
    QStringList descriptions;
};

BOOL CALLBACK collectVisibleWindow(HWND hwnd, LPARAM lParam)
{
    auto *state = reinterpret_cast<EnumWindowsState *>(lParam);
    if (!state || !IsWindowVisible(hwnd))
        return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != state->pid)
        return TRUE;
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    const LONG w = rc.right - rc.left;
    const LONG h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0)
        return TRUE;
    wchar_t cls[128]{};
    wchar_t title[128]{};
    GetClassNameW(hwnd, cls, 128);
    GetWindowTextW(hwnd, title, 128);
    const QString clsStr = QString::fromWCharArray(cls);
    // Ignore OS IME / DWM system helper windows if any are ever marked visible
    if (clsStr == QLatin1String("IME") || clsStr == QLatin1String("MSCTFIME UI"))
        return TRUE;
    state->descriptions.append(QStringLiteral("%1 (%2) %3x%4")
        .arg(clsStr, QString::fromWCharArray(title)).arg(w).arg(h));
    return TRUE;
}
#endif
} // namespace

TopLevelWindowGuard::TopLevelWindowGuard(QObject *parent) : QObject(parent) {}

TopLevelWindowGuard::~TopLevelWindowGuard()
{
    detach();
}

void TopLevelWindowGuard::attach(QCoreApplication *app)
{
    if (app_ == app)
        return;
    detach();
    app_ = app;
    if (app_)
        app_->installEventFilter(this);
}

void TopLevelWindowGuard::detach()
{
    if (app_) {
        app_->removeEventFilter(this);
        app_ = nullptr;
    }
}

void TopLevelWindowGuard::allow(QWidget *widget)
{
    if (!widget)
        return;
    for (const auto &existing : allowed_) {
        if (existing == widget)
            return;
    }
    allowed_.append(widget);
}

void TopLevelWindowGuard::setAllowDialogs(bool allow)
{
    allowDialogs_ = allow;
}

void TopLevelWindowGuard::clear()
{
    incidents_.clear();
}

bool TopLevelWindowGuard::isExpectedTopLevel(const QWidget *widget) const
{
    if (!widget || !widget->isWindow())
        return true;

    for (const auto &entry : allowed_) {
        if (entry == widget)
            return true;
    }

    if (widget->windowType() == Qt::ToolTip || widget->inherits("QTipLabel"))
        return true;

    if (qobject_cast<const QMenu *>(widget) || widget->inherits("QComboBoxPrivateContainer"))
        return true;

    if (widget->windowType() == Qt::Popup && widget->parentWidget() != nullptr)
        return true;

    if (allowDialogs_ && qobject_cast<const QDialog *>(widget))
        return true;

    return false;
}

bool TopLevelWindowGuard::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type == QEvent::Show || type == QEvent::WinIdChange) {
        if (auto *widget = qobject_cast<QWidget *>(watched)) {
            const bool relevant = (type == QEvent::Show)
                ? widget->isWindow()
                : (widget->isWindow() && widget->isVisible());
            if (relevant && !isExpectedTopLevel(widget)) {
                const WindowIncident inc{
                    QString::fromLatin1(widget->metaObject()->className()),
                    widget->objectName(),
                    type == QEvent::Show ? QStringLiteral("Show") : QStringLiteral("WinIdChange"),
                    widget->parentWidget() != nullptr,
                    qobject_cast<const QDialog *>(widget) != nullptr,
                    widget->isVisible()
                };
                incidents_.append(inc);
                Diagnostics::record(
                    Diagnostics::Level::Warning,
                    Diagnostics::Area::Interface,
                    "UI-WIN-001",
                    "An unexpected top-level widget window was shown.");
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

int TopLevelWindowGuard::countOwnProcessVisibleTopLevelWindows()
{
    return describeOwnProcessVisibleTopLevelWindows().size();
}

QStringList TopLevelWindowGuard::describeOwnProcessVisibleTopLevelWindows()
{
#ifdef Q_OS_WIN
    EnumWindowsState state;
    state.pid = GetCurrentProcessId();
    EnumWindows(collectVisibleWindow, reinterpret_cast<LPARAM>(&state));
    return state.descriptions;
#else
    return {};
#endif
}
