#include "ui/EngineTab.h"

#include "core/I18n.h"
#include "core/SystemdUser.h"
#include "core/XdgPaths.h"

#include <QFileInfo>
#include <QFontDatabase>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSplitter>
#include <QVBoxLayout>

namespace bm {

EngineTab::EngineTab(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *infoGroup = new QGroupBox(this);
    infoGroup->setObjectName(QStringLiteral("infoGroup"));
    auto *infoLayout = new QVBoxLayout(infoGroup);
    m_summaryLabel = new QLabel(infoGroup);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoLayout->addWidget(m_summaryLabel);
    root->addWidget(infoGroup);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    m_releaseTable = new QTableWidget(0, 4, splitter);
    m_releaseTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_releaseTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_releaseTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_releaseTable->verticalHeader()->setVisible(false);
    m_releaseTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_releaseTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_releaseTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_releaseTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    m_notesView = new QPlainTextEdit(splitter);
    m_notesView->setReadOnly(true);
    m_notesView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    splitter->addWidget(m_releaseTable);
    splitter->addWidget(m_notesView);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setVisible(false);
    m_stageLabel = new QLabel(this);
    m_stageLabel->setVisible(false);
    root->addWidget(m_progressBar);
    root->addWidget(m_stageLabel);

    auto *btnBar = new QHBoxLayout();
    m_btnFetch = new QPushButton(this);
    m_btnInstall = new QPushButton(this);
    m_btnInstall->setEnabled(false);
    m_btnCancel = new QPushButton(this);
    m_btnCancel->setEnabled(false);
    m_btnRollback = new QPushButton(this);
    m_btnSyncUnit = new QPushButton(this);

    btnBar->addWidget(m_btnFetch);
    btnBar->addWidget(m_btnInstall);
    btnBar->addWidget(m_btnCancel);
    btnBar->addStretch();
    btnBar->addWidget(m_btnRollback);
    btnBar->addWidget(m_btnSyncUnit);
    root->addLayout(btnBar);

    connect(m_btnFetch, &QPushButton::clicked, this, &EngineTab::fetchReleases);
    connect(m_btnInstall, &QPushButton::clicked, this, &EngineTab::installSelectedRelease);
    connect(m_btnCancel, &QPushButton::clicked, this, &EngineTab::cancelInstall);
    connect(m_btnRollback, &QPushButton::clicked, this, &EngineTab::rollbackRuntime);
    connect(m_btnSyncUnit, &QPushButton::clicked, this, &EngineTab::syncUnitAndWrappers);
    connect(m_releaseTable, &QTableWidget::itemSelectionChanged, this, &EngineTab::onReleaseSelectionChanged);

    retranslateUi();
}

EngineTab::~EngineTab() {
    if (m_installWorker) m_installWorker->cancel();
    if (m_installThread) { m_installThread->quit(); m_installThread->wait(3000); }
    if (m_fetchThread) { m_fetchThread->quit(); m_fetchThread->wait(2000); }
}

void EngineTab::retranslateUi() {
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("infoGroup"))) g->setTitle(T("Local XDG Basalt Runtime"));
    m_btnFetch->setText(T("Check Releases"));
    m_btnInstall->setText(T("Install / Update Selected"));
    m_btnCancel->setText(T("Cancel"));
    m_btnRollback->setText(TQ("Rollback Previous"));
    m_btnSyncUnit->setText(TQ("Sync systemd Unit & CLI Wrappers"));
    m_releaseTable->setHorizontalHeaderLabels({T("Version"), T("Published"), T("Archive"), T("Size")});
}

void EngineTab::setContext(const AppConfig &appCfg, const QString &localVersion) {
    const bool first = m_releases.isEmpty();
    m_appCfg = appCfg;
    m_localVersion = localVersion;
    refreshLocalSummary();
    if (first) {
        fetchReleases();
    }
}

void EngineTab::setDemoSummary(const QString &summaryHtml) {
    m_summaryLabel->setText(summaryHtml);
}

