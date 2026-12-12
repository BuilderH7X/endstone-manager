#pragma once

#include <QObject>
#include <memory>

class QWidget;

class SoundManager final : public QObject {
    Q_OBJECT
public:
    explicit SoundManager(QWidget *window);
    ~SoundManager() override;
    void play(const char *effect, bool preview = false);
    static void feedback(QWidget *widget, const char *effect);
    void settings();
    void reload();
    void toggleMute();
    bool available() const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
