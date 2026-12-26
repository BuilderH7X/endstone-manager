#include "ui/themes/TypographyManager.hpp"

#include "console/ConsolePreferences.hpp"
#include "ui/themes/DesignTokens.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace {

struct BundledFontDescriptor {
    const char *family;
    const char *resourcePath;
};

constexpr BundledFontDescriptor kBundledFonts[] = {
    {"Poppins", ":/fonts/Poppins-Regular.ttf"},
    {"Poppins", ":/fonts/Poppins-Bold.ttf"},
    {"Inter", ":/fonts/Inter-Variable.ttf"},
    {"Manrope", ":/fonts/Manrope-Variable.ttf"},
    {"Outfit", ":/fonts/Outfit-Variable.ttf"},
    {"Noto Sans", ":/fonts/NotoSans-Variable.ttf"},
    {"Noto Sans Arabic", ":/fonts/NotoSansArabic-Variable.ttf"},
    {"JetBrains Mono", ":/fonts/JetBrainsMono-Variable.ttf"},
};

constexpr const char *kAllowedExtensions[] = {"ttf", "otf", "ttc", "otc"};

QString sanitizeFileName(const QString &name)
{
    QString out;
    out.reserve(name.size());
    for (const QChar ch : name) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('.') || ch == QLatin1Char('-') || ch == QLatin1Char('_'))
            out.append(ch);
        else
            out.append(QLatin1Char('_'));
    }
    if (out.isEmpty())
        out = QStringLiteral("custom-font.ttf");
    return out;
}

QFont::Weight qtWeight(int numeric)
{
    const int w = std::clamp(numeric, 100, 900);
    if (w >= 800) return QFont::ExtraBold;
    if (w >= 700) return QFont::Bold;
    if (w >= 600) return QFont::DemiBold;
    if (w >= 500) return QFont::Medium;
    if (w >= 400) return QFont::Normal;
    if (w >= 300) return QFont::Light;
    return QFont::Thin;
}

bool isValidExtension(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    for (const char *allowed : kAllowedExtensions) {
        if (ext == QLatin1String(allowed))
            return true;
    }
    return false;
}

} // namespace

TypographyPreferences TypographyPreferences::defaults()
{
    TypographyPreferences p;
    p.appFamily = QString::fromLatin1(design::typography::defaultAppFamily);
    p.consoleFamily = QString::fromLatin1(design::typography::defaultConsoleFamily);
    p.bodyWeight = design::typography::weightRegular;
    p.baseFontSize = design::typography::defaultBaseSize;
    p.headingScale = design::typography::defaultHeadingScale;
    p.consoleFontSize = design::typography::defaultConsoleSize;
    p.letterSpacing = design::typography::defaultLetterSpacing;
    p.boldMode = true;
    return p;
}

