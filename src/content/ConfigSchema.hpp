#pragma once

#include "content/Configuration.hpp"
#include "server/ServerDefinition.hpp"

#include <QDateTime>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVersionNumber>

class ServerProcess;

namespace content {

enum class PropertyCategory { General, Gameplay, Network, Performance, Advanced };

enum class PropertyType {
    Boolean,
    Integer,
    Decimal,
    Enumeration,
    String,
    IpAddress,
    Port,
    PortRange,
    DirectoryName,
    OptionalString,
    StructuredText
};

enum class RestartRequirement { RestartRequired, NewWorldOnly, LiveOrRestart, None };

struct PropertySpec {
    QString key;
    QString title;
    QString description;
    PropertyCategory category = PropertyCategory::General;
    PropertyType type = PropertyType::String;
    QString defaultValue;
    QStringList allowedValues;
    double minValue = 0.0;
    double maxValue = 0.0;
    bool hasBounds = false;
    QString minBdsVersion;
    QString maxBdsVersion;
    QStringList supportedLoaders; // empty = all supported BDS layouts
    RestartRequirement restartRequirement = RestartRequirement::RestartRequired;
    QString dependsOnKey;
    QString dependsOnValue;
    bool securitySensitive = false;
    QString performanceNote;
    QStringList synonyms;
    bool advanced = false;
};

struct ConfigPreset {
    QString id;
    QString name;
    QString description;
    QString sourceNote;
    ServerProperties values;
};

struct PropertyChangeEntry {
    PropertyCategory category = PropertyCategory::General;
    QString key;
    QString title;
    QString beforeValue;
    QString afterValue;
    RestartRequirement restartRequirement = RestartRequirement::RestartRequired;
    bool securitySensitive = false;
    QString securityNote;
    QString validationError;
};

struct PortConflictFinding {
    enum class Severity { Info, PotentialOffline, ConfirmedActive };
    Severity severity = Severity::Info;
    QString protocol = QStringLiteral("UDP");
    int port = 0;
    QString key;
    QString message;
};

struct ImportPlan {
    ServerProperties proposed;
    QStringList skippedProtectedKeys;
    QStringList warnings;
    QString error;
};

struct ConfigRevision {
    QString id;
    QDateTime timestamp;
    QString serverId;
    QString relativeFile = QStringLiteral("server.properties");
    QStringList changedKeys;
    QString status;
    QString restartStatus;
    QString summary;
};

class ConfigDraft {
public:
    void load(const ServerDefinition &server, const ConfigFile &file);
    void clear();

    bool isLoaded() const { return loaded_; }
    QString serverId() const { return serverId_; }
    const ConfigFile &originalFile() const { return original_; }
    const QByteArray &rawBytes() const { return rawBytes_; }
    const QString &rawParseError() const { return rawError_; }
    const QList<DuplicateKeyFinding> &duplicateKeys() const { return duplicates_; }

    QString propertyValue(const QString &key, const QString &fallback = {}) const;
    QString originalPropertyValue(const QString &key, const QString &fallback = {}) const;
    bool isPropertyDirty(const QString &key) const;

    void setProperty(const QString &key, const QString &value);
    void setProperties(const ServerProperties &changes);
    void setRawBytes(const QByteArray &bytes);
    void resetProperty(const QString &key, const QList<PropertySpec> &schema);
    void resetCategory(PropertyCategory category, const QList<PropertySpec> &schema);
    void resolveDuplicates(const QMap<QString, QString> &resolvedValues);
    void discardAll();

    QList<PropertyChangeEntry> computeDiff(const QList<PropertySpec> &schema) const;
    bool hasUnsavedChanges() const;
    int dirtyCount(const QList<PropertySpec> &schema = {}) const;

private:
    void rebuildCachedProperties();

    bool loaded_ = false;
    QString serverId_;
    ConfigFile original_;
    QByteArray rawBytes_;
    QString rawError_;
    ServerProperties originalProps_;
    ServerProperties draftProps_;
    QList<DuplicateKeyFinding> duplicates_;
};

QString loaderKeyForServer(const ServerDefinition &server);
QVersionNumber parseBdsVersion(const QString &minecraftVersion);
bool isPropertySupported(const PropertySpec &spec, const QString &bdsVersion, const QString &loader);

// Reusable schema and builder helpers exposed for Phase 5 Server Wizard and Configuration UI.
QList<PropertySpec> serverPropertySchemaForVersion(const QString &bdsVersion, const QString &loader);
QList<PropertySpec> serverPropertySchema(const ServerDefinition &server);
QList<PropertySpec> searchSchema(const QList<PropertySpec> &schema, const QString &query);

QList<ConfigPreset> performancePresets(const ServerDefinition &server);
ServerProperties buildDefaultProperties(const ServerDefinition &server, const QString &presetId = {});
QString validatePropertyValue(const PropertySpec &spec, const QString &value);
QString categoryDisplayName(PropertyCategory category);

QList<PortConflictFinding> checkPortConflicts(const ServerDefinition &target,
                                              const ServerProperties &props,
                                              const QList<ServerProcess *> &allServers,
                                              bool externalHosting = false,
                                              bool probeSockets = true);

QByteArray exportProperties(const ConfigDraft &draft, const QStringList &onlyKeys = {}, bool includeSensitive = false);
ImportPlan planImportProperties(const QByteArray &sourceBytes,
                                const ServerDefinition &target,
                                const QString &sourceLoader = {},
                                const QString &sourceBds = {});

QList<ConfigRevision> loadConfigHistory(const QString &serverRoot);
QString recordConfigRevision(const QString &serverRoot,
                             const ServerDefinition &server,
                             const QString &relativeFile,
                             const QStringList &changedKeys,
                             const QByteArray &previousBytes,
                             const QString &status,
                             const QString &restartStatus);
QByteArray readConfigRevisionBytes(const QString &serverRoot, const QString &revisionId, QString *error = nullptr);
bool isSensitiveKeyName(const QString &key);

} // namespace content
