#include "services/DesktopNotifier.hpp"

#include "services/Diagnostics.hpp"

#include <QApplication>
#include <QDateTime>
#include <QIcon>
#include <QProcess>
#include <QStandardPaths>
#include <QSystemTrayIcon>

namespace alerts {

namespace {
constexpr int kFailureThreshold = 3;
constexpr qint64 kBackoffMs = 60'000;

QSystemTrayIcon::MessageIcon trayIconFor(AlertSeverity severity)
{
    switch (severity) {
    case AlertSeverity::Critical: return QSystemTrayIcon::Critical;
    case AlertSeverity::Warning:  return QSystemTrayIcon::Warning;
    case AlertSeverity::Success:
    case AlertSeverity::Info:     return QSystemTrayIcon::Information;
    }
    return QSystemTrayIcon::Information;
}

#ifndef Q_OS_WIN
QString urgencyFor(AlertSeverity severity)
{
    switch (severity) {
    case AlertSeverity::Critical: return QStringLiteral("critical");
    case AlertSeverity::Warning:  return QStringLiteral("normal");
    case AlertSeverity::Success:
    case AlertSeverity::Info:     return QStringLiteral("low");
    }
    return QStringLiteral("normal");
}
#endif
} // namespace

NativeDesktopNotifier::NativeDesktopNotifier(QObject *parent)
    : IDesktopNotifier(parent)
{
}

NativeDesktopNotifier::~NativeDesktopNotifier()
{
    if (tray_) {
        tray_->hide();
        delete tray_;
    }
}

QString NativeDesktopNotifier::backendName() const
{
#ifdef Q_OS_WIN
    return QStringLiteral("windows-tray-toast");
#else
    if (!QStandardPaths::findExecutable(QStringLiteral("notify-send")).isEmpty()
        && (!qEnvironmentVariableIsEmpty("DISPLAY") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")))
        return QStringLiteral("freedesktop-notify-send");
    return QStringLiteral("linux-tray-fallback");
#endif
}

bool NativeDesktopNotifier::inBackoff() const
{
    return backoffUntilMs_ > QDateTime::currentMSecsSinceEpoch();
}

void NativeDesktopNotifier::recordFailure(const QString &backend, const QString &reason)
{
    ++consecutiveFailures_;
    if (consecutiveFailures_ >= kFailureThreshold) {
        backoffUntilMs_ = QDateTime::currentMSecsSinceEpoch() + kBackoffMs;
        Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Interface, "NOTIF-001",
                            qPrintable(QStringLiteral("Desktop notifier %1 entered 60s backoff: %2").arg(backend, reason)));
    }
}

void NativeDesktopNotifier::recordSuccess()
{
    consecutiveFailures_ = 0;
    backoffUntilMs_ = 0;
}

bool NativeDesktopNotifier::ensureTray()
{
    if (tray_)
        return true;
    if (!qApp || qApp->platformName() == QLatin1String("offscreen"))
        return false;
    if (!QSystemTrayIcon::isSystemTrayAvailable() || !QSystemTrayIcon::supportsMessages()) {
        if (!trayUnavailableLogged_) {
            trayUnavailableLogged_ = true;
            Diagnostics::record(Diagnostics::Level::Debug, Diagnostics::Area::Interface, "NOTIF-002",
                                "System tray notification delivery is unavailable in this environment.");
        }
        return false;
    }
    tray_ = new QSystemTrayIcon(this);
    QIcon icon(QStringLiteral(":/branding/icon_64.png"));
    if (icon.isNull())
        icon = qApp->windowIcon();
    tray_->setIcon(icon);
    tray_->setToolTip(QStringLiteral("Endstone Manager"));
    connect(tray_, &QSystemTrayIcon::messageClicked, this, [this] {
        if (!lastTrayPayload_.alertId.isEmpty())
            emit activated(lastTrayPayload_.alertId, lastTrayPayload_.target, lastTrayPayload_.targetSection);
    });
    tray_->show();
    return true;
}

bool NativeDesktopNotifier::isAvailable() const
{
    if (!qApp || qApp->platformName() == QLatin1String("offscreen"))
        return false;
#ifdef Q_OS_WIN
    return QSystemTrayIcon::isSystemTrayAvailable() && QSystemTrayIcon::supportsMessages();
#else
    if (!QStandardPaths::findExecutable(QStringLiteral("notify-send")).isEmpty()
        && (!qEnvironmentVariableIsEmpty("DISPLAY") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")))
        return true;
    return QSystemTrayIcon::isSystemTrayAvailable() && QSystemTrayIcon::supportsMessages();
#endif
}

DeliveryResult NativeDesktopNotifier::deliver(const DesktopNotificationPayload &payload)
{
    if (inBackoff())
        return {false, backendName(), QStringLiteral("Temporarily paused after repeated delivery failures.")};
    if (!qApp || qApp->platformName() == QLatin1String("offscreen"))
        return {false, QStringLiteral("unavailable"), QStringLiteral("Headless/offscreen platform has no desktop notification center.")};

    const QString title = payload.title.trimmed().isEmpty()
        ? QStringLiteral("Endstone Manager")
        : payload.title.trimmed();
    const QString body = payload.body.trimmed();
    const int timeout = qBound(2500, payload.timeoutMs, 15000);

#ifdef Q_OS_WIN
    if (!ensureTray()) {
        recordFailure(backendName(), QStringLiteral("System tray unavailable"));
        return {false, backendName(), QStringLiteral("Windows system tray notification service is unavailable.")};
    }
    lastTrayPayload_ = payload;
    tray_->showMessage(title, body, trayIconFor(payload.severity), timeout);
    recordSuccess();
    return {true, backendName(), {}};
#else
    const QString notifySend = QStandardPaths::findExecutable(QStringLiteral("notify-send"));
    const bool hasDisplay = !qEnvironmentVariableIsEmpty("DISPLAY") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
    if (!notifySend.isEmpty() && hasDisplay) {
        QStringList args;
        args << QStringLiteral("--app-name=Endstone Manager")
             << QStringLiteral("--urgency=%1").arg(urgencyFor(payload.severity))
             << QStringLiteral("--expire-time=%1").arg(timeout)
             << title
             << body;
        if (QProcess::startDetached(notifySend, args)) {
            recordSuccess();
            return {true, QStringLiteral("freedesktop-notify-send"), {}};
        }
        recordFailure(QStringLiteral("freedesktop-notify-send"), QStringLiteral("startDetached failed"));
    }
    if (ensureTray()) {
        lastTrayPayload_ = payload;
        tray_->showMessage(title, body, trayIconFor(payload.severity), timeout);
        recordSuccess();
        return {true, QStringLiteral("linux-tray-fallback"), {}};
    }
    recordFailure(backendName(), QStringLiteral("No Linux notification daemon or tray available"));
    return {false, backendName(), QStringLiteral("No supported Linux notification backend is available.")};
#endif
}

MockDesktopNotifier::MockDesktopNotifier(QObject *parent)
    : IDesktopNotifier(parent)
{
}

DeliveryResult MockDesktopNotifier::deliver(const DesktopNotificationPayload &payload)
{
    if (!available_)
        return {false, backendName(), QStringLiteral("Backend unavailable.")};
    if (shouldFail_)
        return {false, backendName(), failReason_};
    delivered_.push_back(payload);
    return {true, backendName(), {}};
}

void MockDesktopNotifier::simulateActivation(int index)
{
    if (delivered_.isEmpty())
        return;
    const int idx = (index < 0 || index >= delivered_.size()) ? (delivered_.size() - 1) : index;
    const auto &p = delivered_[idx];
    emit activated(p.alertId, p.target, p.targetSection);
}

} // namespace alerts
