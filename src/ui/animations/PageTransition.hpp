#pragma once

#include <QElapsedTimer>
#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

class PageTransition final : public QWidget {
public:
    explicit PageTransition(QWidget *parent);
    void play(const QPixmap &outgoing, int direction);
    void finish();
    bool isRunning() const { return animation_.state() == QAbstractAnimation::Running; }

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QVariantAnimation animation_;
    QPixmap frame_;
    QElapsedTimer frameTimer_;
    int direction_ = 1;
};
