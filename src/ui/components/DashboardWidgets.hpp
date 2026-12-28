#pragma once

#include "ui/components/WorkspaceKit.hpp"
#include "ui/themes/Theme.hpp"

#include <QFrame>
#include <QString>
#include <QVector>

#include <functional>
#include <optional>

class ActionButton;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

/**
 * @brief Interactive KPI tile for the Stage 2 Dashboard.
 *
 * Uses Stage 1 AnimationEngine for zero-QSS hover background/border interpolation,
 * subtle border pulse on genuine value changes (never altering the displayed value),
 * and smooth animated progress bars. Supports keyboard activation and focus rings.
 */
class DashboardKpiCard final : public QFrame {
public:
    enum class VisualMode { ProgressBar, Ring, LineSparkline, BarSparkline };

    DashboardKpiCard(const QString &iconName, const QString &title,
                     const QString &defaultDetail = {}, QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void setTone(NoticeTone tone);
    void setValue(const QString &value, const QString &toolTip = {});
    void setDetail(const QString &detail);
    void setStatusPill(const QString &text, NoticeTone tone);
    void setVisualMode(VisualMode mode);
    void setSparklineSamples(const QVector<double> &samples, double maxHint = 0.0);
    void setProgress(std::optional<double> ratio01, const QColor &fillColor = {});
    void setInteractive(bool interactive, std::function<void()> onClick = {});
    QString valueText() const;
    QString detailText() const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    QColor accentForTone() const;
    void animateSurface(bool hovered, bool pressed = false);
    void pulseValueChange();

    QString iconName_;
    QLabel *icon_ = nullptr;
    QLabel *title_ = nullptr;
    StatusBadge *pill_ = nullptr;
    QLabel *value_ = nullptr;
    QLabel *detail_ = nullptr;
    QWidget *progressTrack_ = nullptr;
    QWidget *sparkSpacer_ = nullptr;

    Theme theme_ = Theme::make(false);
    NoticeTone tone_ = NoticeTone::Muted;
    VisualMode visualMode_ = VisualMode::ProgressBar;
    QVector<double> sparkSamples_;
    double sparkMax_ = 0.0;
    bool animated_ = true;
    bool interactive_ = false;
    bool pressed_ = false;
    bool hasProgress_ = false;
    double progress_ = 0.0;
    QColor progressColor_;
    QColor currentBg_;
    QColor currentBorder_;
    QString lastValue_;
    std::function<void()> onClick_;
};

/**
 * @brief Stage 5-ready alert entry displayed in DashboardAlertList.
 *
 * Designed so the centralized Stage 5 Alert/Notification Service can feed
 * real deduplicated alerts directly into the Dashboard without coupling.
 */
struct DashboardAlertItem {
    QString id;
    NoticeTone severity = NoticeTone::Info;
    QString category;
    QString title;
    QString description;
    QString timestamp;
    bool active = true;
    QString actionLabel;
    std::function<void()> onAction;
};

class DashboardAlertList final : public QFrame {
public:
    explicit DashboardAlertList(QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void setHeaderBadge(const QString &text, NoticeTone tone);
    void setAlerts(const QVector<DashboardAlertItem> &items, const QString &emptyTitle, const QString &emptyDetail);
    void setStatusFooter(const QString &statusText, const QString &maintenanceText = {});
    int renderedCount() const { return renderedCount_; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void rebuildRows();

    StatusBadge *badge_ = nullptr;
    QWidget *rowsHost_ = nullptr;
    QVBoxLayout *rowsLayout_ = nullptr;
    QLabel *emptyLabel_ = nullptr;
    QLabel *statusFooter_ = nullptr;
    QLabel *maintenanceFooter_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QVector<DashboardAlertItem> items_;
    QString emptyTitle_;
    QString emptyDetail_;
    QString lastSignature_;
    QStringList seenIds_;
    int renderedCount_ = 0;
};

struct DashboardPlayerChipData {
    QString name;
    std::optional<double> pingMs;
    bool isOperator = false;
    QString uptimeText;
};

class DashboardPlayerRoster final : public QFrame {
public:
    explicit DashboardPlayerRoster(QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void setRoster(const QString &badgeText, NoticeTone badgeTone,
                   const QString &stateSummary,
                   const QVector<DashboardPlayerChipData> &players,
                   int totalOnline);

    std::function<void()> openPlayersRequested;
    int renderedChipCount() const { return renderedChips_; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    StatusBadge *countBadge_ = nullptr;
    ActionButton *openBtn_ = nullptr;
    QLabel *summaryLabel_ = nullptr;
    QWidget *chipsHost_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QString lastSignature_;
    int renderedChips_ = 0;
};

struct DashboardActivityEntry {
    QString timestamp;
    QString category;
    NoticeTone tone = NoticeTone::Muted;
    QString text;
    std::function<void()> onClick;
};

class DashboardActivityFeed final : public QFrame {
public:
    explicit DashboardActivityFeed(QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void setEntries(const QVector<DashboardActivityEntry> &entries, int maxVisible = 8);
    int renderedCount() const { return renderedCount_; }
    QString combinedPlainText() const { return combinedText_; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    StatusBadge *countBadge_ = nullptr;
    QWidget *rowsHost_ = nullptr;
    QVBoxLayout *rowsLayout_ = nullptr;
    QLabel *emptyLabel_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QString lastSignature_;
    QString combinedText_;
    int renderedCount_ = 0;
};
