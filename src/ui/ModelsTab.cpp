#include "ui/ModelsTab.h"

#include "core/BasaltPack.h"
#include "core/I18n.h"
#include "core/XdgPaths.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

namespace bm {

ModelsTab::ModelsTab(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    // Top search / refresh bar
    auto *topBar = new QHBoxLayout();
    m_searchEdit = new QLineEdit(this);
    m_btnSearchHf = new QPushButton(this);
    m_btnRefresh = new QPushButton(this);
    m_chkLocalOnly = new QCheckBox(this);
    topBar->addWidget(m_searchEdit, 1);
    topBar->addWidget(m_btnSearchHf);
    topBar->addWidget(m_btnRefresh);
    topBar->addWidget(m_chkLocalOnly);
    root->addLayout(topBar);

    m_statusLabel = new QLabel(this);
    root->addWidget(m_statusLabel);

    // Split: models table + pack metadata & hardware advisor inspector
    auto *splitter = new QSplitter(Qt::Vertical, this);

    m_table = new QTableWidget(0, 6, splitter);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);

    m_inspector = new QTextEdit(splitter);
    m_inspector->setReadOnly(true);
    m_inspector->setMaximumHeight(180);
    splitter->addWidget(m_table);
    splitter->addWidget(m_inspector);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // Download progress row
    auto *dlRow = new QHBoxLayout();
    m_dlProgress = new QProgressBar(this);
    m_dlProgress->setRange(0, 1000);
    m_dlProgress->setVisible(false);
    m_dlLabel = new QLabel(this);
    m_dlLabel->setVisible(false);
    dlRow->addWidget(m_dlProgress, 1);
    dlRow->addWidget(m_dlLabel, 1);
    root->addLayout(dlRow);

    // Bottom action bar
    auto *actBar = new QHBoxLayout();
    m_btnDownload = new QPushButton(this);
    m_btnStopDl = new QPushButton(this);
    m_btnStopDl->setEnabled(false);
    m_btnRegister = new QPushButton(this);
    m_btnDelete = new QPushButton(this);
    m_btnSha256 = new QPushButton(this);
    m_btnLoad = new QPushButton(this);
    m_btnUnload = new QPushButton(this);

    actBar->addWidget(m_btnDownload);
    actBar->addWidget(m_btnStopDl);
    actBar->addSpacing(8);
    actBar->addWidget(m_btnRegister);
    actBar->addWidget(m_btnLoad);
    actBar->addWidget(m_btnUnload);
    actBar->addStretch();
    actBar->addWidget(m_btnSha256);
    actBar->addWidget(m_btnDelete);
    root->addLayout(actBar);

    // Connections
    connect(m_btnRefresh, &QPushButton::clicked, this, &ModelsTab::refreshCatalog);
    connect(m_btnSearchHf, &QPushButton::clicked, this, &ModelsTab::startHfSearch);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, &ModelsTab::startHfSearch);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ModelsTab::populateTable);
    connect(m_chkLocalOnly, &QCheckBox::toggled, this, &ModelsTab::populateTable);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ModelsTab::onSelectionChanged);
    connect(m_btnDownload, &QPushButton::clicked, this, &ModelsTab::startDownloadSelected);
    connect(m_btnStopDl, &QPushButton::clicked, this, &ModelsTab::stopDownload);
    connect(m_btnRegister, &QPushButton::clicked, this, &ModelsTab::registerSelectedInConfig);
    connect(m_btnDelete, &QPushButton::clicked, this, &ModelsTab::deleteSelectedLocal);
    connect(m_btnSha256, &QPushButton::clicked, this, &ModelsTab::computeSelectedSha256);
    connect(m_btnLoad, &QPushButton::clicked, this, [this]() {
        const int idx = selectedRowDataIndex();
        if (idx < 0) return;
        const QString alias = registeredAliasForRow(m_rows[idx]);
        if (!alias.isEmpty()) emit loadModelRequested(alias);
    });
    connect(m_btnUnload, &QPushButton::clicked, this, [this]() {
        const int idx = selectedRowDataIndex();
        if (idx < 0) return;
        const QString alias = registeredAliasForRow(m_rows[idx]);
        if (!alias.isEmpty()) emit unloadModelRequested(alias);
    });

    retranslateUi();
}

