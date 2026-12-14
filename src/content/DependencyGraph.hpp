#pragma once

#include "content/BedrockPacks.hpp"
#include "content/Plugins.hpp"
#include "ui/themes/Theme.hpp"

#include <QList>
#include <QString>
#include <QWidget>

namespace content {

enum class GraphRelationState {
    Selected,
    Installed,
    Missing,
    OptionalMissing,
    VersionConflict,
    ReverseDependent,
    Circular,
    Unsupported
};

struct DependencyNode {
    QString id;
    QString label;
    QString version;
    GraphRelationState state = GraphRelationState::Installed;
    int tier = 0; // -1 = reverse dependent, 0 = selected root, +1 = direct dep, +2 = transitive dep
};

struct DependencyEdge {
    QString fromId;
    QString toId;
    QString constraint;
    GraphRelationState state = GraphRelationState::Installed;
    bool optional = false;
};

struct DependencyGraphModel {
    QString rootId;
    QString rootTitle;
    QList<DependencyNode> nodes;
    QList<DependencyEdge> edges;
    QStringList warnings;

    bool hasCircular() const;
    int missingCount() const;
    int reverseDependentCount() const;
    QString plainTextSummary() const;
};

DependencyGraphModel buildPluginDependencyGraph(const PluginInfo &selected, const QList<PluginInfo> &inventory, bool mods = false);
DependencyGraphModel buildPackDependencyGraph(const Pack &selected, const QList<Pack> &inventory);

class DependencyGraphWidget final : public QWidget {
public:
    explicit DependencyGraphWidget(QWidget *parent = nullptr);
    void setModel(const DependencyGraphModel &model);
    void setAppearance(const Theme &theme);
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    DependencyGraphModel model_;
    Theme theme_ = Theme::make(false);
};

} // namespace content
