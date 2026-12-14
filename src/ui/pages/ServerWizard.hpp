#pragma once

#include "server/ServerManager.hpp"
#include "services/ServerInstaller.hpp"
#include "ui/themes/Theme.hpp"

#include <QDialog>

class QComboBox;
class QCheckBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QStackedWidget;
class ActionButton;
class PageTransition;

class ServerWizard final : public QDialog {
public:
    enum class Mode { Create, Import, Edit, Duplicate, Update };
    ServerWizard(ServerManager &manager, Mode mode, ServerDefinition definition,
                 const Theme &theme, bool animated, QWidget *parent);
    void reject() override;

private:
    void advance();
    void changeStep(int index);
    void inspectDirectory();
    void install();
    void save(ServerDefinition definition);
    void releaseNote();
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
    QStackedWidget *steps_;
    PageTransition *transition_;
    QLabel *stepLabel_, *message_, *detected_, *releaseNote_, *complete_;
    QLineEdit *name_, *description_, *icon_, *directory_, *python_, *executable_;
    QPlainTextEdit *arguments_, *environment_, *log_;
    QComboBox *method_, *release_, *setupLoader_ = nullptr;
    QProgressBar *progress_;
    QCheckBox *quickCompanion_ = nullptr, *quickOptimizer_ = nullptr;
    ActionButton *back_, *next_, *cancel_, *start_, *folder_, *quickInstall_, *applyLeviPlan_;
    QMap<QString, QWidget *> properties_;
    QMap<QString, QWidget *> settings_;
};