void EngineTab::refreshLocalSummary() {
    const QString rt = m_appCfg.effectiveRuntimeDir();
    const QString libDir = m_appCfg.effectiveLibDir();
    const QString ver = m_localVersion.isEmpty() ? T("Not installed") : m_localVersion;
    const QString uv = EngineVersionUtil::findUvBinary();
    const bool hasVenv = QFileInfo::exists(rt + QStringLiteral("/.venv/bin/python"));
    const bool hasUnit = SystemdUser::unitFileExists(m_appCfg.serviceName);
    const QStringList missingLibs = EngineVersionUtil::missingCudaLibs(m_appCfg);

    QStringList lines;
    lines << QStringLiteral("<b>Installed:</b> %1  |  <b>Platform:</b> %2  |  <b>Runtime:</b> %3")
                 .arg(ver, EngineVersionUtil::hostPlatformTag(), rt);
    lines << QStringLiteral("<b>CUDA 13 Libs (%1):</b> %2  |  <b>.venv:</b> %3  |  <b>uv:</b> %4  |  <b>systemd unit:</b> %5")
                 .arg(libDir,
                      missingLibs.isEmpty() ? QStringLiteral("OK") : QStringLiteral("Missing (%1)").arg(missingLibs.join(QStringLiteral(", "))),
                      hasVenv ? QStringLiteral("OK") : QStringLiteral("Missing"),
                      uv.isEmpty() ? QStringLiteral("Not found") : uv,
                      hasUnit ? QStringLiteral("Installed") : QStringLiteral("Missing"));
    m_summaryLabel->setText(lines.join(QStringLiteral("<br>")));
    m_btnRollback->setEnabled(EngineVersionUtil::hasRollbackBackup(m_appCfg) && !m_installThread);
}

void EngineTab::fetchReleases() {
    if (m_fetchThread) return;
    m_btnFetch->setEnabled(false);
    m_stageLabel->setText(T("Fetching releases from GitHub..."));
    m_stageLabel->setVisible(true);

    m_fetchThread = new QThread(this);
    auto *fetcher = new EngineReleaseFetcher(m_appCfg.engineRepo);
    fetcher->moveToThread(m_fetchThread);
    connect(m_fetchThread, &QThread::started, fetcher, &EngineReleaseFetcher::run);
    connect(fetcher, &EngineReleaseFetcher::finished, this,
            [this](bool ok, const QVector<EngineRelease> &releases, const QString &err) {
                m_btnFetch->setEnabled(true);
                m_stageLabel->setVisible(false);
                if (!ok) {
                    m_notesView->setPlainText(QStringLiteral("Failed to fetch releases: %1").arg(err));
                } else {
                    m_releases = releases;
                    m_releaseTable->setRowCount(releases.size());
                    for (int i = 0; i < releases.size(); ++i) {
                        const auto &r = releases[i];
                        QString tagLabel = r.tag;
                        if (r.tag == m_localVersion) tagLabel += QStringLiteral(" (installed)");
                        else if (i == 0) tagLabel += QStringLiteral(" (latest)");

                        auto *tagItem = new QTableWidgetItem(tagLabel);
                        if (r.tag == m_localVersion) {
                            tagItem->setForeground(QColor(QStringLiteral("#16A34A")));
                            QFont f = tagItem->font();
                            f.setBold(true);
                            tagItem->setFont(f);
                        } else if (i == 0 && EngineVersionUtil::isNewerVersion(r.tag, m_localVersion)) {
                            tagItem->setForeground(QColor(QStringLiteral("#2563EB")));
                            QFont f = tagItem->font();
                            f.setBold(true);
                            tagItem->setFont(f);
                        }
                        m_releaseTable->setItem(i, 0, tagItem);
                        m_releaseTable->setItem(i, 1, new QTableWidgetItem(r.publishedAt));
                        m_releaseTable->setItem(i, 2, new QTableWidgetItem(r.assetName));
                        m_releaseTable->setItem(i, 3, new QTableWidgetItem(XdgPaths::formatBytes(r.assetSize)));
                    }
                    if (!releases.isEmpty()) {
                        m_releaseTable->selectRow(0);
                        emit latestReleaseDiscovered(releases.first().tag);
                    }
                }
                m_fetchThread->quit();
            });
    connect(m_fetchThread, &QThread::finished, fetcher, &QObject::deleteLater);
    connect(m_fetchThread, &QThread::finished, this, [this]() {
        m_fetchThread->deleteLater();
        m_fetchThread = nullptr;
    });
    m_fetchThread->start();
}

void EngineTab::onReleaseSelectionChanged() {
    const int row = m_releaseTable->currentRow();
    const bool valid = (row >= 0 && row < m_releases.size());
    m_btnInstall->setEnabled(valid && !m_installThread);
    if (!valid || m_installThread) return;

    const auto &r = m_releases[row];
    QString header = QStringLiteral("# %1 (%2) — %3 (%4)\n")
                         .arg(r.tag, r.publishedAt, r.assetName, XdgPaths::formatBytes(r.assetSize));
    if (!r.cudaVersion.isEmpty() || r.minDriver > 0) {
        header += QStringLiteral("CUDA: %1 | Min NVIDIA driver: %2\n").arg(r.cudaVersion).arg(r.minDriver);
    }
    if (!r.expectedSha256.isEmpty()) {
        header += QStringLiteral("SHA-256: %1\n").arg(r.expectedSha256);
    }
    header += QStringLiteral("\n") + r.notes;
    m_notesView->setPlainText(header);
}

