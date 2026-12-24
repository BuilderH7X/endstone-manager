#pragma once

#include "ui/animations/MotionController.hpp"

#include <QElapsedTimer>
#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

class QStackedWidget;

class PageTransition final : public QWidget {
public:
    explicit PageTransition(QWidget *parent);
    void play(const QPixmap &outgoing, int direction,
              MotionController::Scope scope = MotionController::Scope::PageTransition,
              int distancePx = 20);
    void finish();
    bool isRunning() const { return animation_.state() == QAbstractAnimation::Running; }

    /**
     * @brief Interrupt-safe directional crossfade helper for QStackedWidget tabs/workspaces.
     *
     * Reuses a lightweight child PageTransition overlay attached to @p stack (no duplicate
     * frameworks or extra workspace members). Automatically skips pixmap grabs when hidden,
     * reduced-motion/off, or above the 4.5M pixel safety budget.
     */
    static void transitionTo(QStackedWidget *stack, QWidget *target, bool animated,
                             MotionController::Scope scope = MotionController::Scope::PageTransition,
                             int distancePx = 14);
    /**
     * @brief Schedules LeviLamina-style staggered spring entrance for visible top-level cards.
     */
    static void scheduleCardSettle(QWidget *page);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QVariantAnimation animation_;
    QPixmap frame_;
    QElapsedTimer frameTimer_;
    int direction_ = 1;
    int distancePx_ = 20;
};
