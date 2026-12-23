#include "ui/components/SoundManager.hpp"
#include "services/Diagnostics.hpp"
#include "ui/animations/DialogTransition.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFormLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QScrollArea>
#include <QSlider>
#include <QTimeEdit>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <array>
#include <vector>

#ifdef ENDSTONE_HAS_MULTIMEDIA
#include <QAudioDevice>
#include <QFutureWatcher>
#include <QMediaDevices>
#include <QSoundEffect>
#include <QtConcurrentRun>
#endif

namespace {
struct Category { const char *id; const char *label; const char *preview; int volume; };
constexpr std::array categories{
    Category{"ui", "Interface", "ui/click", 45},
    Category{"server", "Server lifecycle", "server/online", 90},
    Category{"players", "Players", "players/join", 0},
    Category{"content", "Plugins, add-ons and configuration", "content/install", 60},
    Category{"files", "Files and worlds", "files/world_transfer", 50},
    Category{"backups", "Backups and tasks", "backups/completed", 75},
    Category{"notifications", "Notifications", "notifications/notice", 60},
    Category{"alerts", "Warnings and errors", "notifications/warning", 85},
};
constexpr auto mediaCode = "AUDIO-001";
}

struct SoundManager::Impl {
    explicit Impl(QWidget *widget) : window(widget) { clock.start(); }
    QWidget *window;
    QElapsedTimer clock;
    QHash<QString, int> volume;
    int master = 55;
    bool enabled = true, muted = false, background = false, quiet = false;
    QString pack;
    bool quietHours = false, hover = false;
    QTime quietFrom, quietTo;
#ifdef ENDSTONE_HAS_MULTIMEDIA
    struct Cached {
        QString path;
        std::unique_ptr<QSoundEffect> effect;
        qint64 used = -10000;
        bool pending = false;
    };
    std::vector<Cached> sounds;
    std::unique_ptr<QMediaDevices> devices;
    QFutureWatcher<QAudioDevice> discovery;
    qint64 lastPlayed = -10000;
    bool hasDevice = false;
#endif
};

SoundManager::SoundManager(QWidget *window) : QObject(window), impl_(std::make_unique<Impl>(window))
{
    reload();
    qApp->installEventFilter(this);
#ifdef ENDSTONE_HAS_MULTIMEDIA
    if (Diagnostics::safeMode() || QApplication::platformName() == "offscreen") return;
    const auto loadSounds = [this](const QAudioDevice &device) {
        impl_->sounds.clear();
        impl_->hasDevice = !device.isNull();
        if (!impl_->hasDevice) {
            Diagnostics::record(Diagnostics::Level::Notice, Diagnostics::Area::Audio, mediaCode,
                                "No audio output is available. Sound playback will resume when a device is available.");
            return;
        }
        for (const auto &path : {QStringLiteral("ui/click"), QStringLiteral("ui/click_soft"),
                                 QStringLiteral("ui/navigation")}) {
            auto sound = std::make_unique<QSoundEffect>(device);
            sound->setSource(QUrl("qrc:/audio/" + path + ".wav"));
            impl_->sounds.push_back({path, std::move(sound)});
        }
    };
    connect(&impl_->discovery, &QFutureWatcher<QAudioDevice>::finished, this, [this, loadSounds] {
        impl_->devices = std::make_unique<QMediaDevices>();
        connect(impl_->devices.get(), &QMediaDevices::audioOutputsChanged, this,
                [loadSounds] { loadSounds(QMediaDevices::defaultAudioOutput()); });
        loadSounds(impl_->discovery.result());
    });
    QTimer::singleShot(0, this, [this] {
        impl_->discovery.setFuture(QtConcurrent::run(&QMediaDevices::defaultAudioOutput));
    });
#endif
}

SoundManager::~SoundManager()
{
#ifdef ENDSTONE_HAS_MULTIMEDIA
    if (impl_->discovery.isRunning()) impl_->discovery.waitForFinished();
#endif
}

void SoundManager::reload()
{
    QSettings settings;
    settings.beginGroup("audio");
    impl_->enabled = settings.value("enabled", true).toBool();
    impl_->muted = settings.value("muted", false).toBool();
    impl_->background = settings.value("background", false).toBool();
    impl_->quiet = settings.value("doNotDisturb", false).toBool();
    impl_->quietHours = settings.value("quietHours", false).toBool();
    impl_->quietFrom = settings.value("quietFrom", QTime(22, 0)).toTime();
    impl_->quietTo = settings.value("quietTo", QTime(8, 0)).toTime();
    impl_->hover = settings.value("hover", false).toBool();
    impl_->master = qBound(0, settings.value("master", 55).toInt(), 100);
    impl_->pack = settings.value("pack", "endstone").toString();
    for (const auto &category : categories)
        impl_->volume.insert(category.id, qBound(0, settings.value(category.id, category.volume).toInt(), 100));
#ifdef ENDSTONE_HAS_MULTIMEDIA
    if (!impl_->enabled || impl_->muted || impl_->quiet || impl_->pack == "silent")
        for (auto &entry : impl_->sounds) {
            entry.pending = false;
            entry.effect->stop();
        }
#endif
}

