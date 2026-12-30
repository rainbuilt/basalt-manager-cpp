#pragma once

#include "core/AppConfig.h"
#include "core/BasaltConfig.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>

namespace bm {

class SettingsTab : public QWidget {
    Q_OBJECT
public:
    explicit SettingsTab(QWidget *parent = nullptr);

    void setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg);
    void retranslateUi();

signals:
    void appConfigSaved(const bm::AppConfig &updated);

private:
    void loadIntoWidgets();
    void saveFromWidgets();

    AppConfig m_cfg;
    BasaltConfig m_basaltCfg;

    QComboBox *m_langCombo = nullptr;
    QLineEdit *m_localesDirEdit = nullptr;
    QComboBox *m_trayThemeCombo = nullptr;
    QComboBox *m_trayClickCombo = nullptr;
    QCheckBox *m_autostartAppCheck = nullptr;
    QCheckBox *m_autostartEngineCheck = nullptr;
    QComboBox *m_autostartModelCombo = nullptr;
    QCheckBox *m_minimizeToTrayCheck = nullptr;
    QCheckBox *m_notifyCheck = nullptr;
    QCheckBox *m_autoCheckUpdatesCheck = nullptr;
    QSpinBox *m_updateHoursSpin = nullptr;
    QSpinBox *m_keepPrevSpin = nullptr;

    QLineEdit *m_serviceEdit = nullptr;
    QLineEdit *m_runtimeDirEdit = nullptr;
    QLineEdit *m_libDirEdit = nullptr;
    QLineEdit *m_modelsDirEdit = nullptr;
    QLineEdit *m_basaltCfgEdit = nullptr;
    QLineEdit *m_hfOwnerEdit = nullptr;
    QLineEdit *m_engineRepoEdit = nullptr;

    QPushButton *m_btnSave = nullptr;
    QLabel *m_statusLabel = nullptr;
};

} // namespace bm
