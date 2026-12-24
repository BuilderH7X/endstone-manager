#pragma once

#include "console/ConsolePreferences.hpp"
#include "console/LogQuery.hpp"
#include "ui/themes/Theme.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QStyledItemDelegate>
#include <deque>
#include <list>

class ConsoleModel final : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    const std::deque<LogPtr> &entries() const { return entries_; }
    LogPtr at(int row) const;
    void replace(std::deque<LogPtr> entries);
    void append(const QList<LogPtr> &entries);
    void expire(quint64 sequence);
    int rowFor(quint64 sequence) const;

private:
    std::deque<LogPtr> entries_;
};

class ConsoleDelegate final : public QStyledItemDelegate {
public:
    explicit ConsoleDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void clearStyleCache() const;
    ConsolePreferences preferences;
    Theme theme = Theme::make(false);
    LogQuery query;
    QFont consoleFont;

private:
    struct StyleCacheKey {
        quint64 sequence = 0;
        bool ansi = false;
        bool minecraft = false;
        bool operator==(const StyleCacheKey &o) const
        {
            return sequence == o.sequence && ansi == o.ansi && minecraft == o.minecraft;
        }
    };
    struct StyleCacheHash {
        std::size_t operator()(const StyleCacheKey &k) const noexcept
        {
            return std::size_t(k.sequence * 1315423911ULL) ^ (std::size_t(k.ansi) << 1) ^ std::size_t(k.minecraft);
        }
    };
    struct CachedStyledLog {
        StyleCacheKey key;
        StyledLog styled;
    };
    const StyledLog &cachedStyled(const LogEntry &entry, bool ansi, bool minecraft) const;
    int cachedFontHeight() const;
    QColor levelColor(LogLevel level, LogCategory category) const;
    QString prefix(const LogEntry &entry, int &timeLength) const;

    mutable std::list<CachedStyledLog> styleLru_;
    mutable QHash<quint64, std::list<CachedStyledLog>::iterator> styleIndex_;
    mutable QFont cachedFont_;
    mutable int cachedFontHeight_ = -1;
};