ModelsTab::~ModelsTab() {
    if (m_dlWorker) m_dlWorker->cancel();
    if (m_scanWorker) m_scanWorker->cancel();
    if (m_searchWorker) m_searchWorker->cancel();
    if (m_dlThread) { m_dlThread->quit(); m_dlThread->wait(3000); }
    if (m_scanThread) { m_scanThread->quit(); m_scanThread->wait(2000); }
    if (m_searchThread) { m_searchThread->quit(); m_searchThread->wait(2000); }
}

void ModelsTab::retranslateUi() {
    m_searchEdit->setPlaceholderText(T("Filter list or type a query and press Enter to search Hugging Face..."));
    m_btnSearchHf->setText(T("Search Hugging Face"));
    m_btnRefresh->setText(T("Refresh / Check"));
    m_chkLocalOnly->setText(T("Installed only"));
    m_btnDownload->setText(T("Download Model"));
    m_btnStopDl->setText(T("Stop Download"));
    m_btnRegister->setText(T("Add / Edit in Config"));
    m_btnDelete->setText(T("Delete Selected"));
    m_btnSha256->setText(T("Compute SHA-256"));
    m_btnLoad->setText(T("Load into Engine"));
    m_btnUnload->setText(T("Unload from Engine"));

    m_table->setHorizontalHeaderLabels({
        T("Model"), T("Repository"), T("Status"), T("Local Size"), T("Remote Size"), T("Config Alias")
    });
}

void ModelsTab::setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg, const HardwareInfo &hw) {
    const bool first = m_rows.isEmpty();
    m_appCfg = appCfg;
    m_basaltCfg = basaltCfg;
    m_hw = hw;
    populateTable();
    if (first) {
        refreshCatalog();
    }
}

void ModelsTab::setHardwareInfo(const HardwareInfo &hw) {
    const bool changed = (m_hw.gpus.size() != hw.gpus.size() || m_hw.ramTotalBytes != hw.ramTotalBytes);
    m_hw = hw;
    if (changed) {
        onSelectionChanged();
    }
}

void ModelsTab::setLoadedModels(const QStringList &loadedAliases) {
    if (m_loadedAliases != loadedAliases) {
        m_loadedAliases = loadedAliases;
        populateTable();
    }
}

void ModelsTab::loadDemoRows(const QString &displayDir, const QVector<ModelRow> &rows, const QString &inspectorHtml) {
    m_rows = rows;
    m_statusLabel->setText(QStringLiteral("%1 (%2)").arg(displayDir).arg(rows.size()));
    populateTable();
    if (!inspectorHtml.isEmpty()) {
        m_inspector->setHtml(inspectorHtml);
    }
}

void ModelsTab::refreshCatalog() {
    if (m_scanThread) return;
    m_statusLabel->setText(T("Scanning local models and official Hugging Face catalog..."));
    m_btnRefresh->setEnabled(false);

    m_scanThread = new QThread(this);
    m_scanWorker = new HfCatalogScanWorker(m_appCfg.effectiveModelsDir(), m_appCfg.hfOwner);
    m_scanWorker->moveToThread(m_scanThread);

    connect(m_scanThread, &QThread::started, m_scanWorker, &HfCatalogScanWorker::run);
    connect(m_scanWorker, &HfCatalogScanWorker::finished, this,
            [this](bool ok, const QVector<ModelRow> &rows, const QString &hfErr) {
                Q_UNUSED(ok);
                m_rows = rows;
                m_btnRefresh->setEnabled(true);
                if (!hfErr.isEmpty()) {
                    m_statusLabel->setText(TF("Local scan complete (HF warning: {err})", {{QStringLiteral("err"), hfErr}}));
                } else {
                    m_statusLabel->setText(QStringLiteral("%1 (%2)").arg(m_appCfg.effectiveModelsDir()).arg(rows.size()));
                }
                populateTable();
                emit catalogScanFinished();
                m_scanThread->quit();
            });
    connect(m_scanThread, &QThread::finished, m_scanWorker, &QObject::deleteLater);
    connect(m_scanThread, &QThread::finished, this, [this]() {
        m_scanThread->deleteLater();
        m_scanThread = nullptr;
        m_scanWorker = nullptr;
    });
    m_scanThread->start();
}

