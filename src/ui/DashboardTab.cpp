#include "ui/DashboardTab.h"

#include "core/EngineInstaller.h"
#include "core/I18n.h"
#include "core/XdgPaths.h"

#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>

namespace bm {

DashboardTab::DashboardTab(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    // 1. Service Status & Controls Card
    auto *svcGroup = new QGroupBox(this);
    svcGroup->setObjectName(QStringLiteral("svcGroup"));
    auto *svcLayout = new QVBoxLayout(svcGroup);

    auto *topRow = new QHBoxLayout();
    m_statusLabel = new QLabel(svcGroup);
    QFont sf = m_statusLabel->font();
    sf.setPointSize(sf.pointSize() + 2);
    sf.setBold(true);
    m_statusLabel->setFont(sf);

    m_versionLabel = new QLabel(svcGroup);
    m_btnUpdateBadge = new QPushButton(svcGroup);
    m_btnUpdateBadge->setVisible(false);
    m_btnUpdateBadge->setStyleSheet(QStringLiteral("QPushButton { background-color: #2563EB; color: white; font-weight: bold; padding: 3px 10px; border-radius: 4px; }"));

    topRow->addWidget(m_statusLabel);
    topRow->addSpacing(12);
    topRow->addWidget(m_versionLabel);
    topRow->addWidget(m_btnUpdateBadge);
    topRow->addStretch();
    svcLayout->addLayout(topRow);

    auto *endpointRow = new QHBoxLayout();
    m_endpointLabel = new QLabel(svcGroup);
    m_endpointLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_btnCopyApi = new QPushButton(svcGroup);
    endpointRow->addWidget(m_endpointLabel);
    endpointRow->addWidget(m_btnCopyApi);
    endpointRow->addStretch();
    svcLayout->addLayout(endpointRow);

    auto *btnRow = new QHBoxLayout();
    m_btnStart = new QPushButton(svcGroup);
    m_btnStop = new QPushButton(svcGroup);
    m_btnRestart = new QPushButton(svcGroup);
    m_btnWebConsole = new QPushButton(svcGroup);
    m_btnRefresh = new QPushButton(svcGroup);
    m_chkBootAutostart = new QCheckBox(svcGroup);

    btnRow->addWidget(m_btnStart);
    btnRow->addWidget(m_btnStop);
    btnRow->addWidget(m_btnRestart);
    btnRow->addSpacing(12);
    btnRow->addWidget(m_btnWebConsole);
    btnRow->addWidget(m_btnRefresh);
    btnRow->addStretch();
    btnRow->addWidget(m_chkBootAutostart);
    svcLayout->addLayout(btnRow);

    root->addWidget(svcGroup);

    // 2. Local Hardware & Live Server Card
    auto *hwGroup = new QGroupBox(this);
    hwGroup->setObjectName(QStringLiteral("hwGroup"));
    auto *hwLayout = new QVBoxLayout(hwGroup);

    auto *gpuRow = new QHBoxLayout();
    m_gpuLabel = new QLabel(hwGroup);
    m_vramBar = new QProgressBar(hwGroup);
    m_vramBar->setRange(0, 1000);
    m_vramBar->setFixedWidth(260);
    gpuRow->addWidget(m_gpuLabel, 1);
    gpuRow->addWidget(m_vramBar);
    hwLayout->addLayout(gpuRow);

    auto *ramRow = new QHBoxLayout();
    m_ramLabel = new QLabel(hwGroup);
    m_ramBar = new QProgressBar(hwGroup);
    m_ramBar->setRange(0, 1000);
    m_ramBar->setFixedWidth(260);
    ramRow->addWidget(m_ramLabel, 1);
    ramRow->addWidget(m_ramBar);
    hwLayout->addLayout(ramRow);

    m_metricsLabel = new QLabel(hwGroup);
    m_metricsLabel->setWordWrap(true);
    hwLayout->addWidget(m_metricsLabel);

    root->addWidget(hwGroup);

    // 3. Registered Models Quick Load / Unload Table
    auto *modelsGroup = new QGroupBox(this);
    modelsGroup->setObjectName(QStringLiteral("modelsGroup"));
    auto *modelsLayout = new QVBoxLayout(modelsGroup);

    m_modelsTable = new QTableWidget(0, 6, modelsGroup);
    m_modelsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modelsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_modelsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_modelsTable->verticalHeader()->setVisible(false);
    m_modelsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_modelsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_modelsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_modelsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_modelsTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_modelsTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    modelsLayout->addWidget(m_modelsTable, 1);

    auto *mBtnRow = new QHBoxLayout();
    m_btnLoad = new QPushButton(modelsGroup);
    m_btnUnload = new QPushButton(modelsGroup);
    mBtnRow->addWidget(m_btnLoad);
    mBtnRow->addWidget(m_btnUnload);
    mBtnRow->addStretch();
    modelsLayout->addLayout(mBtnRow);

    root->addWidget(modelsGroup, 1);

    // Connections
    connect(m_btnStart, &QPushButton::clicked, this, &DashboardTab::startServiceRequested);
    connect(m_btnStop, &QPushButton::clicked, this, &DashboardTab::stopServiceRequested);
    connect(m_btnRestart, &QPushButton::clicked, this, &DashboardTab::restartServiceRequested);
    connect(m_btnWebConsole, &QPushButton::clicked, this, &DashboardTab::openWebConsoleRequested);
    connect(m_btnRefresh, &QPushButton::clicked, this, &DashboardTab::refreshRequested);
    connect(m_btnUpdateBadge, &QPushButton::clicked, this, &DashboardTab::openEngineUpdateRequested);
    connect(m_btnCopyApi, &QPushButton::clicked, this, [this]() {
        if (!m_currentApiUrl.isEmpty()) {
            QApplication::clipboard()->setText(m_currentApiUrl);
        }
    });
    connect(m_chkBootAutostart, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_updatingBootCheckbox) {
            emit toggleBootAutostartRequested(checked);
        }
    });
    connect(m_btnLoad, &QPushButton::clicked, this, [this]() {
        const QString alias = selectedModelAlias();
        if (!alias.isEmpty()) emit loadModelRequested(alias);
    });
    connect(m_btnUnload, &QPushButton::clicked, this, [this]() {
        const QString alias = selectedModelAlias();
        if (!alias.isEmpty()) emit unloadModelRequested(alias);
    });

    retranslateUi();
}

