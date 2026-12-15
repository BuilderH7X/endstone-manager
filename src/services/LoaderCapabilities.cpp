#include "services/LoaderCapabilities.hpp"

#include <QCoreApplication>

QList<LoaderCapabilityMatrixEntry> inspectLoaderCapabilities()
{
    return {
        {
            LoaderKind::Endstone,
            QStringLiteral("Endstone"),
            QStringLiteral("Windows x64"),
            PlatformSupport::NativeVerified,
            true, true, true, false, true, true,
            QCoreApplication::translate("LoaderCapabilities",
                "Verified native Endstone 0.11.17 Companion DLL (PE64 Named Pipe Protocol v1/v2), Python & native SDK plugins, and safe live LevelDB backup.")
        },
        {
            LoaderKind::Endstone,
            QStringLiteral("Endstone"),
            QStringLiteral("Linux x86-64"),
            PlatformSupport::NativeVerified,
            true, true, true, false, true, true,
            QCoreApplication::translate("LoaderCapabilities",
                "Verified native ELF64 Endstone Companion (AF_UNIX 0600 + SO_PEERCRED Protocol v1/v2), Python & native .so plugins, and live LevelDB backup.")
        },
        {
            LoaderKind::LeviLamina,
            QStringLiteral("LeviLamina"),
            QStringLiteral("Windows x64"),
            PlatformSupport::NativeVerified,
            true, true, false, true, false, false,
            QCoreApplication::translate("LoaderCapabilities",
                "Native Windows x64 LeviLamina via verified Lip 0.48.0 & Protocol v2 companion; LeviStone enables Python plugins only (never native Endstone DLLs); live DB backup disabled until Phase 9.")
        },
        {
            LoaderKind::LeviLamina,
            QStringLiteral("LeviLamina"),
            QStringLiteral("Linux x86-64 (Native)"),
            PlatformSupport::UnsupportedNative,
            false, false, false, false, false, false,
            QCoreApplication::translate("LoaderCapabilities",
                "No native upstream Linux LeviLamina BDS runtime exists; disabled by default.")
        },
        {
            LoaderKind::LeviLamina,
            QStringLiteral("LeviLamina"),
            QStringLiteral("Linux x86-64 (Wine/Proton External)"),
            PlatformSupport::ExperimentalExternalEmulation,
            false, false, false, false, false, false,
            QCoreApplication::translate("LoaderCapabilities",
                "External Windows emulation only (never native Linux support). Unstable for production; disabled by default.")
        },
        {
            LoaderKind::VanillaBds,
            QStringLiteral("Vanilla BDS"),
            QStringLiteral("Windows / Linux x64"),
            PlatformSupport::NativeVerified,
            false, false, false, false, false, false,
            QCoreApplication::translate("LoaderCapabilities",
                "Process lifecycle, OS resource monitoring, Server Configuration and offline backups; plugin/companion telemetry unavailable.")
        }
    };
}

QString platformSupportLabel(PlatformSupport support)
{
    switch (support) {
    case PlatformSupport::NativeVerified:
        return QCoreApplication::translate("LoaderCapabilities", "Native Verified");
    case PlatformSupport::ExperimentalExternalEmulation:
        return QCoreApplication::translate("LoaderCapabilities", "Experimental Emulation (Disabled)");
    case PlatformSupport::UnsupportedNative:
        return QCoreApplication::translate("LoaderCapabilities", "Unsupported Native Platform");
    }
    return {};
}
