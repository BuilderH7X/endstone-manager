#include "ui/pages/ConfigurationPage.hpp"
#include "ui/components/SoundManager.hpp"
#include "content/Configuration.hpp"
#include "server/ServerManager.hpp"
#include "ui/components/Controls.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextBlock>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
class ConfigHighlight final : public QSyntaxHighlighter {
public:
    explicit ConfigHighlight(QTextDocument *document) : QSyntaxHighlighter(document) {}
protected:
    void highlightBlock(const QString &text) override
    {
        static const QRegularExpression key(R"((^\s*[\w.-]+)(?=\s*[:=])|("[^"\\]*(?:\\.[^"\\]*)*")(?=\s*:))");
        static const QRegularExpression literals(R"(\b(?:true|false|null|[0-9]+)\b)");
        for (auto match : key.globalMatch(text)) setFormat(match.capturedStart(), match.capturedLength(), QColor("#68CB82"));
        for (auto match : literals.globalMatch(text)) setFormat(match.capturedStart(), match.capturedLength(), QColor("#699FE9"));
        const auto trimmed = text.trimmed();
        if (trimmed.startsWith('#') || trimmed.startsWith(';')) setFormat(0, text.size(), QColor("#8F9BAD"));
    }
};

struct Property {
    const char *key, *title, *defaultValue, *explanation;
    int minimum = 0, maximum = 0;
    QStringList choices;
};

using Properties = QList<Property>;

QByteArray rawText(QPlainTextEdit &editor, const QByteArray &original)
{
    auto bytes = editor.toPlainText().toUtf8();
    if (original.contains("\r\n")) bytes.replace("\n", "\r\n");
    if (original.startsWith(QByteArray::fromHex("efbbbf")) && !bytes.startsWith(QByteArray::fromHex("efbbbf")))
        bytes.prepend(QByteArray::fromHex("efbbbf"));
    return bytes;
}
}

ConfigurationPage::ConfigurationPage(ServerManager &manager) : manager_(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 22, 28, 22);
    layout->addWidget(label(tr("Configuration"), "heading"));
    server_ = label({}, "caption");
    layout->addWidget(server_);
    auto *server = new ActionButton(tr("Edit server properties"), "configuration");
    auto *plugin = new ActionButton(tr("Edit plugin configuration file"), "plugins");
    auto *restart = new ActionButton(tr("Restart server…"), "restart");
    layout->addWidget(server);
    layout->addWidget(plugin);
    auto *rules = new ActionButton(tr("Game Rules"), "configuration");
    layout->addWidget(rules);
    connect(rules, &QPushButton::clicked, this, [this] { if (openGamerules) openGamerules(); });
    layout->addWidget(restart);
    layout->addStretch();
    const auto refresh = [this, server, plugin, restart] {
        auto *active = manager_.active();
        server_->setText(active ? tr("%1 · %2").arg(active->definition().name, versionSummary(active->definition()))
                                : tr("Select a managed server."));
        server->setEnabled(active);
        plugin->setEnabled(active);
        restart->setEnabled(active && active->canRestart());
    };
    connect(&manager_, &ServerManager::activeChanged, this, refresh);
    connect(&manager_, &ServerManager::activityChanged, this, refresh);
    connect(server, &QPushButton::clicked, this, [this] { edit("server.properties"); });
    connect(plugin, &QPushButton::clicked, this, &ConfigurationPage::openPluginFile);
    connect(restart, &QPushButton::clicked, this, [this] {
        QPointer<ServerProcess> target(manager_.active());
        if (!target) return;
        QMessageBox dialog(QMessageBox::Question, tr("Restart server"),
            tr("Gracefully restart %1 and load saved changes?").arg(target->definition().name),
            QMessageBox::Yes | QMessageBox::Cancel, this);
        dialog.setTextFormat(Qt::PlainText);
        dialog.setDefaultButton(QMessageBox::Cancel);
        if (dialog.exec() == QMessageBox::Yes && target && target->canRestart()) target->restart();
    });
    refresh();
}

void ConfigurationPage::openPluginFile()
{
    QPointer<ServerProcess> target(manager_.active());
    if (!target) return;
    const auto directory = target->definition().directory;
    const auto path = QFileDialog::getOpenFileName(this, tr("Open a plugin configuration file"),
        QDir(directory).filePath("plugins"), tr("Configuration (*.json *.yaml *.yml *.toml *.ini *.properties *.txt *.conf *.cfg)"));
    if (!path.isEmpty() && target && target == manager_.active())
        edit(QDir(directory).relativeFilePath(path));
}

