#pragma once

#include "core/AppConfig.h"
#include "core/BasaltApiClient.h"
#include "core/BasaltConfig.h"
#include "core/HardwareInfo.h"

#include <QCheckBox>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

namespace bm {

class DashboardTab : public QWidget {
    Q_OBJECT
public:
    explicit DashboardTab(QWidget *parent = nullptr);

    void updateState(const AppConfig &appCfg, const BasaltConfig &basaltCfg,
                     const QString &serviceState, bool serviceEnabled,
                     const QString &localVersion, const QString &latestVersion,
                     const LiveServerStatus &liveStatus, const HardwareInfo &hw);
    void retranslateUi();

signals:
    void startServiceRequested();
    void stopServiceRequested();
    void restartServiceRequested();
    void toggleBootAutostartRequested(bool enabled);
    void loadModelRequested(const QString &alias);
    void unloadModelRequested(const QString &alias);
    void openWebConsoleRequested();
    void openEngineUpdateRequested();
    void refreshRequested();

private:
    QString selectedModelAlias() const;

    QLabel *m_statusLabel = nullptr;
    QLabel *m_versionLabel = nullptr;
    QLabel *m_endpointLabel = nullptr;
    QPushButton *m_btnStart = nullptr;
    QPushButton *m_btnStop = nullptr;
    QPushButton *m_btnRestart = nullptr;
    QPushButton *m_btnWebConsole = nullptr;
    QPushButton *m_btnCopyApi = nullptr;
    QPushButton *m_btnUpdateBadge = nullptr;
    QPushButton *m_btnRefresh = nullptr;
    QCheckBox *m_chkBootAutostart = nullptr;

    QLabel *m_gpuLabel = nullptr;
    QProgressBar *m_vramBar = nullptr;
    QLabel *m_ramLabel = nullptr;
    QProgressBar *m_ramBar = nullptr;
    QLabel *m_metricsLabel = nullptr;

    QTableWidget *m_modelsTable = nullptr;
    QPushButton *m_btnLoad = nullptr;
    QPushButton *m_btnUnload = nullptr;

    QString m_currentApiUrl;
    bool m_updatingBootCheckbox = false;
};

} // namespace bm
