#include "marketplace/MarketplaceSecurity.hpp"
#include "content/BedrockPacks.hpp"

#include <QCoreApplication>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>

namespace marketplace {
namespace {
QString trS(const char *text)
{
    return QCoreApplication::translate("MarketplaceSecurity", text);
}

bool isRestrictedAddress(const QHostAddress &addr)
{
    if (addr.isNull()) return false;
    if (addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast() || addr.isBroadcast() || addr.isUniqueLocalUnicast())
        return true;
    if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
        const quint32 ip = addr.toIPv4Address();
        // 0.0.0.0/8, 10.0.0.0/8, 100.64.0.0/10, 127.0.0.0/8, 169.254.0.0/16, 172.16.0.0/12, 192.168.0.0/16
        if ((ip & 0xFF000000U) == 0x00000000U) return true;
        if ((ip & 0xFF000000U) == 0x0A000000U) return true;
        if ((ip & 0xFFC00000U) == 0x64400000U) return true;
        if ((ip & 0xFF000000U) == 0x7F000000U) return true;
        if ((ip & 0xFFFF0000U) == 0xA9FE0000U) return true;
        if ((ip & 0xFFF00000U) == 0xAC100000U) return true;
        if ((ip & 0xFFFF0000U) == 0xC0A80000U) return true;
    }
    return false;
}

bool versionMatchesConstraint(const QString &installed, const QString &constraint)
{
    if (constraint.trimmed().isEmpty() || constraint.trimmed() == "*")
        return true;
    const auto instVer = QVersionNumber::fromString(installed.trimmed());
    if (instVer.isNull()) return false;
    const QString c = constraint.trimmed();
    if (c.startsWith(QStringLiteral(">=")))
        return instVer >= QVersionNumber::fromString(c.mid(2).trimmed());
    if (c.startsWith(QStringLiteral("^"))) {
        const auto minVer = QVersionNumber::fromString(c.mid(1).trimmed());
        return !minVer.isNull() && instVer >= minVer && instVer.majorVersion() == minVer.majorVersion();
    }
    if (c.startsWith(QStringLiteral("==")) || c.startsWith(QStringLiteral("="))) {
        const QString target = c.startsWith(QStringLiteral("==")) ? c.mid(2).trimmed() : c.mid(1).trimmed();
        return instVer == QVersionNumber::fromString(target);
    }
    const auto exact = QVersionNumber::fromString(c);
    return exact.isNull() ? false : instVer >= exact;
}

bool bedrockVersionsOverlap(const QString &serverBedrock, const QStringList &supported)
{
    if (serverBedrock.trimmed().isEmpty() || supported.isEmpty())
        return false;
    const auto target = content::engineVersion(serverBedrock);
    if (target.isNull())
        return false;
    for (const auto &candidate : supported) {
        const QString c = candidate.trimmed();
        if (c.contains(QLatin1Char('-'))) {
            const auto parts = c.split(QLatin1Char('-'), Qt::SkipEmptyParts);
            if (parts.size() == 2) {
                const auto lo = content::engineVersion(parts[0]);
                const auto hi = content::engineVersion(parts[1]);
                if (!lo.isNull() && !hi.isNull() && target >= lo && target <= hi)
                    return true;
            }
        }
        const auto parsed = content::engineVersion(c);
        if (!parsed.isNull() && parsed.majorVersion() == target.majorVersion()
            && parsed.minorVersion() == target.minorVersion())
            return true;
    }
    return false;
}

bool isNativePluginArtifact(const MarketplaceListing &listing, const MarketplaceRelease *release)
{
    if (listing.kind == ContentKind::LeviLaminaMod)
        return true;
    if (!release)
        return false;
    const QString lower = release->fileName.trimmed().toLower();
    return lower.endsWith(QStringLiteral(".dll")) || lower.endsWith(QStringLiteral(".so"));
}
} // namespace

QVersionNumber normalizeBedrockVersion(const QString &raw)
{
    return content::engineVersion(raw);
}