void ModelsTab::startHfSearch() {
    const QString query = m_searchEdit->text().trimmed();
    if (query.isEmpty()) {
        refreshCatalog();
        return;
    }
    if (m_searchThread) return;
    m_statusLabel->setText(T("Searching Hugging Face…"));
    m_btnSearchHf->setEnabled(false);

    m_searchThread = new QThread(this);
    m_searchWorker = new HfSearchWorker(m_appCfg.effectiveModelsDir(), query);
    m_searchWorker->moveToThread(m_searchThread);

    connect(m_searchThread, &QThread::started, m_searchWorker, &HfSearchWorker::run);
    connect(m_searchWorker, &HfSearchWorker::progress, this, [this](int done, int total) {
        m_statusLabel->setText(QStringLiteral("%1 (%2/%3)").arg(T("Searching Hugging Face…")).arg(done).arg(total));
    });
    connect(m_searchWorker, &HfSearchWorker::finished, this,
            [this, query](bool ok, const QVector<ModelRow> &rows, const QString &err) {
                m_btnSearchHf->setEnabled(true);
                if (!ok && !err.isEmpty()) {
                    m_statusLabel->setText(TF("Failed to check models: {err}", {{QStringLiteral("err"), err}}));
                } else {
                    m_rows = rows;
                    m_statusLabel->setText(QStringLiteral("HF search '%1': %2 model pack(s)").arg(query).arg(rows.size()));
                    populateTable();
                }
                m_searchThread->quit();
            });
    connect(m_searchThread, &QThread::finished, m_searchWorker, &QObject::deleteLater);
    connect(m_searchThread, &QThread::finished, this, [this]() {
        m_searchThread->deleteLater();
        m_searchThread = nullptr;
        m_searchWorker = nullptr;
    });
    m_searchThread->start();
}

QString ModelsTab::registeredAliasForRow(const ModelRow &r) const {
    const int idx = m_basaltCfg.findModelIndexByPath(r.localPath, m_appCfg.effectiveBasaltConfigPath());
    if (idx >= 0) {
        return m_basaltCfg.models[idx].value(QStringLiteral("alias")).toString();
    }
    return {};
}

void ModelsTab::populateTable() {
    const QString filter = m_searchEdit->text().trimmed().toLower();
    const bool localOnly = m_chkLocalOnly->isChecked();

    m_visibleIndices.clear();
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto &r = m_rows[i];
        if (localOnly && !r.isLocal) continue;
        if (!filter.isEmpty() &&
            !r.displayName.toLower().contains(filter) &&
            !r.repo.toLower().contains(filter)) {
            continue;
        }
        m_visibleIndices.append(i);
    }

    m_table->setRowCount(m_visibleIndices.size());
    for (int row = 0; row < m_visibleIndices.size(); ++row) {
        const auto &r = m_rows[m_visibleIndices[row]];
        const QString alias = registeredAliasForRow(r);
        const bool isLoaded = !alias.isEmpty() && m_loadedAliases.contains(alias);

        QString statusText = r.status;
        if (r.status == QStringLiteral("up_to_date")) statusText = T("Up to date");
        else if (r.status == QStringLiteral("update_available")) statusText = T("Update available");
        else if (r.status == QStringLiteral("not_on_hf")) statusText = T("Local / Custom");
        else if (r.status == QStringLiteral("remote_only")) statusText = T("Available on HF");
        if (r.isPartial) statusText += QStringLiteral(" (partial)");
        if (r.hasBadPart) statusText += QStringLiteral(" (sha-bad)");
        if (isLoaded) statusText += QStringLiteral(" ★");

        auto setCol = [&](int col, const QString &text) {
            auto *it = new QTableWidgetItem(text);
            m_table->setItem(row, col, it);
            return it;
        };

        auto *nameItem = setCol(0, r.displayName);
        setCol(1, r.repo.isEmpty() ? QStringLiteral("—") : r.repo);
        auto *stItem = setCol(2, statusText);
        setCol(3, r.isLocal ? XdgPaths::formatBytes(r.localSize) : QStringLiteral("—"));
        setCol(4, r.remoteSize >= 0 ? XdgPaths::formatBytes(r.remoteSize) : QStringLiteral("—"));
        setCol(5, alias.isEmpty() ? QStringLiteral("—") : alias);

        if (isLoaded) {
            nameItem->setForeground(QColor(QStringLiteral("#16A34A")));
            stItem->setForeground(QColor(QStringLiteral("#16A34A")));
            QFont bf = nameItem->font();
            bf.setBold(true);
            nameItem->setFont(bf);
        } else if (r.hasUpdate) {
            stItem->setForeground(QColor(QStringLiteral("#2563EB")));
        } else if (r.isPartial || r.hasBadPart) {
            stItem->setForeground(QColor(QStringLiteral("#D97706")));
        }
    }
    if (m_table->rowCount() > 0 && m_table->currentRow() < 0) {
        m_table->selectRow(0);
    }
    onSelectionChanged();
}