TypographyPreferences TypographyPreferences::load()
{
    TypographyPreferences p = defaults();
    QSettings s;
    s.beginGroup(QStringLiteral("typography"));
    const int schemaVersion = s.value(QStringLiteral("schemaVersion"), 1).toInt();
    p.appFamily = s.value(QStringLiteral("appFamily"), p.appFamily).toString().trimmed();
    if (p.appFamily.isEmpty())
        p.appFamily = QString::fromLatin1(design::typography::defaultAppFamily);
    p.consoleFamily = s.value(QStringLiteral("consoleFamily"), p.consoleFamily).toString().trimmed();
    if (p.consoleFamily.isEmpty())
        p.consoleFamily = QString::fromLatin1(design::typography::defaultConsoleFamily);
    p.bodyWeight = std::clamp(s.value(QStringLiteral("bodyWeight"), p.bodyWeight).toInt(), 400, 800);
    // One-time v1.10.0 migration: upgrade the old Inter default to Poppins Regular/Bold.
    if (schemaVersion < 2 && p.appFamily.compare(QStringLiteral("Inter"), Qt::CaseInsensitive) == 0) {
        p.appFamily = QString::fromLatin1(design::typography::defaultAppFamily);
        if (p.bodyWeight == 500)
            p.bodyWeight = design::typography::weightRegular;
    }
    p.baseFontSize = std::clamp(s.value(QStringLiteral("baseFontSize"), p.baseFontSize).toInt(),
                                design::typography::minBaseSize, design::typography::maxBaseSize);
    p.headingScale = std::clamp(s.value(QStringLiteral("headingScale"), p.headingScale).toDouble(),
                                design::typography::minHeadingScale, design::typography::maxHeadingScale);
    p.consoleFontSize = std::clamp(s.value(QStringLiteral("consoleFontSize"), p.consoleFontSize).toInt(),
                                   design::typography::minConsoleSize, design::typography::maxConsoleSize);
    p.letterSpacing = std::clamp(s.value(QStringLiteral("letterSpacing"), p.letterSpacing).toDouble(),
                                 design::typography::minLetterSpacing, design::typography::maxLetterSpacing);
    p.boldMode = s.value(QStringLiteral("boldMode"), p.boldMode).toBool();
    s.endGroup();

    // Respect legacy ConsolePreferences font if user customized it before typography settings existed
    const auto consolePrefs = ConsolePreferences::load();
    if (!s.contains(QStringLiteral("typography/consoleFamily")) && !consolePrefs.font.trimmed().isEmpty())
        p.consoleFamily = consolePrefs.font.trimmed();
    if (!s.contains(QStringLiteral("typography/consoleFontSize")))
        p.consoleFontSize = std::clamp(consolePrefs.fontSize, design::typography::minConsoleSize, design::typography::maxConsoleSize);
    return p;
}

void TypographyPreferences::save() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("typography"));
    s.setValue(QStringLiteral("schemaVersion"), 2);
    s.setValue(QStringLiteral("appFamily"), appFamily);
    s.setValue(QStringLiteral("consoleFamily"), consoleFamily);
    s.setValue(QStringLiteral("bodyWeight"), std::clamp(bodyWeight, 400, 800));
    s.setValue(QStringLiteral("baseFontSize"), std::clamp(baseFontSize, design::typography::minBaseSize, design::typography::maxBaseSize));
    s.setValue(QStringLiteral("headingScale"), std::clamp(headingScale, design::typography::minHeadingScale, design::typography::maxHeadingScale));
    s.setValue(QStringLiteral("consoleFontSize"), std::clamp(consoleFontSize, design::typography::minConsoleSize, design::typography::maxConsoleSize));
    s.setValue(QStringLiteral("letterSpacing"), std::clamp(letterSpacing, design::typography::minLetterSpacing, design::typography::maxLetterSpacing));
    s.setValue(QStringLiteral("boldMode"), boldMode);
    s.endGroup();
}

TypographyManager &TypographyManager::instance()
{
    static TypographyManager mgr;
    return mgr;
}

TypographyManager::TypographyManager(QObject *parent)
    : QObject(parent)
{
}

void TypographyManager::initialize()
{
    if (initialized_)
        return;
    loadBundledFonts();
    loadImportedFontsFromDisk();
    prefs_ = TypographyPreferences::load();
    // Safe fallback if a removed custom font is referenced
    if (!isFamilyAvailable(prefs_.appFamily) && prefs_.appFamily != QStringLiteral("System Default"))
        prefs_.appFamily = QString::fromLatin1(design::typography::defaultAppFamily);
    if (!isFamilyAvailable(prefs_.consoleFamily) && prefs_.consoleFamily != QStringLiteral("System Default"))
        prefs_.consoleFamily = QString::fromLatin1(design::typography::defaultConsoleFamily);
    // Always register the default app font (Poppins) and Noto Sans Arabic fallback so
    // fallback lookups and mixed-script Arabic text always shape cleanly.
    ensureFamilyLoaded(QString::fromLatin1(design::typography::defaultAppFamily));
    ensureFamilyLoaded(prefs_.appFamily);
    ensureFamilyLoaded(prefs_.consoleFamily);
    ensureFamilyLoaded(QString::fromLatin1(design::typography::arabicFallbackFamily));
    const QString lang = QSettings().value(QStringLiteral("appearance/language")).toString().trimmed().toLower();
    if (lang.startsWith(QStringLiteral("zh")) || lang.startsWith(QStringLiteral("ja"))
        || lang.startsWith(QStringLiteral("ko")) || lang.startsWith(QStringLiteral("ru")))
        ensureFamilyLoaded(QStringLiteral("Noto Sans"));
    initialized_ = true;
    applyToApplication();
}

