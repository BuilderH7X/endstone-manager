#pragma once

#include "ui/themes/Theme.hpp"

#include <QPushButton>
#include <QVariantAnimation>

class QFrame;
class QLabel;
class QToolButton;

QLabel *label(const QString &text, const char *style = nullptr, QWidget *parent = nullptr);
QFrame *panel(const char *style = "card", QWidget *parent = nullptr);
QToolButton *iconButton(const QString &name, const QString &description, const QColor &color);

class ActionButton final : public QPushButton {
public:
    ActionButton(const QString &text, const QString &icon = {}, bool primary = false);
    void setAppearance(const Theme &theme, bool animated);
    void setPrimary(bool primary);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void animateHover(double target);
    QString iconName_;
    bool primary_;
    bool animated_ = true;
    Theme theme_ = Theme::make(false);
    QVariantAnimation hover_;
    QVariantAnimation ripple_;
    QPoint rippleOrigin_;
    double hoverAmount_ = 0;
};

class StatusDot final : public QWidget {
public:
    explicit StatusDot(QWidget *parent = nullptr);
    void setStatus(const QColor &color, bool pulse);

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    QColor color_;
    QVariantAnimation pulse_;
    bool pulsing_ = false;
};
