#pragma once

#include "server/ServerManager.hpp"

#include <QPointer>
#include <QTimer>
#include <QWidget>

class ActionButton;
class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QTableWidget;

class GamerulesPage final : public QWidget {
    Q_OBJECT
public:
    explicit GamerulesPage(ServerManager &manager);

private:
    void clear();
    void updateControls();
    void query(int row, const QString &expected = {});
    void receive();
    void apply();
    void filter();

    ServerManager &manager_;
    QPointer<ServerProcess> owner_;
    quint64 session_ = 0, sequence_ = 0;
    int pending_ = -1, next_ = -1;
    bool batch_ = false;
    QString expected_;
    QTimer timeout_;
    QStringList observed_;
    int shownRow_ = -1;
    QString shownValue_;
    QLabel *status_, *description_;
    QLineEdit *search_;
    QTableWidget *table_;
    QComboBox *boolean_;
    QSpinBox *number_;
    ActionButton *refresh_, *apply_;
};