void EngineTab::installSelectedRelease() {
    const int row = m_releaseTable->currentRow();
    if (row < 0 || row >= m_releases.size() || m_installThread) return;
    const EngineRelease rel = m_releases[row];

    const bool isDowngrade = !m_localVersion.isEmpty() && EngineVersionUtil::isNewerVersion(m_localVersion, rel.tag);
    const QString prompt = (rel.tag == m_localVersion)
                               ? TF("Version {version} is already installed. Reinstall anyway?", {{QStringLiteral("version"), rel.tag}})
                               : QStringLiteral("Install Basalt %1 into %2?\n\nThis will verify SHA-256, sync .venv, ensure CUDA 13 runtime libs, and swap atomically (previous version kept for rollback).")
                                     .arg(rel.tag, m_appCfg.effectiveRuntimeDir());
    if (QMessageBox::question(this, T("Update Engine"), prompt, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes) {
        return;
    }

    m_notesView->clear();
    m_progressBar->setValue(0);
    m_progressBar->setVisible(true);
    m_stageLabel->setVisible(true);
    m_btnInstall->setEnabled(false);
    m_btnFetch->setEnabled(false);
    m_btnRollback->setEnabled(false);
    m_btnCancel->setEnabled(true);

    m_installThread = new QThread(this);
    m_installWorker = new EngineInstallWorker(m_appCfg, rel, true, true);
    m_installWorker->moveToThread(m_installThread);

    connect(m_installThread, &QThread::started, m_installWorker, &EngineInstallWorker::run);
    connect(m_installWorker, &EngineInstallWorker::progressChanged, this, [this](int pct, const QString &stage) {
        m_progressBar->setValue(pct);
        m_stageLabel->setText(stage);
    });
    connect(m_installWorker, &EngineInstallWorker::logLine, this, [this](const QString &line) {
        m_notesView->appendPlainText(line);
    });
    connect(m_installWorker, &EngineInstallWorker::finished, this,
            [this, rel, isDowngrade](bool ok, const QString &msg) {
                m_btnCancel->setEnabled(false);
                m_btnFetch->setEnabled(true);
                m_progressBar->setVisible(false);
                m_stageLabel->setText(msg);
                m_notesView->appendPlainText(QStringLiteral("\n=== %1 ===").arg(msg));
                m_installThread->quit();

                if (ok) {
                    m_localVersion = rel.tag;
                    refreshLocalSummary();
                    emit engineChanged(rel.tag, isDowngrade);
                    QMessageBox::information(this, T("Update Engine"), msg);
                } else {
                    QMessageBox::warning(this, T("Error"), msg);
                }
            });
    connect(m_installThread, &QThread::finished, m_installWorker, &QObject::deleteLater);
    connect(m_installThread, &QThread::finished, this, [this]() {
        m_installThread->deleteLater();
        m_installThread = nullptr;
        m_installWorker = nullptr;
        refreshLocalSummary();
        onReleaseSelectionChanged();
    });
    m_installThread->start();
}

void EngineTab::cancelInstall() {
    if (m_installWorker) {
        m_installWorker->cancel();
        m_btnCancel->setEnabled(false);
    }
}

void EngineTab::rollbackRuntime() {
    if (QMessageBox::question(this, T("Rollback Previous"),
                              T("Restore the previous Basalt runtime backup?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (!EngineVersionUtil::rollbackRuntime(m_appCfg, &err)) {
        QMessageBox::warning(this, T("Error"), err);
        return;
    }
    m_localVersion = SystemdUser::detectLocalEngineVersion(m_appCfg);
    refreshLocalSummary();
    emit engineChanged(m_localVersion, false);
    QMessageBox::information(this, T("Rollback Previous"),
                             QStringLiteral("Rolled back to %1.").arg(m_localVersion));
}

void EngineTab::syncUnitAndWrappers() {
    QString err1, err2;
    const bool ok1 = SystemdUser::writeUnitFileAndReload(m_appCfg, &err1);
    const bool ok2 = SystemdUser::installCliWrappers(m_appCfg, &err2);
    refreshLocalSummary();
    if (ok1 && ok2) {
        QMessageBox::information(
            this, T("Sync systemd Unit & CLI Wrappers"),
            QStringLiteral("Updated:\n- %1\n- %2/basalt*")
                .arg(XdgPaths::systemdUnitFile(m_appCfg.serviceName), XdgPaths::localBinDir())
        );
    } else {
        QMessageBox::warning(this, T("Error"), (err1 + QLatin1Char('\n') + err2).trimmed());
    }
}

} // namespace bm
