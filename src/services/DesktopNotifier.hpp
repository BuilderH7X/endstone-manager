#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QSystemTrayIcon;

namespace alerts {

enum class AlertSeverity {
    Info,
    Success,
    Warning,
    Critical
};

enum class AlertTarget {
    None,
    Dashboard,
    Console,
    Performance,
    Players,
    Backups,
    Configuration,
    Content,
    Diagnostics,
    Settings
};

struct DesktopNotificationPayload {
    QString alertId;
    QString title;
    QString body;
    AlertSeverity severity = AlertSeverity::Info;
    AlertTarget target = AlertTarget::None;
    QString targetSection;
    int timeoutMs = 5000;
};

struct DeliveryResult {
    bool delivered = false;
    QString backend;
    QString reason;
};

/**
 * @brief Platform-independent native desktop notification abstraction.
 *
 * Implementations MUST be non-blocking on the GUI thread and return a truthful
 * DeliveryResult so failure never discards in-app alert history.
 */
class IDesktopNotifier : public QObject {
    Q_OBJECT
public:
    explicit IDesktopNotifier(QObject *parent = nullptr) : QObject(parent) {}
    ~IDesktopNotifier() override = default;

    virtual QString backendName() const = 0;
    virtual bool isAvailable() const = 0;
    virtual DeliveryResult deliver(const DesktopNotificationPayload &payload) = 0;

signals:
    void activated(const QString &alertId, alerts::AlertTarget target, const QString &targetSection);
};

/**
 * @brief Production non-blocking native notifier for Windows and Linux.
 *
 * - Windows: Lazy QSystemTrayIcon using bundled icon (works installed and portable).
 * - Linux: Non-blocking notify-send (when DISPLAY/WAYLAND_DISPLAY set), with
 *          QSystemTrayIcon fallback.
 * - Includes 3-strike 60 s failure backoff and Diagnostics logging.
 */
class NativeDesktopNotifier final : public IDesktopNotifier {
    Q_OBJECT
public:
    explicit NativeDesktopNotifier(QObject *parent = nullptr);
    ~NativeDesktopNotifier() override;

    QString backendName() const override;
    bool isAvailable() const override;
    DeliveryResult deliver(const DesktopNotificationPayload &payload) override;

private:
    bool ensureTray();
    bool inBackoff() const;
    void recordFailure(const QString &backend, const QString &reason);
    void recordSuccess();

    QPointer<QSystemTrayIcon> tray_;
    DesktopNotificationPayload lastTrayPayload_;
    int consecutiveFailures_ = 0;
    qint64 backoffUntilMs_ = 0;
    bool trayUnavailableLogged_ = false;
};

/**
 * @brief Deterministic mock backend for automated Stage 5 testing.
 */
class MockDesktopNotifier final : public IDesktopNotifier {
    Q_OBJECT
public:
    explicit MockDesktopNotifier(QObject *parent = nullptr);

    QString backendName() const override { return QStringLiteral("mock"); }
    bool isAvailable() const override { return available_; }
    DeliveryResult deliver(const DesktopNotificationPayload &payload) override;

    void setAvailable(bool available) { available_ = available; }
    void setShouldFail(bool fail, const QString &reason = QStringLiteral("Simulated delivery failure"))
    {
        shouldFail_ = fail;
        failReason_ = reason;
    }
    const QList<DesktopNotificationPayload> &delivered() const { return delivered_; }
    void clear() { delivered_.clear(); }
    void simulateActivation(int index = -1);

private:
    bool available_ = true;
    bool shouldFail_ = false;
    QString failReason_;
    QList<DesktopNotificationPayload> delivered_;
};

} // namespace alerts
