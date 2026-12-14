#pragma once

#include "monitoring/MonitoringService.hpp"
#include "ui/themes/Theme.hpp"
#include <QJsonObject>
#include <QTimer>
#include <QWidget>
#include <functional>

class ServerManager;
class QLabel;
class QComboBox;
class QLineEdit;
class QListWidget;
class PerformanceGraph;

class ServerPerformance final : public QWidget {
public:
    ServerPerformance(ServerManager &manager, MonitoringService &monitor);
    void setAppearance(const Theme &theme, bool animated);
    std::function<void()> openOptimization;
    void recordMaintenance(const QString &server, const QString &message);
protected:
    void showEvent(QShowEvent *event) override;
private:
    struct Capture {
        QString serverId, conditions;
        QJsonObject context, summary;
        std::deque<ResourceSample> gameplay;
    };
    void refresh();
    void refreshTimeline();
    void capture(bool baseline);
    void exportReport();
    ServerManager &manager_;
    MonitoringService &monitor_;
    PerformanceGraph *tps_, *mspt_;
    PerformanceGraph *beforeGraph_, *afterGraph_;
    QLabel *summary_, *comparison_;
    QComboBox *range_, *metric_;
    QLineEdit *workload_;
    QTimer renderTimer_;
    bool displayPaused_ = false;
    QListWidget *timeline_;
    QHash<QString, QStringList> liveEvents_;
    std::optional<Capture> baseline_, after_;
};
