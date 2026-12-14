#pragma once

#include "ui/themes/Theme.hpp"

#include <QWidget>

class ActionButton;
class ContentCard;
class InlineNotice;
class MonitoringService;
class OptimizationPage;
class PageHeader;
class QLabel;
class QStackedWidget;
class SectionTabs;
class ServerManager;
class ServerPerformance;

class PerformanceWorkspace final : public QWidget {
public:
    PerformanceWorkspace(ServerManager &manager, MonitoringService &monitor, QWidget *parent = nullptr);

    void openSection(const QString &section);
    QString currentSection() const;
    void recordMaintenance(const QString &id, const QString &text);
    void setAppearance(const Theme &theme, bool animated);
    bool applying() const;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void switchTab(const QString &id);
    void ensureSection(const QString &id);
    void refreshOverview();
    QWidget *buildOverview();
    QWidget *buildMulticore();
    QWidget *buildBenchmarks();

    ServerManager &manager_;
    MonitoringService &monitor_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    PageHeader *header_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    QWidget *overview_ = nullptr;
    InlineNotice *telemetryNotice_ = nullptr;
    QLabel *overviewMetrics_ = nullptr, *overviewOptimizer_ = nullptr;
    ContentCard *overviewCard_ = nullptr, *optimizerCard_ = nullptr;

    QWidget *multicore_ = nullptr;
    QLabel *multicoreSummary_ = nullptr;
    QWidget *benchmarks_ = nullptr;
    QLabel *benchmarkSummary_ = nullptr;

    ServerPerformance *liveMetrics_ = nullptr;
    OptimizationPage *optimization_ = nullptr;
};
