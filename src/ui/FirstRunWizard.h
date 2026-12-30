#pragma once

#include "core/AppConfig.h"
#include "core/EngineInstaller.h"

#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>

namespace bm {

class FirstRunWizard : public QDialog {
    Q_OBJECT
public:
    explicit FirstRunWizard(const AppConfig &cfg, QWidget *parent = nullptr);
    ~FirstRunWizard() override;

    QString installedTag() const { return m_installedTag; }

private:
    void fetchLatestRelease();
    void startInstall();

    AppConfig m_cfg;
    EngineRelease m_latest;
    QString m_installedTag;

    QLabel *m_introLabel = nullptr;
    QLabel *m_releaseLabel = nullptr;
    QProgressBar *m_progress = nullptr;
    QPlainTextEdit *m_log = nullptr;
    QPushButton *m_btnInstall = nullptr;
    QPushButton *m_btnSkip = nullptr;

    QThread *m_thread = nullptr;
    EngineInstallWorker *m_worker = nullptr;
};

} // namespace bm
