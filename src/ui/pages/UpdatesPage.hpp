#pragma once

#include "services/RuntimeUpdater.hpp"
#include "services/SelfUpdater.hpp"
#include "services/UpdateEngine.hpp"
#include "services/UpdateRegistry.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class ContentCard;
class InlineNotice;
class PageHeader;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTextBrowser;
class QVBoxLayout;
class SectionTabs;
class ServerManager;
class StatusBadge;

class UpdatesPage final : public QWidget {
    Q_OBJECT
public:
    explicit UpdatesPage(
        ServerManager &servers,
        const Theme &theme = Theme::make(false),
        bool animated = true,
        QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void openSection(const QString &sectionId);
    void checkAllUpdates(bool forceRefresh = true);

    updates::UpdateEngine &engine() { return engine_; }
    const updates::UpdateEngine &engine() const { return engine_; }
    updates::SelfUpdateController &selfUpdater() { return selfUpdater_; }

    int componentCardCount() const { return cardCount_; }
    int releaseHistoryCount() const;
    int operationHistoryCount() const;
    QString currentSectionId() const;

    std::function<void(const QString &message)> onStatusMessage;
    std::function<bool()> onApproveApplicationExit;
    std::function<void()> onOpenDownloads;
    std::function<void()> onOpenServers;
    std::function<void()> onOpenContent;

private:
    void rebuildOverviewCards();
    void rebuildReleaseHistory();
    void rebuildOperationLog();
    void loadPreferencesUi();

    void openReleaseNotesModal(const QString &title, const QString &markdown, const QUrl &releaseUrl);
    void openManagerSelfUpdateDialog(const UpdateEntry &entry);
    void openRuntimeUpdateReviewDialog(const QString &serverId);
    void openRuntimeRollbackDialog(const QString &serverId);
    void openWhatsNewForRelease(const updates::ManagerReleaseInfo &release);

    ServerManager &servers_;
    Theme theme_;
    bool animated_ = true;
    updates::UpdateEngine engine_;
    updates::SelfUpdateController selfUpdater_;

    PageHeader *header_ = nullptr;
    ActionButton *checkAllBtn_ = nullptr;
    ActionButton *downloadsBtn_ = nullptr;
    ActionButton *whatsNewBtn_ = nullptr;
    ActionButton *clearLogBtn_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    // Overview section
    QComboBox *serverCombo_ = nullptr;
    QCheckBox *allServersCheck_ = nullptr;
    QComboBox *categoryCombo_ = nullptr;
    QProgressBar *progressBar_ = nullptr;
    QLabel *progressLabel_ = nullptr;
    QLabel *lastCheckedLabel_ = nullptr;
    InlineNotice *compatBanner_ = nullptr;
    QVBoxLayout *cardsLayout_ = nullptr;
    QWidget *cardsHost_ = nullptr;
    int cardCount_ = 0;

    // Release History section
    QComboBox *releaseKindCombo_ = nullptr;
    QLabel *deltaSummaryLabel_ = nullptr;
    QListWidget *releaseList_ = nullptr;
    QTextBrowser *releaseNotesBrowser_ = nullptr;
    QList<updates::ManagerReleaseInfo> displayedReleases_;

    // Operation Log section
    QVBoxLayout *opLogLayout_ = nullptr;
    QWidget *opLogHost_ = nullptr;

    // Preferences section
    QCheckBox *prefAutoCheck_ = nullptr;
    QSpinBox *prefIntervalSpin_ = nullptr;
    QComboBox *prefChannelCombo_ = nullptr;
    QCheckBox *prefNotify_ = nullptr;
    QCheckBox *prefAutoDownload_ = nullptr;
    QCheckBox *prefWhatsNew_ = nullptr;
    QSpinBox *prefCacheLimitSpin_ = nullptr;
    bool loadingPrefs_ = false;
};