void TypographyManager::loadBundledFonts()
{
    if (bundledLoaded_)
        return;
    bundledFamilies_.clear();
    bundledFamilies_.reserve(static_cast<qsizetype>(std::size(kBundledFonts)));
    for (const auto &entry : kBundledFonts) {
        const QString name = QString::fromLatin1(entry.family);
        if (!bundledFamilies_.contains(name, Qt::CaseInsensitive))
            bundledFamilies_.push_back(name);
    }
    bundledLoaded_ = true;
}

void TypographyManager::ensureFamilyLoaded(const QString &family) const
{
    if (family.isEmpty())
        return;
    if (loadedBundledFamilies_.contains(family, Qt::CaseInsensitive))
        return;
    bool loadedAny = false;
    for (const auto &entry : kBundledFonts) {
        const QString name = QString::fromLatin1(entry.family);
        if (name.compare(family, Qt::CaseInsensitive) != 0)
            continue;
        const int id = QFontDatabase::addApplicationFont(QString::fromLatin1(entry.resourcePath));
        if (id >= 0) {
            loadedAny = true;
            for (const QString &fam : QFontDatabase::applicationFontFamilies(id)) {
                if (!fam.isEmpty() && !loadedBundledFamilies_.contains(fam, Qt::CaseInsensitive))
                    loadedBundledFamilies_.push_back(fam);
            }
        }
    }
    if (loadedAny && !loadedBundledFamilies_.contains(family, Qt::CaseInsensitive))
        loadedBundledFamilies_.push_back(family);
}

QString TypographyManager::userFontsDirectory() const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString dir = QDir(base).filePath(QStringLiteral("user-fonts"));
    QDir().mkpath(dir);
    return dir;
}

QString TypographyManager::registryFilePath() const
{
    return QDir(userFontsDirectory()).filePath(QStringLiteral("registry.json"));
}

bool TypographyManager::hasValidFontMagic(const QByteArray &data)
{
    if (data.size() < 12)
        return false;
    const auto *b = reinterpret_cast<const unsigned char *>(data.constData());
    const uint32_t tag = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | uint32_t(b[3]);
    // TrueType (0x00010000 or 'true'), OpenType CFF ('OTTO'), TrueType Collection ('ttcf'), Apple 'typ1'
    return tag == 0x00010000U || tag == 0x74727565U || tag == 0x4F54544FU || tag == 0x74746366U || tag == 0x74797031U;
}

int TypographyManager::clampedWeight(int weight)
{
    if (weight >= 750) return 800;
    if (weight >= 650) return 700;
    if (weight >= 550) return 600;
    if (weight >= 450) return 500;
    return 400;
}

