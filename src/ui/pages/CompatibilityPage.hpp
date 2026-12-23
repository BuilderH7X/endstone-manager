#pragma once

#include "content/CompatibilityEngine.hpp"
#include "ui/themes/Theme.hpp"

#include <QWidget>
#include <functional>

class ActionButton;
class EmptyState;
class InlineNotice;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QScrollArea;
class QSplitter;
class ServerManager;
class StatusBadge;
class QVBoxLayout;

class CompatibilityPage final : public QWidget {
public:
    explicit CompatibilityPage(ServerManager &manager,
                               content::compat::CompatibilityService &service,
                               QWidget *parent = nullptr);

    void setAppearance(const Theme &theme, bool animated);
    void refreshContext();
    void startScan(bool force = true);
    void cancelScan();

    std::function<void(const QString &)> notify;

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void buildUi();
    void applyReport(const content::compat::CompatibilityReport &report);
    void rebuildItemList();
    void renderSelectedItem(const QString &itemId);
    void exportReport(bool markdown);
    void updateResponsiveLayout();
    void updateSummaryPills(const content::compat::CompatibilityReport *report);
    void clearDetails();

    ServerManager &manager_;
    content::compat::CompatibilityService &service_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QString currentServerId_;
    QString selectedItemId_;
    content::compat::CompatibilityReport currentReport_;
    bool hasReport_ = false;

    InlineNotice *disclaimerNotice_ = nullptr;
    QLabel *kpiItemsVal_ = nullptr;
    QLabel *kpiCompatVal_ = nullptr;
    QLabel *kpiWarnVal_ = nullptr;
    QLabel *kpiIncompatVal_ = nullptr;
    QLabel *kpiIssuesVal_ = nullptr;
    QLabel *scanMetaLabel_ = nullptr;
    QList<QWidget *> kpiCards_;

    ActionButton *scanBtn_ = nullptr;
    ActionButton *cancelBtn_ = nullptr;
    ActionButton *exportJsonBtn_ = nullptr;
    ActionButton *exportMdBtn_ = nullptr;
    QProgressBar *progressBar_ = nullptr;

    QLineEdit *searchEdit_ = nullptr;
    QComboBox *kindFilter_ = nullptr;
    QComboBox *statusFilter_ = nullptr;
    QComboBox *severityFilter_ = nullptr;

    EmptyState *emptyState_ = nullptr;
    QWidget *resultsHost_ = nullptr;
    QSplitter *splitter_ = nullptr;
    QListWidget *itemList_ = nullptr;
    QScrollArea *detailScroll_ = nullptr;
    QWidget *detailHost_ = nullptr;
    QVBoxLayout *detailLayout_ = nullptr;
};
