#include "ui/TrayController.h"

#include "core/EngineInstaller.h"
#include "core/I18n.h"
#include "core/SystemdUser.h"
#include "core/XdgPaths.h"
#include "ui/BenchTab.h"
#include "ui/ConfigTab.h"
#include "ui/DashboardTab.h"
#include "ui/EngineTab.h"
#include "ui/FirstRunWizard.h"
#include "ui/ModelsTab.h"
#include "ui/SettingsTab.h"
#include "ui/TrayIconRenderer.h"

#include <QApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QMessageBox>
#include <QThread>
#include <QUrl>

namespace bm {

TrayController::TrayController(bool startInTray, MainWindow::TabIndex initialTab,
                               const QString &langOverride, QObject *parent)
    : QObject(parent) {
    m_appCfg = AppConfig::load();
    const QString effectiveLang = langOverride.trimmed().isEmpty() ? m_appCfg.language : langOverride.trimmed();
    I18n::instance().setLanguage(effectiveLang, m_appCfg.localesDir);

    m_basaltCfg = BasaltConfig::load(m_appCfg.effectiveBasaltConfigPath());
    m_apiClient.setEndpoint(m_basaltCfg.serverBaseUrl(), m_basaltCfg.apiKey());
    m_localVersion = SystemdUser::detectLocalEngineVersion(m_appCfg);

    m_window = new MainWindow();
    m_window->setMinimizeToTray(m_appCfg.minimizeToTrayOnClose && QSystemTrayIcon::isSystemTrayAvailable());

    // Wire window tab signals
    connect(m_window->dashboardTab(), &DashboardTab::startServiceRequested, this, &TrayController::startService);
    connect(m_window->dashboardTab(), &DashboardTab::stopServiceRequested, this, &TrayController::stopService);
    connect(m_window->dashboardTab(), &DashboardTab::restartServiceRequested, this, &TrayController::restartService);
    connect(m_window->dashboardTab(), &DashboardTab::toggleBootAutostartRequested, this, &TrayController::toggleBootAutostart);
    connect(m_window->dashboardTab(), &DashboardTab::loadModelRequested, this, &TrayController::loadModel);
    connect(m_window->dashboardTab(), &DashboardTab::unloadModelRequested, this, &TrayController::unloadModel);
    connect(m_window->dashboardTab(), &DashboardTab::openWebConsoleRequested, this, &TrayController::openWebConsole);
    connect(m_window->dashboardTab(), &DashboardTab::openEngineUpdateRequested, this, [this]() {
        m_window->showTab(MainWindow::TabEngine);
    });
    connect(m_window->dashboardTab(), &DashboardTab::refreshRequested, this, [this]() {
        refreshAll();
        refreshHardwareAsync();
    });

    connect(m_window->modelsTab(), &ModelsTab::basaltConfigChanged, this, &TrayController::saveBasaltConfig);
    connect(m_window->modelsTab(), &ModelsTab::loadModelRequested, this, &TrayController::loadModel);
    connect(m_window->modelsTab(), &ModelsTab::unloadModelRequested, this, &TrayController::unloadModel);
    connect(m_window->modelsTab(), &ModelsTab::downloadActivityChanged, this, [this](bool active, const QString &summary) {
        m_downloadActive = active;
        m_downloadSummary = summary;
        if (active && !m_spinTimer.isActive()) m_spinTimer.start();
        syncTrayVisuals();
    });

    connect(m_window->configTab(), &ConfigTab::saveRequested, this, &TrayController::saveBasaltConfig);

    connect(m_window->engineTab(), &EngineTab::engineChanged, this, [this](const QString &tag, bool isDowngrade) {
        m_localVersion = tag;
        if (isDowngrade) {
            m_appCfg.autoCheckUpdates = false;
            m_appCfg.pinnedVersion = tag;
        } else {
            m_appCfg.pinnedVersion.clear();
        }
        m_appCfg.save();
        m_basaltCfg = BasaltConfig::load(m_appCfg.effectiveBasaltConfigPath());
        refreshAll();
    });
    connect(m_window->engineTab(), &EngineTab::latestReleaseDiscovered, this, [this](const QString &latestTag) {
        m_latestVersion = latestTag;
        syncTrayVisuals();
        pushStateToWindow();
    });

    connect(m_window->settingsTab(), &SettingsTab::appConfigSaved, this, &TrayController::applyUpdatedAppConfig);

    connect(&I18n::instance(), &I18n::languageChanged, this, [this]() {
        m_window->retranslateUi();
        syncTrayVisuals();
        pushStateToWindow();
    });

    // API client callbacks
    connect(&m_apiClient, &BasaltApiClient::statusUpdated, this, [this](const LiveServerStatus &st) {
        m_liveStatus = st;
        if (!st.busyModels.isEmpty() && !m_spinTimer.isActive()) {
            m_spinTimer.start();
        }
        if (m_autostartModelPending && st.reachable && !m_appCfg.autostartModel.isEmpty()) {
            if (!st.loadedModels.contains(m_appCfg.autostartModel) && st.busyModels.isEmpty()) {
                m_autostartModelPending = false;
                loadModel(m_appCfg.autostartModel);
            } else if (st.loadedModels.contains(m_appCfg.autostartModel)) {
                m_autostartModelPending = false;
            }
        }
        syncTrayVisuals();
        pushStateToWindow();
    });
    connect(&m_apiClient, &BasaltApiClient::modelActionFinished, this,
            [this](const QString &action, const QString &modelId, bool ok, const QString &msg) {
                if (!ok) {
                    notifyUser(T("Models Manager"),
                               TF("Model action failed: {err}", {{QStringLiteral("err"), msg}}),
                               QSystemTrayIcon::Warning);
                } else {
                    notifyUser(m_appCfg.serviceName,
                               action == QStringLiteral("load")
                                   ? QStringLiteral("%1: %2").arg(T("Model loaded"), modelId)
                                   : QStringLiteral("%1: %2").arg(T("Unloaded"), modelId));
                }
                refreshAll();
            });

    // Build system tray
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        m_tray = new QSystemTrayIcon(this);
        buildMenu();
        m_tray->setContextMenu(m_menu);
        connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
                if (m_appCfg.trayClickAction == QStringLiteral("models")) m_window->showTab(MainWindow::TabModels);
                else if (m_appCfg.trayClickAction == QStringLiteral("logs")) m_window->showTab(MainWindow::TabLogs);
                else if (m_appCfg.trayClickAction == QStringLiteral("web_console")) openWebConsole();
                else if (m_window->isVisible()) m_window->hide();
                else m_window->showTab(MainWindow::TabDashboard);
            }
        });
        syncTrayVisuals();
        m_tray->show();
        // Force a post-registration icon sync so KDE Plasma StatusNotifierItem always receives NewIcon
        QTimer::singleShot(250, this, [this]() {
            m_lastTrayIconKey.clear();
            syncTrayVisuals();
        });
    }

    // Timers: lightweight polling; hardware polling pauses when window is hidden!
    m_pollTimer.setInterval(3000);
    connect(&m_pollTimer, &QTimer::timeout, this, &TrayController::refreshAll);
    m_pollTimer.start();

    m_hwTimer.setInterval(4000);
    connect(&m_hwTimer, &QTimer::timeout, this, &TrayController::refreshHardwareAsync);
    connect(m_window, &MainWindow::visibilityChanged, this, [this](bool visible) {
        if (visible) {
            refreshHardwareAsync();
            m_hwTimer.start();
        } else {
            m_hwTimer.stop();
        }
    });

    m_spinTimer.setInterval(180);
    connect(&m_spinTimer, &QTimer::timeout, this, [this]() {
        if (!m_downloadActive && m_liveStatus.busyModels.isEmpty()) {
            m_spinTimer.stop();
            syncTrayVisuals();
            return;
        }
        m_spinStep = (m_spinStep + 1) % 6;
        syncTrayVisuals();
    });

    m_updateTimer.setInterval(qMax(1, m_appCfg.updateCheckHours) * 3600 * 1000);
    connect(&m_updateTimer, &QTimer::timeout, this, &TrayController::checkEngineUpdatesAsync);
    if (m_appCfg.autoCheckUpdates) {
        m_updateTimer.start();
        QTimer::singleShot(4000, this, &TrayController::checkEngineUpdatesAsync);
    }

    // Autostart engine if configured
    if (m_appCfg.autostartEngine && !m_localVersion.isEmpty()) {
        if (SystemdUser::serviceState(m_appCfg.effectiveServiceUnit()) != QStringLiteral("active")) {
            startService();
        }
        if (!m_appCfg.autostartModel.isEmpty()) {
            m_autostartModelPending = true;
        }
    }

    refreshAll();
    refreshHardwareAsync();

    if (!startInTray || !QSystemTrayIcon::isSystemTrayAvailable()) {
        m_window->showTab(initialTab);
    }

    // Offer guided setup if Basalt binary is not installed yet
    if (m_localVersion.isEmpty()) {
        QTimer::singleShot(300, this, &TrayController::maybeLaunchFirstRunWizard);
    }
}

