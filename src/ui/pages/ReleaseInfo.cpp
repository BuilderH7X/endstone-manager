#include "ui/pages/ReleaseInfo.hpp"
#include "services/Diagnostics.hpp"
#include "ui/components/Controls.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSysInfo>
#include <QTimer>
#include <QVBoxLayout>
#include <QVersionNumber>

namespace {
constexpr auto repository = "https://github.com/BuilderH7X/endstone-manager";
constexpr auto requestUrl = "https://api.github.com/repos/BuilderH7X/endstone-manager/releases?per_page=30";
constexpr qsizetype responseLimit = 2 * 1024 * 1024;

QRegularExpressionMatch version(const QString &value)
{
    static const QRegularExpression valid(QStringLiteral(
        R"(\Av?(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})(?:-preview\.([1-9][0-9]{0,5}))?\z)"));
    return valid.match(value);
}

QString tr(const char *message) { return QCoreApplication::translate("ReleaseInfo", message); }

void link(QVBoxLayout &layout, const QString &text, const QString &url)
{
    auto *button = new QPushButton(text);
    layout.addWidget(button, 0, Qt::AlignLeft);
    QObject::connect(button, &QPushButton::clicked, button, [url] { QDesktopServices::openUrl(QUrl(url)); });
}

void showUpdate(QWidget *parent, const QJsonObject &release, const QString &message)
{
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("productDialog");
    dialog->setWindowTitle(tr("Endstone Manager updates"));
    auto *layout = new QVBoxLayout(dialog);
    const auto tag = release.value("tag_name").toString();
    layout->addWidget(label(message, "section"));
    layout->addWidget(label(tr("Installed version %1").arg(ENDSTONE_VERSION), "caption"));
    if (!tag.isEmpty()) {
        dialog->resize(570, 450);
        auto *notes = new QPlainTextEdit(release.value("body").toString().left(16000));
        notes->setReadOnly(true);
        layout->addWidget(notes);
        const auto versionText = tag.mid(1);
#ifdef Q_OS_WIN
        const auto expected = QStringList{QString("EndstoneManager-%1-Windows-x64-Setup.exe").arg(versionText),
            QString("EndstoneManager-%1-Windows-x64-Portable.zip").arg(versionText)};
#else
        const auto expected = QStringList{QString("EndstoneManager-%1-Linux-x86_64.tar.gz").arg(versionText)};
#endif
        for (const auto &value : release.value("assets").toArray()) {
            const auto asset = value.toObject();
            const auto name = asset.value("name").toString();
            const auto bytes = asset.value("size").toInteger();
            if (expected.contains(name) && bytes > 0)
                layout->addWidget(label(tr("%1 · %2 MiB").arg(name).arg(bytes / 1048576.0, 0, 'f', 1), "caption"));
        }
        link(*layout, tr("Open official release"), QString(repository) + "/releases/tag/" + tag);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    dialog->open();
}
}

bool newerRelease(const QString &current, const QString &candidate)
{
    const auto a = version(current), b = version(candidate);
    if (!a.hasMatch() || !b.hasMatch()) return false;
    const auto triplet = [](const QRegularExpressionMatch &v) {
        return QVersionNumber(v.captured(1).toInt(), v.captured(2).toInt(), v.captured(3).toInt());
    };
    if (const auto order = QVersionNumber::compare(triplet(a), triplet(b)); order != 0) return order < 0;
    if (a.captured(4).isEmpty()) return false;
    return b.captured(4).isEmpty() || a.captured(4).toInt() < b.captured(4).toInt();
}

void checkForAppUpdates(QWidget *parent, bool manual)
{
    if (parent->findChild<QNetworkAccessManager *>("appUpdateRequest")) return;
    auto *network = new QNetworkAccessManager(parent);
    network->setObjectName("appUpdateRequest");
    QNetworkRequest request{QUrl(requestUrl)};
    request.setRawHeader("User-Agent", "EndstoneManager/" ENDSTONE_VERSION);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto *reply = network->get(request);
    QTimer::singleShot(12000, reply, &QNetworkReply::abort);
    reply->setReadBufferSize(responseLimit + 1);
    QObject::connect(reply, &QIODevice::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > responseLimit) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, parent, [parent, network, reply, manual] {
        network->deleteLater();
        const auto fail = [parent, manual] {
            Diagnostics::record(Diagnostics::Level::Warning, Diagnostics::Area::Application, "UPDATE-001",
                                "The application update check did not receive valid GitHub release metadata.");
            if (manual) showUpdate(parent, {}, tr("Could not check for updates. Try again later."));
        };
        if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > responseLimit
            || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return fail();
        const auto releases = QJsonDocument::fromJson(reply->readAll());
        if (!releases.isArray()) return fail();
        QSettings settings;
        const bool preview = settings.value("updates/preview", false).toBool();
        QJsonObject best;
        auto selected = QStringLiteral(ENDSTONE_VERSION);
        for (const auto &item : releases.array()) {
            const auto release = item.toObject();
            const auto tag = release.value("tag_name").toString();
            if (!tag.startsWith('v') || release.value("draft").toBool(true)
                || (!preview && (release.value("prerelease").toBool(true) || tag.contains('-')))) continue;
            if (!newerRelease(selected, tag)) continue;
            selected = tag;
            best = release;
        }
        if (best.isEmpty()) {
            if (manual) showUpdate(parent, {}, tr("You have the latest version for your update channel."));
            return;
        }
        Diagnostics::record(Diagnostics::Level::Info, Diagnostics::Area::Application, "UPDATE-002",
                            "An official Endstone Manager update is available.");
        showUpdate(parent, best, tr("Endstone Manager %1 is available").arg(selected));
    });
}