void ConfigurationPage::edit(const QString &relative)
{
    QPointer<ServerProcess> selected(manager_.active());
    if (!selected) return;
    const auto def = selected->definition();
    const bool structured = relative == "server.properties";
    const auto file = content::readConfig(def.directory, relative, structured);
    if (!file.error.isEmpty()) { QMessageBox::warning(this, tr("Configuration unavailable"), file.error); return; }
    QDialog dialog(this);
    dialog.resize(770, 580);
    dialog.setWindowTitle(tr("%1 · %2").arg(def.name, relative));
    auto *layout = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    auto *raw = new QPlainTextEdit(QString::fromUtf8(file.original));
    raw->setLineWrapMode(QPlainTextEdit::NoWrap);
    new ConfigHighlight(raw->document());
    auto *rawPage = new QWidget;
    auto *rawLayout = new QVBoxLayout(rawPage);
    auto *tools = new QHBoxLayout;
    auto *search = new QLineEdit;
    search->setPlaceholderText(tr("Find text"));
    auto *find = new ActionButton(tr("Find next"));
    auto *replace = new ActionButton(tr("Replace all"));
    auto *position = label({}, "caption");
    tools->addWidget(search, 1);
    tools->addWidget(find);
    tools->addWidget(replace);
    tools->addWidget(position);
    connect(find, &QPushButton::clicked, &dialog, [raw, search] {
        if (search->text().isEmpty() || raw->find(search->text())) return;
        raw->moveCursor(QTextCursor::Start);
        raw->find(search->text());
    });
    connect(replace, &QPushButton::clicked, &dialog, [&, raw, search] {
        if (search->text().isEmpty()) return;
        bool accepted = false;
        const auto value = QInputDialog::getText(&dialog, tr("Replace all matches"), tr("Replacement text"),
                                                 QLineEdit::Normal, {}, &accepted);
        if (!accepted) return;
        auto edit = raw->textCursor();
        edit.beginEditBlock();
        edit.select(QTextCursor::Document);
        edit.insertText(raw->toPlainText().replace(search->text(), value));
        edit.endEditBlock();
    });
    const auto cursor = [raw, position] {
        const auto current = raw->textCursor();
        position->setText(QObject::tr("Line %1 · column %2").arg(current.blockNumber() + 1).arg(current.positionInBlock() + 1));
    };
    connect(raw, &QPlainTextEdit::cursorPositionChanged, &dialog, cursor);
    cursor();
    rawLayout->addLayout(tools);
    rawLayout->addWidget(raw, 1);
    const auto properties = content::properties(file.original);
    QMap<QString, std::function<QString()>> inputs;
    QMap<QString, QString> initial;
    if (structured) {
        const QList<QPair<QString, Properties>> groups{
            {tr("General"), {{"server-name","Server name","Dedicated Server","Name presented to clients."},
                {"max-players","Maximum players","10","Concurrent players allowed.",1,65535},
                {"gamemode","Game mode","survival","Default game mode.",0,0,{"survival","creative","adventure"}},
                {"difficulty","Difficulty","easy","Default difficulty.",0,0,{"peaceful","easy","normal","hard"}},
                {"allow-cheats","Allow cheats","false","Permit cheat commands.",0,0,{"true","false"}},
                {"online-mode","Online authentication","true","Require platform authentication for joining.",0,0,{"true","false"}},
                {"allow-list","Use allowlist","false","Restrict admission to the server allowlist.",0,0,{"true","false"}}}},
            {tr("Networking"), {{"server-port","IPv4 port","19132","UDP port for IPv4.",1,65535},
                {"server-portv6","IPv6 port","19133","UDP port for IPv6.",1,65535},
                {"enable-lan-visibility","Advertise on LAN","true","Announce the server on the local network.",0,0,{"true","false"}}}},
            {tr("Performance"), {{"view-distance","View distance","32","Maximum view distance in chunks.",5,128},
                {"tick-distance","Simulation distance","4","Tick distance in chunks.",4,12},
                {"player-idle-timeout","Idle timeout","30","Minutes before an inactive player is disconnected.",0,1440},
                {"max-threads","Maximum worker threads","8","Use zero to let Bedrock choose.",0,1024}}},
            {tr("World"), {{"level-name","World directory","Bedrock level","Existing or new directory below worlds."},
                {"level-seed","World seed","","Applied when creating a world."},
                {"default-player-permission-level","New-player permission","member","Permission level for new players.",0,0,{"visitor","member","operator"}},
                {"texturepack-required","Require resource packs","false","Ask clients to accept the selected packs.",0,0,{"true","false"}}}}
        };
        for (const auto &[group, fields] : groups) {
            auto *container = new QWidget;
            auto *form = new QFormLayout(container);
            for (const auto &property : fields) {
                const auto name = QString::fromLatin1(property.key);
                const auto value = properties.value(name, QString::fromLatin1(property.defaultValue));
                QWidget *widget = nullptr;
                std::function<void()> reset;
                if (!property.choices.isEmpty()) {
                    auto *input = new QComboBox;
                    input->addItems(property.choices);
                    if (!property.choices.contains(value)) input->addItem(value);
                    input->setCurrentText(value);
                    inputs.insert(name, [input] { return input->currentText(); });
                    reset = [input, property] { input->setCurrentText(QString::fromLatin1(property.defaultValue)); };
                    widget = input;
                } else if (property.maximum > 0) {
                    auto *input = new QSpinBox;
                    input->setRange(property.minimum, property.maximum);
                    input->setValue(value.toInt());
                    inputs.insert(name, [input] { return QString::number(input->value()); });
                    reset = [input, property] { input->setValue(QByteArray(property.defaultValue).toInt()); };
                    widget = input;
                } else {
                    auto *input = new QLineEdit(value);
                    inputs.insert(name, [input] { return input->text(); });
                    reset = [input, property] { input->setText(QString::fromLatin1(property.defaultValue)); };
                    widget = input;
                }
                initial.insert(name, inputs.value(name)());
                widget->setToolTip(tr("%1 Default %2. Applies on restart.").arg(property.explanation, property.defaultValue));
                auto *row = new QHBoxLayout;
                row->addWidget(widget, 1);
                auto *resetButton = new ActionButton(tr("Reset"));
                row->addWidget(resetButton);
                connect(resetButton, &QPushButton::clicked, &dialog, reset);
                form->addRow(QString::fromLatin1(property.title), row);
            }
            auto *scroll = new QScrollArea;
            scroll->setWidgetResizable(true);
            scroll->setWidget(container);
            tabs->addTab(scroll, group);
        }
    }
    const int rawTab = tabs->addTab(rawPage, tr("Raw text"));
    const auto gather = [&] {
        ServerProperties changes;
        for (auto it = inputs.constBegin(); it != inputs.constEnd(); ++it) {
            const auto value = it.value()();
            if (value != initial.value(it.key())) changes.insert(it.key(), value);
        }
        return changes;
    };
    connect(tabs, &QTabWidget::currentChanged, &dialog, [&](int index) {
        if (index != rawTab || !structured) return;
        const auto changes = gather();
        if (changes.isEmpty()) return;
        raw->setPlainText(QString::fromUtf8(content::patchProperties(rawText(*raw, file.original), changes)));
        for (auto it = inputs.constBegin(); it != inputs.constEnd(); ++it) initial[it.key()] = it.value()();
    });
    auto *status = label(tr("Save applies offline. Unknown properties and comments are retained."), "caption");
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!selected || selected->busy()) { status->setText(tr("Stop the selected server before saving.")); return; }
        auto updated = rawText(*raw, file.original);
        if (structured && tabs->currentIndex() != rawTab)
            updated = content::patchProperties(updated, gather());
        if (updated == file.original) { status->setText(tr("No unsaved changes.")); return; }
        const auto error = content::validateConfig(relative, updated);
        if (!error.isEmpty()) { status->setText(error); return; }
        if (structured) {
            const auto newProps = content::properties(updated);
            const auto previous = content::properties(file.original);
            for (const auto &key : {"server-port", "server-portv6"}) {
                if (!newProps.contains(key) || newProps.value(key) == previous.value(key)) continue;
                const int port = newProps.value(key).toInt();
                for (const auto *other : manager_.servers()) {
                    if (other == selected || (other->definition().port != port && other->definition().ipv6Port != port)) continue;
                    status->setText(tr("Port %1 is already configured for %2.").arg(port).arg(other->definition().name));
                    return;
                }
            }
        }
        QDialog review(&dialog);
        review.setWindowTitle(tr("Review configuration changes"));
        review.resize(800, 490);
        auto *reviewLayout = new QVBoxLayout(&review);
        auto *pair = new QHBoxLayout;
        for (const auto &data : {file.original, updated}) {
            auto *text = new QPlainTextEdit(content::maskedPreview(data));
            text->setReadOnly(true);
            text->setAccessibleName(data == file.original ? tr("Before") : tr("After"));
            auto *column = new QVBoxLayout;
            column->addWidget(label(text->accessibleName(), "section"));
            column->addWidget(text);
            pair->addLayout(column, 1);
        }
        reviewLayout->addLayout(pair);
        auto *confirm = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        reviewLayout->addWidget(confirm);
        connect(confirm, &QDialogButtonBox::accepted, &review, &QDialog::accept);
        connect(confirm, &QDialogButtonBox::rejected, &review, &QDialog::reject);
        if (review.exec() != QDialog::Accepted) return;
        buttons->setEnabled(false);
        status->setText(tr("Saving with backup…"));
        auto *watcher = new QFutureWatcher<QString>(&dialog);
        connect(watcher, &QFutureWatcher<QString>::finished, &dialog, [&, watcher] {
            const auto result = watcher->result();
            watcher->deleteLater();
            if (result.isEmpty()) dialog.accept();
            else { status->setText(result); buttons->setEnabled(true); }
        });
        watcher->setFuture(QtConcurrent::run([def, relative, file, updated] { return content::commitConfig(def, relative, file, updated); }));
    });
    if (dialog.exec() == QDialog::Accepted) {
        server_->setText(tr("%1 · configuration saved. Restart required.").arg(def.name));
        SoundManager::feedback(this, "content/saved");
    }
}