bool SoundManager::available() const
{
#ifdef ENDSTONE_HAS_MULTIMEDIA
    return impl_->hasDevice;
#else
    return false;
#endif
}

void SoundManager::feedback(QWidget *widget, const char *effect)
{
    if (auto *manager = widget->window()->findChild<SoundManager *>(QString{}, Qt::FindDirectChildrenOnly))
        manager->play(effect);
}

void SoundManager::play(const char *effect, bool preview)
{
#ifdef ENDSTONE_HAS_MULTIMEDIA
    if (!available() || !impl_->enabled || impl_->muted || impl_->pack == "silent" || (impl_->quiet && !preview)
        || (!impl_->background && (!impl_->window->isVisible() || impl_->window->isMinimized())))
        return;
    if (impl_->quietHours && !preview && impl_->quietFrom != impl_->quietTo) {
        const auto time = QTime::currentTime();
        if (impl_->quietFrom < impl_->quietTo ? time >= impl_->quietFrom && time < impl_->quietTo
            : time >= impl_->quietFrom || time < impl_->quietTo) return;
    }
    QString path = QString::fromLatin1(effect);
    auto category = path.section('/', 0, 0);
    if (path == "notifications/warning" || path == "notifications/error" || path == "notifications/critical"
        || path == "notifications/performance") category = "alerts";
    if (category == "ui" && impl_->pack != "endstone")
        path = impl_->pack == "voxel" ? "variants/voxel" : "variants/minimal";
    const qreal volume = impl_->master * impl_->volume.value(category, 0) / 10000.0;
    if (volume <= 0) return;
    const auto now = impl_->clock.elapsed();
    if (!preview && category == "ui" && now - impl_->lastPlayed < 65) return;
    auto &cache = impl_->sounds;
    auto selected = std::find_if(cache.begin(), cache.end(), [&](const auto &entry) { return entry.path == path; });
    if (selected == cache.end()) {
        if (cache.size() == 16) {
            auto idle = cache.end();
            for (auto it = cache.begin(); it != cache.end(); ++it)
                if (it >= cache.begin() + 3 && !it->effect->isPlaying() && (idle == cache.end() || it->used < idle->used))
                    idle = it;
            if (idle == cache.end()) return;
            cache.erase(idle);
        }
        auto sound = std::make_unique<QSoundEffect>(QMediaDevices::defaultAudioOutput());
        auto *voice = sound.get();
        connect(voice, &QSoundEffect::statusChanged, this, [this, voice] {
            if (voice->status() == QSoundEffect::Error) {
                Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Audio, "AUDIO-002",
                                    "A bundled sound could not be loaded.");
                return;
            }
            for (auto &entry : impl_->sounds) {
                if (entry.effect.get() != voice || !entry.pending || voice->status() != QSoundEffect::Ready) continue;
                entry.pending = false;
                if (impl_->clock.elapsed() - entry.used < 600 && impl_->enabled && !impl_->muted
                    && impl_->pack != "silent" && (impl_->background || !impl_->window->isMinimized())
                    && std::count_if(impl_->sounds.begin(), impl_->sounds.end(),
                                      [](const auto &clip) { return clip.effect->isPlaying(); }) < 4)
                    voice->play();
                break;
            }
        });
        cache.push_back({path, std::move(sound)});
        selected = std::prev(cache.end());
        selected->effect->setSource(QUrl("qrc:/audio/" + path + ".wav"));
    }
    if (selected->effect->isPlaying() || (!preview && now - selected->used < (category == "ui" ? 100 : 1500))) return;
    const auto playing = std::count_if(cache.begin(), cache.end(), [](const auto &clip) { return clip.effect->isPlaying(); });
    if (playing >= 4) return;
    selected->used = now;
    impl_->lastPlayed = now;
    selected->effect->setVolume(impl_->pack == "minimal" ? volume * .65 : volume);
    if (selected->effect->status() == QSoundEffect::Ready) selected->effect->play();
    else if (selected->effect->status() == QSoundEffect::Loading) selected->pending = true;
#else
    Q_UNUSED(effect);
    Q_UNUSED(preview);
#endif
}

bool SoundManager::eventFilter(QObject *object, QEvent *event)
{
    if (object == impl_->window && event->type() == QEvent::WindowStateChange
        && impl_->window->isMinimized() && !impl_->background) {
#ifdef ENDSTONE_HAS_MULTIMEDIA
        for (auto &entry : impl_->sounds) {
            entry.pending = false;
            entry.effect->stop();
        }
#endif
    }
    const auto *button = qobject_cast<const QAbstractButton *>(object);
    if (impl_->hover && button && button->isEnabled() && event->type() == QEvent::Enter) play("ui/press");
    if (button && button->isEnabled() && button->isDown() && event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && button->rect().contains(mouse->position().toPoint())) {
            if (qobject_cast<const QCheckBox *>(button))
                play(button->isChecked() ? "ui/toggle_off" : "ui/toggle_on");
            else if (button->objectName().endsWith("Nav")) play("ui/navigation");
            else if (button->objectName() == "sidebarToggle")
                play(button->accessibleName().contains(tr("Expand")) ? "ui/expand" : "ui/collapse");
            else play("ui/click_soft");
        }
    }
    return false;
}

