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



void showAbout(QWidget *parent, std::function<void()> openUpdates)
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
    auto *summary = label(tr("Native Minecraft Bedrock server management with Endstone.\nBuilderH7X and contributors · Apache License 2.0 source\nQt %1 · %2\nNative companions for Endstone 0.11.17 / 26.70 and 0.11.18 / 26.71")
        .arg(qVersion(), QSysInfo::currentCpuArchitecture()), "caption");
    summary->setWordWrap(true);
    layout->addWidget(summary);
    link(*layout, tr("Showcase website"), "https://builderh7x.github.io/endstone-manager/");
    link(*layout, tr("Qt LGPL 3.0 notices and corresponding source"), "https://github.com/BuilderH7X/endstone-manager/blob/main/docs/redistribution.md");
    link(*layout, tr("Documentation"), QString(repository) + "/tree/main/docs");
    link(*layout, tr("Repository and contributors"), QString(repository) + "/graphs/contributors");
    link(*layout, tr("Report an issue"), QString(repository) + "/issues/new/choose");
    link(*layout, tr("Third-party notices"), QString(repository) + "/blob/main/THIRD-PARTY-NOTICES.txt");
    auto *check = new QPushButton(tr("Check for app updates"));
    layout->addWidget(check);
    QObject::connect(check, &QPushButton::clicked, dialog, [dialog, openUpdates = std::move(openUpdates)] {
        dialog->accept();
        openUpdates();
    });
    dialog->open();
}
