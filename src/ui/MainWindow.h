#pragma once

#include "core/AppConfig.h"
#include "core/BasaltApiClient.h"
#include "core/BasaltConfig.h"
#include "core/HardwareInfo.h"

#include <QMainWindow>
#include <QTabWidget>

namespace bm {

class DashboardTab;
class ModelsTab;
class ConfigTab;
class LogsTab;
class EngineTab;
class BenchTab;
class SettingsTab;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum TabIndex {
        TabDashboard = 0,
        TabModels = 1,
        TabConfig = 2,
        TabLogs = 3,
        TabEngine = 4,
        TabBench = 5,
        TabSettings = 6,
    };

    explicit MainWindow(QWidget *parent = nullptr);

    void setMinimizeToTray(bool enabled) { m_minimizeToTray = enabled; }
    void showTab(TabIndex idx);
    void retranslateUi();
    bool captureScreenshots(const QString &outDir);

    DashboardTab *dashboardTab() const { return m_dashboard; }
    ModelsTab *modelsTab() const { return m_models; }
    ConfigTab *configTab() const { return m_config; }
    LogsTab *logsTab() const { return m_logs; }
    EngineTab *engineTab() const { return m_engine; }
    BenchTab *benchTab() const { return m_bench; }
    SettingsTab *settingsTab() const { return m_settings; }

    void syncState(const AppConfig &appCfg, const BasaltConfig &basaltCfg,
                   const QString &serviceState, bool serviceEnabled,
                   const QString &localVersion, const QString &latestVersion,
                   const LiveServerStatus &liveStatus, const HardwareInfo &hw);

signals:
    void visibilityChanged(bool visible);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    QTabWidget *m_tabs = nullptr;
    DashboardTab *m_dashboard = nullptr;
    ModelsTab *m_models = nullptr;
    ConfigTab *m_config = nullptr;
    LogsTab *m_logs = nullptr;
    EngineTab *m_engine = nullptr;
    BenchTab *m_bench = nullptr;
    SettingsTab *m_settings = nullptr;
    bool m_minimizeToTray = true;
    bool m_contextsInitialized = false;
};

} // namespace bm
