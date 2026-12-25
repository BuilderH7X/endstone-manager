#pragma once

#include "ui/themes/Theme.hpp"

#include <QStyledItemDelegate>

class QAbstractItemView;
class QProgressBar;
class QSlider;
class QWidget;

namespace controls {

/**
 * @brief Lightweight delegate giving QTableView/QTableWidget/QTreeWidget/QListWidget
 *        consistent hover tint, selected row surface + 3 px leading accent bar (RTL-aware),
 *        and crisp keyboard focus outline with zero per-row animation allocations.
 */
class InteractiveItemDelegate final : public QStyledItemDelegate {
public:
    explicit InteractiveItemDelegate(QObject *parent = nullptr);
    void setTheme(const Theme &theme);
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    Theme theme_ = Theme::make(false);
};

/**
 * @brief Installs or updates InteractiveItemDelegate on child item views under @p root.
 *
 * Skips consoleOutput and views that already carry a non-default custom delegate so
 * existing specialized rendering is never overridden.
 */
void enhanceTree(QWidget *root, const Theme &theme);

/**
 * @brief Attaches smooth visual interpolation to a determinate QProgressBar without
 *        ever altering QProgressBar::value() (indeterminate bars pass through natively).
 */
void attachSmoothProgress(QProgressBar *bar, const Theme &theme);

/**
 * @brief Styles a horizontal QSlider with LeviLamina-inspired rounded track, solid accent fill,
 *        glowing dark-bordered circular thumb, and animated hover (1.18x) / press (1.28x) scale.
 */
void attachLeviSlider(QSlider *slider, const Theme &theme);

/**
 * @brief Sets the standardized validation state property ("error", "warning", "valid", or "")
 *        on inputs/selectors and repolishes cleanly so interface.qss transitions apply.
 */
void setValidationState(QWidget *widget, const QString &state);

} // namespace controls
