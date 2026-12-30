#include "ui/MainWindow.h"

#include "core/I18n.h"
#include "ui/BenchTab.h"
#include "ui/ConfigTab.h"
#include "ui/DashboardTab.h"
#include "ui/EngineTab.h"
#include "ui/LogsTab.h"
#include "ui/ModelsTab.h"
#include "ui/SettingsTab.h"
#include "ui/TrayIconRenderer.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QIcon>
#include <QPixmap>
#include <QShortcut>
#include <QStatusBar>

namespace bm {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowIcon(TrayIconRenderer::renderAppIcon());
    resize(1040, 700);
    setMinimumSize(780, 520);

    m_tabs = new QTabWidget(this);
    m_dashboard = new DashboardTab(m_tabs);
    m_models = new ModelsTab(m_tabs);
    m_config = new ConfigTab(m_tabs);
    m_logs = new LogsTab(m_tabs);
    m_engine = new EngineTab(m_tabs);
    m_bench = new BenchTab(m_tabs);
    m_settings = new SettingsTab(m_tabs);

    m_tabs->addTab(m_dashboard, QString());
    m_tabs->addTab(m_models, QString());
    m_tabs->addTab(m_config, QString());
    m_tabs->addTab(m_logs, QString());
    m_tabs->addTab(m_engine, QString());
    m_tabs->addTab(m_bench, QString());
    m_tabs->addTab(m_settings, QString());

    setCentralWidget(m_tabs);

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == TabLogs) {
            m_logs->startStreamingIfVisible();
        } else {
            m_logs->stopStreaming();
        }
    });

    for (int i = 0; i < 7; ++i) {
        auto *sc = new QShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(i + 1)), this);
        connect(sc, &QShortcut::activated, this, [this, i]() { m_tabs->setCurrentIndex(i); });
    }

    retranslateUi();
}

void MainWindow::retranslateUi() {
    setWindowTitle(QStringLiteral("Basalt Manager %1").arg(QStringLiteral(BASALT_MANAGER_VERSION)));
    m_tabs->setTabText(TabDashboard, TQ("Dashboard"));
    m_tabs->setTabText(TabModels, TQ("Models Manager"));
    m_tabs->setTabText(TabConfig, TQ("Config"));
    m_tabs->setTabText(TabLogs, TQ("Logs & Diagnostics"));
    m_tabs->setTabText(TabEngine, TQ("Update Engine"));
    m_tabs->setTabText(TabBench, TQ("Benchmarks"));
    m_tabs->setTabText(TabSettings, TQ("Settings"));

    m_dashboard->retranslateUi();
    m_models->retranslateUi();
    m_config->retranslateUi();
    m_logs->retranslateUi();
    m_engine->retranslateUi();
    m_bench->retranslateUi();
    m_settings->retranslateUi();
}

void MainWindow::showTab(TabIndex idx) {
    m_tabs->setCurrentIndex(static_cast<int>(idx));
    show();
    raise();
    activateWindow();
    if (idx == TabLogs) {
        m_logs->startStreamingIfVisible();
    }
}

bool MainWindow::captureScreenshots(const QString &outDir) {
    QDir().mkpath(outDir);
    const QVector<QPair<TabIndex, QString>> targets = {
        {TabDashboard, QStringLiteral("dashboard.png")},
        {TabModels,    QStringLiteral("models.png")},
        {TabConfig,    QStringLiteral("config.png")},
        {TabLogs,      QStringLiteral("logs.png")},
        {TabEngine,    QStringLiteral("engine.png")},
        {TabBench,     QStringLiteral("benchmarks.png")},
        {TabSettings,  QStringLiteral("settings.png")},
    };
    show();
    for (const auto &[idx, fname] : targets) {
        m_tabs->setCurrentIndex(static_cast<int>(idx));
        QApplication::processEvents();
        QPixmap pm = grab();
        if (!pm.save(QDir(outDir).filePath(fname))) {
            return false;
        }
    }
    return true;
}

void MainWindow::syncState(const AppConfig &appCfg, const BasaltConfig &basaltCfg,
                           const QString &serviceState, bool serviceEnabled,
                           const QString &localVersion, const QString &latestVersion,
                           const LiveServerStatus &liveStatus, const HardwareInfo &hw) {
    m_minimizeToTray = appCfg.minimizeToTrayOnClose;
    m_dashboard->updateState(appCfg, basaltCfg, serviceState, serviceEnabled, localVersion, latestVersion, liveStatus, hw);
    m_models->setHardwareInfo(hw);
    m_models->setLoadedModels(liveStatus.loadedModels);
    m_config->setHardwareInfo(hw);
    m_logs->setContext(appCfg, basaltCfg.serverBaseUrl(), basaltCfg.apiKey());

    if (!m_contextsInitialized) {
        m_contextsInitialized = true;
        m_models->setContext(appCfg, basaltCfg, hw);
        m_config->setContext(appCfg, basaltCfg, hw);
        m_engine->setContext(appCfg, localVersion);
        m_bench->setContext(appCfg, basaltCfg);
        m_settings->setContext(appCfg, basaltCfg);
    }
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (m_minimizeToTray) {
        m_logs->stopStreaming();
        hide();
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    emit visibilityChanged(true);
}

void MainWindow::hideEvent(QHideEvent *event) {
    m_logs->stopStreaming();
    QMainWindow::hideEvent(event);
    emit visibilityChanged(false);
}

} // namespace bm