void showAbout(QWidget *parent)
{
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("productDialog");
    dialog->setWindowTitle(tr("About Endstone Manager"));
    dialog->resize(480, 510);
    auto *layout = new QVBoxLayout(dialog);
    auto *icon = new QLabel;
    icon->setPixmap(QIcon(":/branding/icon_master.png").pixmap(96, 96));
    layout->addWidget(icon, 0, Qt::AlignHCenter);
    layout->addWidget(label(tr("Endstone Manager %1").arg(ENDSTONE_VERSION), "section"), 0, Qt::AlignHCenter);
    auto *summary = label(tr("Native Minecraft Bedrock server management with Endstone.\nBuilderH7X and contributors · Apache License 2.0 source\nQt %1 · %2\nWindows companion for Endstone 0.11.16 and Bedrock 26.65")
        .arg(qVersion(), QSysInfo::currentCpuArchitecture()), "caption");
    summary->setWordWrap(true);
    layout->addWidget(summary);
    link(*layout, tr("Showcase website"), "https://builderh7x.github.io/endstone-manager/");
    link(*layout, tr("Qt LGPL 3.0 notices and corresponding source"), "https://github.com/BuilderH7X/endstone-manager/blob/main/docs/redistribution.md");
    link(*layout, tr("Documentation"), QString(repository) + "/tree/main/docs");
    link(*layout, tr("Repository and contributors"), QString(repository) + "/graphs/contributors");
    link(*layout, tr("Report an issue"), QString(repository) + "/issues/new/choose");
    link(*layout, tr("Third-party notices"), QString(repository) + "/blob/main/THIRD-PARTY-NOTICES.txt");
    for (const auto &option : {std::pair{tr("Check at startup"), "updates/automatic"},
                               std::pair{tr("Include previews"), "updates/preview"}}) {
        auto *checkbox = new QCheckBox(option.first);
        checkbox->setChecked(QSettings().value(option.second, false).toBool());
        layout->addWidget(checkbox);
        QObject::connect(checkbox, &QCheckBox::toggled, dialog, [key = option.second](bool on) { QSettings().setValue(key, on); });
    }
    auto *check = new QPushButton(tr("Check for app updates"));
    layout->addWidget(check);
    QObject::connect(check, &QPushButton::clicked, dialog, [dialog] { checkForAppUpdates(dialog, true); });
    dialog->open();
}