bool isSafeProviderUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme() != QStringLiteral("https") || !url.userInfo().isEmpty() || url.hasFragment())
        return false;
    const QString host = url.host().trimmed().toLower();
    if (host.isEmpty() || host == QStringLiteral("localhost") || host.endsWith(QStringLiteral(".local"))
        || host.endsWith(QStringLiteral(".internal")))
        return false;
    const QHostAddress addr(host);
    if (!addr.isNull() && isRestrictedAddress(addr))
        return false;
    return true;
}

QString redactCredentials(QString text)
{
    static const QRegularExpression githubTokens(QStringLiteral(R"(\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9_]{12,}|github_pat_[A-Za-z0-9_]{20,}\b)"));
    static const QRegularExpression bearerTokens(QStringLiteral(R"((?i)(Authorization\s*:\s*Bearer\s+)[^\s\r\n]+)"));
    static const QRegularExpression apiKeyHeaders(QStringLiteral(R"((?i)(x-api-key\s*:\s*)[^\s\r\n]+)"));
    static const QRegularExpression entityTokens(QStringLiteral(R"((?i)(x-entitytoken\s*:\s*)[^\s\r\n]+)"));
    static const QRegularExpression bcryptKeys(QStringLiteral(R"(\$2[aby]\$\d{2}\$[./A-Za-z0-9]{20,})"));
    static const QRegularExpression urlTokens(QStringLiteral(R"((?i)([?&](?:token|key|api_key|access_token)=)[^&\s]+)"));
    text.replace(githubTokens, QStringLiteral("[REDACTED_GITHUB_TOKEN]"));
    text.replace(bearerTokens, QStringLiteral("\\1[REDACTED]"));
    text.replace(apiKeyHeaders, QStringLiteral("\\1[REDACTED]"));
    text.replace(entityTokens, QStringLiteral("\\1[REDACTED]"));
    text.replace(bcryptKeys, QStringLiteral("[REDACTED_API_KEY]"));
    text.replace(urlTokens, QStringLiteral("\\1[REDACTED]"));
    return text;
}

QString hostPlatformTag()
{
#ifdef Q_OS_WIN
    return QStringLiteral("win-x64");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux-x64");
#else
    return QStringLiteral("unknown");
#endif
}

