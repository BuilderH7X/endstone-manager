#pragma once

#include "server/ServerManager.hpp"
#include "services/NetworkDoctor.hpp"
#include "services/ServerInstaller.hpp"
#include "ui/themes/Theme.hpp"

#include <QDialog>

class ActionButton;
class ContentCard;
class ExpandableSection;
class InlineNotice;
class PageTransition;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QStackedWidget;
class SectionTabs;

class ServerWizard final : public QDialog {
public:
    enum class Mode { Create, Import, Edit, Duplicate, Update };
    ServerWizard(ServerManager &manager, Mode mode, ServerDefinition definition,
                 const Theme &theme, bool animated, QWidget *parent);
    void reject() override;

    // Deterministic test helper for preset & Quick Join inspection
    void applyPresetForTesting(const QString &presetId);
    ServerProperties collectedPropertiesForTesting() const { return properties(); }

private:
    void advance();
    void changeStep(int index);
    void inspectDirectory();
    void updateStorageNote();
    void install();
    void save(ServerDefinition definition);
    void releaseNote();
    void applyPreset(const QString &presetId);
    void updateNetworkReview();
    void openNetworkDoctor();
    void previewLeviLamina();
    void installLeviLamina();
    ServerProperties properties() const;

    ServerManager &manager_;
    Mode mode_;
    ServerDefinition definition_;
    Theme theme_;
    bool animated_;
    bool completing_ = false;
    bool quick_ = false;
    bool optionalInstallRunning_ = false;
    bool leviPrepared_ = false;
    QString savedId_, suggestedExecutable_;
    QStringList installationOutput_;
    ServerInstaller installer_;

    QStackedWidget *steps_ = nullptr;
    PageTransition *transition_ = nullptr;
    QLabel *stepLabel_ = nullptr, *message_ = nullptr, *detected_ = nullptr, *diskSpaceLabel_ = nullptr;
    QLabel *releaseNote_ = nullptr, *complete_ = nullptr, *reviewSummary_ = nullptr, *quickJoinLabel_ = nullptr;
    InlineNotice *networkNotice_ = nullptr;

    QLineEdit *name_ = nullptr, *description_ = nullptr, *icon_ = nullptr, *directory_ = nullptr;
    QLineEdit *python_ = nullptr, *executable_ = nullptr;
    QPlainTextEdit *arguments_ = nullptr, *environment_ = nullptr, *log_ = nullptr;
    QComboBox *method_ = nullptr, *release_ = nullptr, *setupLoader_ = nullptr, *hostingModeCombo_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QCheckBox *quickCompanion_ = nullptr, *quickOptimizer_ = nullptr;
    QCheckBox *optLeviOptimize_ = nullptr, *optLeviAntiCheat_ = nullptr;
    ActionButton *back_ = nullptr, *next_ = nullptr, *cancel_ = nullptr, *start_ = nullptr;
    ActionButton *folder_ = nullptr, *quickInstall_ = nullptr, *applyLeviPlan_ = nullptr;
    ActionButton *doctorBtn_ = nullptr, *readyDoctorBtn_ = nullptr, *copyLocalBtn_ = nullptr, *copyLanBtn_ = nullptr;

    SectionTabs *configSubTabs_ = nullptr;
    QStackedWidget *configSubStack_ = nullptr;
    ContentCard *endstoneCard_ = nullptr, *leviCard_ = nullptr, *customCard_ = nullptr;
    ExpandableSection *identityAdvanced_ = nullptr;

    QMap<QString, QWidget *> properties_;
    QMap<QString, QWidget *> settings_;
};
