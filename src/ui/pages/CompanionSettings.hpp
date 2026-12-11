#pragma once

#include <QString>

class QWidget;
class ServerProcess;

bool editCompanionSettings(QWidget *parent);
void manageCompanion(ServerProcess &server, QWidget *parent);
QString downloadOfficialCompanion(ServerProcess &server, QWidget *parent);
