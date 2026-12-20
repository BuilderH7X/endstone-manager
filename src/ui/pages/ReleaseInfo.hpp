#pragma once

#include <functional>

#include <QString>

class QWidget;
void showAbout(QWidget *parent, std::function<void()> openUpdates);
bool newerRelease(const QString &current, const QString &candidate);
