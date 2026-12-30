#pragma once

#include "core/AppConfig.h"
#include "core/BasaltConfig.h"
#include "core/HardwareInfo.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTextEdit>
#include <QWidget>

namespace bm {

class ConfigTab : public QWidget {
    Q_OBJECT
public:
    explicit ConfigTab(QWidget *parent = nullptr);

    void setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg, const HardwareInfo &hw);
    void setHardwareInfo(const HardwareInfo &hw) { m_hw = hw; }
    void retranslateUi();

signals:
    void saveRequested(const bm::BasaltConfig &cfg, bool restartAfter);

private:
    void loadIntoWidgets();
    void loadSelectedModelIntoForm();
    void commitCurrentModelForm();
    BasaltConfig buildConfigFromUi();
    void addModelFromDisk();
    void removeSelectedModel();
    void applyRecommendedEngineTuning();
    void runConfigCheck();

    AppConfig m_appCfg;
    BasaltConfig m_draft;
    HardwareInfo m_hw;
    int m_editingModelIdx = -1;
    bool m_loadingUi = false;

    // Server
    QLineEdit *m_hostEdit = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QCheckBox *m_lazyCheck = nullptr;
    QLineEdit *m_apiKeyEdit = nullptr;

    // Engine
    QSpinBox *m_vramReserveSpin = nullptr;
    QSpinBox *m_ramReserveSpin = nullptr;
    QComboBox *m_pleIoCombo = nullptr;
    QSpinBox *m_idleUnloadSpin = nullptr;
    QSpinBox *m_promptCacheSpin = nullptr;
    QCheckBox *m_residentExpertsCheck = nullptr;
    QSpinBox *m_residentBudgetSpin = nullptr;
    QPushButton *m_btnAutoTune = nullptr;

    // Models editor
    QListWidget *m_modelList = nullptr;
    QPushButton *m_btnAddModel = nullptr;
    QPushButton *m_btnRemoveModel = nullptr;
    QLineEdit *m_mAliasEdit = nullptr;
    QLineEdit *m_mPathEdit = nullptr;
    QLineEdit *m_mGpuEdit = nullptr;
    QComboBox *m_mGpuModeCombo = nullptr;
    QComboBox *m_mKvCombo = nullptr;
    QSpinBox *m_mMaxCtxSpin = nullptr;
    QComboBox *m_mVisionCombo = nullptr;
    QCheckBox *m_mRoutePriorCheck = nullptr;
    QCheckBox *m_mRouteTailCheck = nullptr;

    // Actions & validation
    QPushButton *m_btnValidate = nullptr;
    QPushButton *m_btnSave = nullptr;
    QPushButton *m_btnSaveRestart = nullptr;
    QLabel *m_statusLabel = nullptr;
};

} // namespace bm