int ModelsTab::selectedRowDataIndex() const {
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_visibleIndices.size()) return -1;
    return m_visibleIndices[row];
}

void ModelsTab::onSelectionChanged() {
    const int idx = selectedRowDataIndex();
    const bool has = (idx >= 0);
    const bool dlRunning = (m_dlThread != nullptr);

    if (!has) {
        m_inspector->clear();
        m_btnDownload->setEnabled(false);
        m_btnRegister->setEnabled(false);
        m_btnDelete->setEnabled(false);
        m_btnSha256->setEnabled(false);
        m_btnLoad->setEnabled(false);
        m_btnUnload->setEnabled(false);
        return;
    }

    const ModelRow &r = m_rows[idx];
    const QString alias = registeredAliasForRow(r);
    const bool canDl = (!r.parts.isEmpty() && !r.parts.first().downloadUrl.isEmpty()) &&
                       (!r.isLocal || r.hasUpdate || r.isPartial);

    m_btnDownload->setEnabled(!dlRunning && canDl);
    m_btnDownload->setText(r.hasUpdate ? T("Update Selected") : (r.isPartial ? T("Resume") : T("Download Model")));
    m_btnRegister->setEnabled(r.isLocal);
    m_btnDelete->setEnabled(r.isLocal && !dlRunning);
    m_btnSha256->setEnabled(r.isLocal);
    m_btnLoad->setEnabled(!alias.isEmpty());
    m_btnUnload->setEnabled(!alias.isEmpty());

    QStringList lines;
    lines << QStringLiteral("<b>%1</b> (%2)").arg(r.displayName.toHtmlEscaped(),
                                                  r.repo.isEmpty() ? QStringLiteral("local") : r.repo.toHtmlEscaped());
    if (r.isMultiPart) {
        lines << QStringLiteral("Multi-part pack: %1 parts").arg(r.partCount);
    }

    if (r.isLocal && QFileInfo::exists(r.localPath)) {
        const BasaltPackMeta meta = BasaltPack::readPackMeta(r.localPath);
        if (meta.valid) {
            const auto &s = meta.summary;
            QString spec = QStringLiteral("Arch: <b>%1</b> | Layers: %2 | Context: %3 | Heads: %4/%5")
                               .arg(s.arch.isEmpty() ? QStringLiteral("?") : s.arch)
                               .arg(s.blockCount)
                               .arg(s.contextLength)
                               .arg(s.headCount)
                               .arg(s.kvHeadCount);
            if (s.experts > 0) {
                spec += QStringLiteral(" | MoE: %1 (%2 active)").arg(s.experts).arg(s.expertUsed);
            }
            if (meta.hasVision) spec += QStringLiteral(" | Vision");
            if (meta.hasMtp) spec += QStringLiteral(" | MTP");
            lines << spec;

            const qint64 sz = BasaltPack::packTotalSizeOnDisk(r.localPath);
            for (const QString &adv : BasaltPack::buildModelAdvice(sz, s, m_hw)) {
                lines << adv.toHtmlEscaped();
            }
        }
    } else {
        for (const QString &hl : m_hw.formattedSummary()) {
            lines << hl.toHtmlEscaped();
        }
    }

    m_inspector->setHtml(lines.join(QStringLiteral("<br>")));
}

