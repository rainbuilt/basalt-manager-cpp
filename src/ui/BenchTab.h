#pragma once

#include "core/AppConfig.h"
#include "core/BasaltConfig.h"
#include "core/BenchRunner.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

namespace bm {

class BenchTab : public QWidget {
    Q_OBJECT
public:
    explicit BenchTab(QWidget *parent = nullptr);

    void setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg);
    void setDemoContent(const QString &modelLabel, const QString &outputText, const QVector<BenchHistoryItem> &history);
    void retranslateUi();

private:
    void populatePresets();
    void populateModels();
    void populateHistory();
    void onPresetChanged();
    void runBenchmark();

    AppConfig m_appCfg;
    BasaltConfig m_basaltCfg;
    BenchRunner m_runner;
    QVector<BenchPreset> m_presets;

    QComboBox *m_presetCombo = nullptr;
    QComboBox *m_modelCombo = nullptr;
    QLineEdit *m_argsEdit = nullptr;
    QLabel *m_descLabel = nullptr;
    QPushButton *m_btnRun = nullptr;
    QPushButton *m_btnStop = nullptr;
    QPlainTextEdit *m_output = nullptr;
    QTableWidget *m_historyTable = nullptr;
};

} // namespace bm