void TypographyManager::loadImportedFontsFromDisk()
{
    // Remove previously loaded dynamic font IDs first
    for (const auto &entry : importedFonts_) {
        if (entry.fontDbId >= 0)
            QFontDatabase::removeApplicationFont(entry.fontDbId);
    }
    importedFonts_.clear();

    QFile file(registryFilePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
        return;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray())
        return;

    const QString root = QDir::cleanPath(userFontsDirectory());
    const QJsonArray arr = doc.array();
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        ImportedFontInfo info;
        info.id = obj.value(QStringLiteral("id")).toString();
        info.family = obj.value(QStringLiteral("family")).toString();
        info.fileName = obj.value(QStringLiteral("fileName")).toString();
        info.storedPath = QDir::cleanPath(QDir(root).filePath(info.fileName));
        info.sha256 = obj.value(QStringLiteral("sha256")).toString();
        info.bytes = obj.value(QStringLiteral("bytes")).toInteger();
        info.monospace = obj.value(QStringLiteral("monospace")).toBool();
        if (info.id.isEmpty() || info.fileName.isEmpty() || !info.storedPath.startsWith(root + QLatin1Char('/')))
            continue;
        QFile f(info.storedPath);
        if (!f.exists() || f.size() <= 0 || f.size() > maxImportBytes() || !f.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = f.readAll();
        if (!hasValidFontMagic(bytes))
            continue;
        const int fontId = QFontDatabase::addApplicationFontFromData(bytes);
        if (fontId < 0)
            continue;
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        if (families.isEmpty()) {
            QFontDatabase::removeApplicationFont(fontId);
            continue;
        }
        info.fontDbId = fontId;
        info.family = families.first();
        info.monospace = isMonospaceFont(info.family);
        info.loaded = true;
        importedFonts_.push_back(info);
    }
}

void TypographyManager::reloadImportedFonts()
{
    loadImportedFontsFromDisk();
    emit importedFontsChanged();
}

void TypographyManager::saveImportedRegistry() const
{
    QJsonArray arr;
    for (const auto &info : importedFonts_) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), info.id);
        obj.insert(QStringLiteral("family"), info.family);
        obj.insert(QStringLiteral("fileName"), info.fileName);
        obj.insert(QStringLiteral("sha256"), info.sha256);
        obj.insert(QStringLiteral("bytes"), static_cast<double>(info.bytes));
        obj.insert(QStringLiteral("monospace"), info.monospace);
        arr.append(obj);
    }
    QSaveFile file(registryFilePath());
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    file.commit();
}

TypographyManager::ImportResult TypographyManager::importCustomFont(const QString &sourceFilePath)
{
    ImportResult result;
    const QFileInfo fi(sourceFilePath);
    if (!fi.exists() || !fi.isFile()) {
        result.error = QStringLiteral("Font file does not exist.");
        return result;
    }
    if (!isValidExtension(sourceFilePath)) {
        result.error = QStringLiteral("Unsupported font format. Select a .ttf, .otf, .ttc, or .otc file.");
        return result;
    }
    if (fi.size() <= 0) {
        result.error = QStringLiteral("Font file is empty.");
        return result;
    }
    if (fi.size() > maxImportBytes()) {
        result.error = QStringLiteral("Font file exceeds the 25 MiB limit.");
        return result;
    }
    QFile src(sourceFilePath);
    if (!src.open(QIODevice::ReadOnly)) {
        result.error = QStringLiteral("Unable to read the selected font file.");
        return result;
    }
    const QByteArray bytes = src.readAll();
    if (!hasValidFontMagic(bytes)) {
        result.error = QStringLiteral("File header does not match a valid TrueType or OpenType font.");
        return result;
    }
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    for (const auto &existing : importedFonts_) {
        if (existing.sha256 == hash && existing.loaded) {
            result.ok = true;
            result.duplicate = true;
            result.info = existing;
            return result;
        }
    }
    const int dbId = QFontDatabase::addApplicationFontFromData(bytes);
    if (dbId < 0) {
        result.error = QStringLiteral("Qt could not load this font. The file may be corrupted or unsupported.");
        return result;
    }
    const QStringList families = QFontDatabase::applicationFontFamilies(dbId);
    if (families.isEmpty()) {
        QFontDatabase::removeApplicationFont(dbId);
        result.error = QStringLiteral("Font loaded with no usable font families.");
        return result;
    }

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString safeBase = sanitizeFileName(fi.fileName());
    const QString destName = hash.left(12) + QLatin1Char('-') + safeBase;
    const QString destPath = QDir(userFontsDirectory()).filePath(destName);
    QSaveFile out(destPath);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        QFontDatabase::removeApplicationFont(dbId);
        result.error = QStringLiteral("Could not copy font into user-fonts storage.");
        return result;
    }

    ImportedFontInfo info;
    info.id = id;
    info.family = families.first();
    info.fileName = destName;
    info.storedPath = destPath;
    info.sha256 = hash;
    info.bytes = bytes.size();
    info.monospace = isMonospaceFont(info.family);
    info.loaded = true;
    info.fontDbId = dbId;
    importedFonts_.push_back(info);
    saveImportedRegistry();
    emit importedFontsChanged();

    result.ok = true;
    result.info = info;
    return result;
}