CompatibilityResult evaluateCompatibility(
    const MarketplaceListing &listing,
    const MarketplaceRelease *release,
    const ServerDefinition *server,
    const QStringList &installedPackageIds)
{
    CompatibilityResult res;

    if (listing.javaEditionOnly) {
        res.status = CompatibilityStatus::Incompatible;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Minecraft Java Edition project — incompatible with Minecraft Bedrock Dedicated Server.");
        res.installable = false;
        return res;
    }

    if (listing.clientOnly || listing.kind == ContentKind::Unsupported) {
        res.status = CompatibilityStatus::Incompatible;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Client-only or unsupported package type for server installation.");
        res.installable = false;
        return res;
    }

    const QString host = hostPlatformTag();
    const QStringList platforms = release && !release->platforms.isEmpty() ? release->platforms : listing.platforms;
    if (!platforms.isEmpty() && !platforms.contains(QStringLiteral("any")) && !platforms.contains(host)) {
        res.status = CompatibilityStatus::Incompatible;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Published builds target %1, not current host platform %2.").arg(platforms.join(", "), host);
        res.installable = false;
        return res;
    }

    if (release && release->sourceArchive) {
        res.status = CompatibilityStatus::Incompatible;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Source-code archive is not an installable plugin, mod, or Bedrock pack.");
        res.installable = false;
        return res;
    }

    if (!server) {
        res.status = CompatibilityStatus::ManualReviewRequired;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Select a managed server to validate loader, architecture, and Bedrock version compatibility.");
        res.installable = false;
        return res;
    }

    const bool isLeviServer = !server->leviLamina.isEmpty();
    const bool isEndstoneServer = !isLeviServer && !server->endstone.isEmpty();
    const QString reqLoader = (release && !release->loaderRequirement.isEmpty()
        ? release->loaderRequirement : listing.loaderRequirement).trimmed().toLower();

    // 1. Strict native binary / loader rules (never loosened for binary ABI safety)
    if (listing.kind == ContentKind::LeviLaminaMod || reqLoader == QStringLiteral("levilamina")) {
        if (!isLeviServer) {
            res.status = CompatibilityStatus::Incompatible;
            res.badgeText = compatibilityLabel(res.status);
            res.reason = isEndstoneServer
                ? trS("LeviLamina native mod. Loading original LeviLamina DLLs on Endstone is unsafe and disabled.")
                : trS("LeviLamina native mod requires a LeviLamina server.");
            res.installable = false;
            return res;
        }
#ifndef Q_OS_WIN
        res.status = CompatibilityStatus::Incompatible;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Native LeviLamina mods require Windows x64 hosting.");
        res.installable = false;
        return res;
#endif
    } else if (listing.kind == ContentKind::EndstonePlugin || reqLoader == QStringLiteral("endstone")) {
        if (!isEndstoneServer) {
            res.status = CompatibilityStatus::Incompatible;
            res.badgeText = compatibilityLabel(res.status);
            res.reason = isLeviServer
                ? trS("Endstone plugin targets Endstone servers; use a dedicated LeviStone setup only if verified for Python plugins.")
                : trS("Endstone plugin requires an Endstone-enabled server.");
            res.installable = false;
            return res;
        }
    }

    // 2. Check required dependencies if any missing
    const auto &deps = release && !release->dependencies.isEmpty() ? release->dependencies : listing.dependencies;
    for (const auto &dep : deps) {
        if (!dep.optional && !dep.id.isEmpty()) {
            const bool present = std::any_of(installedPackageIds.cbegin(), installedPackageIds.cend(),
                [&dep](const QString &installed) {
                    return installed.compare(dep.id, Qt::CaseInsensitive) == 0
                        || installed.compare(dep.name, Qt::CaseInsensitive) == 0;
                });
            if (!present) {
                res.status = CompatibilityStatus::DependencyRequired;
                res.badgeText = compatibilityLabel(res.status);
                res.reason = trS("Requires dependency: %1 %2.").arg(dep.name.isEmpty() ? dep.id : dep.name, dep.versionConstraint).trimmed();
                res.installable = !listing.requiresManualVisit;
                return res;
            }
        }
    }

    const QString minVerStr = release && !release->minBedrockVersion.isEmpty() ? release->minBedrockVersion : listing.minBedrockVersion;
    const QString maxVerStr = release && !release->maxBedrockVersion.isEmpty() ? release->maxBedrockVersion : listing.maxBedrockVersion;
    const QVersionNumber minVer = content::engineVersion(minVerStr);
    const QVersionNumber maxVer = content::engineVersion(maxVerStr);
    const QVersionNumber targetVer = content::engineVersion(server->minecraft);
    const QStringList bedrockList = release && !release->bedrockVersions.isEmpty()
        ? release->bedrockVersions : listing.supportedBedrockVersions;
    const bool experimental = listing.requiresExperimental || (release && release->requiresExperimental);

    // 3. Separate rules for Bedrock content (packs, add-ons, worlds, world templates)
    const bool isBedrockContent = listing.kind == ContentKind::BehaviorPack
        || listing.kind == ContentKind::ResourcePack
        || listing.kind == ContentKind::Addon
        || listing.kind == ContentKind::World
        || listing.kind == ContentKind::WorldTemplate;

    if (isBedrockContent) {
        if (listing.requiresManualVisit || (release && release->downloadMode == DownloadMode::ExternalBrowserOnly)) {
            res.status = CompatibilityStatus::ManualReviewRequired;
            res.badgeText = compatibilityLabel(res.status);
            res.reason = trS("Available on provider website; inspect downloaded .mcpack/.mcaddon/.mcworld via Add-on Manager.");
            res.installable = false;
            return res;
        }
        if (!targetVer.isNull()) {
            if (!minVer.isNull() && targetVer < minVer) {
                res.status = CompatibilityStatus::Incompatible;
                res.badgeText = compatibilityLabel(res.status);
                res.reason = trS("Requires Bedrock %1 or newer; server runs %2.").arg(minVerStr, server->minecraft);
                res.installable = false;
                return res;
            }
            if (!maxVer.isNull() && targetVer > maxVer) {
                res.status = CompatibilityStatus::Incompatible;
                res.badgeText = compatibilityLabel(res.status);
                res.reason = trS("Declared maximum Bedrock version is %1; server runs %2.").arg(maxVerStr, server->minecraft);
                res.installable = false;
                return res;
            }
            if (!bedrockList.isEmpty()) {
                if (bedrockVersionsOverlap(server->minecraft, bedrockList)) {
                    if (experimental) {
                        res.status = CompatibilityStatus::RequiresExperimental;
                        res.badgeText = compatibilityLabel(res.status);
                        res.reason = trS("Matches Bedrock %1, with experimental features required.").arg(server->minecraft);
                    } else {
                        res.status = CompatibilityStatus::Compatible;
                        res.badgeText = compatibilityLabel(res.status);
                        res.reason = trS("Verified match for Bedrock %1.").arg(server->minecraft);
                    }
                    res.installable = true;
                    return res;
                }
                QVersionNumber minListed, maxListed;
                for (const auto &v : bedrockList) {
                    const auto pv = content::engineVersion(v);
                    if (pv.isNull()) continue;
                    if (minListed.isNull() || pv < minListed) minListed = pv;
                    if (maxListed.isNull() || pv > maxListed) maxListed = pv;
                }
                if (!minListed.isNull() && minListed > targetVer && minVer.isNull()) {
                    res.status = CompatibilityStatus::Incompatible;
                    res.badgeText = compatibilityLabel(res.status);
                    res.reason = trS("Targets newer Bedrock %1; server runs %2.").arg(bedrockList.join(", "), server->minecraft);
                    res.installable = false;
                    return res;
                }
                if (!maxListed.isNull() && maxListed < targetVer) {
                    // Older Bedrock packs (e.g. 1.20 / 1.21) frequently run cleanly on newer servers (1.26.x); do not reject as Incompatible!
                    res.status = experimental ? CompatibilityStatus::RequiresExperimental : CompatibilityStatus::NotTestedOnVersion;
                    res.badgeText = compatibilityLabel(res.status);
                    res.reason = experimental
                        ? trS("Tested on Bedrock %1 with experimental APIs; review before activating on %2.").arg(bedrockList.join(", "), server->minecraft)
                        : trS("Tested on Bedrock %1 (older than %2); safe to download and inspect manifest.").arg(bedrockList.join(", "), server->minecraft);
                    res.installable = true;
                    return res;
                }
            }
            if (!minVer.isNull()) {
                if (experimental) {
                    res.status = CompatibilityStatus::RequiresExperimental;
                    res.badgeText = compatibilityLabel(res.status);
                    res.reason = trS("Requires experimental Bedrock toggles or Beta APIs on %1.").arg(server->minecraft);
                    res.installable = true;
                    return res;
                }
                res.status = CompatibilityStatus::Compatible;
                res.badgeText = compatibilityLabel(res.status);
                res.reason = trS("Meets minimum Bedrock engine %1 for server %2.").arg(minVerStr, server->minecraft);
                res.installable = true;
                return res;
            }
        }
        if (experimental) {
            res.status = CompatibilityStatus::RequiresExperimental;
            res.badgeText = compatibilityLabel(res.status);
            res.reason = trS("Requires experimental Bedrock gameplay features or Beta Script APIs.");
            res.installable = true;
            return res;
        }
        res.status = CompatibilityStatus::UnknownCompatibility;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Bedrock version was not pinned in provider metadata; inspect downloaded manifest before installing.");
        res.installable = true;
        return res;
    }

    // 4. LeviLamina native mods & Endstone plugins/tools
    const bool nativeBinary = isNativePluginArtifact(listing, release);
    if (!bedrockList.isEmpty() && !server->minecraft.isEmpty()) {
        if (bedrockVersionsOverlap(server->minecraft, bedrockList)) {
            res.status = experimental ? CompatibilityStatus::RequiresExperimental : CompatibilityStatus::Compatible;
            res.badgeText = compatibilityLabel(res.status);
            res.reason = trS("Verified match for Bedrock %1.").arg(server->minecraft);
            res.installable = true;
            return res;
        }
        if (listing.kind == ContentKind::LeviLaminaMod || nativeBinary) {
            res.status = CompatibilityStatus::Incompatible;
            res.badgeText = compatibilityLabel(res.status);
            res.reason = trS("Targets Bedrock %1, whereas active server runs Bedrock %2.")
                .arg(bedrockList.join(", "), server->minecraft);
            res.installable = false;
            return res;
        }
        res.status = CompatibilityStatus::NotTestedOnVersion;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Tested on Bedrock %1; server runs %2. Inspect plugin compatibility before enabling.")
            .arg(bedrockList.join(", "), server->minecraft);
        res.installable = (release && release->downloadMode == DownloadMode::DirectDownload);
        return res;
    }

    if (listing.kind == ContentKind::EndstonePlugin && isEndstoneServer && bedrockList.isEmpty()) {
        res.status = CompatibilityStatus::UnknownCompatibility;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Declared Endstone plugin, but release metadata did not pin a Bedrock version; review archive before installing.");
        res.installable = true;
        return res;
    }

    if (listing.kind == ContentKind::LeviLaminaMod && isLeviServer && bedrockList.isEmpty()) {
        res.status = CompatibilityStatus::UnknownCompatibility;
        res.badgeText = compatibilityLabel(res.status);
        res.reason = trS("Release does not declare supported Bedrock versions.");
        res.installable = false;
        return res;
    }

    res.status = CompatibilityStatus::UnknownCompatibility;
    res.badgeText = compatibilityLabel(res.status);
    res.reason = trS("Compatibility metadata is incomplete; inspect release assets carefully.");
    res.installable = (release && release->downloadMode == DownloadMode::DirectDownload);
    return res;
}

