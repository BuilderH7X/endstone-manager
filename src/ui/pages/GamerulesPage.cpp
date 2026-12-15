#include "ui/pages/GamerulesPage.hpp"
#include "services/Gamerules.hpp"
#include "ui/components/Controls.hpp"
#include "ui/components/WorkspaceKit.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <iterator>

namespace {
constexpr const auto &rules = gameruleDefinitions;
constexpr auto ruleCount = static_cast<int>(std::size(rules));

int indexForRule(const QString &id)
{
    for (int i = 0; i < ruleCount; ++i) {
        if (id.compare(QLatin1String(rules[i].id), Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}
}

GamerulesPage::GamerulesPage(ServerManager &manager, QWidget *parent)
    : QWidget(parent), manager_(manager)
{
    setObjectName("pageRoot");
    setAttribute(Qt::WA_StyledBackground);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 6, 4, 12);
    layout->setSpacing(10);

    offlineNotice_ = new InlineNotice(NoticeTone::Info);
    offlineNotice_->setObjectName("gamerulesOfflineNotice");
    layout->addWidget(offlineNotice_);

    auto *toolbar = new QHBoxLayout;
    toolbar->setSpacing(8);
    search_ = new QLineEdit;
    search_->setObjectName("gamerulesSearchInput");
    search_->setAccessibleName(tr("Search game rules"));
    search_->setPlaceholderText(tr("Search Bedrock game rules (name, category, description)…"));
    categoryFilter_ = new QComboBox;
    categoryFilter_->setObjectName("gamerulesCategoryFilter");
    categoryFilter_->addItem(tr("All categories"), QString{});
    categoryFilter_->addItem(tr("World"), QStringLiteral("World"));
    categoryFilter_->addItem(tr("Players"), QStringLiteral("Players"));
    categoryFilter_->addItem(tr("Mobs"), QStringLiteral("Mobs"));
    categoryFilter_->addItem(tr("Combat"), QStringLiteral("Combat"));
    refresh_ = new ActionButton(tr("Read live values"), "restart", true);
    refresh_->setObjectName("gamerulesRefreshButton");
    toolbar->addWidget(search_, 1);
    toolbar->addWidget(categoryFilter_);
    toolbar->addWidget(refresh_);
    layout->addLayout(toolbar);

    table_ = new QTableWidget(ruleCount, 4);
    table_->setObjectName("gamerulesTable");
    table_->setHorizontalHeaderLabels({tr("Rule"), tr("Category"), tr("Current value"), tr("State")});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    observed_.fill(QString{}, ruleCount);
    states_.fill(RuleState::Unknown, ruleCount);

    for (int row = 0; row < ruleCount; ++row) {
        auto *titleItem = new QTableWidgetItem(QStringLiteral("%1 (%2)").arg(tr(rules[row].title), QString::fromLatin1(rules[row].id)));
        table_->setItem(row, 0, titleItem);
        table_->setItem(row, 1, new QTableWidgetItem(tr(rules[row].category)));
        table_->setItem(row, 2, new QTableWidgetItem);
        table_->setItem(row, 3, new QTableWidgetItem);
    }
    layout->addWidget(table_, 1);

    auto *detailBox = new QFrame;
    detailBox->setObjectName("card");
    auto *detailLayout = new QVBoxLayout(detailBox);
    detailLayout->setContentsMargins(14, 10, 14, 10);
    detailLayout->setSpacing(8);
    description_ = label({}, "caption");
    description_->setWordWrap(true);
    detailLayout->addWidget(description_);

    auto *edit = new QHBoxLayout;
    boolean_ = new QComboBox;
    boolean_->setObjectName("gamerulesBoolInput");
    boolean_->addItem(tr("Off (false)"), "false");
    boolean_->addItem(tr("On (true)"), "true");
    boolean_->setAccessibleName(tr("New boolean game rule value"));
    number_ = new QSpinBox;
    number_->setObjectName("gamerulesIntInput");
    number_->setAccessibleName(tr("New numeric game rule value"));
    apply_ = new ActionButton(tr("Review and apply…"), "configuration", true);
    apply_->setObjectName("gamerulesApplyButton");
    edit->addWidget(boolean_);
    edit->addWidget(number_);
    edit->addWidget(apply_);
    edit->addStretch();
    detailLayout->addLayout(edit);

    status_ = label({}, "caption");
    status_->setWordWrap(true);
    detailLayout->addWidget(status_);
    layout->addWidget(detailBox);

    timeout_.setSingleShot(true);
    timeout_.setInterval(3000);
    connect(&timeout_, &QTimer::timeout, this, [this] {
        if (pending_ < 0) return;
        const bool setting = !expected_.isEmpty();
        states_[pending_] = RuleState::Failed;
        if (!setting) observed_[pending_].clear();
        pending_ = -1;
        expected_.clear();
        if (batch_ && next_ < ruleCount) query(next_++);
        else {
            batch_ = false;
            status_->setText(setting ? tr("The server did not confirm the requested game rule change within 3 seconds.")
                                     : tr("Some game rules did not return a reading and remain marked Failed/Unknown."));
            updateControls();
        }
    });

    connect(&manager_, &ServerManager::activeChanged, this, &GamerulesPage::clear);
    connect(&manager_, &ServerManager::activityChanged, this, [this] {
        if (owner_ && (owner_ != manager_.active() || owner_->state() != ServerProcess::State::Online
                       || owner_->session() != session_)) {
            clear();
        } else {
            updateControls();
        }
    });
    connect(table_, &QTableWidget::currentCellChanged, this, &GamerulesPage::updateControls);
    connect(search_, &QLineEdit::textChanged, this, &GamerulesPage::filter);
    connect(categoryFilter_, &QComboBox::currentIndexChanged, this, &GamerulesPage::filter);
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

void GamerulesPage::setAppearance(const Theme &theme, bool animated)
{
    theme_ = theme;
    animated_ = animated;
    if (offlineNotice_) offlineNotice_->setAppearance(theme, animated);
    for (auto *btn : {refresh_, apply_}) {
        if (btn) btn->setAppearance(theme, animated);
    }
}

QString GamerulesPage::stateLabel(RuleState state)
{
    switch (state) {
    case RuleState::Unknown: return tr("Unknown");
    case RuleState::Offline: return tr("Offline");
    case RuleState::Unsupported: return tr("Unsupported");
    case RuleState::Pending: return tr("Pending…");
    case RuleState::Confirmed: return tr("Confirmed");
    case RuleState::Applied: return tr("Applied");
    case RuleState::Failed: return tr("Failed");
    }
    return tr("Unknown");
}

void GamerulesPage::clear()
{
    if (owner_) disconnect(owner_, &ServerProcess::logsChanged, this, &GamerulesPage::receive);
    owner_.clear();
    session_ = 0;
    timeout_.stop();
    observed_.fill(QString{}, ruleCount);
    pending_ = next_ = -1;
    expected_.clear();
    batch_ = false;
    const auto *server = manager_.active();
    const bool supported = server && gamerulesSupported(server->definition());
    const bool online = server && server->state() == ServerProcess::State::Online;
    if (!server) {
        states_.fill(RuleState::Unknown, ruleCount);
        status_->setText(tr("Select an Endstone server to manage Bedrock game rules."));
    } else if (!supported) {
        states_.fill(RuleState::Unsupported, ruleCount);
        status_->setText(tr("Game rule live readback requires a running Endstone server."));
    } else if (!online) {
        states_.fill(RuleState::Offline, ruleCount);
        status_->setText(tr("Server is offline. Start it to read and apply Bedrock game rules."));
    } else {
        states_.fill(RuleState::Unknown, ruleCount);
        status_->setText(tr("Click Read live values to query current game rules from the running server."));
    }
    updateControls();
}

void GamerulesPage::updateControls()
{
    auto *server = manager_.active();
    const bool supported = server && gamerulesSupported(server->definition());
    const bool online = server && server->state() == ServerProcess::State::Online && supported;

    if (!server) {
        offlineNotice_->setNotice(NoticeTone::Muted, tr("No server selected"),
            tr("Select a managed server in the sidebar to inspect world game rules."));
        offlineNotice_->clearActions();
        offlineNotice_->show();
    } else if (!supported) {
        offlineNotice_->setNotice(NoticeTone::Warning, tr("Live Game Rules unavailable for this runtime"),
            gamerulesUnavailableReason(server->definition(), server->state() == ServerProcess::State::Online));
        offlineNotice_->clearActions();
        offlineNotice_->show();
    } else if (!online) {
        offlineNotice_->setNotice(NoticeTone::Info, tr("Server offline — live confirmation required"),
            gamerulesUnavailableReason(server->definition(), false));
        offlineNotice_->setActions(server->canStart() ? tr("Start server") : QString{}, [this] {
            if (startServer) startServer();
            else if (auto *srv = manager_.active(); srv && srv->canStart()) srv->start();
        });
        offlineNotice_->show();
    } else {
        offlineNotice_->hide();
    }

    for (int row = 0; row < ruleCount; ++row) {
        const auto value = observed_.value(row);
        table_->item(row, 2)->setText(value.isEmpty() ? tr("—") : value);
        table_->item(row, 3)->setText(stateLabel(states_.value(row, RuleState::Unknown)));
    }
    const auto row = table_->currentRow();
    const bool valid = row >= 0 && !table_->isRowHidden(row);
    const bool numeric = valid && rules[row].maximum >= 0;
    const auto previous = observed_.value(row);
    description_->setText(valid ? QStringLiteral("%1 (%2) — %3").arg(tr(rules[row].title), QString::fromLatin1(rules[row].id), tr(rules[row].description)) : QString{});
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
    const auto catFilter = categoryFilter_->currentData().toString();
    for (int row = 0; row < ruleCount; ++row) {
        const bool catMatches = catFilter.isEmpty() || QLatin1String(rules[row].category) == catFilter;
        const bool textMatches = needle.isEmpty()
            || table_->item(row, 0)->text().contains(needle, Qt::CaseInsensitive)
            || QLatin1String(rules[row].category).contains(needle, Qt::CaseInsensitive)
            || tr(rules[row].description).contains(needle, Qt::CaseInsensitive);
        table_->setRowHidden(row, !(catMatches && textMatches));
    }
    updateControls();
}

void GamerulesPage::query(int row, const QString &expected)
{
    if (!owner_ || owner_->session() != session_) { clear(); return; }
    pending_ = row;
    expected_ = expected;
    states_[row] = RuleState::Pending;
    sequence_ = owner_->sequence();
    if (!owner_->submitCommand("gamerule " + QString::fromLatin1(rules[row].id))) {
        states_[row] = RuleState::Failed;
        pending_ = -1;
        batch_ = false;
        status_->setText(tr("The server console did not accept the game rule query."));
    } else {
        timeout_.start();
        status_->setText(tr("Querying %1 from running server…").arg(QLatin1String(rules[row].id)));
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
        const bool setting = !expected_.isEmpty();
        const bool confirmed = !setting || expected_ == *reading;
        observed_[pending_] = *reading;
        states_[pending_] = setting ? (confirmed ? RuleState::Applied : RuleState::Failed) : RuleState::Confirmed;
        pending_ = -1;
        expected_.clear();
        timeout_.stop();
        if (batch_ && next_ < ruleCount) query(next_++);
        else {
            batch_ = false;
            status_->setText(setting
                ? (confirmed ? tr("Game rule change verified by live server readback.")
                             : tr("Server readback did not match the requested value."))
                : tr("Confirmed game rule values read from the running server."));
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
        tr("Change %1 (%2) from %3 to %4?\n%5").arg(tr(rules[row].title), id, previous, value, tr(rules[row].description)),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes || !owner_ || owner_ != server || owner_->session() != session
        || observed_.value(row) != previous || pending_ >= 0) return;
    states_[row] = RuleState::Pending;
    updateControls();
    if (!owner_->submitCommand("gamerule " + id + ' ' + value)) {
        states_[row] = RuleState::Failed;
        status_->setText(tr("The server console did not accept the game rule change."));
        updateControls();
        return;
    }
    query(row, value);
}

int GamerulesPage::ruleCountForTesting() const
{
    return ruleCount;
}

GamerulesPage::RuleState GamerulesPage::stateForRuleForTesting(const QString &id) const
{
    const int idx = indexForRule(id);
    return idx >= 0 ? states_.value(idx, RuleState::Unknown) : RuleState::Unsupported;
}

QString GamerulesPage::valueForRuleForTesting(const QString &id) const
{
    const int idx = indexForRule(id);
    return idx >= 0 ? observed_.value(idx) : QString{};
}

bool GamerulesPage::applyLiveReadingForTesting(const QString &serverId, quint64 session, const QString &ruleId, const QString &line)
{
    auto *active = manager_.active();
    if (!active || active->definition().id != serverId || session == 0)
        return false;
    if (owner_ && (owner_ != active || session_ != session))
        return false;
    const int idx = indexForRule(ruleId);
    if (idx < 0) return false;
    const auto parsed = parseGameruleReading(line, ruleId);
    if (!parsed) return false;
    const int max = rules[idx].maximum;
    bool numeric = false;
    const int num = parsed->toInt(&numeric);
    if ((max >= 0 && (!numeric || num < 0 || num > max))
        || (max < 0 && *parsed != "true" && *parsed != "false"))
        return false;
    observed_[idx] = *parsed;
    states_[idx] = RuleState::Confirmed;
    updateControls();
    return true;
}
