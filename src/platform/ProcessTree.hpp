#pragma once

#include <memory>

class QProcess;

class ProcessTree {
public:
    ProcessTree();
    ~ProcessTree();
    bool prepare(QProcess &process);
    void terminate();
    void release();

private:
    struct Native;
    std::unique_ptr<Native> native_;
};