int selectBestCompatibleRelease(
    const MarketplaceListing &listing,
    const ServerDefinition *server,
    const QStringList &installedPackageIds)
{
    if (listing.releases.isEmpty())
        return -1;
    const auto rank = [](CompatibilityStatus s) -> int {
        switch (s) {
        case CompatibilityStatus::Compatible: return 7;
        case CompatibilityStatus::CompatibleWithWarnings: return 6;
        case CompatibilityStatus::RequiresExperimental: return 5;
        case CompatibilityStatus::NotTestedOnVersion: return 4;
        case CompatibilityStatus::UnknownCompatibility: return 3;
        case CompatibilityStatus::DependencyRequired: return 2;
        case CompatibilityStatus::ManualReviewRequired: return 1;
        case CompatibilityStatus::Incompatible:
        default: return 0;
        }
    };
    int bestIndex = 0;
    int bestRank = -1;
    for (int i = 0; i < listing.releases.size(); ++i) {
        const auto compat = evaluateCompatibility(listing, &listing.releases.at(i), server, installedPackageIds);
        const int r = rank(compat.status);
        if (r > bestRank) {
            bestRank = r;
            bestIndex = i;
        }
    }
    return bestIndex;
}

QList<ResolvedDependency> resolveDependencies(
    const MarketplaceListing &listing,
    const MarketplaceRelease *release,
    const QStringList &installedPackageIds,
    const QHash<QString, MarketplaceListing> &knownCatalog,
    const QHash<QString, QString> &installedVersions)
{
    QList<ResolvedDependency> resolved;
    const auto &deps = release && !release->dependencies.isEmpty() ? release->dependencies : listing.dependencies;
    QSet<QString> visiting;
    if (!listing.id.isEmpty())
        visiting.insert(listing.id.toCaseFolded());

    for (const auto &dep : deps) {
        ResolvedDependency entry;
        entry.id = dep.id;
        entry.name = dep.name.isEmpty() ? dep.id : dep.name;
        entry.requiredVersion = dep.versionConstraint;
        entry.optional = dep.optional;

        const QString depKey = dep.id.toCaseFolded();
        if (depKey == listing.id.toCaseFolded()) {
            entry.state = DependencyState::Circular;
            entry.note = trS("Self-referential dependency.");
            resolved.append(entry);
            continue;
        }

        // Check two-hop cycle via catalog metadata if present
        bool cycle = false;
        if (knownCatalog.contains(depKey)) {
            const auto &child = knownCatalog.value(depKey);
            for (const auto &grand : child.dependencies) {
                if (grand.id.compare(listing.id, Qt::CaseInsensitive) == 0) {
                    cycle = true;
                    break;
                }
            }
        }
        if (cycle) {
            entry.state = DependencyState::Circular;
            entry.note = trS("Circular dependency detected between packages.");
            resolved.append(entry);
            continue;
        }

        if (!dep.supported) {
            entry.state = DependencyState::Unsupported;
            entry.note = trS("Marked unsupported on this server loader or OS.");
            resolved.append(entry);
            continue;
        }

        QString instVer;
        const bool isInstalled = std::any_of(installedPackageIds.cbegin(), installedPackageIds.cend(),
            [&dep](const QString &candidate) {
                return candidate.compare(dep.id, Qt::CaseInsensitive) == 0
                    || candidate.compare(dep.name, Qt::CaseInsensitive) == 0;
            });
        if (isInstalled) {
            instVer = installedVersions.value(dep.id.toCaseFolded(),
                installedVersions.value(dep.name.toCaseFolded()));
            entry.installedVersion = instVer;
            if (!dep.versionConstraint.isEmpty() && !instVer.isEmpty()
                && !versionMatchesConstraint(instVer, dep.versionConstraint)) {
                entry.state = DependencyState::VersionConflict;
                entry.note = trS("Installed %1 conflicts with required %2.")
                    .arg(instVer, dep.versionConstraint);
            } else {
                entry.state = DependencyState::Installed;
                entry.note = instVer.isEmpty() ? trS("Already installed.")
                                               : trS("Installed (%1).").arg(instVer);
            }
        } else {
            entry.state = dep.optional ? DependencyState::OptionalMissing : DependencyState::Missing;
            entry.note = dep.optional ? trS("Optional dependency not installed.")
                                      : trS("Required dependency is not installed.");
        }
        resolved.append(entry);
    }
    return resolved;
}

