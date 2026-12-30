#pragma once

#include "core/AppConfig.h"
#include "core/BasaltApiClient.h"
#include "core/BasaltConfig.h"
#include "core/HardwareInfo.h"
#include "ui/MainWindow.h"

#include <QAction>
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>
#include <QTimer>

namespace bm {

class TrayController : public QObject {
    Q_OBJECT
public:
    explicit TrayController(bool startInTray, MainWindow::TabIndex initialTab,
                            const QString &langOverride = QString(), QObject *parent = nullptr);
    ~TrayController() override;

    void handleExternalActivate(const QString &tabName);
    MainWindow *mainWindow() const { return m_window; }

private:
    void buildMenu();
    void rebuildQuickModelsMenu();
    void refreshAll();
    void refreshHardwareAsync();
    void checkEngineUpdatesAsync();
    void syncTrayVisuals();
    void pushStateToWindow();

    void startService();
    void stopService();
    void restartService();
    void toggleBootAutostart(bool enabled);
    void loadModel(const QString &alias);
    void unloadModel(const QString &alias);
    void openWebConsole();
    void saveBasaltConfig(const BasaltConfig &cfg, bool restartAfter);
    void applyUpdatedAppConfig(const AppConfig &cfg);
    void notifyUser(const QString &title, const QString &body,
                    QSystemTrayIcon::MessageIcon icon = QSystemTrayIcon::Information);
    void maybeLaunchFirstRunWizard();

    AppConfig m_appCfg;
    BasaltConfig m_basaltCfg;
    HardwareInfo m_hw;
    LiveServerStatus m_liveStatus;
    QString m_serviceState = QStringLiteral("inactive");
    bool m_serviceEnabled = false;
    QString m_localVersion;
    QString m_latestVersion;

    bool m_downloadActive = false;
    QString m_downloadSummary;
    bool m_autostartModelPending = false;
    bool m_hwPollInFlight = false;
    bool m_updateCheckInFlight = false;
    int m_spinStep = 0;
    QString m_lastTrayIconKey;

    BasaltApiClient m_apiClient;
    MainWindow *m_window = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_menu = nullptr;
    QMenu *m_modelsSubmenu = nullptr;

    QAction *m_actStatus = nullptr;
    QAction *m_actLoaded = nullptr;
    QAction *m_actToggleSvc = nullptr;
    QAction *m_actRestartSvc = nullptr;
    QAction *m_actDashboard = nullptr;
    QAction *m_actModels = nullptr;
    QAction *m_actConfig = nullptr;
    QAction *m_actLogs = nullptr;
    QAction *m_actEngine = nullptr;
    QAction *m_actBench = nullptr;
    QAction *m_actWebConsole = nullptr;
    QAction *m_actSettings = nullptr;
    QAction *m_actQuit = nullptr;

    QTimer m_pollTimer;
    QTimer m_hwTimer;
    QTimer m_spinTimer;
    QTimer m_updateTimer;
};

} // namespace bm
