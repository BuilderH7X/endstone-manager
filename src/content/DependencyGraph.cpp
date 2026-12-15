#include "content/DependencyGraph.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QSet>
#include <algorithm>

namespace content {
namespace {
QString trD(const char *text)
{
    return QCoreApplication::translate("DependencyGraph", text);
}

QString stateLabel(GraphRelationState s)
{
    switch (s) {
    case GraphRelationState::Selected: return trD("Selected");
    case GraphRelationState::Installed: return trD("Installed");
    case GraphRelationState::Missing: return trD("Missing");
    case GraphRelationState::OptionalMissing: return trD("Optional (not installed)");
    case GraphRelationState::VersionConflict: return trD("Version mismatch");
    case GraphRelationState::ReverseDependent: return trD("Depends on selected");
    case GraphRelationState::Circular: return trD("Circular dependency");
    case GraphRelationState::Unsupported: return trD("Requires runtime check");
    }
    return {};
}
} // namespace

bool DependencyGraphModel::hasCircular() const
{
    return std::ranges::any_of(nodes, [](const DependencyNode &n) { return n.state == GraphRelationState::Circular; })
        || std::ranges::any_of(edges, [](const DependencyEdge &e) { return e.state == GraphRelationState::Circular; });
}

int DependencyGraphModel::missingCount() const
{
    int count = 0;
    for (const auto &n : nodes)
        if (n.state == GraphRelationState::Missing || n.state == GraphRelationState::VersionConflict)
            ++count;
    return count;
}

int DependencyGraphModel::reverseDependentCount() const
{
    int count = 0;
    for (const auto &n : nodes)
        if (n.tier < 0) ++count;
    return count;
}

QString DependencyGraphModel::plainTextSummary() const
{
    QStringList lines{QStringLiteral("%1 (%2)").arg(rootTitle, rootId)};
    for (const auto &edge : edges) {
        lines.append(QStringLiteral("  %1 -> %2 [%3] %4")
            .arg(edge.fromId, edge.toId, stateLabel(edge.state), edge.constraint));
    }
    for (const auto &w : warnings)
        lines.append(QStringLiteral("  ! %1").arg(w));
    return lines.join('\n');
}

DependencyGraphModel buildPluginDependencyGraph(const PluginInfo &selected, const QList<PluginInfo> &inventory, bool mods)
{
    DependencyGraphModel model;
    const auto keyFn = [mods](const QString &name) { return mods ? name.toCaseFolded() : pluginIdentity(name); };

    model.rootId = keyFn(selected.name);
    model.rootTitle = selected.name;
    model.nodes.append({model.rootId, selected.name, selected.version, GraphRelationState::Selected, 0});

    QHash<QString, int> byKey;
    for (int i = 0; i < inventory.size(); ++i)
        byKey.insert(keyFn(inventory[i].name), i);

    QSet<QString> addedNodes{model.rootId};
    const auto addNode = [&](const DependencyNode &n) {
        if (!addedNodes.contains(n.id)) {
            addedNodes.insert(n.id);
            model.nodes.append(n);
        }
    };

    // Reverse dependents (tier -1)
    for (const auto &cand : inventory) {
        const QString cKey = keyFn(cand.name);
        if (cKey == model.rootId) continue;
        for (const auto &dep : pluginDependencies(cand)) {
            if (!dep.optional && keyFn(dep.name) == model.rootId) {
                addNode({cKey, cand.name, cand.version, GraphRelationState::ReverseDependent, -1});
                model.edges.append({cand.name, selected.name, dep.constraint, GraphRelationState::ReverseDependent, false});
                break;
            }
        }
    }

    // Forward + transitive walk (detecting cycles up to depth 4)
    QSet<QString> activePath{model.rootId};
    const std::function<void(const PluginInfo &, int)> walk = [&](const PluginInfo &cur, int tier) {
        if (tier > 3) return;
        const QString fromName = cur.name;
        for (const auto &dep : pluginDependencies(cur)) {
            const QString dKey = keyFn(dep.name);
            if (dKey.isEmpty()) continue;

            if (activePath.contains(dKey)) {
                addNode({dKey + QStringLiteral("#cycle"), dep.name, {}, GraphRelationState::Circular, tier});
                model.edges.append({fromName, dep.name, dep.constraint, GraphRelationState::Circular, dep.optional});
                model.warnings.append(trD("Circular dependency detected via %1.").arg(dep.name));
                continue;
            }

            if (byKey.contains(dKey)) {
                const auto &target = inventory.at(byKey.value(dKey));
                const bool unusable = target.disabled || !target.error.isEmpty();
                const auto st = unusable ? GraphRelationState::Missing : GraphRelationState::Installed;
                addNode({dKey, target.name, target.version, st, tier});
                model.edges.append({fromName, target.name, dep.constraint, st, dep.optional});
                if (!unusable) {
                    activePath.insert(dKey);
                    walk(target, tier + 1);
                    activePath.remove(dKey);
                }
            } else {
                const auto st = dep.optional ? GraphRelationState::OptionalMissing : GraphRelationState::Missing;
                addNode({dKey, dep.name, {}, st, tier});
                model.edges.append({fromName, dep.name, dep.constraint, st, dep.optional});
            }
        }
        for (const auto &pkg : cur.packages) {
            const QString pkgId = QStringLiteral("py:") + pkg.toLower();
            addNode({pkgId, pkg, {}, GraphRelationState::Unsupported, tier});
            model.edges.append({fromName, pkg, trD("Python package"), GraphRelationState::Unsupported, false});
        }
    };
    walk(selected, 1);

    model.warnings.append(selected.warnings);
    if (!selected.error.isEmpty()) model.warnings.append(selected.error);
    return model;
}

DependencyGraphModel buildPackDependencyGraph(const Pack &selected, const QList<Pack> &inventory)
{
    DependencyGraphModel model;
    model.rootId = selected.uuid.isEmpty() ? selected.path : selected.uuid.toLower();
    model.rootTitle = selected.name;
    model.nodes.append({model.rootId, selected.name, selected.version, GraphRelationState::Selected, 0});

    QMultiHash<QString, int> byUuid;
    for (int i = 0; i < inventory.size(); ++i)
        if (!inventory[i].uuid.isEmpty()) byUuid.insert(inventory[i].uuid.toLower(), i);

    QSet<QString> addedNodes{model.rootId};
    const auto addNode = [&](const DependencyNode &n) {
        if (!addedNodes.contains(n.id)) {
            addedNodes.insert(n.id);
            model.nodes.append(n);
        }
    };

    // Reverse dependents (tier -1)
    for (const auto &cand : inventory) {
        const QString cKey = cand.uuid.toLower();
        if (cand.path == selected.path || cKey.isEmpty()) continue;
        for (const auto &dep : cand.dependencies) {
            if (!dep.uuid.isEmpty() && dep.uuid.compare(selected.uuid, Qt::CaseInsensitive) == 0) {
                const bool exactVer = dep.version == selected.version;
                const auto st = exactVer ? GraphRelationState::ReverseDependent : GraphRelationState::VersionConflict;
                addNode({cKey, cand.name, cand.version, st, -1});
                model.edges.append({cand.name, selected.name, dep.version, st, false});
                break;
            }
        }
    }

    QSet<QString> activePath{model.rootId};
    const std::function<void(const Pack &, int)> walk = [&](const Pack &cur, int tier) {
        if (tier > 3) return;
        for (const auto &dep : cur.dependencies) {
            if (dep.uuid.isEmpty()) {
                const QString mKey = QStringLiteral("mod:") + dep.module;
                addNode({mKey, dep.module, dep.version, GraphRelationState::Unsupported, tier});
                model.edges.append({cur.name, dep.module, dep.version, GraphRelationState::Unsupported, false});
                continue;
            }
            const QString uKey = dep.uuid.toLower();
            if (activePath.contains(uKey)) {
                addNode({uKey + QStringLiteral("#cycle"), dep.uuid, dep.version, GraphRelationState::Circular, tier});
                model.edges.append({cur.name, dep.uuid, dep.version, GraphRelationState::Circular, false});
                model.warnings.append(trD("Circular pack dependency detected for %1.").arg(dep.uuid));
                continue;
            }
            const auto matches = byUuid.values(uKey);
            if (matches.isEmpty()) {
                addNode({uKey, dep.uuid, dep.version, GraphRelationState::Missing, tier});
                model.edges.append({cur.name, dep.uuid, dep.version, GraphRelationState::Missing, false});
                continue;
            }
            int exactIdx = -1;
            for (int idx : matches) {
                if (inventory[idx].version == dep.version) { exactIdx = idx; break; }
            }
            const int chosen = exactIdx >= 0 ? exactIdx : matches.first();
            const auto &target = inventory[chosen];
            const auto st = (exactIdx >= 0 && packUsable(target)) ? GraphRelationState::Installed : GraphRelationState::VersionConflict;
            addNode({uKey, target.name, target.version, st, tier});
            model.edges.append({cur.name, target.name, dep.version, st, false});
            if (exactIdx >= 0 && packUsable(target)) {
                activePath.insert(uKey);
                walk(target, tier + 1);
                activePath.remove(uKey);
            }
        }
    };
    walk(selected, 1);

    for (const auto &issue : selected.issues)
        model.warnings.append(QStringLiteral("[%1] %2").arg(issue.code, issue.message));
    return model;
}

DependencyGraphWidget::DependencyGraphWidget(QWidget *parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setAccessibleName(tr("Dependency graph visualization"));
}

void DependencyGraphWidget::setModel(const DependencyGraphModel &model)
{
    model_ = model;
    setAccessibleDescription(model_.plainTextSummary());
    updateGeometry();
    update();
}

void DependencyGraphWidget::setAppearance(const Theme &theme)
{
    theme_ = theme;
    update();
}

QSize DependencyGraphWidget::minimumSizeHint() const
{
    const int tiers = 3;
    Q_UNUSED(tiers);
    return QSize(480, 210);
}

void DependencyGraphWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF bounds = rect().adjusted(4, 4, -4, -4);
    p.setPen(QPen(theme_.border, 1.0));
    p.setBrush(theme_.inset);
    p.drawRoundedRect(bounds, 10, 10);