InstalledMatch matchInstalledContent(
    const MarketplaceListing &listing,
    const ServerDefinition *server,
    const QList<ProvenanceReceipt> &receipts,
    const QHash<QString, QString> &installedPluginVersions,
    const QHash<QString, QString> &installedPackVersions,
    const QHash<QString, QString> &installedLipVersions)
{
    InstalledMatch match;
    if (!server) return match;

    const QString latestVer = !listing.releases.isEmpty() ? listing.releases.first().version : QString{};
    auto checkUpdate = [&](const QString &inst) {
        match.installed = true;
        match.installedVersion = inst;
        match.availableVersion = latestVer;
        if (!inst.isEmpty() && !latestVer.isEmpty()) {
            const auto vInst = QVersionNumber::fromString(inst.startsWith('v') ? inst.mid(1) : inst);
            const auto vAvail = QVersionNumber::fromString(latestVer.startsWith('v') ? latestVer.mid(1) : latestVer);
            if (!vInst.isNull() && !vAvail.isNull() && vAvail > vInst)
                match.updateAvailable = true;
        }
    };

    // 1. Provenance receipt matching by provider+listingId or manifest UUID
    for (const auto &r : receipts) {
        if ((r.providerKey == providerKey(listing.provider) && r.listingId == listing.id)
            || (!listing.manifestUuid.isEmpty() && r.manifestUuid.compare(listing.manifestUuid, Qt::CaseInsensitive) == 0)) {
            match.matchBasis = QStringLiteral("provenance");
            checkUpdate(r.version);
            return match;
        }
    }

    // 2. Lip / Bedrinth package identity
    const QString lipKey = (listing.lipPackageId.isEmpty() ? listing.id : listing.lipPackageId).toCaseFolded();
    if (installedLipVersions.contains(lipKey)) {
        match.matchBasis = QStringLiteral("lipPackageId");
        checkUpdate(installedLipVersions.value(lipKey));
        return match;
    }

    // 3. Manifest UUID
    if (!listing.manifestUuid.isEmpty() && installedPackVersions.contains(listing.manifestUuid.toCaseFolded())) {
        match.matchBasis = QStringLiteral("manifestUuid");
        checkUpdate(installedPackVersions.value(listing.manifestUuid.toCaseFolded()));
        return match;
    }

    // 4. Plugin package identity / canonical slug
    const QString pkgKey = (listing.canonicalSlug.isEmpty() ? listing.title : listing.canonicalSlug).toCaseFolded();
    if (installedPluginVersions.contains(pkgKey)) {
        match.matchBasis = QStringLiteral("packageId");
        checkUpdate(installedPluginVersions.value(pkgKey));
        return match;
    }

    return match;
}

} // namespace marketplace
