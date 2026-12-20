#include <QtCore/QEvent>
#include <QtCore/QTimer>
#include <QtGui/QAction>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPushButton>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {
struct Counters {
    std::uint64_t timer, paint, updateRequest, updateTimer, updatePaint, started, updatesVisible, updaterCpuNs;
};

Counters *openCounters()
{
    const auto *path = std::getenv("ENDSTONE_IDLE_COUNTERS");
    if (!path) return nullptr;
    const int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0600);
    if (fd < 0) return nullptr;
    if (ftruncate(fd, sizeof(Counters)) != 0) {
        close(fd);
        return nullptr;
    }
    void *mapping = mmap(nullptr, sizeof(Counters), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    unsetenv("LD_PRELOAD");
    return mapping == MAP_FAILED ? nullptr : static_cast<Counters *>(mapping);
}

void add(std::uint64_t &value, std::uint64_t amount = 1) { __atomic_fetch_add(&value, amount, __ATOMIC_RELAXED); }

std::uint64_t threadCpuNs()
{
    timespec value{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &value);
    return value.tv_sec * 1000000000ULL + value.tv_nsec;
}

bool inUpdates(QObject *object)
{
    for (auto *parent = object; parent; parent = parent->parent()) {
        const auto *name = parent->metaObject()->className();
        if (strstr(name, "UpdatesPage") || strstr(name, "UpdateEngine") || strstr(name, "SelfUpdateController"))
            return true;
    }
    return false;
}
}

bool QApplication::notify(QObject *receiver, QEvent *event)
{
    using Notify = bool (*)(QApplication *, QObject *, QEvent *);
    static const auto original = reinterpret_cast<Notify>(dlsym(RTLD_NEXT, "_ZN12QApplication6notifyEP7QObjectP6QEvent"));
    if (!original) std::abort();
    static auto *c = openCounters();
    if (!c) return original(this, receiver, event);
    static bool setup = false;
    const auto type = event->type();
    const bool updater = (type == QEvent::Timer || type == QEvent::Paint) && inUpdates(receiver);
    if (type == QEvent::Timer) {
        add(c->timer);
        if (updater) add(c->updateTimer);
    } else if (type == QEvent::Paint) {
        add(c->paint);
        if (updater) add(c->updatePaint);
    } else if (type == QEvent::UpdateRequest) {
        add(c->updateRequest);
    } else if (type == QEvent::Show && !setup && qobject_cast<QMainWindow *>(receiver)) {
        setup = true;
        QTimer::singleShot(1500, receiver, [receiver] {
            if (!getenv("ENDSTONE_IDLE_START")) return;
            auto *button = receiver->findChild<QPushButton *>(QStringLiteral("startServer"));
            if (button && button->isEnabled()) {
                button->click();
                add(c->started);
            }
        });
        QTimer::singleShot(2500, receiver, [receiver] {
            if (auto *button = receiver->findChild<QPushButton *>(QStringLiteral("sidebarSettingsButton"))) {
                button->click();
                if (auto *action = receiver->findChild<QAction *>(QStringLiteral("openUpdatesSettingsAction"))) {
                    if (auto *menu = receiver->findChild<QMenu *>(QStringLiteral("appSettingsMenu"))) menu->hide();
                    action->trigger();
                }
            }
        });
    } else if (type == QEvent::Show) {
        if (receiver->objectName() == QStringLiteral("updatesPage")) add(c->updatesVisible);
        if (getenv("ENDSTONE_IDLE_START") && receiver->objectName() == QStringLiteral("confirmation")) {
            auto *dialog = qobject_cast<QDialog *>(receiver);
            if (dialog && dialog->windowTitle() == QStringLiteral("Download Bedrock Dedicated Server"))
                QTimer::singleShot(0, dialog, [dialog] {
                    if (auto *confirm = dialog->findChild<QPushButton *>(QStringLiteral("confirmForceStop")))
                        confirm->click();
                });
        }
    }
    static thread_local bool measuring = false;
    if (!updater || measuring) return original(this, receiver, event);
    measuring = true;
    const auto before = threadCpuNs();
    const bool handled = original(this, receiver, event);
    add(c->updaterCpuNs, threadCpuNs() - before);
    measuring = false;
    return handled;
}
