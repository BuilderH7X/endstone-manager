#pragma once

#include "ui/animations/MotionController.hpp"
#include "ui/animations/VisualEffects.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class ExpandableSection;
class QComboBox;
class QLabel;
class QSlider;
class SkeletonCard;
class StatusDot;
class ToggleSwitch;

class MotionSettingsPage final : public QWidget {
    Q_OBJECT
public:
    explicit MotionSettingsPage(const Theme &theme, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    void refreshStats();
    std::function<void(const QString &)> onStatusMessage;
    std::function<void()> onMotionApplied;
    std::function<void(VfxKind)> onPreviewVfx;

    void previewVfxForTesting(VfxKind kind);
    VfxOverlay *vfxOverlayForTesting() const { return vfxPreviewOverlay_; }

private:
    void loadFromController();
    void applyFromControls();

    Theme theme_ = Theme::make(false);
    bool loading_ = false;

    ToggleSwitch *enabled_ = nullptr;
    QComboBox *quality_ = nullptr;
    QSlider *speedSlider_ = nullptr;
    QLabel *speedLabel_ = nullptr;
    ToggleSwitch *respectOs_ = nullptr;
    ToggleSwitch *adaptive_ = nullptr;
    QLabel *osLabel_ = nullptr;
    QLabel *statsLabel_ = nullptr;

    ToggleSwitch *pageTransitions_ = nullptr;
    ToggleSwitch *sidebarMotion_ = nullptr;
    ToggleSwitch *microInteractions_ = nullptr;
    ToggleSwitch *tabIndicators_ = nullptr;
    ToggleSwitch *cardEntrances_ = nullptr;
    ToggleSwitch *chartsAndCounters_ = nullptr;
    ToggleSwitch *decorativeEffects_ = nullptr;

    ActionButton *resetBtn_ = nullptr;
    ActionButton *previewBtn_ = nullptr;
    ToggleSwitch *previewToggle_ = nullptr;
    ExpandableSection *previewExpand_ = nullptr;
    SkeletonCard *previewSkeleton_ = nullptr;
    StatusDot *previewDot_ = nullptr;
    QComboBox *vfxCombo_ = nullptr;
    ActionButton *vfxPreviewBtn_ = nullptr;
    QLabel *vfxCountLabel_ = nullptr;
    VfxOverlay *vfxPreviewOverlay_ = nullptr;
};
