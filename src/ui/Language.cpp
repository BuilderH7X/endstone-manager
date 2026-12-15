#include "ui/Language.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

const QList<LanguageChoice> &interfaceLanguages()
{
    static const QList<LanguageChoice> choices{
        {"en", "English"}, {"ar", "العربية"}, {"fr", "Français"}, {"de", "Deutsch"},
        {"es", "Español"}, {"it", "Italiano"}, {"pt_BR", "Português (Brasil)"},
        {"ru", "Русский"}, {"ja", "日本語"}, {"ko", "한국어"},
        {"zh_CN", "简体中文"}, {"zh_TW", "繁體中文"}
    };
    return choices;
}

InterfaceTranslator::InterfaceTranslator(const QString &code)
{
    if (code == "en") return;
    QFile source(":/translations/interface.json");
    if (!source.open(QIODevice::ReadOnly)) return;
    const auto data = QJsonDocument::fromJson(source.readAll()).object().value(code).toObject();
    for (auto item = data.constBegin(); item != data.constEnd(); ++item) {
        if (item.value().isString()) messages_.insert(item.key(), item.value().toString());
    }
}

bool InterfaceTranslator::isEmpty() const
{
    return messages_.isEmpty();
}

QString InterfaceTranslator::translate(const char *context, const char *sourceText, const char *disambiguation, int n) const
{
    if (!context || !sourceText || disambiguation || n >= 0) return {};
    const QLatin1StringView scope(context);
    if (scope != "Navigation" && scope != "QWidget" && scope != "GamerulesPage"
        && scope != "DiagnosticsCenter" && scope != "Marketplace"
        && scope != "MarketplaceSecurity" && scope != "MarketplaceProviders"
        && scope != "ContentProvenance" && scope != "DependencyGraph" && scope != "ContentPage"
        && scope != "ContentWorkspace" && scope != "ConfigSchema" && scope != "ConfigurationWorkspace"
        && scope != "ConfigurationPage" && scope != "NetworkDoctor" && scope != "NetworkDoctorDialog"
        && scope != "ServerWizard" && scope != "PerformanceWorkspace" && scope != "ServerPerformance"
        && scope != "OptimizationPage" && scope != "WorldPreparation" && scope != "WorldsWorkspace"
        && scope != "PlayersPage" && scope != "UpdateCenter" && scope != "LoaderMigration"
        && scope != "ConsolePage" && scope != "CompanionSettings" && scope != "Settings"
        && scope != "Dashboard" && scope != "Servers" && scope != "WorldDatabase")
        return {};
    return messages_.value(QString::fromUtf8(sourceText));
}

