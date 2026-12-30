#pragma once

#include "core/AppConfig.h"
#include "core/EngineInstaller.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QThread>
#include <QWidget>

namespace bm {

class EngineTab : public QWidget {
    Q_OBJECT
public:
    explicit EngineTab(QWidget *parent = nullptr);
    ~EngineTab() override;

    void setContext(const AppConfig &appCfg, const QString &localVersion);
    void setDemoSummary(const QString &summaryHtml);
    void fetchReleases();
    void retranslateUi();

signals:
    void engineChanged(const QString &installedTag, bool isDowngrade);
    void latestReleaseDiscovered(const QString &latestTag);

private:
    void refreshLocalSummary();
    void installSelectedRelease();
    void cancelInstall();
    void rollbackRuntime();
    void syncUnitAndWrappers();
    void onReleaseSelectionChanged();

    AppConfig m_appCfg;
    QString m_localVersion;
    QVector<EngineRelease> m_releases;

    QLabel *m_summaryLabel = nullptr;
    QTableWidget *m_releaseTable = nullptr;
    QPlainTextEdit *m_notesView = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_stageLabel = nullptr;

    QPushButton *m_btnFetch = nullptr;
    QPushButton *m_btnInstall = nullptr;
    QPushButton *m_btnCancel = nullptr;
    QPushButton *m_btnRollback = nullptr;
    QPushButton *m_btnSyncUnit = nullptr;

    QThread *m_fetchThread = nullptr;
    QThread *m_installThread = nullptr;
    EngineInstallWorker *m_installWorker = nullptr;
};

} // namespace bm
