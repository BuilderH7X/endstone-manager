#pragma once

#include "monitoring/ResourceSample.hpp"
#include <atomic>
#include <memory>

class JobResourceQuery {
public:
    ProcessCounters read() const;
    bool valid() const { return bool(handle_) || group_ > 0; }

private:
    friend class ProcessTree;
    std::shared_ptr<void> handle_;
    qint64 group_ = 0;
};

HostCounters readHostResources();
ProcessCounters readManagerResources();
DiskUsage scanServerStorage(const QString &directory, const QString &logDirectory,
                            const std::atomic_bool &cancel, std::atomic_uint &visited);
