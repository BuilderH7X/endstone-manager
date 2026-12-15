#pragma once

#include "content/ConfigSchema.hpp"
#include "ui/themes/Theme.hpp"

#include <QMap>
#include <QSet>
#include <QTimer>
#include <QWidget>
#include <functional>

class ActionButton;
class ConfigurationPage;
class ContentCard;
class ExpandableSection;
class GamerulesPage;
class InlineNotice;
class PageHeader;
class QCheckBox;
class QComboBox;
class QFileSystemWatcher;
class QFrame;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class SectionTabs;
class ServerManager;
class StatusBadge;

class ConfigurationWorkspace final : public QWidget {
public:
    explicit ConfigurationWorkspace(ServerManager &manager, QWidget *parent = nullptr);

    void openSection(const QString &section);
    void openPluginFile(const QString &relativePath = {});
    QString currentSection() const;
    void setAppearance(const Theme &theme, bool animated);

    bool hasUnsavedChanges() const;
    bool confirmBeforeClose(QWidget *parent = nullptr);

    std::function<void()> openAdvancedFiles;
    std::function<void()> openWorlds;
    std::function<void()> openPlayers;
    std::function<void()> openOptimization;
    std::function<void(const QString &)> notify;

    // Deterministic automated testing hooks
    void searchForTesting(const QString &query);
    int searchResultCountForTesting() const { return lastSearchMatches_.size(); }
    bool setPropertyForTesting(const QString &key, const QString &value);
    bool setRawTextForTesting(const QByteArray &bytes);
    int draftDirtyCountForTesting() const;
    QString draftPropertyForTesting(const QString &key) const;
    QString conflictSummaryForTesting() const;
    QString reviewAndCommitForTesting(bool autoAccept = true);
    void simulateExternalChangeForTesting(const QByteArray &diskBytes);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct ControlBinding {
        content::PropertySpec spec;
        QWidget *widget = nullptr;
        QWidget *rowContainer = nullptr;
        QLabel *errorLabel = nullptr;
        std::function<void(const QString &)> applyToUi;
        std::function<void(bool)> setEnabled;
    };

    void switchTab(const QString &id);
    void ensureSection(const QString &id);
    void onServerChanged();
    void loadOrSelectDraftForActive();
    content::ConfigDraft *activeDraft();
    const content::ConfigDraft *activeDraft() const;

    QWidget *buildSchemaSection(const QString &sectionId,
                                const QString &title,
                                const QString &subtitle,
                                content::PropertyCategory category,
                                bool includePresets = false,
                                bool includeNetworkChecks = false);
    QWidget *buildControlRow(const content::PropertySpec &spec, QWidget *parentSection);
    QWidget *buildAdvancedSection();

    void syncControlsFromDraft();
    void syncRawEditorFromDraft();
    void updateDirtyBanner();
    void updateNetworkConflictNotice(bool probeSockets = false);
    void updateSearchResults();
    void navigateToSetting(const QString &key);
    void updateWatcher();
    void checkExternalModification();

    void openReviewAndSaveDialog(bool restartAfterSave = false);
    QString executeSaveCommit(const ServerDefinition &server,
                              const content::ConfigFile &original,
                              const QByteArray &updated,
                              const QStringList &changedKeys,
                              bool restartAfterSave);
    void openPresetPreview(const content::ConfigPreset &preset);
    void openHistoryDialog();
    void showImportExportMenu();
    void exportSelectedDialog();
    void importPropertiesFromFile();
    void copyFromOtherServer();
    void resolveDuplicatesDialog();
    void applyResetCategory(content::PropertyCategory category);

    ServerManager &manager_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    bool updatingUi_ = false;
    QString activeServerId_;
    QStringList knownWorlds_;

    QMap<QString, content::ConfigDraft> drafts_;
    QMap<QString, ServerProperties> pendingRestartChanges_;
    QSet<QString> externalChangedServers_;
    QList<content::PropertySpec> schema_;
    QList<content::PropertySpec> lastSearchMatches_;
    QMap<QString, ControlBinding> bindings_;

    PageHeader *header_ = nullptr;
    ActionButton *openFolderButton_ = nullptr;
    ActionButton *advancedFilesButton_ = nullptr;
    ActionButton *importExportButton_ = nullptr;
    ActionButton *historyButton_ = nullptr;

    QLineEdit *searchInput_ = nullptr;
    QWidget *searchResultsBar_ = nullptr;
    QHBoxLayout *searchResultsLayout_ = nullptr;
    QTimer searchTimer_;

    QFrame *dirtyBar_ = nullptr;
    StatusBadge *dirtyBadge_ = nullptr;
    QLabel *dirtyText_ = nullptr;
    ActionButton *reviewSaveBtn_ = nullptr;
    ActionButton *saveRestartBtn_ = nullptr;
    ActionButton *discardBtn_ = nullptr;

    InlineNotice *restartNotice_ = nullptr;
    InlineNotice *externalNotice_ = nullptr;

    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    QScrollArea *generalScroll_ = nullptr;
    QScrollArea *gameplayScroll_ = nullptr;
    QScrollArea *networkScroll_ = nullptr;
    QScrollArea *performanceScroll_ = nullptr;
    GamerulesPage *gamerules_ = nullptr;
    QWidget *advancedHost_ = nullptr;

    // Network specific live indicators
    QCheckBox *externalHostingCheck_ = nullptr;
    InlineNotice *networkConflictNotice_ = nullptr;
    QLabel *networkRuntimeInfo_ = nullptr;

    // Performance presets
    QList<ActionButton *> presetButtons_;
    QLabel *optimizerAdvisorLabel_ = nullptr;

    // Advanced raw inline editor & legacy plugin dialog host
    ConfigurationPage *pluginHelper_ = nullptr;
    QPlainTextEdit *rawEditor_ = nullptr;
    std::function<void(const Theme &)> updateRawGutterTheme_;
    QLineEdit *rawFindInput_ = nullptr;
    QLabel *rawCursorLabel_ = nullptr;
    QLabel *rawValidationLabel_ = nullptr;
    InlineNotice *duplicateNotice_ = nullptr;
    QList<ContentCard *> sectionCards_;
    QList<ExpandableSection *> sectionExpanders_;
    QList<ActionButton *> sectionButtons_;

    QFileSystemWatcher *watcher_ = nullptr;
    QTimer watcherDebounce_;
    bool savingInProgress_ = false;
};
