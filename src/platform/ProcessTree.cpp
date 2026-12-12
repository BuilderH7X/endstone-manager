#include "platform/ProcessTree.hpp"
#include "platform/WindowsResources.hpp"

#include <QProcess>
#include <QCoreApplication>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_LINUX)
#include <cerrno>
#include <cstdlib>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <sys/wait.h>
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

void ProcessTree::startServer(QProcess &process, const QString &program, const QStringList &arguments)
{
#ifdef Q_OS_LINUX
    process.start(QCoreApplication::applicationFilePath(),
                  QStringList{"--supervise-linux", QString::number(QCoreApplication::applicationPid()), program} + arguments);
#else
    process.start(program, arguments);
#endif
}

#ifdef Q_OS_LINUX
int ProcessTree::superviseLinux(int argc, char **argv)
{
    if (argc < 4 || getpgrp() != getpid()) return 125;
    char *end = nullptr;
    const auto expectedParent = std::strtol(argv[2], &end, 10);
    if (!end || *end || expectedParent < 2) return 125;
    sigset_t watched, previous;
    sigemptyset(&watched);
    sigaddset(&watched, SIGTERM);
    sigaddset(&watched, SIGCHLD);
    if (sigprocmask(SIG_BLOCK, &watched, &previous) || prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != expectedParent)
        return 125;
    const auto child = fork();
    if (child < 0) return 125;
    if (child == 0) {
        sigprocmask(SIG_SETMASK, &previous, nullptr);
        execv(argv[3], argv + 3);
        _exit(127);
    }
    for (;;) {
        int event = 0;
        if (sigwait(&watched, &event) != 0 || event == SIGTERM) {
            // Qt's process group contains only this server and its launcher.
            kill(0, SIGKILL);
            return 125;
        }
        int status = 0;
        pid_t result;
        do { result = waitpid(child, &status, WNOHANG); } while (result == -1 && errno == EINTR);
        if (result == 0) continue;
        if (result == -1) return 125;
        if (WIFEXITED(status)) return WEXITSTATUS(status);
        if (WIFSIGNALED(status)) {
            sigprocmask(SIG_SETMASK, &previous, nullptr);
            raise(WTERMSIG(status));
            return 128 + WTERMSIG(status);
        }
    }
}
#endif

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
