#include "ui/SettingsTab.h"

#include "core/I18n.h"
#include "core/XdgPaths.h"

#include <QCoreApplication>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

namespace bm {

SettingsTab::SettingsTab(QWidget *parent) : QWidget(parent) {
    auto *outer = new QVBoxLayout(this);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto *container = new QWidget(scroll);
    auto *root = new QVBoxLayout(container);
    root->setSpacing(10);

    // UI & Tray group
    auto *uiGroup = new QGroupBox(container);
    uiGroup->setObjectName(QStringLiteral("uiGroup"));
    auto *uiForm = new QFormLayout(uiGroup);

    m_langCombo = new QComboBox(uiGroup);
    m_localesDirEdit = new QLineEdit(uiGroup);
    m_trayThemeCombo = new QComboBox(uiGroup);
    m_trayThemeCombo->addItem(QStringLiteral("Auto"), QStringLiteral("auto"));
    m_trayThemeCombo->addItem(QStringLiteral("Color"), QStringLiteral("color"));
    m_trayThemeCombo->addItem(QStringLiteral("Dark Panel"), QStringLiteral("dark"));
    m_trayThemeCombo->addItem(QStringLiteral("Light Panel"), QStringLiteral("light"));

    m_trayClickCombo = new QComboBox(uiGroup);
    m_trayClickCombo->addItem(QStringLiteral("Open Control Center"), QStringLiteral("dashboard"));
    m_trayClickCombo->addItem(QStringLiteral("Open Models Manager"), QStringLiteral("models"));
    m_trayClickCombo->addItem(QStringLiteral("Open Logs"), QStringLiteral("logs"));
    m_trayClickCombo->addItem(QStringLiteral("Open Web Console"), QStringLiteral("web_console"));

    m_minimizeToTrayCheck = new QCheckBox(uiGroup);
    m_notifyCheck = new QCheckBox(uiGroup);

    uiForm->addRow(QStringLiteral("Language:"), m_langCombo);
    uiForm->addRow(QStringLiteral("Extra Locales Dir:"), m_localesDirEdit);
    uiForm->addRow(QStringLiteral("Tray Icon Theme:"), m_trayThemeCombo);
    uiForm->addRow(QStringLiteral("Tray Click Action:"), m_trayClickCombo);
    uiForm->addRow(QString(), m_minimizeToTrayCheck);
    uiForm->addRow(QString(), m_notifyCheck);
    root->addWidget(uiGroup);

    // Startup & Updates group
    auto *startGroup = new QGroupBox(container);
    startGroup->setObjectName(QStringLiteral("startGroup"));
    auto *startForm = new QFormLayout(startGroup);

    m_autostartAppCheck = new QCheckBox(startGroup);
    m_autostartEngineCheck = new QCheckBox(startGroup);
    m_autostartModelCombo = new QComboBox(startGroup);
    m_autoCheckUpdatesCheck = new QCheckBox(startGroup);
    m_updateHoursSpin = new QSpinBox(startGroup);
    m_updateHoursSpin->setRange(1, 720);
    m_updateHoursSpin->setSuffix(QStringLiteral(" h"));
    m_keepPrevSpin = new QSpinBox(startGroup);
    m_keepPrevSpin->setRange(0, 10);

    startForm->addRow(QString(), m_autostartAppCheck);
    startForm->addRow(QString(), m_autostartEngineCheck);
    startForm->addRow(QStringLiteral("Model to load on startup:"), m_autostartModelCombo);
    startForm->addRow(QString(), m_autoCheckUpdatesCheck);
    startForm->addRow(QStringLiteral("Update check interval:"), m_updateHoursSpin);
    startForm->addRow(QStringLiteral("Keep previous model backups:"), m_keepPrevSpin);
    root->addWidget(startGroup);

    // XDG Paths & Sources group
    auto *pathGroup = new QGroupBox(container);
    pathGroup->setObjectName(QStringLiteral("pathGroup"));
    auto *pathForm = new QFormLayout(pathGroup);

    m_serviceEdit = new QLineEdit(pathGroup);
    m_runtimeDirEdit = new QLineEdit(pathGroup);
    m_runtimeDirEdit->setPlaceholderText(XdgPaths::basaltRuntimeDir());
    m_libDirEdit = new QLineEdit(pathGroup);
    m_libDirEdit->setPlaceholderText(XdgPaths::basaltLibDir());
    m_modelsDirEdit = new QLineEdit(pathGroup);
    m_modelsDirEdit->setPlaceholderText(XdgPaths::basaltModelsDir());
    m_basaltCfgEdit = new QLineEdit(pathGroup);
    m_basaltCfgEdit->setPlaceholderText(XdgPaths::basaltConfigFile());
    m_hfOwnerEdit = new QLineEdit(pathGroup);
    m_engineRepoEdit = new QLineEdit(pathGroup);

    pathForm->addRow(QStringLiteral("systemd --user service:"), m_serviceEdit);
    pathForm->addRow(QStringLiteral("Runtime dir (XDG):"), m_runtimeDirEdit);
    pathForm->addRow(QStringLiteral("CUDA 13 lib dir (XDG):"), m_libDirEdit);
    pathForm->addRow(QStringLiteral("Models dir (XDG):"), m_modelsDirEdit);
    pathForm->addRow(QStringLiteral("basalt_config.json:"), m_basaltCfgEdit);
    pathForm->addRow(QStringLiteral("Official HF Owner:"), m_hfOwnerEdit);
    pathForm->addRow(QStringLiteral("Engine GitHub Repo:"), m_engineRepoEdit);
    root->addWidget(pathGroup);

    root->addStretch();
    scroll->setWidget(container);
    outer->addWidget(scroll, 1);

    auto *bottom = new QHBoxLayout();
    m_btnSave = new QPushButton(this);
    m_statusLabel = new QLabel(this);
    bottom->addWidget(m_btnSave);
    bottom->addSpacing(12);
    bottom->addWidget(m_statusLabel, 1);
    outer->addLayout(bottom);

    connect(m_btnSave, &QPushButton::clicked, this, &SettingsTab::saveFromWidgets);
    retranslateUi();
}

void SettingsTab::retranslateUi() {
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("uiGroup"))) g->setTitle(TQ("Interface & System Tray"));
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("startGroup"))) g->setTitle(TQ("Startup & Updates"));
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("pathGroup"))) g->setTitle(TQ("XDG Paths & Upstream Sources"));

    m_minimizeToTrayCheck->setText(T("Keep running in system tray when window is closed"));
    m_notifyCheck->setText(T("Show desktop tray notifications"));
    m_autostartAppCheck->setText(T("Launch Basalt Manager automatically on desktop login"));
    m_autostartEngineCheck->setText(T("Start Basalt service when Basalt Manager launches"));
    m_autoCheckUpdatesCheck->setText(T("Check for newer Basalt engine releases automatically"));
    m_btnSave->setText(T("Save Settings"));
}

