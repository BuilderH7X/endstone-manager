#pragma once

#include "services/NotificationService.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <array>
#include <functional>

class ActionButton;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class ToggleSwitch;

class NotificationSettingsPage final : public QWidget {
public:
    explicit NotificationSettingsPage(alerts::NotificationService &service,
                                      const Theme &theme,
                                      QWidget *parent = nullptr);

    void setAppearance(const Theme &theme);
    void loadFromService();

    std::function<void(const QString &)> onStatusMessage;

private:
    void buildUi();
    void applyToService();
    void resetDefaults();

    alerts::NotificationService &service_;
    Theme theme_ = Theme::make(false);
    bool loading_ = false;

    ToggleSwitch *masterEnabled_ = nullptr;
    ToggleSwitch *inAppEnabled_ = nullptr;
    ToggleSwitch *desktopEnabled_ = nullptr;
    ToggleSwitch *soundEnabled_ = nullptr;
    ToggleSwitch *quietMode_ = nullptr;
    QSpinBox *maxHistory_ = nullptr;
    QSpinBox *retentionDays_ = nullptr;
    QSpinBox *cooldownSec_ = nullptr;
    QSpinBox *repeatSec_ = nullptr;
    QLabel *backendLabel_ = nullptr;

    std::array<ToggleSwitch *, static_cast<size_t>(alerts::AlertCategory::Count)> catEnabled_{};
    std::array<ToggleSwitch *, static_cast<size_t>(alerts::AlertCategory::Count)> catRecovery_{};
    std::array<ToggleSwitch *, 4> sevInApp_{};
    std::array<ToggleSwitch *, 4> sevDesktop_{};

    QDoubleSpinBox *tpsWarn_ = nullptr;
    QDoubleSpinBox *tpsCrit_ = nullptr;
    QDoubleSpinBox *tpsRec_ = nullptr;
    QDoubleSpinBox *msptWarn_ = nullptr;
    QDoubleSpinBox *msptCrit_ = nullptr;
    QDoubleSpinBox *msptRec_ = nullptr;
    QDoubleSpinBox *cpuWarn_ = nullptr;
    QDoubleSpinBox *cpuRec_ = nullptr;
    QSpinBox *memWarn_ = nullptr;
    QSpinBox *memRec_ = nullptr;
    QSpinBox *hostFreeMem_ = nullptr;
    QDoubleSpinBox *diskWarn_ = nullptr;
    QDoubleSpinBox *diskRec_ = nullptr;
    QSpinBox *playerThreshold_ = nullptr;
    QSpinBox *sustainedSec_ = nullptr;

    ActionButton *saveBtn_ = nullptr;
    ActionButton *resetBtn_ = nullptr;
    ActionButton *testBtn_ = nullptr;
};
