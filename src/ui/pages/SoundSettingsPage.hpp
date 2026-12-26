#pragma once

#include "ui/components/SoundManager.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <array>
#include <functional>

class ActionButton;
class QComboBox;
class QLabel;
class QSlider;
class QTimeEdit;
class StatusBadge;
class ToggleSwitch;

class SoundSettingsPage final : public QWidget {
public:
    explicit SoundSettingsPage(SoundManager &manager,
                               const Theme &theme,
                               QWidget *parent = nullptr);

    void setAppearance(const Theme &theme);
    void loadFromManager();

    std::function<void(const QString &)> onStatusMessage;

private:
    void buildUi();
    void applyFromUi();
    void resetDefaults();
    void refreshBackendStatus();

    SoundManager &manager_;
    Theme theme_ = Theme::make(false);
    bool loading_ = false;

    StatusBadge *backendBadge_ = nullptr;
    QLabel *backendDetail_ = nullptr;

    ToggleSwitch *masterEnabled_ = nullptr;
    ToggleSwitch *mutedToggle_ = nullptr;
    ToggleSwitch *uiGroupToggle_ = nullptr;
    ToggleSwitch *notifGroupToggle_ = nullptr;
    ToggleSwitch *serverGroupToggle_ = nullptr;
    ToggleSwitch *quietModeToggle_ = nullptr;
    ToggleSwitch *quietHoursToggle_ = nullptr;
    QTimeEdit *quietFrom_ = nullptr;
    QTimeEdit *quietTo_ = nullptr;
    ToggleSwitch *backgroundToggle_ = nullptr;
    ToggleSwitch *hoverToggle_ = nullptr;
    QComboBox *packCombo_ = nullptr;

    QSlider *masterVolume_ = nullptr;
    QLabel *masterVolLabel_ = nullptr;
    ActionButton *masterPreviewBtn_ = nullptr;

    std::array<ToggleSwitch *, static_cast<size_t>(SoundCategory::Count)> catEnabled_{};
    std::array<QSlider *, static_cast<size_t>(SoundCategory::Count)> catVolume_{};
    std::array<QLabel *, static_cast<size_t>(SoundCategory::Count)> catVolLabel_{};
    std::array<ActionButton *, static_cast<size_t>(SoundCategory::Count)> catPreview_{};

    QComboBox *clipCombo_ = nullptr;
    ActionButton *clipPlayBtn_ = nullptr;
    ActionButton *resetBtn_ = nullptr;
};
