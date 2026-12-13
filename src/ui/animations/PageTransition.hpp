#pragma once

#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

class PageTransition final : public QWidget {
public:
    explicit PageTransition(QWidget *parent);
    void play(const QPixmap &outgoing, int direction);
    void finish();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QVariantAnimation animation_;
    QPixmap frame_;
    int direction_ = 1;
};