void SettingsTab::setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg) {
    m_cfg = appCfg;
    m_basaltCfg = basaltCfg;
    loadIntoWidgets();
}

void SettingsTab::loadIntoWidgets() {
    m_langCombo->clear();
    m_langCombo->addItem(T("Auto-detect"), QStringLiteral("auto"));
    for (const auto &[code, name] : I18n::instance().availableLanguages()) {
        m_langCombo->addItem(QStringLiteral("%1 (%2)").arg(name, code), code);
    }
    const int langIdx = m_langCombo->findData(m_cfg.language.toLower());
    m_langCombo->setCurrentIndex(langIdx >= 0 ? langIdx : 0);

    m_localesDirEdit->setText(m_cfg.localesDir);

    const int themeIdx = m_trayThemeCombo->findData(m_cfg.trayIconTheme);
    m_trayThemeCombo->setCurrentIndex(themeIdx >= 0 ? themeIdx : 0);

    const int clickIdx = m_trayClickCombo->findData(m_cfg.trayClickAction);
    m_trayClickCombo->setCurrentIndex(clickIdx >= 0 ? clickIdx : 0);

    m_minimizeToTrayCheck->setChecked(m_cfg.minimizeToTrayOnClose);
    m_notifyCheck->setChecked(m_cfg.showSystemdNotifications);
    m_autostartAppCheck->setChecked(AppConfig::isAutostartInstalled());
    m_autostartEngineCheck->setChecked(m_cfg.autostartEngine);

    m_autostartModelCombo->clear();
    m_autostartModelCombo->addItem(T("(None — keep lazy)"), QString());
    for (const QString &alias : m_basaltCfg.aliases()) {
        m_autostartModelCombo->addItem(alias, alias);
    }
    const int mIdx = m_autostartModelCombo->findData(m_cfg.autostartModel);
    m_autostartModelCombo->setCurrentIndex(mIdx >= 0 ? mIdx : 0);

    m_autoCheckUpdatesCheck->setChecked(m_cfg.autoCheckUpdates);
    m_updateHoursSpin->setValue(m_cfg.updateCheckHours);
    m_keepPrevSpin->setValue(m_cfg.keepPrevVersions);

    m_serviceEdit->setText(m_cfg.serviceName);
    m_runtimeDirEdit->setText(m_cfg.runtimeDir);
    m_libDirEdit->setText(m_cfg.libDir);
    m_modelsDirEdit->setText(m_cfg.modelsDir);
    m_basaltCfgEdit->setText(m_cfg.basaltConfigPath);
    m_hfOwnerEdit->setText(m_cfg.hfOwner);
    m_engineRepoEdit->setText(m_cfg.engineRepo);
}