    if (model_.nodes.isEmpty()) {
        p.setPen(theme_.muted);
        p.drawText(bounds, Qt::AlignCenter, tr("No dependencies to display."));
        return;
    }

    QList<DependencyNode> rev, root, fwd;
    for (const auto &n : model_.nodes) {
        if (n.tier < 0) rev.append(n);
        else if (n.tier == 0) root.append(n);
        else fwd.append(n);
    }

    // Limit visual density cleanly; complex graphs remain accessible via tree view
    if (rev.size() > 6) rev = rev.mid(0, 6);
    if (fwd.size() > 8) fwd = fwd.mid(0, 8);

    const auto toneColor = [this](GraphRelationState st) {
        switch (st) {
        case GraphRelationState::Selected:
        case GraphRelationState::Installed: return theme_.accent;
        case GraphRelationState::ReverseDependent: return theme_.info;
        case GraphRelationState::OptionalMissing:
        case GraphRelationState::Unsupported: return theme_.warning;
        case GraphRelationState::Missing:
        case GraphRelationState::VersionConflict:
        case GraphRelationState::Circular: return theme_.error;
        }
        return theme_.muted;
    };

    const bool hasRev = !rev.isEmpty();
    const bool hasFwd = !fwd.isEmpty();
    const qreal colW = qMin<qreal>(190.0, bounds.width() / ((hasRev ? 1 : 0) + 1 + (hasFwd ? 1 : 0) + 0.6));
    const qreal centerX = bounds.center().x() - colW * 0.5;
    const qreal revX = hasRev ? qMax(bounds.left() + 14, centerX - colW - 44) : centerX;
    const qreal fwdX = hasFwd ? qMin(bounds.right() - colW - 14, centerX + colW + 44) : centerX;

