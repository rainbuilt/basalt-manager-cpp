#include "ui/BenchTab.h"

#include "core/I18n.h"
#include "core/SystemdUser.h"

#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSplitter>
#include <QVBoxLayout>

namespace bm {

BenchTab::BenchTab(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *form = new QFormLayout();
    m_presetCombo = new QComboBox(this);
    m_modelCombo = new QComboBox(this);
    m_argsEdit = new QLineEdit(this);
    m_descLabel = new QLabel(this);
    m_descLabel->setWordWrap(true);

    form->addRow(T("Preset:"), m_presetCombo);
    form->addRow(T("Model:"), m_modelCombo);
    form->addRow(T("Custom Args:"), m_argsEdit);
    form->addRow(QString(), m_descLabel);
    root->addLayout(form);

    auto *btnRow = new QHBoxLayout();
    m_btnRun = new QPushButton(this);
    m_btnStop = new QPushButton(this);
    m_btnStop->setEnabled(false);
    btnRow->addWidget(m_btnRun);
    btnRow->addWidget(m_btnStop);
    btnRow->addStretch();
    root->addLayout(btnRow);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    m_output = new QPlainTextEdit(splitter);
    m_output->setReadOnly(true);
    m_output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    m_historyTable = new QTableWidget(0, 5, splitter);
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_historyTable->verticalHeader()->setVisible(false);
    m_historyTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_historyTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);

    splitter->addWidget(m_output);
    splitter->addWidget(m_historyTable);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    connect(m_presetCombo, &QComboBox::currentIndexChanged, this, &BenchTab::onPresetChanged);
    connect(m_btnRun, &QPushButton::clicked, this, &BenchTab::runBenchmark);
    connect(m_btnStop, &QPushButton::clicked, &m_runner, &BenchRunner::stop);
    connect(&m_runner, &BenchRunner::outputChunk, this, [this](const QString &chunk) {
        m_output->moveCursor(QTextCursor::End);
        m_output->insertPlainText(chunk);
        m_output->moveCursor(QTextCursor::End);
    });
    connect(&m_runner, &BenchRunner::finished, this, [this](int code, int elapsed, const QString &headline) {
        m_btnRun->setEnabled(true);
        m_btnStop->setEnabled(false);
        m_output->appendPlainText(QStringLiteral("\n--- Exit %1 (%2s) %3 ---")
                                      .arg(code)
                                      .arg(elapsed)
                                      .arg(headline));
        populateHistory();
    });

    retranslateUi();
    populateHistory();
}

void BenchTab::retranslateUi() {
    m_btnRun->setText(T("Run Benchmark"));
    m_btnStop->setText(T("Stop"));
    m_argsEdit->setPlaceholderText(T("Leave empty to use preset defaults"));
    m_historyTable->setHorizontalHeaderLabels({T("Time"), T("Preset"), T("Model"), T("Metrics"), T("Duration")});
    populatePresets();
}

void BenchTab::setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg) {
    m_appCfg = appCfg;
    m_basaltCfg = basaltCfg;
    populatePresets();
    populateModels();
}

void BenchTab::setDemoContent(const QString &modelLabel, const QString &outputText, const QVector<BenchHistoryItem> &history) {
    m_modelCombo->clear();
    m_modelCombo->addItem(modelLabel, QStringLiteral("/home/user/.local/share/basalt/models/Qwen4-35B-A3B-NVFP4.basalt"));
    m_output->setPlainText(outputText);
    m_historyTable->setRowCount(history.size());
    for (int i = 0; i < history.size(); ++i) {
        const auto &it = history[i];
        m_historyTable->setItem(i, 0, new QTableWidgetItem(it.timestamp));
        m_historyTable->setItem(i, 1, new QTableWidgetItem(it.presetId));
        m_historyTable->setItem(i, 2, new QTableWidgetItem(it.modelName));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(it.headline));
        m_historyTable->setItem(i, 4, new QTableWidgetItem(QStringLiteral("%1s (rc=%2)").arg(it.elapsedSec).arg(it.exitCode)));
    }
}

