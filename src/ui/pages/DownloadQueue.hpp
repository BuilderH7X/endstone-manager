#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>
#include <functional>

class QWidget;
class QObject;

void showDownloadQueue(QWidget *parent);
QString queuePluginDownload(QWidget *parent, const QUrl &url, const QByteArray &expected, const QString &target,
                            QObject *owner, std::function<void(const QString &)> finished);

