#pragma once

#include "content/ServerFiles.hpp"
#include "monitoring/MonitoringService.hpp"

#include <QFutureWatcher>
#include <QWidget>
#include <memory>

class QLabel;
class QLineEdit;
class QComboBox;
class QPlainTextEdit;
class QStandardItemModel;
class QSortFilterProxyModel;
class QTableView;
class QTreeWidget;
class ServerManager;

class FilesPage final : public QWidget {
public:
    FilesPage(ServerManager &manager, MonitoringService &monitor);
    bool busy() const { return bool(cancel_); }
    void refresh();

protected:
    void showEvent(QShowEvent *event) override;

private:
    QStringList selection() const;
    void navigate(const QString &path, bool addHistory = true);
    void operation(content::FileAction action, QStringList sources, const QString &destination = {});
    void preview();
    void edit(const QString &file);
    void menu(const QPoint &position);
    void storage();

    ServerManager &manager_;
    MonitoringService &monitor_;
    QLabel *status_, *previewImage_, *storage_;
    QLineEdit *path_, *search_;
    QPlainTextEdit *preview_;
    QTreeWidget *tree_;
    QTableView *table_;
    QStandardItemModel *model_;
    QSortFilterProxyModel *proxy_;
    QString folder_, serverId_;
    QStringList history_, clipboard_;
    int historyIndex_ = -1, viewRequest_ = 0, previewRequest_ = 0;
    bool cut_ = false;
    std::shared_ptr<std::atomic_bool> cancel_;
};
