#include "ui/pages/ConsoleView.hpp"

#include <QPainter>
#include <QListView>
#include <QTextLayout>
#include <algorithm>
#include <cmath>

int ConsoleModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(entries_.size());
}

QVariant ConsoleModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || (role != Qt::DisplayRole && role != Qt::AccessibleTextRole && role != Qt::ToolTipRole))
        return {};
    const auto value = at(index.row());
    return value ? QVariant(value->message) : QVariant{};
}

LogPtr ConsoleModel::at(int row) const
{
    return row >= 0 && row < rowCount() ? entries_[row] : LogPtr{};
}

void ConsoleModel::replace(std::deque<LogPtr> entries)
{
    beginResetModel();
    entries_ = std::move(entries);
    endResetModel();
}

void ConsoleModel::append(const QList<LogPtr> &entries)
{
    if (entries.isEmpty())
        return;
    const int first = rowCount();
    beginInsertRows({}, first, first + static_cast<int>(entries.size()) - 1);
    entries_.insert(entries_.end(), entries.begin(), entries.end());
    endInsertRows();
}

void ConsoleModel::expire(quint64 sequence)
{
    const auto boundary = std::lower_bound(entries_.begin(), entries_.end(), sequence,
        [](const LogPtr &entry, quint64 id) { return entry->sequence < id; });
    if (boundary != entries_.begin()) {
        beginRemoveRows({}, 0, static_cast<int>(boundary - entries_.begin()) - 1);
        entries_.erase(entries_.begin(), boundary);
        endRemoveRows();
    }
}

int ConsoleModel::rowFor(quint64 sequence) const
{
    const auto selected = std::lower_bound(entries_.begin(), entries_.end(), sequence,
        [](const LogPtr &entry, quint64 id) { return entry->sequence < id; });
    return selected == entries_.end() ? rowCount() - 1 : static_cast<int>(selected - entries_.begin());
}

QColor ConsoleDelegate::levelColor(LogLevel level, LogCategory category) const
{
    if (category == LogCategory::Chat)
        return preferences.colors.value("chat", theme.info);
    switch (level) {
    case LogLevel::Trace:
    case LogLevel::Debug: return preferences.colors.value("debug", QColor{"#9b8de3"});
    case LogLevel::Info: return preferences.colors.value("info", theme.accent);
    case LogLevel::Warning: return preferences.colors.value("warning", theme.warning);
    case LogLevel::Error:
    case LogLevel::Fatal: return preferences.colors.value("error", theme.error);
    case LogLevel::Unknown: return theme.muted;
    }
    Q_UNREACHABLE();
}

QString ConsoleDelegate::prefix(const LogEntry &entry, int &timeLength) const
{
    QString result;
    if (preferences.timestamps)
        result = entry.time.toString("HH:mm:ss.zzz") + QStringLiteral("  ");
    timeLength = static_cast<int>(result.size());
    if (preferences.levels)
        result += levelName(entry.level).leftJustified(7) + QStringLiteral("  ");
    return result;
}

namespace {
constexpr std::size_t kStyleCacheLimit = 512;

int layoutLines(QTextLayout &layout, int width, bool wrap)
{
    QTextOption options;
    options.setWrapMode(wrap ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
    options.setTextDirection(Qt::LeftToRight);
    layout.setTextOption(options);
    int height = 0;
    layout.beginLayout();
    for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(qMax(40, width));
        line.setPosition(QPointF(0, height));
        height += static_cast<int>(std::ceil(line.height()));
        if (height > 280)
            break;
    }
    layout.endLayout();
    return height;
}
}

void ConsoleDelegate::clearStyleCache() const
{
    styleLru_.clear();
    styleIndex_.clear();
    cachedFontHeight_ = -1;
}

const StyledLog &ConsoleDelegate::cachedStyled(const LogEntry &entry, bool ansi, bool minecraft) const
{
    const StyleCacheKey key{entry.sequence, ansi, minecraft};
    const quint64 lookup = entry.sequence ^ (ansi ? 0x9e3779b97f4a7c15ULL : 0ULL) ^ (minecraft ? 0xbf58476d1ce4e5b9ULL : 0ULL);
    auto it = styleIndex_.find(lookup);
    if (it != styleIndex_.end() && it.value()->key == key) {
        styleLru_.splice(styleLru_.begin(), styleLru_, it.value());
        return styleLru_.front().styled;
    }
    if (it != styleIndex_.end()) {
        styleLru_.erase(it.value());
        styleIndex_.erase(it);
    }
    if (styleLru_.size() >= kStyleCacheLimit) {
        const auto &back = styleLru_.back().key;
        const quint64 backLookup = back.sequence ^ (back.ansi ? 0x9e3779b97f4a7c15ULL : 0ULL) ^ (back.minecraft ? 0xbf58476d1ce4e5b9ULL : 0ULL);
        styleIndex_.remove(backLookup);
        styleLru_.pop_back();
    }
    styleLru_.push_front(CachedStyledLog{key, terminalText(QStringView(entry.raw).left(2048), ansi, minecraft)});
    styleIndex_.insert(lookup, styleLru_.begin());
    return styleLru_.front().styled;
}

