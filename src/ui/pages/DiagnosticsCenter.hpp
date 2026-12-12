#pragma once

#include <QString>
#include <functional>

class QWidget;
void showDiagnosticsCenter(QWidget *parent, std::function<QString()> overview = {});
