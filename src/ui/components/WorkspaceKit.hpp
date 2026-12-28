#pragma once

#include "ui/themes/Theme.hpp"

#include <QFrame>
#include <QLabel>
#include <QPropertyAnimation>
#include <QVariantAnimation>
#include <QWidget>
#include <functional>

class ActionButton;
class QBoxLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QToolButton;
class QVBoxLayout;

enum class NoticeTone { Muted, Info, Accent, Warning, Error };

class StatusBadge final : public QLabel {
public:
    explicit StatusBadge(const QString &text = {}, NoticeTone tone = NoticeTone::Muted, QWidget *parent = nullptr);
    void setBadge(const QString &text, NoticeTone tone);
    void setAppearance(const Theme &theme);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void applyColorTarget(bool animate);

    NoticeTone tone_ = NoticeTone::Muted;
    Theme theme_ = Theme::make(false);
    QColor currentColor_;
    bool hasText_ = false;
};

class PageHeader final : public QFrame {
public:
    PageHeader(const QString &title, const QString &subtitle = {}, QWidget *parent = nullptr);
    void setTitle(const QString &title);
    void setSubtitle(const QString &subtitle);
    void setContextBadge(const QString &text, NoticeTone tone = NoticeTone::Muted);
    void addAction(QWidget *widget);
    void setAppearance(const Theme &theme);

private:
    QLabel *title_, *subtitle_;
    StatusBadge *badge_;
    QHBoxLayout *actions_;
};

class SectionTabs final : public QWidget {
public:
    explicit SectionTabs(QWidget *parent = nullptr);
    int addTab(const QString &id, const QString &title, const QString &icon = {}, const QString &tooltip = {});
    void setCurrentId(const QString &id, bool notify = false);
    QString currentId() const;
    void setTabVisible(const QString &id, bool visible);
    void setTabEnabled(const QString &id, bool enabled);
    void setAppearance(const Theme &theme);

    std::function<void(const QString &id)> currentChanged;

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void updateIndicator(bool animate);
    struct TabItem {
        QString id, iconName;
        QPushButton *button = nullptr;
    };

    QHBoxLayout *layout_;
    QWidget *pill_ = nullptr;
    QWidget *indicator_ = nullptr;
    bool indicatorPlaced_ = false;
    QList<TabItem> tabs_;
    QString currentId_;
    Theme theme_ = Theme::make(false);
};

class ContentCard final : public QFrame {
public:
    ContentCard(const QString &title, const QString &description = {}, QWidget *parent = nullptr);
    void setTitle(const QString &title);
    void setDescription(const QString &description);
    void setBadge(const QString &text, NoticeTone tone = NoticeTone::Muted);
    void setMetadata(const QString &text);
    void addAction(QWidget *widget);
    void setHoverAnimated(bool enabled);
    void setAppearance(const Theme &theme);
    void playEntrance(int staggerIndex = 0);

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void animateHover(bool hovered);

    QLabel *title_, *description_, *metadata_;
    StatusBadge *badge_;
    QHBoxLayout *actions_;
    Theme theme_ = Theme::make(false);
    QColor currentBg_;
    QColor currentBorder_;
    bool hoverAnimated_ = true;
};

class EmptyState final : public QFrame {
public:
    EmptyState(const QString &icon, const QString &title, const QString &description, QWidget *parent = nullptr);
    void setState(const QString &icon, const QString &title, const QString &description);
    ActionButton *setPrimaryAction(const QString &text, const QString &icon = {}, std::function<void()> callback = {});
    void clearPrimaryAction();
    void setAppearance(const Theme &theme, bool animated);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    QLabel *icon_, *title_, *description_;
    QHBoxLayout *actionSlot_;
    ActionButton *action_ = nullptr;
    QString iconName_ = "servers";
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
};

class SettingsRow final : public QWidget {
public:
    SettingsRow(const QString &title, const QString &explanation, QWidget *control, QWidget *parent = nullptr);
};

class ExpandableSection final : public QFrame {
public:
    explicit ExpandableSection(const QString &title, bool expanded = false, QWidget *parent = nullptr);
    QVBoxLayout *bodyLayout() const { return bodyLayout_; }
    void setExpanded(bool expanded);
    bool isExpanded() const { return expanded_; }
    void setAppearance(const Theme &theme);

protected:
    void hideEvent(QHideEvent *event) override;

private:
    QPushButton *toggle_;
    QWidget *body_;
    QVBoxLayout *bodyLayout_;
    bool expanded_ = false;
    Theme theme_ = Theme::make(false);
};

class SkeletonCard final : public QFrame {
public:
    explicit SkeletonCard(int heightPx = 88, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    Theme theme_ = Theme::make(false);
    QVariantAnimation shimmer_;
    double phase_ = 0.0;
};

class InlineNotice final : public QFrame {
public:
    explicit InlineNotice(NoticeTone tone = NoticeTone::Info, QWidget *parent = nullptr);
    void setNotice(NoticeTone tone, const QString &title, const QString &message);
    void setActions(const QString &primaryText, std::function<void()> primaryCallback,
                    const QString &secondaryText = {}, std::function<void()> secondaryCallback = {});
    void clearActions();
    void setAppearance(const Theme &theme, bool animated);

private:
    QLabel *icon_, *title_, *message_;
    QPushButton *primary_ = nullptr, *secondary_ = nullptr;
    NoticeTone tone_ = NoticeTone::Info;
    Theme theme_ = Theme::make(false);
};
