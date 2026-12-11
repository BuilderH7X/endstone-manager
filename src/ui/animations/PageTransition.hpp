#pragma once

#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

class PageTransition final : public QWidget {
public:
    explicit PageTransition(QWidget *parent);
    void play(const QPixmap &frame, const QColor &background, int direction);
    void finish();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVariantAnimation animation_;
    QPixmap frame_;
    QColor background_;
    int direction_ = 1;
};