TrayController::~TrayController() {
    delete m_window;
}

void TrayController::handleExternalActivate(const QString &tabName) {
    MainWindow::TabIndex idx = MainWindow::TabDashboard;
    const QString t = tabName.trimmed().toLower();
    if (t == QStringLiteral("models")) idx = MainWindow::TabModels;
    else if (t == QStringLiteral("config")) idx = MainWindow::TabConfig;
    else if (t == QStringLiteral("logs")) idx = MainWindow::TabLogs;
    else if (t == QStringLiteral("engine")) idx = MainWindow::TabEngine;
    else if (t == QStringLiteral("bench")) idx = MainWindow::TabBench;
    else if (t == QStringLiteral("settings")) idx = MainWindow::TabSettings;
    m_window->showTab(idx);
}

void TrayController::buildMenu() {
    m_menu = new QMenu();
    m_actStatus = m_menu->addAction(T("Status: checking..."));
    m_actStatus->setEnabled(false);

    m_actLoaded = m_menu->addAction(QString());
    m_actLoaded->setEnabled(false);
    m_actLoaded->setVisible(false);

    m_menu->addSeparator();
    m_actToggleSvc = m_menu->addAction(T("Start"));
    m_actRestartSvc = m_menu->addAction(T("Restart"));

    m_modelsSubmenu = m_menu->addMenu(T("Quick Load / Unload"));

    m_menu->addSeparator();
    m_actDashboard = m_menu->addAction(T("Control Center"));
    m_actModels = m_menu->addAction(T("Models Manager"));
    m_actConfig = m_menu->addAction(T("Config"));
    m_actLogs = m_menu->addAction(T("View Logs"));
    m_actEngine = m_menu->addAction(T("Update Engine"));
    m_actBench = m_menu->addAction(T("Benchmarks"));
    m_actWebConsole = m_menu->addAction(T("Open Web Console"));

    m_menu->addSeparator();
    m_actSettings = m_menu->addAction(T("Settings"));
    m_actQuit = m_menu->addAction(T("Quit"));

    connect(m_actToggleSvc, &QAction::triggered, this, [this]() {
        if (m_serviceState == QStringLiteral("active")) stopService();
        else startService();
    });
    connect(m_actRestartSvc, &QAction::triggered, this, &TrayController::restartService);
    connect(m_actDashboard, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabDashboard); });
    connect(m_actModels, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabModels); });
    connect(m_actConfig, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabConfig); });
    connect(m_actLogs, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabLogs); });
    connect(m_actEngine, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabEngine); });
    connect(m_actBench, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabBench); });
    connect(m_actWebConsole, &QAction::triggered, this, &TrayController::openWebConsole);
    connect(m_actSettings, &QAction::triggered, this, [this]() { m_window->showTab(MainWindow::TabSettings); });
    connect(m_actQuit, &QAction::triggered, qApp, &QCoreApplication::quit);
}

