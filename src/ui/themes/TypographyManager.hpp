#pragma once

#include <QFont>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

struct ImportedFontInfo {
    QString id;
    QString family;
    QString fileName;
    QString storedPath;
    QString sha256;
    qint64 bytes = 0;
    bool monospace = false;
    bool loaded = false;
    int fontDbId = -1;
};

struct TypographyPreferences {
    QString appFamily = QStringLiteral("Inter");
    QString consoleFamily = QStringLiteral("JetBrains Mono");
    int bodyWeight = 500;       // 400..800
    int baseFontSize = 13;      // 11..18
    double headingScale = 1.0;  // 0.85..1.35
    int consoleFontSize = 12;   // 8..28
    double letterSpacing = 0.0; // -0.5..2.0
    bool boldMode = true;       // Default bold identity

    bool operator==(const TypographyPreferences &other) const = default;

    static TypographyPreferences load();
    void save() const;
    static TypographyPreferences defaults();
};

class TypographyManager final : public QObject {
    Q_OBJECT
public:
    enum class Role {
        Brand,
        PageHeading,
        SectionHeading,
        CardTitle,
        MetricValue,
        Button,
        Navigation,
        Body,
        Caption,
        Console
    };

    static TypographyManager &instance();

    void initialize();
    bool isInitialized() const { return initialized_; }

    const TypographyPreferences &preferences() const { return prefs_; }
    void setPreferences(const TypographyPreferences &prefs, bool persist = true);
    void resetToDefaults(bool persist = true);

    void applyToApplication();

    QFont fontForRole(Role role, const TypographyPreferences &prefs) const;
    QFont fontForRole(Role role) const;
    QFont effectiveAppFont(const TypographyPreferences &prefs) const;
    QFont effectiveConsoleFont(const TypographyPreferences &prefs) const;

    QString resolvedAppFamily(const TypographyPreferences &prefs) const;
    QString resolvedConsoleFamily(const TypographyPreferences &prefs) const;

    QStringList bundledFamilies() const;
    QStringList systemFamilies() const;
    QStringList availableAppFamilies() const;
    QStringList availableConsoleFamilies() const;

    const QVector<ImportedFontInfo> &importedFonts() const { return importedFonts_; }
    QString userFontsDirectory() const;
    static constexpr qint64 maxImportBytes() { return 25LL * 1024LL * 1024LL; }

    struct ImportResult {
        bool ok = false;
        bool duplicate = false;
        QString error;
        ImportedFontInfo info;
    };

    ImportResult importCustomFont(const QString &sourceFilePath);
    bool removeImportedFont(const QString &idOrFamily, QString *error = nullptr);
    void reloadImportedFonts();

    bool isMonospaceFont(const QString &family) const;
    bool isFamilyAvailable(const QString &family) const;
    void ensureFamilyLoaded(const QString &family) const;
    QStringList fallbackFamiliesFor(const QString &primaryFamily, bool monospace) const;

    QString styleTokenSignature() const;
    QString qssFontFamilyString(const QString &family, bool monospace) const;

signals:
    void typographyChanged();
    void importedFontsChanged();

private:
    explicit TypographyManager(QObject *parent = nullptr);
    void loadBundledFonts();
    void loadImportedFontsFromDisk();
    void saveImportedRegistry() const;
    QString registryFilePath() const;
    static bool hasValidFontMagic(const QByteArray &data);
    static int clampedWeight(int weight);

    bool initialized_ = false;
    bool bundledLoaded_ = false;
    TypographyPreferences prefs_;
    QStringList bundledFamilies_;
    mutable QStringList loadedBundledFamilies_;
    QVector<ImportedFontInfo> importedFonts_;
    QString lastAppliedSignature_;
};
