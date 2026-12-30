#include "ui/FirstRunWizard.h"

#include "core/HardwareInfo.h"
#include "core/I18n.h"
#include "core/XdgPaths.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>

namespace bm {

FirstRunWizard::FirstRunWizard(const AppConfig &cfg, QWidget *parent)
    : QDialog(parent), m_cfg(cfg) {
    setWindowTitle(T("Basalt First-Run Setup"));
    resize(640, 440);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    const HardwareInfo hw = HardwareInfo::detect();
    const QString hwLines = hw.formattedSummary().join(QStringLiteral("<br>"));

    m_introLabel = new QLabel(
        QStringLiteral(
            "<h3>%1</h3>"
            "<p>%2</p>"
            "<p><b>XDG Paths (rootless, no sudo):</b><br>"
            "Runtime: <code>%3</code><br>"
            "CUDA 13 Libs: <code>%4</code><br>"
            "Models: <code>%5</code><br>"
            "Config: <code>%6</code></p>"
            "<p><b>Detected Hardware:</b><br>%7</p>")
            .arg(T("Install the latest Basalt engine cleanly in your XDG user directories"),
                 T("Basalt Manager will download the latest official release, verify SHA-256, provision isolated CUDA 13 libraries if needed, sync the Python .venv, and configure your systemd --user service."),
                 m_cfg.effectiveRuntimeDir(),
                 m_cfg.effectiveLibDir(),
                 m_cfg.effectiveModelsDir(),
                 m_cfg.effectiveBasaltConfigPath(),
                 hwLines),
        this
    );
    m_introLabel->setWordWrap(true);
    root->addWidget(m_introLabel);

    m_releaseLabel = new QLabel(T("Checking latest Basalt release..."), this);
    root->addWidget(m_releaseLabel);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    root->addWidget(m_log, 1);

    auto *btnRow = new QHBoxLayout();
    m_btnInstall = new QPushButton(T("Install Latest Basalt"), this);
    m_btnInstall->setEnabled(false);
    m_btnSkip = new QPushButton(T("Skip for Now"), this);
    btnRow->addStretch();
    btnRow->addWidget(m_btnSkip);
    btnRow->addWidget(m_btnInstall);
    root->addLayout(btnRow);

    connect(m_btnInstall, &QPushButton::clicked, this, &FirstRunWizard::startInstall);
    connect(m_btnSkip, &QPushButton::clicked, this, &QDialog::reject);

    fetchLatestRelease();
}

FirstRunWizard::~FirstRunWizard() {
    if (m_worker) m_worker->cancel();
    if (m_thread) { m_thread->quit(); m_thread->wait(3000); }
}

void FirstRunWizard::fetchLatestRelease() {
    auto *th = new QThread(this);
    auto *fetcher = new EngineReleaseFetcher(m_cfg.engineRepo);
    fetcher->moveToThread(th);
    connect(th, &QThread::started, fetcher, &EngineReleaseFetcher::run);
    connect(fetcher, &EngineReleaseFetcher::finished, this,
            [this, th](bool ok, const QVector<EngineRelease> &rels, const QString &err) {
                if (ok && !rels.isEmpty()) {
                    m_latest = rels.first();
                    m_releaseLabel->setText(QStringLiteral("<b>Latest release:</b> %1 (%2, %3)")
                                                .arg(m_latest.tag, m_latest.assetName, XdgPaths::formatBytes(m_latest.assetSize)));
                    m_btnInstall->setEnabled(true);
                } else {
                    m_releaseLabel->setText(QStringLiteral("Could not check GitHub releases: %1").arg(err));
                }
                th->quit();
            });
    connect(th, &QThread::finished, fetcher, &QObject::deleteLater);
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

void FirstRunWizard::startInstall() {
    if (m_latest.downloadUrl.isEmpty() || m_thread) return;
    m_btnInstall->setEnabled(false);
    m_btnSkip->setEnabled(false);
    m_progress->setVisible(true);
    m_progress->setValue(0);
    m_log->clear();

    m_thread = new QThread(this);
    m_worker = new EngineInstallWorker(m_cfg, m_latest, false, true);
    m_worker->moveToThread(m_thread);

    connect(m_thread, &QThread::started, m_worker, &EngineInstallWorker::run);
    connect(m_worker, &EngineInstallWorker::progressChanged, this, [this](int pct, const QString &stage) {
        m_progress->setValue(pct);
        m_releaseLabel->setText(stage);
    });
    connect(m_worker, &EngineInstallWorker::logLine, m_log, &QPlainTextEdit::appendPlainText);
    connect(m_worker, &EngineInstallWorker::finished, this, [this](bool ok, const QString &msg) {
        m_thread->quit();
        if (ok) {
            m_installedTag = m_latest.tag;
            QMessageBox::information(this, T("Basalt First-Run Setup"), msg);
            accept();
        } else {
            m_btnInstall->setEnabled(true);
            m_btnSkip->setEnabled(true);
            QMessageBox::warning(this, T("Error"), msg);
        }
    });
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_thread, &QThread::finished, this, [this]() {
        m_thread->deleteLater();
        m_thread = nullptr;
        m_worker = nullptr;
    });
    m_thread->start();
}

} // namespace bm