void DashboardTab::retranslateUi() {
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("svcGroup"))) g->setTitle(TQ("Basalt Service (systemd --user)"));
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("hwGroup"))) g->setTitle(TQ("Local Hardware & Server Status"));
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("modelsGroup"))) g->setTitle(TQ("Registered Models"));

    m_btnStart->setText(T("Start"));
    m_btnStop->setText(T("Stop"));
    m_btnRestart->setText(T("Restart"));
    m_btnWebConsole->setText(T("Open Web Console"));
    m_btnCopyApi->setText(T("Copy API URL"));
    m_btnRefresh->setText(T("Refresh"));
    m_chkBootAutostart->setText(T("Start on boot (systemd --user enable)"));
    m_btnLoad->setText(T("Load into Engine"));
    m_btnUnload->setText(T("Unload from Engine"));

    m_modelsTable->setHorizontalHeaderLabels({
        T("Alias"), T("Model Pack"), T("Size"), T("KV / Context"), T("GPU"), T("Runtime State")
    });
}

QString DashboardTab::selectedModelAlias() const {
    const int row = m_modelsTable->currentRow();
    if (row < 0) return {};
    auto *item = m_modelsTable->item(row, 0);
    return item ? item->text() : QString();
}

void DashboardTab::updateState(const AppConfig &appCfg, const BasaltConfig &basaltCfg,
                               const QString &serviceState, bool serviceEnabled,
                               const QString &localVersion, const QString &latestVersion,
                               const LiveServerStatus &liveStatus, const HardwareInfo &hw) {
    const bool active = (serviceState == QStringLiteral("active"));
    const bool failed = (serviceState == QStringLiteral("failed"));

    if (active) {
        m_statusLabel->setText(QStringLiteral("● %1: %2").arg(appCfg.effectiveServiceUnit(), T("Active")));
        m_statusLabel->setStyleSheet(QStringLiteral("color: #16A34A;"));
    } else if (failed) {
        m_statusLabel->setText(QStringLiteral("● %1: %2").arg(appCfg.effectiveServiceUnit(), T("Failed")));
        m_statusLabel->setStyleSheet(QStringLiteral("color: #DC2626;"));
    } else {
        m_statusLabel->setText(QStringLiteral("○ %1: %2").arg(appCfg.effectiveServiceUnit(), serviceState));
        m_statusLabel->setStyleSheet(QStringLiteral("color: #D97706;"));
    }

    const QString verStr = localVersion.isEmpty() ? T("Not installed") : localVersion;
    m_versionLabel->setText(QStringLiteral("Basalt %1").arg(verStr));

    const bool hasUpdate = !latestVersion.isEmpty() && EngineVersionUtil::isNewerVersion(latestVersion, localVersion);
    m_btnUpdateBadge->setVisible(hasUpdate);
    if (hasUpdate) {
        m_btnUpdateBadge->setText(TF("Update available: {ver}", {{QStringLiteral("ver"), latestVersion}}));
    }

    const QString baseUrl = basaltCfg.serverBaseUrl();
    m_currentApiUrl = baseUrl + QStringLiteral("/v1");
    m_endpointLabel->setText(QStringLiteral("OpenAI API: %1   |   Web UI: %2").arg(m_currentApiUrl, baseUrl));

    m_btnStart->setEnabled(!active && !localVersion.isEmpty());
    m_btnStop->setEnabled(active);
    m_btnRestart->setEnabled(!localVersion.isEmpty());
    m_btnWebConsole->setEnabled(active);

    m_updatingBootCheckbox = true;
    m_chkBootAutostart->setChecked(serviceEnabled);
    m_updatingBootCheckbox = false;

    // Hardware display
    if (!hw.gpus.isEmpty()) {
        const auto &g = hw.gpus.first();
        QString name = g.name;
        name.remove(QStringLiteral("NVIDIA GeForce "));
        m_gpuLabel->setText(QStringLiteral("GPU: %1 (sm_%2)  |  %3°C  |  %4%  |  %5 / %6 W")
                                .arg(name,
                                     g.computeCap.isEmpty() ? QStringLiteral("?") : g.computeCap)
                                .arg(g.tempC)
                                .arg(g.utilPct)
                                .arg(g.powerW, 0, 'f', 0)
                                .arg(g.powerCapW, 0, 'f', 0));
        const int permille = (g.vramTotalBytes > 0)
                                 ? static_cast<int>((g.vramUsedBytes * 1000) / g.vramTotalBytes)
                                 : 0;
        m_vramBar->setValue(qBound(0, permille, 1000));
        m_vramBar->setFormat(QStringLiteral("VRAM %1 / %2")
                                 .arg(XdgPaths::formatBytes(g.vramUsedBytes),
                                      XdgPaths::formatBytes(g.vramTotalBytes)));
    } else {
        m_gpuLabel->setText(T("GPU: not detected"));
        m_vramBar->setValue(0);
        m_vramBar->setFormat(QStringLiteral("—"));
    }

    const qint64 ramUsed = qMax<qint64>(0, hw.ramTotalBytes - hw.ramAvailBytes);
    const int ramPermille = (hw.ramTotalBytes > 0) ? static_cast<int>((ramUsed * 1000) / hw.ramTotalBytes) : 0;
    m_ramLabel->setText(QStringLiteral("RAM (%1 CPU threads)").arg(hw.cpuCores));
    m_ramBar->setValue(qBound(0, ramPermille, 1000));
    m_ramBar->setFormat(QStringLiteral("%1 / %2")
                            .arg(XdgPaths::formatBytes(ramUsed),
                                 XdgPaths::formatBytes(hw.ramTotalBytes)));

    // Live API metrics summary
    if (!active) {
        m_metricsLabel->setText(T("Server stopped — GPU VRAM is free for desktop and gaming workloads."));
    } else if (!liveStatus.reachable) {
        m_metricsLabel->setText(T("Waiting for Basalt HTTP server response..."));
    } else {
        QStringList parts;
        if (!liveStatus.loadedModels.isEmpty()) {
            parts << TF("Loaded model: {models}", {{QStringLiteral("models"), liveStatus.loadedModels.join(QStringLiteral(", "))}});
        } else {
            parts << T("Loaded model: none (lazy idle)");
        }
        if (liveStatus.health.contains(QStringLiteral("status"))) {
            parts << QStringLiteral("Health: %1").arg(liveStatus.health.value(QStringLiteral("status")).toString());
        }
        if (liveStatus.metrics.contains(QStringLiteral("requests_total"))) {
            parts << QStringLiteral("Requests: %1").arg(liveStatus.metrics.value(QStringLiteral("requests_total")).toInt());
        }
        if (liveStatus.metrics.contains(QStringLiteral("decode_tps"))) {
            parts << QStringLiteral("Decode: %1 tok/s").arg(liveStatus.metrics.value(QStringLiteral("decode_tps")).toDouble(), 0, 'f', 1);
        }
        m_metricsLabel->setText(parts.join(QStringLiteral("   |   ")));
    }

    // Registered models table
    QMap<QString, QString> stateById;
    for (const auto &sm : liveStatus.models) {
        stateById.insert(sm.id, sm.state);
    }

    const QString prevSelected = selectedModelAlias();
    const QString bCfgPath = appCfg.effectiveBasaltConfigPath();
    m_modelsTable->setRowCount(basaltCfg.models.size());
    int restoreRow = -1;

    for (int i = 0; i < basaltCfg.models.size(); ++i) {
        const QJsonObject &m = basaltCfg.models[i];
        const QString alias = m.value(QStringLiteral("alias")).toString();
        const QString resolved = basaltCfg.resolveModelPath(m.value(QStringLiteral("model")).toString(), bCfgPath);
        QFileInfo fi(resolved);
        const bool exists = fi.exists();
        const qint64 demoSz = static_cast<qint64>(m.value(QStringLiteral("_demo_size")).toDouble(0));
        const QString packLabel = (exists || demoSz > 0) ? fi.fileName() : QStringLiteral("[missing] %1").arg(fi.fileName());
        const QString sizeStr = exists ? XdgPaths::formatBytes(fi.size())
                                       : (demoSz > 0 ? XdgPaths::formatBytes(demoSz) : T("missing"));
        const QString kv = m.value(QStringLiteral("kv")).toString(QStringLiteral("default"));
        const int maxCtx = m.value(QStringLiteral("max-context")).toInt(0);
        const QString kvCtx = maxCtx > 0 ? QStringLiteral("%1 / %2").arg(kv).arg(maxCtx) : kv;
        const QString gpu = m.value(QStringLiteral("gpu")).toVariant().toString();
        const QString rtState = active ? stateById.value(alias, T("unloaded")) : T("stopped");

        auto setCell = [&](int col, const QString &text) {
            auto *item = new QTableWidgetItem(text);
            m_modelsTable->setItem(i, col, item);
            return item;
        };
        setCell(0, alias);
        setCell(1, packLabel);
        setCell(2, sizeStr);
        setCell(3, kvCtx);
        setCell(4, gpu.isEmpty() ? QStringLiteral("auto") : gpu);
        auto *stItem = setCell(5, rtState);

        if (rtState.compare(QStringLiteral("loaded"), Qt::CaseInsensitive) == 0 ||
            rtState.compare(QStringLiteral("ready"), Qt::CaseInsensitive) == 0) {
            stItem->setForeground(QColor(QStringLiteral("#16A34A")));
            QFont bf = stItem->font();
            bf.setBold(true);
            stItem->setFont(bf);
        } else if (rtState.contains(QStringLiteral("loading"), Qt::CaseInsensitive)) {
            stItem->setForeground(QColor(QStringLiteral("#D97706")));
        }

        if (alias == prevSelected) restoreRow = i;
    }

    if (restoreRow >= 0) {
        m_modelsTable->selectRow(restoreRow);
    } else if (basaltCfg.models.size() > 0 && m_modelsTable->currentRow() < 0) {
        m_modelsTable->selectRow(0);
    }

    const bool hasRow = (m_modelsTable->rowCount() > 0);
    m_btnLoad->setEnabled(active && hasRow);
    m_btnUnload->setEnabled(active && hasRow);
}

} // namespace bm