void BenchTab::populatePresets() {
    const int prev = m_presetCombo->currentIndex();
    m_presets = BenchRunner::presets();
    m_presetCombo->blockSignals(true);
    m_presetCombo->clear();
    for (const auto &p : m_presets) {
        m_presetCombo->addItem(p.label, p.id);
    }
    if (prev >= 0 && prev < m_presets.size()) m_presetCombo->setCurrentIndex(prev);
    m_presetCombo->blockSignals(false);
    onPresetChanged();
}

void BenchTab::populateModels() {
    m_modelCombo->clear();
    QStringList seen;
    const QString bCfgPath = m_appCfg.effectiveBasaltConfigPath();
    for (const auto &m : m_basaltCfg.models) {
        const QString p = m_basaltCfg.resolveModelPath(m.value(QStringLiteral("model")).toString(), bCfgPath);
        if (QFileInfo::exists(p) && !seen.contains(p)) {
            seen.append(p);
            const QString alias = m.value(QStringLiteral("alias")).toString();
            m_modelCombo->addItem(QStringLiteral("%1 (%2)").arg(alias, QFileInfo(p).fileName()), p);
        }
    }
    QDir d(m_appCfg.effectiveModelsDir());
    for (const QString &f : d.entryList({QStringLiteral("*.basalt")}, QDir::Files, QDir::Name)) {
        const QString full = d.filePath(f);
        if (!seen.contains(full)) {
            seen.append(full);
            m_modelCombo->addItem(f, full);
        }
    }
}

void BenchTab::populateHistory() {
    const auto items = BenchRunner::loadHistory();
    m_historyTable->setRowCount(items.size());
    for (int i = 0; i < items.size(); ++i) {
        const auto &it = items[i];
        m_historyTable->setItem(i, 0, new QTableWidgetItem(it.timestamp));
        m_historyTable->setItem(i, 1, new QTableWidgetItem(it.presetId));
        m_historyTable->setItem(i, 2, new QTableWidgetItem(it.modelName));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(it.headline));
        m_historyTable->setItem(i, 4, new QTableWidgetItem(QStringLiteral("%1s (rc=%2)").arg(it.elapsedSec).arg(it.exitCode)));
    }
}

void BenchTab::onPresetChanged() {
    const int idx = m_presetCombo->currentIndex();
    if (idx < 0 || idx >= m_presets.size()) return;
    const auto &p = m_presets[idx];
    m_descLabel->setText(p.description);
    m_modelCombo->setEnabled(p.needsModel);
    m_argsEdit->setPlaceholderText(p.defaultArgs.join(QLatin1Char(' ')));
}

void BenchTab::runBenchmark() {
    const int idx = m_presetCombo->currentIndex();
    if (idx < 0 || idx >= m_presets.size()) return;
    const auto &preset = m_presets[idx];

    if (preset.needsModel && SystemdUser::serviceState(m_appCfg.effectiveServiceUnit()) == QStringLiteral("active")) {
        const auto ans = QMessageBox::question(
            this, T("Benchmarks"),
            T("The Basalt service is currently running and may occupy GPU VRAM. Stop the service before running the benchmark?"),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes
        );
        if (ans == QMessageBox::Cancel) return;
        if (ans == QMessageBox::Yes) {
            SystemdUser::stop(m_appCfg.effectiveServiceUnit());
        }
    }

    m_output->clear();
    QString err;
    if (!m_runner.startPreset(m_appCfg, preset, m_modelCombo->currentData().toString(), m_argsEdit->text(), &err)) {
        QMessageBox::warning(this, T("Error"), err);
        return;
    }
    m_btnRun->setEnabled(false);
    m_btnStop->setEnabled(true);
}

} // namespace bm
