#pragma once

#include "ui/themes/Theme.hpp"

#include <QAbstractButton>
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
    void setLoading(bool loading);
    bool isLoading() const { return loading_; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void animateHover(double target);
    QString iconName_;
    bool primary_;
    bool animated_ = true;
    bool loading_ = false;
    Theme theme_ = Theme::make(false);
    QVariantAnimation spinner_;
    QPoint rippleOrigin_;
    double hoverAmount_ = 0.0;
    double rippleProgress_ = 0.0;
    bool rippleActive_ = false;
    double spinAngle_ = 0.0;
};

class ToggleSwitch final : public QAbstractButton {
public:
    explicit ToggleSwitch(bool checked = false, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void nextCheckState() override;

private:
    void animateThumb(double target);
    Theme theme_ = Theme::make(false);
    QVariantAnimation thumb_;
    QVariantAnimation hover_;
    double position_ = 0.0;
    double hoverAmount_ = 0.0;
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
