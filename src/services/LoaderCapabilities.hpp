#pragma once

#include <QList>
#include <QString>

enum class LoaderKind { Endstone, LeviLamina, VanillaBds };
enum class PlatformSupport { NativeVerified, ExperimentalExternalEmulation, UnsupportedNative };

struct LoaderCapabilityMatrixEntry {
    LoaderKind loader = LoaderKind::Endstone;
    QString loaderName;
    QString platform;
    PlatformSupport support = PlatformSupport::NativeVerified;
    bool companionSupported = false;
    bool telemetrySupported = false;
    bool liveDbBackupSupported = false;
    bool lipModsSupported = false;
    bool pythonPluginsSupported = false;
    bool nativeEndstoneDllsSupported = false;
    QString notes;
};

QList<LoaderCapabilityMatrixEntry> inspectLoaderCapabilities();
QString platformSupportLabel(PlatformSupport support);
