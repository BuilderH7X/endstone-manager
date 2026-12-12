#pragma once

#include <QString>

class QWidget;
void showAbout(QWidget *parent);
void checkForAppUpdates(QWidget *parent, bool manual);
bool newerRelease(const QString &current, const QString &candidate);