int ConsoleDelegate::cachedFontHeight() const
{
    if (cachedFontHeight_ < 0 || cachedFont_ != consoleFont) {
        cachedFont_ = consoleFont;
        cachedFontHeight_ = QFontMetrics(consoleFont).height();
    }
    return cachedFontHeight_;
}

QSize ConsoleDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const int height = cachedFontHeight() + preferences.lineSpacing;
    const auto entry = static_cast<const ConsoleModel *>(index.model())->at(index.row());
    if (!entry || !preferences.wrap)
        return {qMax(1, option.rect.width()), height};
    int time = 0;
    const auto &clean = cachedStyled(*entry, false, preferences.minecraft).text;
    QTextLayout layout(prefix(*entry, time) + clean, consoleFont);
    const auto *view = qobject_cast<const QListView *>(parent());
    const int width = view ? view->viewport()->width() : option.rect.width();
    return {width, qMax(height, layoutLines(layout, width - 16, true) + preferences.lineSpacing)};
}

void ConsoleDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto entry = static_cast<const ConsoleModel *>(index.model())->at(index.row());
    if (!entry)
        return;
    painter->save();
    painter->setClipRect(option.rect);
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    if (selected)
        painter->fillRect(option.rect, theme.selection);
    else if (index.row() % 2)
        painter->fillRect(option.rect, QColor(theme.text.red(), theme.text.green(), theme.text.blue(), 4));
    const auto &styled = cachedStyled(*entry, preferences.ansi, preferences.minecraft);
    int timeLength = 0;
    const auto lead = prefix(*entry, timeLength);
    const int leadLength = static_cast<int>(lead.size());
    QString text = lead + styled.text;
    if (entry->raw.size() > 2048)
        text += QStringLiteral(" …");
    QTextLayout layout(text, consoleFont);
    QList<QTextLayout::FormatRange> formats;
    QTextCharFormat normal, timestamp, severity;
    const bool light = theme.console.lightness() > 140;
    normal.setForeground(preferences.colors.value("text", light ? theme.text : QColor{"#cdd2dc"}));
    timestamp.setForeground(preferences.colors.value("timestamp", light ? theme.muted : QColor{"#87919e"}));
    severity.setForeground(levelColor(entry->level, entry->category));
    severity.setFontWeight(QFont::DemiBold);
    formats.append({0, timeLength, timestamp});
    formats.append({timeLength, leadLength - timeLength, severity});
    // Each character receives one style, with search highlights overriding its background.
    auto changes = query.positions(styled.text);
    int offset = 0, run = 0, match = 0;
    const int total = static_cast<int>(styled.text.size());
    while (offset < total) {
        int end = total;
        QTextCharFormat format = normal;
        while (run < styled.styles.size() && styled.styles[run].offset + styled.styles[run].length <= offset)
            ++run;
        if (run < styled.styles.size()) {
            const auto &style = styled.styles[run];
            if (style.offset > offset)
                end = qMin(end, style.offset);
            else {
                end = qMin(end, style.offset + style.length);
                if (style.foreground.isValid()) format.setForeground(style.foreground);
                if (style.background.isValid()) format.setBackground(style.background);
                if (style.bold) format.setFontWeight(QFont::Bold);
                format.setFontItalic(style.italic);
                format.setFontUnderline(style.underline);
                format.setFontStrikeOut(style.strike);
            }
        }
        while (match < changes.size() && changes[match].first + changes[match].second <= offset)
            ++match;
        if (match < changes.size()) {
            const auto [begin, length] = changes[match];
            if (begin > offset)
                end = qMin(end, begin);
            else {
                end = qMin(end, begin + length);
                format.setBackground(theme.warning);
                format.setForeground(QColor{"#141311"});
            }
        }
        formats.append({leadLength + offset, end - offset, format});
        offset = end;
    }
    layout.setFormats(formats);
    layoutLines(layout, option.rect.width() - 16, preferences.wrap);
    layout.draw(painter, QPoint(option.rect.x() + 8, option.rect.y() + preferences.lineSpacing / 2));
    painter->restore();
}
