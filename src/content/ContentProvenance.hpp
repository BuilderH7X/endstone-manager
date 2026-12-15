#pragma once

#include "content/BedrockPacks.hpp"
#include "content/Plugins.hpp"
#include "marketplace/MarketplaceModels.hpp"
#include "server/ServerDefinition.hpp"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace content {

enum class ContentOrigin {
    ManagerInstalled,
    MarketplaceInstalled,
    ManuallyInstalled,
    WorldLocalCustom,
    VerifiedBuiltinBds,
    UnverifiedOrigin,
    InvalidOrConflicting
};

struct BuiltinPackRef {
    QString uuid;
    PackKind kind = PackKind::Behavior;
    QString label;
    QString minEngineFamily;
};

struct BaselineInventory {
    QString bedrockVersion;
    QString runtimeSource;
    QSet<QString> builtinKeys; // lower("<uuid>|<behavior|resource>")
    QHash<QString, QByteArray> manifestHashes; // lower("<uuid>|<behavior|resource>") -> sha256 hex
};

struct ClassifiedPack {
    Pack pack;
    ContentOrigin origin = ContentOrigin::UnverifiedOrigin;
    QString originDetail;
    marketplace::ProvenanceReceipt receipt;
    bool hasReceipt = false;
    bool protectedBuiltin = false;
    QStringList activeWorlds;
    QString groupId;
};

struct AddonGroup {
    QString id;
    QString title;
    QString description;
    QString author;
    QString version;
    ContentOrigin origin = ContentOrigin::UnverifiedOrigin;
    QString originDetail;
    bool protectedBuiltin = false;
    bool hasBehavior = false;
    bool hasResource = false;
    bool hasScripts = false;
    qint64 totalBytes = 0;
    qint64 installedAt = 0;
    QStringList activeWorlds;
    QList<ClassifiedPack> components;
    QString summaryStatus;
};

struct InventoryCounts {
    int custom = 0;
    int active = 0;
    int inactive = 0;
    int issues = 0;
    int builtin = 0;
    int unverified = 0;
};

QString originLabel(ContentOrigin origin);
QByteArray packManifestSha256(const Pack &pack);
QList<BuiltinPackRef> builtinReferenceInventory();
bool hasVerifiedBuiltinInventory(const QString &bedrockVersion, const BaselineInventory *baseline = nullptr);
bool isVerifiedBuiltinPack(const Pack &pack, const QString &bedrockVersion, const BaselineInventory *baseline = nullptr);

BaselineInventory loadServerBaseline(const QString &serverDirectory);
QString saveServerBaseline(const QString &serverDirectory, const BaselineInventory &baseline);

QList<ClassifiedPack> classifyPacks(
    const ServerDefinition &server,
    const QList<Pack> &packs,
    const QList<marketplace::ProvenanceReceipt> &receipts,
    const QHash<QString, WorldPacks> &worlds,
    const BaselineInventory *baseline = nullptr);

QList<AddonGroup> groupRelatedPacks(const QList<ClassifiedPack> &classified);
InventoryCounts computeInventoryCounts(const QList<AddonGroup> &groups, const QString &selectedWorld);

QString confirmPackOrigin(const ServerDefinition &server, const Pack &pack, ContentOrigin confirmedOrigin);
QString reconcileProvenanceReceipts(const ServerDefinition &server, const QList<Pack> &packs, const QList<PluginInfo> &plugins);

bool isSafePluginConfigPath(const ServerDefinition &server, const QString &relative);
QStringList detectPluginConfigFiles(const ServerDefinition &server, const PluginInfo &plugin);
QString editPluginConfigFile(const ServerDefinition &server, const QString &relative,
                             const QByteArray &original, const QByteArray &updated);

} // namespace content