bool TypographyManager::removeImportedFont(const QString &idOrFamily, QString *error)
{
    int idx = -1;
    for (int i = 0; i < importedFonts_.size(); ++i) {
        if (importedFonts_[i].id == idOrFamily || importedFonts_[i].family.compare(idOrFamily, Qt::CaseInsensitive) == 0) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (error) *error = QStringLiteral("Imported font was not found.");
        return false;
    }

    const ImportedFontInfo removed = importedFonts_.takeAt(idx);
    if (removed.fontDbId >= 0)
        QFontDatabase::removeApplicationFont(removed.fontDbId);
    if (!removed.storedPath.isEmpty())
        QFile::remove(removed.storedPath);
    saveImportedRegistry();

    bool changedPrefs = false;
    if (prefs_.appFamily.compare(removed.family, Qt::CaseInsensitive) == 0) {
        prefs_.appFamily = QString::fromLatin1(design::typography::defaultAppFamily);
        changedPrefs = true;
    }
    if (prefs_.consoleFamily.compare(removed.family, Qt::CaseInsensitive) == 0) {
        prefs_.consoleFamily = QString::fromLatin1(design::typography::defaultConsoleFamily);
        changedPrefs = true;
    }
    emit importedFontsChanged();
    if (changedPrefs)
        setPreferences(prefs_, true);
    return true;
}

bool TypographyManager::isFamilyAvailable(const QString &family) const
{
    if (family.isEmpty())
        return false;
    if (family == QStringLiteral("System Default"))
        return true;
    for (const auto &entry : kBundledFonts) {
        if (QString::fromLatin1(entry.family).compare(family, Qt::CaseInsensitive) == 0)
            return true;
    }
    if (bundledFamilies_.contains(family, Qt::CaseInsensitive))
        return true;
    for (const auto &info : importedFonts_) {
        if (info.loaded && info.family.compare(family, Qt::CaseInsensitive) == 0)
            return true;
    }
    return QFontDatabase::hasFamily(family);
}

bool TypographyManager::isMonospaceFont(const QString &family) const
{
    if (family.isEmpty() || family == QStringLiteral("System Default"))
        return false;
    if (family.compare(QStringLiteral("JetBrains Mono"), Qt::CaseInsensitive) == 0)
        return true;
    ensureFamilyLoaded(family);
    if (QFontDatabase::isFixedPitch(family))
        return true;
    QFont probe(family);
    probe.setPixelSize(16);
    const QFontMetricsF fm(probe);
    const qreal wi = fm.horizontalAdvance(QLatin1Char('i'));
    const qreal wm = fm.horizontalAdvance(QLatin1Char('W'));
    return wm > 0.0 && std::abs(wm - wi) < 0.5;
}

QString TypographyManager::resolvedAppFamily(const TypographyPreferences &prefs) const
{
    if (prefs.appFamily == QStringLiteral("System Default")) {
#ifdef Q_OS_WIN
        return QStringLiteral("Segoe UI");
#else
        return QStringLiteral("Sans Serif");
#endif
    }
    if (isFamilyAvailable(prefs.appFamily))
        return prefs.appFamily;
    if (isFamilyAvailable(QString::fromLatin1(design::typography::defaultAppFamily)))
        return QString::fromLatin1(design::typography::defaultAppFamily);
    return QStringLiteral("Sans Serif");
}

