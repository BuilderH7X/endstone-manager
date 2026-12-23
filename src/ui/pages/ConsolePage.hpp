#pragma once

#include "server/ServerManager.hpp"
#include "ui/pages/ConsoleView.hpp"

#include <QFutureWatcher>
#include <QPointer>
#include <QWidget>
#include <atomic>

class ActionButton;
class QCheckBox;
class QComboBox;
class QCompleter;
class QLabel;
class QLineEdit;
class QListView;
class QStringListModel;
class StatusDot;
class QToolButton;
class StatusBadge;

class ConsolePage final : public QWidget {
public:
    explicit ConsolePage(ServerManager &manager, QWidget *parent = nullptr);
    ~ConsolePage() override;
    void setAppearance(const Theme &theme, bool animated);
    void reloadPreferences();

    std::function<void(const QString &)> notify;
    std::function<void(ServerProcess *)> forceStop;
    std::function<void()> openSettings;
    std::function<void()> fullScreen;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct ViewState {
        LogQuery query;
        quint64 seen = 0, anchor = 0, cleared = 0;
        bool paused = false, follow = true;
        QString draft;
    };
    struct SearchResult {
        std::deque<LogPtr> entries;
        quint64 last = 0, revision = 0;
    };
    void refreshServers();
    void switchServer();
    void updateStatus();
    void updateBatch();
    void updateStats();
    void scheduleSearch();
    void findMatches();
    void finishSearch();
    void jumpToLatest();
    void moveMatch(int direction);
    void clearVisible();
    void copySelection();
    void showEntry(int row);
    void startExport();
    void submit(const QString &text, bool confirm = false);
    void updateSuggestions(const QString &text, bool show);
    void recall(int direction);
    void searchHistory();
    void shortcuts();
    void refreshShortcuts();
    void report(const QString &text);
    QStringList &history();
    QString key() const;
    ViewState &viewState();
    void adjustFont(int delta);

    ServerManager &manager_;
    QPointer<ServerProcess> server_;
    Theme theme_ = Theme::make(false);
    ConsolePreferences preferences_ = ConsolePreferences::load();
    bool animated_ = true, restoring_ = false, autoMoving_ = false;
    QHash<QString, ViewState> sessions_;
    QHash<QString, QStringList> histories_;
    QString historyDraft_;
    int historyIndex_ = -1, matchRow_ = -1;
    quint64 revision_ = 0, last_ = 0;
    QTimer debounce_, statusTimer_, catchUp_;
    QFutureWatcher<SearchResult> watcher_;
    QFutureWatcher<QString> exportWatcher_;
    std::shared_ptr<std::atomic_bool> cancelSearch_, cancelExport_;
    ConsoleModel *model_;
    ConsoleDelegate *delegate_;
    QListView *output_;
    QLineEdit *command_, *search_, *plugin_;
    QComboBox *serverChoice_, *severity_, *category_, *source_, *timeRange_;
    QCompleter *completion_;
    QStringListModel *suggestions_;
    QCheckBox *case_, *whole_, *regex_, *follow_;
    QLabel *status_, *stats_, *searchStatus_;
    StatusDot *dot_;
    StatusBadge *stateBadge_ = nullptr;
    QWidget *searchBar_, *shortcutBar_;
    ActionButton *start_, *stop_, *restart_, *force_, *pause_, *latest_, *exportButton_, *resetFilters_ = nullptr;
    QToolButton *send_;
    QList<ActionButton *> buttons_;
};