    QHash<QString, QRectF> rects;
    const auto layoutColumn = [&](const QList<DependencyNode> &col, qreal x) {
        if (col.isEmpty()) return;
        const qreal boxH = qMin<qreal>(42.0, (bounds.height() - 24.0) / qMax(1, col.size()) - 6.0);
        const qreal totalH = col.size() * boxH + (col.size() - 1) * 8.0;
        qreal y = bounds.center().y() - totalH * 0.5;
        for (const auto &n : col) {
            rects.insert(n.label, QRectF(x, y, colW, qMax<qreal>(26.0, boxH)));
            y += boxH + 8.0;
        }
    };
    layoutColumn(rev, revX);
    layoutColumn(root, centerX);
    layoutColumn(fwd, fwdX);

    // Draw connecting cubic edges
    for (const auto &e : model_.edges) {
        if (!rects.contains(e.fromId) || !rects.contains(e.toId)) continue;
        const QRectF a = rects.value(e.fromId);
        const QRectF b = rects.value(e.toId);
        const QPointF start(a.center().x() <= b.center().x() ? a.right() : a.left(), a.center().y());
        const QPointF end(a.center().x() <= b.center().x() ? b.left() : b.right(), b.center().y());
        const qreal dx = (end.x() - start.x()) * 0.5;

        QPainterPath path(start);
        path.cubicTo(start.x() + dx, start.y(), end.x() - dx, end.y(), end.x(), end.y());
        QPen pen(toneColor(e.state), e.optional ? 1.3 : 1.9,
                 e.state == GraphRelationState::Missing || e.state == GraphRelationState::Circular ? Qt::DashLine : Qt::SolidLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }

    // Draw nodes
    const auto drawList = [&](const QList<DependencyNode> &col) {
        for (const auto &n : col) {
            const QRectF r = rects.value(n.label);
            if (r.isNull()) continue;
            const QColor accent = toneColor(n.state);
            p.setPen(QPen(accent, n.tier == 0 ? 1.8 : 1.2));
            p.setBrush(theme_.card);
            p.drawRoundedRect(r, 8, 8);

            p.setPen(theme_.text);
            const QString title = n.version.isEmpty() ? n.label : QStringLiteral("%1 (%2)").arg(n.label, n.version);
            const QString elided = p.fontMetrics().elidedText(title, Qt::ElideRight, int(r.width() - 14));
            p.drawText(r.adjusted(7, 2, -7, -2), Qt::AlignVCenter | Qt::AlignLeft, elided);
        }
    };
    drawList(rev);
    drawList(root);
    drawList(fwd);
}

} // namespace content
