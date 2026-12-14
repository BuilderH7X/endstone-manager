#pragma once

#include <QWidget>
#include <functional>

class SettingsPage final : public QWidget {
public:
    SettingsPage(bool light, bool animations, std::function<void(bool)> themeChanged,
                 std::function<void(bool)> animationsChanged, std::function<void()> consoleSettings,
                 std::function<void()> resourceSettings,
                 std::function<void()> companionSettings,
                 std::function<void()> visualChanged, std::function<void()> audioSettings,
                 std::function<void()> diagnosticsCenter, std::function<void()> about,
                 std::function<void()> updates,
                 QWidget *parent = nullptr);
};
