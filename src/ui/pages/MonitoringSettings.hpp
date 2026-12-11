#pragma once

#include <QString>

class MonitoringService;
class ServerManager;
class QWidget;

bool editMonitoringSettings(MonitoringService &monitor, ServerManager &manager, const QString &serverId,
                            QWidget *parent);
