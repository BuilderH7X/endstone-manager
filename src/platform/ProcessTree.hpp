#pragma once
#include <QtTypes>

#include <memory>

class QProcess;
class JobResourceQuery;

class ProcessTree {
public:
    ProcessTree();
    ~ProcessTree();
    bool prepare(QProcess &process);
    void started(qint64 pid);
    void terminate();
    void release();
    JobResourceQuery resourceQuery() const;

private:
    struct Native;
    std::unique_ptr<Native> native_;
};