void ModelsTab::startDownloadSelected() {
    const int idx = selectedRowDataIndex();
    if (idx < 0 || m_dlThread) return;
    const ModelRow row = m_rows[idx];

    m_dlProgress->setValue(0);
    m_dlProgress->setVisible(true);
    m_dlLabel->setText(QStringLiteral("Starting %1...").arg(row.displayName));
    m_dlLabel->setVisible(true);
    m_btnDownload->setEnabled(false);
    m_btnStopDl->setEnabled(true);
    emit downloadActivityChanged(true, row.displayName);

    m_dlThread = new QThread(this);
    m_dlWorker = new ModelDownloadWorker(m_appCfg.effectiveModelsDir(), row, m_appCfg.keepPrevVersions);
    m_dlWorker->moveToThread(m_dlThread);

    connect(m_dlThread, &QThread::started, m_dlWorker, &ModelDownloadWorker::run);
    connect(m_dlWorker, &ModelDownloadWorker::progressChanged, this, [this](double pct, const QString &txt) {
        m_dlProgress->setValue(static_cast<int>(pct * 10.0));
        m_dlLabel->setText(txt);
        emit downloadActivityChanged(true, txt);
    });
    connect(m_dlWorker, &ModelDownloadWorker::finished, this,
            [this, row](bool ok, bool cancelled, const QString &primaryPath, const QString &msg) {
                m_btnStopDl->setEnabled(false);
                m_dlProgress->setVisible(false);
                m_dlLabel->setVisible(false);
                emit downloadActivityChanged(false, {});
                m_dlThread->quit();

                if (ok) {
                    m_statusLabel->setText(msg);
                    refreshCatalog();
                    // Offer automatic hardware-tuned registration if not already in config
                    const QString bCfgPath = m_appCfg.effectiveBasaltConfigPath();
                    if (m_basaltCfg.findModelIndexByPath(primaryPath, bCfgPath) < 0 &&
                        BasaltPack::isPackCompleteOnDisk(primaryPath)) {
                        const auto answer = QMessageBox::question(
                            this, T("Models Manager"),
                            QStringLiteral("%1\n\n%2").arg(msg, T("Register this model in basalt_config.json with hardware-recommended settings?")),
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes
                        );
                        if (answer == QMessageBox::Yes) {
                            const BasaltPackMeta meta = BasaltPack::readPackMeta(primaryPath);
                            const qint64 packSize = BasaltPack::packTotalSizeOnDisk(primaryPath);
                            QJsonObject entry = BasaltPack::suggestModelEntry(meta.summary.arch, meta.summary, m_hw, packSize);
                            entry.insert(QStringLiteral("alias"), m_basaltCfg.suggestUniqueAlias(primaryPath));
                            entry.insert(QStringLiteral("model"), primaryPath);
                            m_basaltCfg.upsertModel(entry, bCfgPath);
                            emit basaltConfigChanged(m_basaltCfg, true);
                        }
                    }
                } else if (cancelled) {
                    m_statusLabel->setText(T("Download stopped"));
                    refreshCatalog();
                } else {
                    QMessageBox::warning(this, T("Error"), msg);
                    refreshCatalog();
                }
            });
    connect(m_dlThread, &QThread::finished, m_dlWorker, &QObject::deleteLater);
    connect(m_dlThread, &QThread::finished, this, [this]() {
        m_dlThread->deleteLater();
        m_dlThread = nullptr;
        m_dlWorker = nullptr;
        onSelectionChanged();
    });
    m_dlThread->start();
}

void ModelsTab::stopDownload() {
    if (m_dlWorker) {
        m_dlWorker->cancel();
        m_btnStopDl->setEnabled(false);
        m_dlLabel->setText(T("Stopping download (keeping .part for resume)..."));
    }
}

