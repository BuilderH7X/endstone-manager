#pragma once

#include "services/NotificationService.hpp"
#include "ui/themes/Theme.hpp"

#include <QElapsedTimer>
#include <QFrame>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include <optional>

class ActionButton;
class EmptyState;
class QComboBox;
class QLabel;
class QScrollArea;
class StatusBadge;
class QVBoxLayout;

/**
 * @brief Title-bar bell button with crisp unread indicator pill and AnimationEngine feedback.
 */
class NotificationBellButton final : public QToolButton {
public:
    explicit NotificationBellButton(QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    void setUnreadCount(int count, bool hasCritical);
    int unreadCount() const { return unreadCount_; }

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    Theme theme_ = Theme::make(false);
    int unreadCount_ = 0;
    bool hasCritical_ = false;
    double hover_ = 0.0;
    double press_ = 0.0;
    double badgeScale_ = 1.0;
};

/**
 * @brief In-application Notification Center panel anchored inside MainWindow::shell_.
 *
 * Simplified, uncluttered design: concise filter pills, Remove recent notification
 * with inline Undo, click-to-read cards with at most two compact contextual actions,
 * and smooth open/close/card/undo animations via AnimationEngine.
 */
class NotificationCenter final : public QFrame {
public:
    explicit NotificationCenter(alerts::NotificationService &service, QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void setOpen(bool open, bool animated = true);
    bool isOpen() const { return open_; }
    void repositionIn(const QRect &parentRect);
    void setFilterScope(alerts::AlertFilter::Scope scope);
    int renderedCardCount() const { return renderedCount_; }

    std::function<void()> openSettingsRequested;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    enum class CardAnimMode { None, NewOnly, StaggerVisible };

    void rebuildList(CardAnimMode animMode);
    void syncHeaderAndEmptyState();
    void dismissAlertWithAnimation(const alerts::AlertRecord &rec, QWidget *cardWidget);
    void updateFilterButtons();
    void removeMostRecentVisible();
    void showUndoFor(const alerts::AlertRecord &removed);
    void showUndoBatch(const QList<alerts::AlertRecord> &removed);
    void hideUndoBar(bool animated);
    QList<alerts::AlertRecord> visibleItems() const;

    alerts::NotificationService &service_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    bool open_ = false;
    bool importantFilter_ = false;
    bool suppressNextRebuild_ = false;
    alerts::AlertFilter filter_;
    StatusBadge *unreadBadge_ = nullptr;
    QComboBox *categoryCombo_ = nullptr;
    QList<QPair<int, ActionButton *>> filterButtons_;
    QScrollArea *scroll_ = nullptr;
    QWidget *listHost_ = nullptr;
    QVBoxLayout *listLayout_ = nullptr;
    EmptyState *emptyState_ = nullptr;
    ActionButton *removeRecentBtn_ = nullptr;
    ActionButton *markAllBtn_ = nullptr;
    ActionButton *clearBtn_ = nullptr;
    QFrame *undoBar_ = nullptr;
    QLabel *undoLabel_ = nullptr;
    ActionButton *undoBtn_ = nullptr;
    QTimer undoTimer_;
    std::optional<alerts::AlertRecord> lastRemoved_;
    QList<alerts::AlertRecord> lastRemovedBatch_;
    QSet<QString> seenAlertIds_;
    QElapsedTimer openTimer_;
    int renderedCount_ = 0;
    bool initialLoaded_ = false;
};