QString TypographyManager::resolvedConsoleFamily(const TypographyPreferences &prefs) const
{
    if (prefs.consoleFamily == QStringLiteral("System Default")) {
#ifdef Q_OS_WIN
        return QStringLiteral("Consolas");
#else
        return QStringLiteral("Monospace");
#endif
    }
    if (isFamilyAvailable(prefs.consoleFamily))
        return prefs.consoleFamily;
    if (isFamilyAvailable(QString::fromLatin1(design::typography::defaultConsoleFamily)))
        return QString::fromLatin1(design::typography::defaultConsoleFamily);
#ifdef Q_OS_WIN
    return QStringLiteral("Consolas");
#else
    return QStringLiteral("Monospace");
#endif
}

QStringList TypographyManager::fallbackFamiliesFor(const QString &primaryFamily, bool monospace) const
{
    QStringList list;
    auto push = [&](const QString &fam) {
        if (!fam.isEmpty() && !list.contains(fam, Qt::CaseInsensitive))
            list.push_back(fam);
    };
    push(primaryFamily);
    if (monospace) {
        push(QString::fromLatin1(design::typography::defaultConsoleFamily));
        push(QString::fromLatin1(design::typography::arabicFallbackFamily));
#ifdef Q_OS_WIN
        push(QStringLiteral("Cascadia Mono"));
        push(QStringLiteral("Consolas"));
#else
        push(QStringLiteral("DejaVu Sans Mono"));
        push(QStringLiteral("Monospace"));
#endif
    } else {
        push(QString::fromLatin1(design::typography::latinFallbackFamily));
        push(QString::fromLatin1(design::typography::arabicFallbackFamily));
#ifdef Q_OS_WIN
        push(QStringLiteral("Segoe UI"));
        push(QStringLiteral("Microsoft YaHei UI"));
        push(QStringLiteral("Yu Gothic UI"));
        push(QStringLiteral("Malgun Gothic"));
#else
        push(QStringLiteral("Noto Sans CJK SC"));
        push(QStringLiteral("DejaVu Sans"));
#endif
    }
    return list;
}

QString TypographyManager::qssFontFamilyString(const QString &family, bool monospace) const
{
    const QStringList fams = fallbackFamiliesFor(family, monospace);
    QStringList quoted;
    quoted.reserve(fams.size());
    for (const QString &fam : fams)
        quoted.push_back(QStringLiteral("\"%1\"").arg(fam));
    return quoted.join(QStringLiteral(", "));
}

QStringList TypographyManager::bundledFamilies() const
{
    return {
        QStringLiteral("Inter"),
        QStringLiteral("Manrope"),
        QStringLiteral("Outfit"),
        QStringLiteral("Noto Sans"),
        QStringLiteral("Noto Sans Arabic"),
        QStringLiteral("JetBrains Mono"),
    };
}

QStringList TypographyManager::systemFamilies() const
{
    return QFontDatabase::families();
}

QStringList TypographyManager::availableAppFamilies() const
{
    QStringList list;
    QSet<QString> seen;
    auto push = [&](const QString &fam) {
        if (!fam.isEmpty() && !seen.contains(fam.toLower())) {
            seen.insert(fam.toLower());
            list.push_back(fam);
        }
    };
    for (const QString &fam : {QStringLiteral("Inter"), QStringLiteral("Manrope"), QStringLiteral("Outfit"),
                               QStringLiteral("Noto Sans"), QStringLiteral("Noto Sans Arabic")}) {
        if (isFamilyAvailable(fam))
            push(fam);
    }
    push(QStringLiteral("System Default"));
    for (const auto &info : importedFonts_) {
        if (info.loaded)
            push(info.family);
    }
    for (const QString &fam : QFontDatabase::families()) {
        if (!fam.startsWith(QLatin1Char('@')))
            push(fam);
    }
    return list;
}

