#include "platform/ProcessTree.hpp"
#include "platform/WindowsResources.hpp"

#include <QProcess>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_LINUX)
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

struct ProcessTree::Native {
#ifdef Q_OS_WIN
    HANDLE job = nullptr;
    PPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    STARTUPINFOEXW startup{};

    ~Native()
    {
        if (list) {
            DeleteProcThreadAttributeList(list);
            HeapFree(GetProcessHeap(), 0, list);
        }
        if (job)
            CloseHandle(job);
    }
#elif defined(Q_OS_LINUX)
    qint64 group = 0;
#endif
};

ProcessTree::ProcessTree() = default;
ProcessTree::~ProcessTree()
{
    release();
}

bool ProcessTree::prepare(QProcess &process)
{
#ifdef Q_OS_WIN
    auto next = std::make_unique<Native>();
    next->job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!next->job || !SetInformationJobObject(next->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return false;
    SIZE_T length = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &length);
    auto *memory = static_cast<PPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, length));
    if (!memory)
        return false;
    if (!InitializeProcThreadAttributeList(memory, 1, 0, &length)) {
        HeapFree(GetProcessHeap(), 0, memory);
        return false;
    }
    next->list = memory;
    if (!UpdateProcThreadAttribute(memory, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &next->job,
                                   sizeof(next->job), nullptr, nullptr))
        return false;
    native_ = std::move(next);
    process.setCreateProcessArgumentsModifier([this](QProcess::CreateProcessArguments *args) {
        native_->startup.StartupInfo = *args->startupInfo;
        native_->startup.StartupInfo.cb = sizeof(STARTUPINFOEXW);
        native_->startup.lpAttributeList = native_->list;
        args->startupInfo = &native_->startup.StartupInfo;
        args->flags |= EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW;
    });
#elif defined(Q_OS_LINUX)
    native_ = std::make_unique<Native>();
    process.setChildProcessModifier([] {
        if (::setsid() == -1) ::_exit(126);
    });
#else
    Q_UNUSED(process);
#endif
    return true;
}

void ProcessTree::started(qint64 pid)
{
#ifdef Q_OS_LINUX
    if (native_ && pid > 1) native_->group = pid;
#else
    Q_UNUSED(pid);
#endif
}

void ProcessTree::terminate()
{
#ifdef Q_OS_WIN
    if (native_)
        TerminateJobObject(native_->job, 1);
#elif defined(Q_OS_LINUX)
    if (native_ && native_->group > 1) ::kill(-static_cast<pid_t>(native_->group), SIGKILL);
#endif
}

void ProcessTree::release()
{
    // A sampling ticket can briefly own a query handle. Preserve immediate child cleanup.
    terminate();
    native_.reset();
}

JobResourceQuery ProcessTree::resourceQuery() const
{
    JobResourceQuery query;
#ifdef Q_OS_WIN
    HANDLE copy = nullptr;
    if (native_ && DuplicateHandle(GetCurrentProcess(), native_->job, GetCurrentProcess(), &copy,
                                   JOB_OBJECT_QUERY, FALSE, 0))
        query.handle_ = std::shared_ptr<void>(copy, [](void *handle) { CloseHandle(handle); });
#elif defined(Q_OS_LINUX)
    if (native_) query.group_ = native_->group;
#endif
    return query;
}