void SoundManager::toggleMute()
{
    QSettings().setValue("audio/muted", !impl_->muted);
    reload();
}

void SoundManager::settings()
{
    QDialog dialog(impl_->window);
    dialog.setObjectName("soundSettings");
    dialogs::DialogTransition::attach(&dialog, dialogs::Profile::Settings);
    dialog.setWindowTitle(tr("Audio and sound effects"));
    dialog.resize(580, 665);
    QVBoxLayout outer(&dialog);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *form = new QWidget;
    form->setObjectName("pageRoot");
    form->setAttribute(Qt::WA_StyledBackground);
    scroll->setWidget(form);
    outer.addWidget(scroll);
    QFormLayout layout(form);
    auto *device = new QLabel(available() ? tr("Audio output available") : tr("Audio output unavailable"));
    device->setObjectName("caption");
    layout.addRow(device);
    const auto update = [this](const QString &key, const QVariant &value) {
        QSettings().setValue("audio/" + key, value);
        reload();
    };
    const auto check = [&](const QString &label, const char *key, bool value) {
        auto *option = new QCheckBox(label);
        option->setChecked(value);
        layout.addRow(option);
        connect(option, &QCheckBox::toggled, &dialog, [=](bool checked) { update(key, checked); });
    };
    check(tr("Enable sound effects"), "enabled", impl_->enabled);
    check(tr("Mute all sound effects"), "muted", impl_->muted);
    check(tr("Play when minimized"), "background", impl_->background);
    check(tr("Do not disturb"), "doNotDisturb", impl_->quiet);
    check(tr("Play hover sounds"), "hover", impl_->hover);
    check(tr("Quiet hours"), "quietHours", impl_->quietHours);
    auto *hours = new QHBoxLayout;
    auto *from = new QTimeEdit(impl_->quietFrom);
    auto *to = new QTimeEdit(impl_->quietTo);
    from->setAccessibleName(tr("Quiet hours start"));
    to->setAccessibleName(tr("Quiet hours end"));
    hours->addWidget(from);
    hours->addWidget(new QLabel(tr("to")));
    hours->addWidget(to);
    layout.addRow(tr("Quiet hours schedule"), hours);
    connect(from, &QTimeEdit::timeChanged, &dialog, [=](QTime time) { update("quietFrom", time); });
    connect(to, &QTimeEdit::timeChanged, &dialog, [=](QTime time) { update("quietTo", time); });
    QComboBox packs;
    packs.addItem(tr("Endstone"), "endstone");
    packs.addItem(tr("Minimal"), "minimal");
    packs.addItem(tr("Voxel"), "voxel");
    packs.addItem(tr("Silent"), "silent");
    packs.setCurrentIndex(qMax(0, packs.findData(impl_->pack)));
    layout.addRow(tr("Sound pack"), &packs);
    connect(&packs, &QComboBox::currentIndexChanged, &dialog, [&](int i) { update("pack", packs.itemData(i)); });
    const auto slider = [&](const QString &label, const char *key, int value, const char *sample) {
        auto *row = new QHBoxLayout;
        auto *volume = new QSlider(Qt::Horizontal);
        volume->setAccessibleName(label);
        volume->setRange(0, 100);
        volume->setValue(value);
        row->addWidget(volume, 1);
        auto *preview = new QPushButton(tr("Preview"));
        row->addWidget(preview);
        layout.addRow(label, row);
        connect(volume, &QSlider::valueChanged, &dialog, [=](int value) { update(key, value); });
        connect(preview, &QPushButton::clicked, &dialog, [this, sample] { play(sample, true); });
    };
    slider(tr("Master volume"), "master", impl_->master, "notifications/notice");
    for (const auto &category : categories)
        slider(tr(category.label), category.id, impl_->volume.value(category.id), category.preview);
    QComboBox clips;
    QFile manifest(":/audio/manifest.json");
    if (manifest.open(QIODevice::ReadOnly))
        for (const auto &path : QJsonDocument::fromJson(manifest.readAll()).object().value("durationMs").toObject().keys())
            clips.addItem(path.chopped(4));
    QPushButton playSelected(tr("Play selected"));
    auto *clip = new QHBoxLayout;
    clip->addWidget(&clips, 1);
    clip->addWidget(&playSelected);
    layout.addRow(tr("Sound preview"), clip);
    connect(&playSelected, &QPushButton::clicked, &dialog, [&] { play(clips.currentText().toLatin1().constData(), true); });
    QPushButton reset(tr("Reset audio settings"));
    layout.addRow(&reset);
    connect(&reset, &QPushButton::clicked, &dialog, [&] {
        QSettings().remove("audio");
        reload();
        dialog.accept();
        QTimer::singleShot(0, this, &SoundManager::settings);
    });
    QPushButton close(tr("Done"));
    outer.addWidget(&close, 0, Qt::AlignRight);
    connect(&close, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}
