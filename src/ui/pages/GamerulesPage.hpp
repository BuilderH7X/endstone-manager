#pragma once

#include "server/ServerManager.hpp"
#include "ui/themes/Theme.hpp"

#include <QList>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <functional>

class ActionButton;
class InlineNotice;
class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QTableWidget;

class GamerulesPage final : public QWidget {
    Q_OBJECT
public:
    enum class RuleState { Unknown, Offline, Unsupported, Pending, Confirmed, Applied, Failed };

    explicit GamerulesPage(ServerManager &manager, QWidget *parent = nullptr);
    void setAppearance(const Theme &theme, bool animated);

    std::function<void()> startServer;

    // Deterministic testing helpers
    int ruleCountForTesting() const;
    RuleState stateForRuleForTesting(const QString &id) const;
    QString valueForRuleForTesting(const QString &id) const;
    bool applyLiveReadingForTesting(const QString &serverId, quint64 session, const QString &ruleId, const QString &line);

private:
    void clear();
    void updateControls();
    void query(int row, const QString &expected = {});
    void receive();
    void apply();
    void filter();
    static QString stateLabel(RuleState state);

    ServerManager &manager_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;
    QPointer<ServerProcess> owner_;
    quint64 session_ = 0, sequence_ = 0;
    int pending_ = -1, next_ = -1;
    bool batch_ = false;
    QString expected_;
    QTimer timeout_;
    QStringList observed_;
    QList<RuleState> states_;
    int shownRow_ = -1;
    QString shownValue_;

    InlineNotice *offlineNotice_ = nullptr;
    QLabel *status_ = nullptr, *description_ = nullptr;
    QLineEdit *search_ = nullptr;
    QComboBox *categoryFilter_ = nullptr;
    QTableWidget *table_ = nullptr;
    QComboBox *boolean_ = nullptr;
    QSpinBox *number_ = nullptr;
    ActionButton *refresh_ = nullptr, *apply_ = nullptr;
};
