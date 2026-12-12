#pragma once
#include <QtTypes>
#include <QStringList>

#include <memory>

class QProcess;
class JobResourceQuery;
class QString;

class ProcessTree {
public:
    ProcessTree();
    ~ProcessTree();
    bool prepare(QProcess &process);
    void startServer(QProcess &process, const QString &program, const QStringList &arguments);
#ifdef Q_OS_LINUX
    static int superviseLinux(int argc, char **argv);
#endif
    void started(qint64 pid);
    void terminate();
    void release();
    JobResourceQuery resourceQuery() const;

private:
    struct Native;
    std::unique_ptr<Native> native_;
};