QStringList TypographyManager::availableConsoleFamilies() const
{
    QStringList list;
    QSet<QString> seen;
    auto push = [&](const QString &fam) {
        if (!fam.isEmpty() && !seen.contains(fam.toLower())) {
            seen.insert(fam.toLower());
            list.push_back(fam);
        }
    };
    if (isFamilyAvailable(QStringLiteral("JetBrains Mono")))
        push(QStringLiteral("JetBrains Mono"));
    push(QStringLiteral("System Default"));
    for (const auto &info : importedFonts_) {
        if (info.loaded)
            push(info.family);
    }
    for (const QString &fam : QFontDatabase::families()) {
        if (!fam.startsWith(QLatin1Char('@')) && QFontDatabase::isFixedPitch(fam))
            push(fam);
    }
    return list;
}

QFont TypographyManager::fontForRole(Role role, const TypographyPreferences &prefs) const
{
    const bool isConsole = (role == Role::Console);
    const QString family = isConsole ? resolvedConsoleFamily(prefs) : resolvedAppFamily(prefs);
    ensureFamilyLoaded(family);
    QFont font;
    font.setFamilies(fallbackFamiliesFor(family, isConsole));
    font.setHintingPreference(QFont::PreferNoHinting);

    const int bodyW = clampedWeight(prefs.bodyWeight);
    const int basePx = std::clamp(prefs.baseFontSize, design::typography::minBaseSize, design::typography::maxBaseSize);
    const double hScale = std::clamp(prefs.headingScale, design::typography::minHeadingScale, design::typography::maxHeadingScale);
    const bool bold = prefs.boldMode;

    int px = basePx;
    int weight = bodyW;
    switch (role) {
    case Role::Brand:
        px = static_cast<int>(std::round((basePx + 1) * std::min(1.15, hScale)));
        weight = bold ? design::typography::weightExtraBold : design::typography::weightBold;
        break;
    case Role::PageHeading:
        px = static_cast<int>(std::round((basePx + 17) * hScale));
        weight = bold ? design::typography::weightExtraBold : design::typography::weightBold;
        break;
    case Role::SectionHeading:
        px = static_cast<int>(std::round((basePx + 3) * hScale));
        weight = bold ? design::typography::weightBold : std::max(bodyW, design::typography::weightSemibold);
        break;
    case Role::CardTitle:
        px = basePx + 1;
        weight = bold ? design::typography::weightBold : std::max(bodyW, design::typography::weightSemibold);
        break;
    case Role::MetricValue:
        px = static_cast<int>(std::round((basePx + 15) * hScale));
        weight = bold ? design::typography::weightExtraBold : design::typography::weightBold;
        break;
    case Role::Button:
        px = basePx;
        weight = bold ? design::typography::weightBold : std::max(bodyW, design::typography::weightSemibold);
        break;
    case Role::Navigation:
        px = basePx;
        weight = bold ? design::typography::weightSemibold : bodyW;
        break;
    case Role::Body:
        px = basePx;
        weight = bodyW;
        break;
    case Role::Caption:
        px = std::max(10, basePx - 1);
        weight = bold ? design::typography::weightMedium : design::typography::weightRegular;
        break;
    case Role::Console:
        px = std::clamp(prefs.consoleFontSize, design::typography::minConsoleSize, design::typography::maxConsoleSize);
        weight = design::typography::weightRegular;
        break;
    }

    font.setPixelSize(px);
    font.setWeight(qtWeight(weight));
    if (!isConsole && std::abs(prefs.letterSpacing) > 0.01)
        font.setLetterSpacing(QFont::AbsoluteSpacing, prefs.letterSpacing);
    return font;
}

QFont TypographyManager::fontForRole(Role role) const
{
    return fontForRole(role, prefs_);
}

