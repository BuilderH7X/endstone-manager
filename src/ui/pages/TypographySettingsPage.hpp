#pragma once

#include "ui/themes/Theme.hpp"
#include "ui/themes/TypographyManager.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QSpinBox;
class ToggleSwitch;
class InlineNotice;

class TypographySettingsPage final : public QWidget {
    Q_OBJECT
public:
    explicit TypographySettingsPage(const Theme &theme, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme);
    std::function<void(const QString &)> onStatusMessage;
    std::function<void()> onTypographyApplied;

private:
    void populateFontLists();
    void refreshImportedList();
    void loadFromManager();
    TypographyPreferences gatherDraft() const;
    void updatePreview();
    void applyDraft();
    void importFontDialog();
    void removeSelectedImportedFont();

    Theme theme_ = Theme::make(false);
    bool loading_ = false;

    QComboBox *appFamily_ = nullptr;
    QComboBox *consoleFamily_ = nullptr;
    QComboBox *bodyWeight_ = nullptr;
    QSpinBox *baseSize_ = nullptr;
    QDoubleSpinBox *headingScale_ = nullptr;
    QSpinBox *consoleSize_ = nullptr;
    QDoubleSpinBox *letterSpacing_ = nullptr;
    ToggleSwitch *boldMode_ = nullptr;

    InlineNotice *monoWarning_ = nullptr;
    QListWidget *importedList_ = nullptr;
    ActionButton *importBtn_ = nullptr;
    ActionButton *removeBtn_ = nullptr;
    ActionButton *applyBtn_ = nullptr;
    ActionButton *resetBtn_ = nullptr;

    // Live preview widgets
    QLabel *previewHeading_ = nullptr;
    QLabel *previewNav_ = nullptr;
    QLabel *previewCardTitle_ = nullptr;
    QLabel *previewMetric_ = nullptr;
    ActionButton *previewButton_ = nullptr;
    QLabel *previewDesc_ = nullptr;
    QLabel *previewMulti_ = nullptr;
    QLabel *previewConsole_ = nullptr;
};
