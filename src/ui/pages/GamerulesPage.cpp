#include "ui/pages/GamerulesPage.hpp"
#include "services/Gamerules.hpp"
#include "ui/components/Controls.hpp"

#include <QComboBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <iterator>

namespace {
struct Rule {
    const char *id;
    const char *category;
    const char *description;
    int maximum = -1;
};
constexpr Rule rules[]{
    {"dodaylightcycle", QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows the day and night cycle to progress.")},
    {"doweathercycle", QT_TRANSLATE_NOOP("GamerulesPage", "World"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Allows the weather to change naturally.")},
    {"keepinventory", QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Players retain their inventory after death.")},
    {"domobloot", QT_TRANSLATE_NOOP("GamerulesPage", "Mobs"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Controls item drops from mobs.")},
    {"spawnradius", QT_TRANSLATE_NOOP("GamerulesPage", "Players"),
        QT_TRANSLATE_NOOP("GamerulesPage", "Radius in blocks around the world spawn point."), 128}
};
constexpr auto ruleCount = static_cast<int>(std::size(rules));
}

GamerulesPage::GamerulesPage(ServerManager &manager) : manager_(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(26, 20, 26, 20);
    layout->addWidget(label(tr("Game Rules"), "heading"));
    auto *toolbar = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setAccessibleName(tr("Search game rules"));
    search_->setPlaceholderText(tr("Search game rules"));
    refresh_ = new ActionButton(tr("Read current values"), "refresh");
    toolbar->addWidget(search_, 1);
    toolbar->addWidget(refresh_);
    layout->addLayout(toolbar);
    table_ = new QTableWidget(ruleCount, 3);
    table_->setHorizontalHeaderLabels({tr("Rule"), tr("Category"), tr("Current value")});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for (int row = 0; row < ruleCount; ++row) {
        table_->setItem(row, 0, new QTableWidgetItem(QString::fromLatin1(rules[row].id)));
        table_->setItem(row, 1, new QTableWidgetItem(tr(rules[row].category)));
        table_->setItem(row, 2, new QTableWidgetItem);
        observed_.append(QString{});
    }
    layout->addWidget(table_, 1);
    description_ = label({}, "caption");
    description_->setWordWrap(true);
    layout->addWidget(description_);
    auto *edit = new QHBoxLayout;
    boolean_ = new QComboBox;
    boolean_->addItem(tr("Off"), "false");
    boolean_->addItem(tr("On"), "true");
    boolean_->setAccessibleName(tr("New game rule value"));
    number_ = new QSpinBox;
    number_->setAccessibleName(tr("New game rule value"));
    apply_ = new ActionButton(tr("Review and apply…"), "configuration");
    edit->addWidget(boolean_);
    edit->addWidget(number_);
    edit->addWidget(apply_);
    edit->addStretch();
    layout->addLayout(edit);
    status_ = label({}, "caption");
    status_->setWordWrap(true);
    layout->addWidget(status_);
    timeout_.setSingleShot(true);
    timeout_.setInterval(3000);
    connect(&timeout_, &QTimer::timeout, this, [this] {
        if (pending_ < 0) return;
        observed_[pending_].clear();
        const bool setting = !expected_.isEmpty();
        pending_ = -1;
        expected_.clear();
        if (batch_ && next_ < ruleCount) query(next_++);
        else {
            batch_ = false;
            status_->setText(setting ? tr("The server did not verify the change.") : tr("Unconfirmed values are unavailable."));
            updateControls();
        }
    });
    connect(&manager_, &ServerManager::activeChanged, this, &GamerulesPage::clear);
    connect(&manager_, &ServerManager::activityChanged, this, [this] {
        if (owner_ && (owner_ != manager_.active() || owner_->state() != ServerProcess::State::Online
            || owner_->session() != session_)) clear();
        else updateControls();
    });
    connect(table_, &QTableWidget::currentCellChanged, this, &GamerulesPage::updateControls);
    connect(search_, &QLineEdit::textChanged, this, &GamerulesPage::filter);
    connect(refresh_, &QPushButton::clicked, this, [this] {
        clear();
        auto *server = manager_.active();
        if (!server || !gamerulesSupported(server->definition()) || server->state() != ServerProcess::State::Online) return;
        owner_ = server;
        session_ = server->session();
        connect(server, &ServerProcess::logsChanged, this, &GamerulesPage::receive);
        batch_ = true;
        next_ = 1;
        query(0);
    });
    connect(apply_, &QPushButton::clicked, this, &GamerulesPage::apply);
    table_->selectRow(0);
    clear();
}

void GamerulesPage::clear()
{
    if (owner_) disconnect(owner_, &ServerProcess::logsChanged, this, &GamerulesPage::receive);
    owner_.clear();
    timeout_.stop();
    observed_.fill(QString{});
    pending_ = next_ = -1;
    expected_.clear();
    batch_ = false;
    status_->setText(tr("Read the current rules from a running Endstone 0.11.17 server with Bedrock 26.70."));
    updateControls();
}

void GamerulesPage::updateControls()
{
    const auto *server = manager_.active();
    const bool online = server && server->state() == ServerProcess::State::Online && gamerulesSupported(server->definition());
    for (int row = 0; row < ruleCount; ++row) {
        const auto value = observed_.value(row);
        table_->item(row, 2)->setText(value.isEmpty() ? tr("Unavailable") : value);
    }
    const auto row = table_->currentRow();
    const bool valid = row >= 0 && !table_->isRowHidden(row);
    const bool numeric = valid && rules[row].maximum >= 0;
    const auto previous = observed_.value(row);
    description_->setText(valid ? tr(rules[row].description) : QString{});
    number_->setVisible(numeric);
    boolean_->setVisible(valid && !numeric);
    const int shown = valid ? row : -1;
    if (shownRow_ != shown || shownValue_ != previous) {
        shownRow_ = shown;
        shownValue_ = previous;
        if (numeric) {
            number_->setRange(0, rules[row].maximum);
            number_->setValue(previous.toInt());
        } else if (valid) {
            boolean_->setCurrentIndex(previous == "true" ? 1 : 0);
        }
    }
    const bool editable = online && owner_ == server && pending_ < 0 && valid && !previous.isEmpty();
    number_->setEnabled(editable);
    boolean_->setEnabled(editable);
    apply_->setEnabled(editable);
    refresh_->setEnabled(online && pending_ < 0);
}

void GamerulesPage::filter()
{
    const auto needle = search_->text().trimmed();
    for (int row = 0; row < ruleCount; ++row)
        table_->setRowHidden(row, !table_->item(row, 0)->text().contains(needle, Qt::CaseInsensitive)
            && !table_->item(row, 1)->text().contains(needle, Qt::CaseInsensitive)
            && !tr(rules[row].description).contains(needle, Qt::CaseInsensitive));
    updateControls();
}

void GamerulesPage::query(int row, const QString &expected)
{
    if (!owner_ || owner_->session() != session_) { clear(); return; }
    pending_ = row;
    expected_ = expected;
    sequence_ = owner_->sequence();
    if (!owner_->submitCommand("gamerule " + QString::fromLatin1(rules[row].id))) {
        pending_ = -1;
        batch_ = false;
        status_->setText(tr("The server console did not accept the query."));
    } else {
        timeout_.start();
        status_->setText(tr("Waiting for the server to report %1…").arg(QLatin1String(rules[row].id)));
    }
    updateControls();
}

void GamerulesPage::receive()
{
    if (pending_ < 0 || !owner_ || owner_->session() != session_) return;
    for (auto item = owner_->logs().rbegin(); item != owner_->logs().rend() && (*item)->sequence > sequence_; ++item) {
        const auto &line = **item;
        if (line.session != session_ || line.source != "OUT") continue;
        const auto reading = parseGameruleReading(line.raw, QString::fromLatin1(rules[pending_].id));
        if (!reading) continue;
        const int max = rules[pending_].maximum;
        bool numeric = false;
        const auto value = reading->toInt(&numeric);
        if ((max >= 0 && (!numeric || value < 0 || value > max))
            || (max < 0 && *reading != "true" && *reading != "false")) continue;
        const auto confirmed = expected_.isEmpty() || expected_ == *reading;
        observed_[pending_] = *reading;
        pending_ = -1;
        expected_.clear();
        timeout_.stop();
        if (batch_ && next_ < ruleCount) query(next_++);
        else {
            batch_ = false;
            status_->setText(confirmed ? tr("Values read from the server.") : tr("The server reported a different value."));
            updateControls();
        }
        return;
    }
}

void GamerulesPage::apply()
{
    const auto row = table_->currentRow();
    if (!apply_->isEnabled() || row < 0 || !owner_) return;
    const auto value = rules[row].maximum >= 0 ? QString::number(number_->value()) : boolean_->currentData().toString();
    if (value == observed_.value(row)) return;
    const auto id = QString::fromLatin1(rules[row].id);
    auto *server = owner_.data();
    const auto session = session_;
    const auto previous = observed_.value(row);
    const auto answer = QMessageBox::question(this, tr("Change game rule"),
        tr("Change %1 from %2 to %3?\n%4").arg(id, previous, value, tr(rules[row].description)),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes || !owner_ || owner_ != server || owner_->session() != session
        || observed_.value(row) != previous || pending_ >= 0) return;
    if (!owner_->submitCommand("gamerule " + id + ' ' + value)) {
        status_->setText(tr("The server console did not accept the change."));
        return;
    }
    query(row, value);
}