QFont TypographyManager::effectiveAppFont(const TypographyPreferences &prefs) const
{
    return fontForRole(Role::Body, prefs);
}

QFont TypographyManager::effectiveConsoleFont(const TypographyPreferences &prefs) const
{
    return fontForRole(Role::Console, prefs);
}

void TypographyManager::setPreferences(const TypographyPreferences &prefs, bool persist)
{
    TypographyPreferences clean = prefs;
    clean.bodyWeight = std::clamp(clean.bodyWeight, 400, 800);
    clean.baseFontSize = std::clamp(clean.baseFontSize, design::typography::minBaseSize, design::typography::maxBaseSize);
    clean.headingScale = std::clamp(clean.headingScale, design::typography::minHeadingScale, design::typography::maxHeadingScale);
    clean.consoleFontSize = std::clamp(clean.consoleFontSize, design::typography::minConsoleSize, design::typography::maxConsoleSize);
    clean.letterSpacing = std::clamp(clean.letterSpacing, design::typography::minLetterSpacing, design::typography::maxLetterSpacing);
    if (clean.appFamily.trimmed().isEmpty())
        clean.appFamily = QString::fromLatin1(design::typography::defaultAppFamily);
    if (clean.consoleFamily.trimmed().isEmpty())
        clean.consoleFamily = QString::fromLatin1(design::typography::defaultConsoleFamily);

    prefs_ = clean;
    ensureFamilyLoaded(prefs_.appFamily);
    ensureFamilyLoaded(prefs_.consoleFamily);
    if (persist) {
        prefs_.save();
        // Keep legacy ConsolePreferences synchronized
        auto cp = ConsolePreferences::load();
        const QString resolvedCon = resolvedConsoleFamily(prefs_);
        if (cp.font != resolvedCon || cp.fontSize != prefs_.consoleFontSize) {
            cp.font = resolvedCon;
            cp.fontSize = prefs_.consoleFontSize;
            cp.save();
        }
    }
    applyToApplication();
    emit typographyChanged();
}

void TypographyManager::resetToDefaults(bool persist)
{
    setPreferences(TypographyPreferences::defaults(), persist);
}

QString TypographyManager::styleTokenSignature() const
{
    return QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8")
        .arg(resolvedAppFamily(prefs_),
             resolvedConsoleFamily(prefs_),
             QString::number(prefs_.bodyWeight),
             QString::number(prefs_.baseFontSize),
             QString::number(prefs_.headingScale, 'f', 2),
             QString::number(prefs_.consoleFontSize),
             QString::number(prefs_.letterSpacing, 'f', 2),
             prefs_.boldMode ? QStringLiteral("1") : QStringLiteral("0"));
}

void TypographyManager::applyToApplication()
{
    const QString sig = styleTokenSignature();
    if (sig == lastAppliedSignature_)
        return;
    lastAppliedSignature_ = sig;
    const QString appFam = resolvedAppFamily(prefs_);
    const QString conFam = resolvedConsoleFamily(prefs_);
    auto registerFallback = [](const QString &primary, QStringList list) {
        list.removeAll(primary);
        if (list.isEmpty())
            return;
        QFont::removeSubstitutions(primary);
        QFont::insertSubstitutions(primary, list);
    };
    registerFallback(appFam, fallbackFamiliesFor(appFam, false));
    registerFallback(QString::fromLatin1(design::typography::defaultAppFamily),
                     fallbackFamiliesFor(QString::fromLatin1(design::typography::defaultAppFamily), false));
    registerFallback(conFam, fallbackFamiliesFor(conFam, true));
    registerFallback(QString::fromLatin1(design::typography::defaultConsoleFamily),
                     fallbackFamiliesFor(QString::fromLatin1(design::typography::defaultConsoleFamily), true));
    if (qApp) {
        QFont baseFont = effectiveAppFont(prefs_);
        baseFont.setFamilies(fallbackFamiliesFor(appFam, false));
        qApp->setFont(baseFont);
    }
}