void TrayController::rebuildQuickModelsMenu() {
    if (!m_modelsSubmenu) return;
    m_modelsSubmenu->clear();
    const bool active = (m_serviceState == QStringLiteral("active"));
    m_modelsSubmenu->setEnabled(active && !m_basaltCfg.models.isEmpty());
    if (!active || m_basaltCfg.models.isEmpty()) return;

    for (const QString &alias : m_basaltCfg.aliases()) {
        const bool isLoaded = m_liveStatus.loadedModels.contains(alias);
        auto *act = m_modelsSubmenu->addAction(
            isLoaded ? QStringLiteral("● %1 (%2)").arg(alias, T("Unload"))
                     : QStringLiteral("○ %1 (%2)").arg(alias, T("Load"))
        );
        connect(act, &QAction::triggered, this, [this, alias, isLoaded]() {
            if (isLoaded) unloadModel(alias);
            else loadModel(alias);
        });
    }
}

void TrayController::refreshAll() {
    const QString unit = m_appCfg.effectiveServiceUnit();
    m_serviceState = SystemdUser::serviceState(unit);
    m_serviceEnabled = SystemdUser::isServiceEnabled(unit);

    if (m_serviceState == QStringLiteral("active")) {
        m_apiClient.setEndpoint(m_basaltCfg.serverBaseUrl(), m_basaltCfg.apiKey());
        m_apiClient.pollStatus();
    } else {
        m_liveStatus = LiveServerStatus{};
    }

    syncTrayVisuals();
    pushStateToWindow();
}

