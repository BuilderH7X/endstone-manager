#pragma once

#include "content/providers/CurseForgeProvider.hpp"
#include "content/providers/McpedlProvider.hpp"
#include "content/providers/ProviderShared.hpp"
#include "ui/themes/Theme.hpp"

#include <QTimer>
#include <QWidget>

#include <atomic>
#include <functional>
#include <memory>

class ActionButton;
class EmptyState;
class InlineNotice;
class QComboBox;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class ServerManager;
class SkeletonCard;
class StatusBadge;

namespace content {
class ContentInventoryService;
}

class AddonPortalPage final : public QWidget {
public:
    enum class PortalKind { Mcpedl, CurseForge };

    AddonPortalPage(PortalKind kind,
                    ServerManager &manager,
                    content::ContentInventoryService *inventory,
                    QWidget *parent = nullptr);
    ~AddonPortalPage() override;

    PortalKind kind() const { return kind_; }
    void setAppearance(const Theme &theme, bool animated);
    void refreshTargetServer();
    void reloadLive(bool forceRefresh = false);
    void openApiKeySettings();
    bool busy() const { return loading_ || loadingMore_ || installing_; }

    // For automated tests
    std::shared_ptr<content::provider::IContentProvider> providerObject() const;
    void setTransportForTesting(net::AsyncHttpTransport transport);
    int displayedCardCount() const { return items_.size(); }
    bool isSetupPanelVisible() const;
    void openFilesModalForFirstItem();
    void loadNextPageForTesting();
    void triggerQuickTagForTesting(const QString &query);

    std::function<void(const QString &)> notify;
    std::function<void(const QString &title)> installSucceeded;

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QColor accentColor() const;
    QString accentName() const;
    void buildUi();
    void buildSetupPanel(QWidget *parent);
    void updateSetupVisibility();
    void updateHeaderContext();
    void updateCategoryStyles();
    void updateSortStyles();
    void updateQuickTagStyles();
    void loadPage(int page, bool append, bool forceRefresh);
    void renderItems();
    void renderSkeletons(bool show);
    void updateFooterState();
    int computeColumnCount() const;
    void showErrorNotice(const content::provider::ProviderError &err);
    void hideErrorNotice();
    void openFilesDialog(const content::provider::PortalItem &item);
    void startInstallFlow(const content::provider::PortalItem &item,
                          const content::provider::PortalFile &file,
                          std::function<void(bool)> onFinished = {});
    void finishInstall(const content::provider::PortalItem &item,
                       const content::provider::PortalFile &file,
                       const QString &localPath,
                       const QByteArray &sha256Hex,
                       bool hashVerified,
                       const QString &activateWorld,
                       const ServerDefinition &server,
                       std::function<void(bool)> onFinished);
    void setDownloadBanner(bool visible, const QString &text = {}, int percent = -1);
    void cancelActiveInstall();
    void saveAndConnectApiKey();
    void testApiKeyConnection();

    PortalKind kind_;
    ServerManager &manager_;
    content::ContentInventoryService *inventory_ = nullptr;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    std::shared_ptr<content::provider::McpedlProvider> mcpedl_;
    std::shared_ptr<content::provider::CurseForgeProvider> curseforge_;

    QString activeQuery_;
    QString category_ = QStringLiteral("all");
    QString sortKey_;
    int currentPage_ = 1;
    int totalCount_ = 0;
    bool hasMore_ = false;
    bool loading_ = false;
    bool loadingMore_ = false;
    bool installing_ = false;
    bool firstShown_ = false;
    bool forceShowSetup_ = false;
    int lastCols_ = 0;
    QList<content::provider::PortalItem> items_;
    QSet<QString> installedKeys_;
    std::shared_ptr<std::atomic_bool> installCancel_;

    QTimer searchDebounce_;
    QTimer resizeDebounce_;

    // Header widgets
    QFrame *headerCard_ = nullptr;
    QLabel *headerIcon_ = nullptr;
    QLabel *headerTitle_ = nullptr;
    QLabel *headerSubtitle_ = nullptr;
    StatusBadge *extBadge_ = nullptr;
    StatusBadge *liveBadge_ = nullptr;
    QFrame *serverPill_ = nullptr;
    QLabel *serverPillValue_ = nullptr;
    ActionButton *syncBtn_ = nullptr;
    ActionButton *refreshBtn_ = nullptr;
    ActionButton *apiKeyBtn_ = nullptr;

    // CurseForge BYO setup panel
    QFrame *setupPanel_ = nullptr;
    QLineEdit *apiKeyInput_ = nullptr;
    QPushButton *apiKeyToggle_ = nullptr;
    ActionButton *testKeyBtn_ = nullptr;
    ActionButton *saveKeyBtn_ = nullptr;
    ActionButton *getKeyBtn_ = nullptr;
    ActionButton *clearKeyBtn_ = nullptr;
    QLabel *setupStatusLabel_ = nullptr;

    // Download progress bar
    QFrame *downloadBanner_ = nullptr;
    QLabel *downloadLabel_ = nullptr;
    QProgressBar *downloadProgress_ = nullptr;
    ActionButton *cancelDownloadBtn_ = nullptr;

    // Control bar
    QFrame *controlBar_ = nullptr;
    QLineEdit *searchInput_ = nullptr;
    QPushButton *clearSearchBtn_ = nullptr;
    ActionButton *searchBtn_ = nullptr;
    QComboBox *mcpedlSortCombo_ = nullptr;
    QList<QPair<QString, QPushButton *>> cfSortButtons_;
    QWidget *quickTagsRow_ = nullptr;
    QList<QPair<QString, QPushButton *>> quickTagButtons_;
    QList<QPair<QString, QPushButton *>> categoryButtons_;
    QLabel *resultCountLabel_ = nullptr;

    // Content area
    InlineNotice *errorNotice_ = nullptr;
    QScrollArea *scrollArea_ = nullptr;
    QWidget *gridHost_ = nullptr;
    QGridLayout *gridLayout_ = nullptr;
    QWidget *skeletonHost_ = nullptr;
    QGridLayout *skeletonGrid_ = nullptr;
    QList<SkeletonCard *> skeletons_;
    EmptyState *emptyState_ = nullptr;
    QWidget *footerBar_ = nullptr;
    ActionButton *loadMoreBtn_ = nullptr;
    QLabel *allLoadedLabel_ = nullptr;
};