void SettingsTab::saveFromWidgets() {
    m_cfg.language = m_langCombo->currentData().toString();
    m_cfg.localesDir = m_localesDirEdit->text().trimmed();
    m_cfg.trayIconTheme = m_trayThemeCombo->currentData().toString();
    m_cfg.trayClickAction = m_trayClickCombo->currentData().toString();
    m_cfg.minimizeToTrayOnClose = m_minimizeToTrayCheck->isChecked();
    m_cfg.showSystemdNotifications = m_notifyCheck->isChecked();
    m_cfg.autostartApp = m_autostartAppCheck->isChecked();
    m_cfg.autostartEngine = m_autostartEngineCheck->isChecked();
    m_cfg.autostartModel = m_autostartModelCombo->currentData().toString();
    m_cfg.autoCheckUpdates = m_autoCheckUpdatesCheck->isChecked();
    m_cfg.updateCheckHours = m_updateHoursSpin->value();
    m_cfg.keepPrevVersions = m_keepPrevSpin->value();
    m_cfg.serviceName = m_serviceEdit->text().trimmed().isEmpty() ? QStringLiteral("basalt") : m_serviceEdit->text().trimmed();
    m_cfg.runtimeDir = m_runtimeDirEdit->text().trimmed();
    m_cfg.libDir = m_libDirEdit->text().trimmed();
    m_cfg.modelsDir = m_modelsDirEdit->text().trimmed();
    m_cfg.basaltConfigPath = m_basaltCfgEdit->text().trimmed();
    m_cfg.hfOwner = m_hfOwnerEdit->text().trimmed().isEmpty() ? QStringLiteral("jesdga") : m_hfOwnerEdit->text().trimmed();
    m_cfg.engineRepo = m_engineRepoEdit->text().trimmed().isEmpty() ? QStringLiteral("https://github.com/jesdga95/basalt") : m_engineRepoEdit->text().trimmed();

    QString err;
    if (!m_cfg.save(QString(), &err)) {
        m_statusLabel->setText(QStringLiteral("Save error: %1").arg(err));
        return;
    }
    AppConfig::setAutostartInstalled(m_cfg.autostartApp, QCoreApplication::applicationFilePath());
    I18n::instance().setLanguage(m_cfg.language, m_cfg.localesDir);

    m_statusLabel->setText(T("Settings saved."));
    emit appConfigSaved(m_cfg);
}

} // namespace bm