void TrayController::refreshHardwareAsync() {
    if (m_hwPollInFlight) return;
    m_hwPollInFlight = true;
    auto *th = QThread::create([this]() {
        const HardwareInfo hw = HardwareInfo::detect();
        QMetaObject::invokeMethod(this, [this, hw]() {
            m_hwPollInFlight = false;
            m_hw = hw;
            pushStateToWindow();
        }, Qt::QueuedConnection);
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

void TrayController::checkEngineUpdatesAsync() {
    if (m_updateCheckInFlight || !m_appCfg.autoCheckUpdates) return;
    m_updateCheckInFlight = true;

    auto *th = new QThread(this);
    auto *fetcher = new EngineReleaseFetcher(m_appCfg.engineRepo);
    fetcher->moveToThread(th);
    connect(th, &QThread::started, fetcher, &EngineReleaseFetcher::run);
    connect(fetcher, &EngineReleaseFetcher::finished, this,
            [this, th](bool ok, const QVector<EngineRelease> &rels, const QString &err) {
                Q_UNUSED(err);
                m_updateCheckInFlight = false;
                if (ok && !rels.isEmpty()) {
                    const QString latest = rels.first().tag;
                    const bool isNew = EngineVersionUtil::isNewerVersion(latest, m_localVersion);
                    const bool firstNotice = (latest != m_latestVersion);
                    m_latestVersion = latest;
                    if (isNew && firstNotice && !m_localVersion.isEmpty()) {
                        notifyUser(
                            T("Update Engine"),
                            TF("New engine version available: {remote} (current: {local}).", {
                                {QStringLiteral("remote"), latest},
                                {QStringLiteral("local"), m_localVersion},
                            })
                        );
                    }
                    syncTrayVisuals();
                    pushStateToWindow();
                }
                th->quit();
            });
    connect(th, &QThread::finished, fetcher, &QObject::deleteLater);
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

void TrayController::syncTrayVisuals() {
    const bool active = (m_serviceState == QStringLiteral("active"));
    const bool failed = (m_serviceState == QStringLiteral("failed"));
    const bool spinning = m_downloadActive || !m_liveStatus.busyModels.isEmpty();
    const bool hasUpdate = !m_latestVersion.isEmpty() && EngineVersionUtil::isNewerVersion(m_latestVersion, m_localVersion);

    const QString iconKey = QStringLiteral("%1:%2:%3:%4:%5:%6")
                                .arg(m_appCfg.trayIconTheme)
                                .arg(active ? 1 : 0)
                                .arg(failed ? 1 : 0)
                                .arg(spinning ? 1 : 0)
                                .arg(spinning ? m_spinStep : 0)
                                .arg(hasUpdate ? 1 : 0);

    if (m_tray) {
        if (iconKey != m_lastTrayIconKey) {
            m_lastTrayIconKey = iconKey;
            const QIcon icon = TrayIconRenderer::renderIcon(m_appCfg.trayIconTheme, active, failed, spinning, m_spinStep, hasUpdate);
            m_tray->setIcon(icon);
        }

        QStringList tip;
        tip << QStringLiteral("%1: %2").arg(m_appCfg.serviceName, m_serviceState);
        if (!m_localVersion.isEmpty()) {
            tip << QStringLiteral("Engine: %1%2")
                       .arg(m_localVersion, hasUpdate ? QStringLiteral(" → %1").arg(m_latestVersion) : QString());
        }
        if (!m_liveStatus.loadedModels.isEmpty()) {
            tip << TF("Loaded model: {models}", {{QStringLiteral("models"), m_liveStatus.loadedModels.join(QStringLiteral(", "))}});
        }
        if (m_downloadActive && !m_downloadSummary.isEmpty()) {
            tip << QStringLiteral("Download: %1").arg(m_downloadSummary);
        }
        m_tray->setToolTip(tip.join(QLatin1Char('\n')));
    }

    if (m_menu) {
        m_actStatus->setIcon(TrayIconRenderer::makeDotIcon(active ? QStringLiteral("#22C55E")
                                                                  : (failed ? QStringLiteral("#EF4444")
                                                                            : QStringLiteral("#94A3B8"))));
        m_actStatus->setText(active ? T("Service status: active") : T("Service status: inactive"));

        if (!m_liveStatus.loadedModels.isEmpty()) {
            m_actLoaded->setText(TF("Loaded model: {models}", {{QStringLiteral("models"), m_liveStatus.loadedModels.join(QStringLiteral(", "))}}));
            m_actLoaded->setVisible(true);
        } else {
            m_actLoaded->setVisible(false);
        }

        m_actToggleSvc->setText(active
                                    ? TF("Stop {service}", {{QStringLiteral("service"), m_appCfg.serviceName}})
                                    : TF("Start {service}", {{QStringLiteral("service"), m_appCfg.serviceName}}));
        m_actRestartSvc->setText(T("Restart"));
        m_actDashboard->setText(T("Control Center"));
        m_actModels->setText(T("Models Manager"));
        m_actConfig->setText(T("Config"));
        m_actLogs->setText(T("View Logs"));
        m_actEngine->setText(m_localVersion.isEmpty()
                                 ? T("Update Engine")
                                 : QStringLiteral("%1 (%2%3)")
                                       .arg(T("Update Engine"),
                                            m_localVersion,
                                            hasUpdate ? QStringLiteral(" → %1").arg(m_latestVersion) : QString()));
        m_actBench->setText(T("Benchmarks"));
        m_actWebConsole->setText(T("Open Web Console"));
        m_actWebConsole->setEnabled(active);
        m_actSettings->setText(T("Settings"));
        m_actQuit->setText(T("Quit"));
        m_modelsSubmenu->setTitle(T("Quick Load / Unload"));
        rebuildQuickModelsMenu();
    }
}

void TrayController::pushStateToWindow() {
    if (!m_window) return;
    m_window->syncState(m_appCfg, m_basaltCfg, m_serviceState, m_serviceEnabled,
                        m_localVersion, m_latestVersion, m_liveStatus, m_hw);
}

void TrayController::startService() {
    const auto r = SystemdUser::start(m_appCfg.effectiveServiceUnit());
    if (r.ok()) {
        notifyUser(m_appCfg.serviceName, TF("Service {service} started", {{QStringLiteral("service"), m_appCfg.serviceName}}));
    } else {
        notifyUser(m_appCfg.serviceName,
                   TF("Failed to start {service}: {err}", {{QStringLiteral("service"), m_appCfg.serviceName}, {QStringLiteral("err"), r.stdErr.trimmed()}}),
                   QSystemTrayIcon::Warning);
    }
    refreshAll();
}

void TrayController::stopService() {
    const auto r = SystemdUser::stop(m_appCfg.effectiveServiceUnit());
    if (r.ok()) {
        notifyUser(m_appCfg.serviceName, TF("Service {service} stopped", {{QStringLiteral("service"), m_appCfg.serviceName}}));
    } else {
        notifyUser(m_appCfg.serviceName,
                   TF("Failed to stop {service}: {err}", {{QStringLiteral("service"), m_appCfg.serviceName}, {QStringLiteral("err"), r.stdErr.trimmed()}}),
                   QSystemTrayIcon::Warning);
    }
    refreshAll();
}

void TrayController::restartService() {
    const auto r = SystemdUser::restart(m_appCfg.effectiveServiceUnit());
    if (!r.ok()) {
        notifyUser(m_appCfg.serviceName, r.stdErr.trimmed(), QSystemTrayIcon::Warning);
    }
    refreshAll();
}

void TrayController::toggleBootAutostart(bool enabled) {
    const auto r = enabled ? SystemdUser::enable(m_appCfg.effectiveServiceUnit())
                           : SystemdUser::disable(m_appCfg.effectiveServiceUnit());
    if (!r.ok()) {
        notifyUser(m_appCfg.serviceName, r.stdErr.trimmed(), QSystemTrayIcon::Warning);
    }
    refreshAll();
}

void TrayController::loadModel(const QString &alias) {
    m_apiClient.setEndpoint(m_basaltCfg.serverBaseUrl(), m_basaltCfg.apiKey());
    m_apiClient.loadModel(alias);
}

void TrayController::unloadModel(const QString &alias) {
    m_apiClient.setEndpoint(m_basaltCfg.serverBaseUrl(), m_basaltCfg.apiKey());
    m_apiClient.unloadModel(alias);
}

void TrayController::openWebConsole() {
    QDesktopServices::openUrl(QUrl(m_basaltCfg.serverBaseUrl()));
}

void TrayController::saveBasaltConfig(const BasaltConfig &cfg, bool restartAfter) {
    QString err;
    if (!cfg.save(m_appCfg.effectiveBasaltConfigPath(), &err)) {
        QMessageBox::warning(m_window, T("Error"), err);
        return;
    }
    m_basaltCfg = cfg;
    m_apiClient.setEndpoint(m_basaltCfg.serverBaseUrl(), m_basaltCfg.apiKey());
    m_window->configTab()->setContext(m_appCfg, m_basaltCfg, m_hw);
    m_window->modelsTab()->setContext(m_appCfg, m_basaltCfg, m_hw);
    m_window->benchTab()->setContext(m_appCfg, m_basaltCfg);

    if (restartAfter && m_serviceState == QStringLiteral("active")) {
        restartService();
    } else {
        refreshAll();
    }
}

void TrayController::applyUpdatedAppConfig(const AppConfig &cfg) {
    m_appCfg = cfg;
    m_basaltCfg = BasaltConfig::load(m_appCfg.effectiveBasaltConfigPath());
    m_localVersion = SystemdUser::detectLocalEngineVersion(m_appCfg);
    m_window->setMinimizeToTray(m_appCfg.minimizeToTrayOnClose && QSystemTrayIcon::isSystemTrayAvailable());
    m_window->modelsTab()->setContext(m_appCfg, m_basaltCfg, m_hw);
    m_window->configTab()->setContext(m_appCfg, m_basaltCfg, m_hw);
    m_window->engineTab()->setContext(m_appCfg, m_localVersion);
    m_window->benchTab()->setContext(m_appCfg, m_basaltCfg);
    if (m_appCfg.autoCheckUpdates) {
        m_updateTimer.start(qMax(1, m_appCfg.updateCheckHours) * 3600 * 1000);
    } else {
        m_updateTimer.stop();
    }
    syncTrayVisuals();
    pushStateToWindow();
}

void TrayController::notifyUser(const QString &title, const QString &body, QSystemTrayIcon::MessageIcon icon) {
    if (m_tray && m_appCfg.showSystemdNotifications) {
        m_tray->showMessage(title, body, icon, 4000);
    }
}

void TrayController::maybeLaunchFirstRunWizard() {
    FirstRunWizard wiz(m_appCfg, m_window);
    if (wiz.exec() == QDialog::Accepted && !wiz.installedTag().isEmpty()) {
        m_localVersion = wiz.installedTag();
        m_basaltCfg = BasaltConfig::load(m_appCfg.effectiveBasaltConfigPath());
        m_window->engineTab()->setContext(m_appCfg, m_localVersion);
        m_window->configTab()->setContext(m_appCfg, m_basaltCfg, m_hw);
        refreshAll();
    }
}

} // namespace bm
