#pragma once

#include <functional>

class ServerProcess;
class QWidget;

void showUpdateCenter(QWidget *parent, ServerProcess *server, std::function<void()> openServers,
                      std::function<void()> openPackages, std::function<void()> openExtensions,
                      std::function<void()> openUpdates);

