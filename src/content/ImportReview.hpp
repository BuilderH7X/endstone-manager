#pragma once

#include "content/BedrockPacks.hpp"
#include "content/Plugins.hpp"

namespace content {
struct ImportReview {
    enum class Kind { Unknown, Packs, Plugin, World };
    Kind kind = Kind::Unknown;
    QString error, source, worldDirectory, worldName;
    QStringList details;
    PackImport packs;
    PluginInfo plugin;
    std::shared_ptr<QTemporaryDir> staging;
};

ImportReview inspectImport(const QString &path, const ServerDefinition &server);
QString applyImport(const ImportReview &review, const ServerDefinition &server, const QString &worldName);
}