void ModelsTab::registerSelectedInConfig() {
    const int idx = selectedRowDataIndex();
    if (idx < 0) return;
    const ModelRow &r = m_rows[idx];
    if (!r.isLocal) return;

    const QString bCfgPath = m_appCfg.effectiveBasaltConfigPath();
    const int existingIdx = m_basaltCfg.findModelIndexByPath(r.localPath, bCfgPath);
    const BasaltPackMeta meta = BasaltPack::readPackMeta(r.localPath);
    const qint64 packSize = BasaltPack::packTotalSizeOnDisk(r.localPath);

    QJsonObject entry = (existingIdx >= 0)
                            ? m_basaltCfg.models[existingIdx]
                            : BasaltPack::suggestModelEntry(meta.summary.arch, meta.summary, m_hw, packSize);
    if (!entry.contains(QStringLiteral("alias"))) {
        entry.insert(QStringLiteral("alias"), m_basaltCfg.suggestUniqueAlias(r.localPath));
    }
    entry.insert(QStringLiteral("model"), r.localPath);

    QDialog dlg(this);
    dlg.setWindowTitle(T("Add / Edit in Config"));
    dlg.resize(480, 320);
    auto *form = new QFormLayout(&dlg);

    auto *aliasEdit = new QLineEdit(entry.value(QStringLiteral("alias")).toString(), &dlg);
    auto *gpuEdit = new QLineEdit(entry.value(QStringLiteral("gpu")).toVariant().toString(), &dlg);
    auto *kvCombo = new QComboBox(&dlg);
    kvCombo->setEditable(true);
    kvCombo->addItems(BasaltPack::allKnownKvOptions(meta.summary.arch));
    kvCombo->setCurrentText(entry.value(QStringLiteral("kv")).toString());

    auto *ctxSpin = new QSpinBox(&dlg);
    ctxSpin->setRange(1024, 1048576);
    ctxSpin->setSingleStep(8192);
    ctxSpin->setValue(entry.value(QStringLiteral("max-context")).toInt(131072));

    auto *visionCombo = new QComboBox(&dlg);
    visionCombo->addItems({QStringLiteral("dynamic"), QStringLiteral("on"), QStringLiteral("off"), QStringLiteral("")});
    visionCombo->setCurrentText(entry.value(QStringLiteral("vision")).toString(QStringLiteral("dynamic")));

    form->addRow(T("Alias:"), aliasEdit);
    form->addRow(T("Model File:"), new QLabel(r.localPath, &dlg));
    form->addRow(T("GPU:"), gpuEdit);
    form->addRow(T("KV Cache:"), kvCombo);
    form->addRow(T("Max Context:"), ctxSpin);
    form->addRow(T("Vision:"), visionCombo);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return;

    const QString alias = aliasEdit->text().trimmed();
    if (alias.isEmpty()) return;
    entry.insert(QStringLiteral("alias"), alias);
    if (!gpuEdit->text().trimmed().isEmpty()) entry.insert(QStringLiteral("gpu"), gpuEdit->text().trimmed());
    if (!kvCombo->currentText().trimmed().isEmpty()) entry.insert(QStringLiteral("kv"), kvCombo->currentText().trimmed());
    entry.insert(QStringLiteral("max-context"), ctxSpin->value());
    if (!visionCombo->currentText().isEmpty()) entry.insert(QStringLiteral("vision"), visionCombo->currentText());
    else entry.remove(QStringLiteral("vision"));

    m_basaltCfg.upsertModel(entry, bCfgPath);
    emit basaltConfigChanged(m_basaltCfg, true);
    populateTable();
}

void ModelsTab::deleteSelectedLocal() {
    const int idx = selectedRowDataIndex();
    if (idx < 0) return;
    const ModelRow &r = m_rows[idx];
    if (!r.isLocal) return;

    const auto ans = QMessageBox::question(
        this, T("Delete Selected"),
        QStringLiteral("Delete local file(s) for '%1' (%2) and unregister from basalt_config.json?")
            .arg(r.displayName, XdgPaths::formatBytes(r.localSize)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No
    );
    if (ans != QMessageBox::Yes) return;

    const QDir dir(m_appCfg.effectiveModelsDir());
    for (const auto &p : r.parts) {
        QFile::remove(dir.filePath(p.fileName));
        QFile::remove(dir.filePath(QStringLiteral(".%1.part").arg(p.fileName)));
    }
    if (m_basaltCfg.removeModelByPath(r.localPath, m_appCfg.effectiveBasaltConfigPath())) {
        emit basaltConfigChanged(m_basaltCfg, true);
    }
    refreshCatalog();
}

void ModelsTab::computeSelectedSha256() {
    const int idx = selectedRowDataIndex();
    if (idx < 0) return;
    const ModelRow row = m_rows[idx];
    if (!row.isLocal) return;

    m_statusLabel->setText(QStringLiteral("Computing SHA-256 for %1...").arg(row.primaryFileName));
    m_btnSha256->setEnabled(false);

    auto *thread = QThread::create([this, path = row.localPath, name = row.primaryFileName]() {
        const QString hash = HfModelManager::computeFileSha256(path);
        QMetaObject::invokeMethod(this, [this, name, hash]() {
            m_btnSha256->setEnabled(true);
            m_statusLabel->setText(QStringLiteral("SHA-256 (%1): %2").arg(name, hash));
            QMessageBox::information(this, T("Compute SHA-256"),
                                     QStringLiteral("%1\n\n%2").arg(name, hash));
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

} // namespace bm
