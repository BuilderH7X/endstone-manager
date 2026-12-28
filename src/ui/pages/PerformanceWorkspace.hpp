#pragma once

#include "platform/MulticoreMonitor.hpp"
#include "services/BenchmarkCenter.hpp"
#include "ui/themes/Theme.hpp"

#include <QFrame>
#include <QLabel>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <optional>

class ActionButton;
class ContentCard;
class CoreUtilizationGrid;
class ExpandableSection;
class InlineNotice;
class MonitoringService;
class OptimizationPage;
class PageHeader;
class PerformanceGraph;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class SectionTabs;
class ServerManager;
class ServerPerformance;

class CompactMetricTile final : public QFrame {
public:
    CompactMetricTile(const QString &title, const QString &value, const QString &subtitle = {}, QWidget *parent = nullptr)
        : QFrame(parent)
    {
        setObjectName("card");
        setMinimumHeight(108);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(12, 10, 12, 10);
        lay->setSpacing(3);
        titleLabel_ = new QLabel(title);
        titleLabel_->setObjectName("caption");
        titleLabel_->setWordWrap(true);
        valueLabel_ = new QLabel(value);
        valueLabel_->setObjectName("serverName");
        subLabel_ = new QLabel(subtitle);
        subLabel_->setObjectName("caption");
        subLabel_->setWordWrap(true);
        lay->addWidget(titleLabel_);
        lay->addWidget(valueLabel_);
        lay->addWidget(subLabel_);
        lay->addStretch(1);
    }

    void setValue(const QString &value, const QString &subtitle = {})
    {
        valueLabel_->setText(value);
        if (!subtitle.isEmpty())
            subLabel_->setText(subtitle);
    }

    void setAppearance(const Theme &) {}

private:
    QLabel *titleLabel_ = nullptr, *valueLabel_ = nullptr, *subLabel_ = nullptr;
};

class PerformanceWorkspace final : public QWidget {
public:
    PerformanceWorkspace(ServerManager &manager, MonitoringService &monitor, QWidget *parent = nullptr);

    void openSection(const QString &section);
    QString currentSection() const;
    void recordMaintenance(const QString &id, const QString &text);
    void setAppearance(const Theme &theme, bool animated);
    bool applying() const;
    bool multicoreTimerActiveForTesting() const { return multicoreTimer_.isActive(); }

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void switchTab(const QString &id);
    void ensureSection(const QString &id);
    void syncMulticoreTimer();
    void refreshOverview();
    void refreshMulticore();
    void applyMulticoreSettings();
    void captureBenchmark(bool baseline);
    void saveBenchmarkJson();
    void compareBenchmarkFiles();
    void exportBenchmarkMarkdown();
    void updateBenchmarkOutput();

    QWidget *buildOverview();
    QWidget *buildMulticore();
    QWidget *buildTuning();
    QWidget *buildBenchmarks();
    void loadTuning();
    void saveTuning();

    ServerManager &manager_;
    MonitoringService &monitor_;
    Theme theme_ = Theme::make(false);
    bool animated_ = true;

    PageHeader *header_ = nullptr;
    SectionTabs *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    // Overview
    QWidget *overview_ = nullptr;
    InlineNotice *telemetryNotice_ = nullptr, *healthNotice_ = nullptr;
    CompactMetricTile *tileTps_ = nullptr, *tileMspt_ = nullptr, *tilePlayers_ = nullptr;
    CompactMetricTile *tileCpu_ = nullptr, *tileRam_ = nullptr, *tileUptimePing_ = nullptr, *tileStorage_ = nullptr;
    PerformanceGraph *overviewGraph_ = nullptr;
    QComboBox *overviewMetric_ = nullptr, *overviewRange_ = nullptr;
    QLabel *overviewGraphHint_ = nullptr;
    ExpandableSection *advancedDiagnostics_ = nullptr;
    QLabel *overviewMetrics_ = nullptr, *overviewOptimizer_ = nullptr;
    ContentCard *overviewCard_ = nullptr, *optimizerCard_ = nullptr, *stagesCard_ = nullptr, *incidentsCard_ = nullptr;
    QTableWidget *stagesTable_ = nullptr, *incidentsTable_ = nullptr;

    // Multicore
    QWidget *multicore_ = nullptr;
    ContentCard *multicoreCard_ = nullptr, *multicoreControlsCard_ = nullptr;
    CompactMetricTile *mcHostTile_ = nullptr, *mcTopoTile_ = nullptr, *mcThreadsTile_ = nullptr, *mcAffinityTile_ = nullptr;
    CoreUtilizationGrid *coreGrid_ = nullptr;
    CoreUtilizationGrid *overviewCoreGrid_ = nullptr;
    QLabel *multicoreApplyStatus_ = nullptr;
    QLineEdit *affinityCoresEdit_ = nullptr;
    QComboBox *priorityCombo_ = nullptr;
    ActionButton *applyAffinityBtn_ = nullptr;
    ActionButton *allCoresBtn_ = nullptr;
    QTimer multicoreTimer_;
    platform::HostTopology topology_;
    platform::CoreTickSnapshot prevTicks_;
    platform::CoreUtilizationSample latestCoreSample_;

    // Simplified Server Tuning (moved from Configuration -> Performance)
    QWidget *tuning_ = nullptr;
    ContentCard *tuningCard_ = nullptr;
    QLabel *tuningStatus_ = nullptr;
    QSpinBox *tuneViewDist_ = nullptr;
    QSpinBox *tuneTickDist_ = nullptr;
    QSpinBox *tuneMaxThreads_ = nullptr;
    QSpinBox *tuneCompression_ = nullptr;
    QComboBox *tuneCompressionAlg_ = nullptr;
    ActionButton *tuneSaveBtn_ = nullptr;
    ActionButton *tuneReloadBtn_ = nullptr;

    // Benchmarks (retained internally for legacy code compatibility; tab removed)
    QWidget *benchmarks_ = nullptr;
    ContentCard *benchmarkCard_ = nullptr;
    InlineNotice *benchmarkAttributionNotice_ = nullptr;
    QLineEdit *benchmarkWorkloadEdit_ = nullptr;
    QSpinBox *benchmarkWindowSpin_ = nullptr, *benchmarkTrialsSpin_ = nullptr;
    QCheckBox *benchmarkDisposableCheck_ = nullptr;
    QPlainTextEdit *benchmarkReportEdit_ = nullptr;
    QLabel *benchmarkSummary_ = nullptr;
    ActionButton *benchBaselineBtn_ = nullptr, *benchCandidateBtn_ = nullptr;
    ActionButton *benchSaveBtn_ = nullptr, *benchCompareBtn_ = nullptr, *benchMarkdownBtn_ = nullptr;
    std::optional<benchmark::BenchmarkRunReport> benchmarkBaseline_, benchmarkCandidate_;

    ServerPerformance *liveMetrics_ = nullptr;
    OptimizationPage *optimization_ = nullptr;
};
