#include "ui/ConfigTab.h"

#include "core/BasaltPack.h"
#include "core/Diagnostics.h"
#include "core/I18n.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QSplitter>
#include <QThread>
#include <QVBoxLayout>

namespace bm {

ConfigTab::ConfigTab(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    // Top row: Server & Engine side-by-side
    auto *topRow = new QHBoxLayout();

    auto *srvGroup = new QGroupBox(this);
    srvGroup->setObjectName(QStringLiteral("srvGroup"));
    auto *srvForm = new QFormLayout(srvGroup);
    m_hostEdit = new QLineEdit(srvGroup);
    m_portSpin = new QSpinBox(srvGroup);
    m_portSpin->setRange(1, 65535);
    m_lazyCheck = new QCheckBox(srvGroup);
    m_apiKeyEdit = new QLineEdit(srvGroup);
    m_apiKeyEdit->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_apiKeyEdit->setPlaceholderText(QStringLiteral("(optional)"));
    srvForm->addRow(QStringLiteral("Host:"), m_hostEdit);
    srvForm->addRow(QStringLiteral("Port:"), m_portSpin);
    srvForm->addRow(QStringLiteral("Lazy Load:"), m_lazyCheck);
    srvForm->addRow(QStringLiteral("API Key:"), m_apiKeyEdit);
    topRow->addWidget(srvGroup, 1);

    auto *engGroup = new QGroupBox(this);
    engGroup->setObjectName(QStringLiteral("engGroup"));
    auto *engForm = new QFormLayout(engGroup);
    m_vramReserveSpin = new QSpinBox(engGroup);
    m_vramReserveSpin->setRange(0, 65536);
    m_vramReserveSpin->setSingleStep(128);
    m_vramReserveSpin->setSuffix(QStringLiteral(" MiB"));

    m_ramReserveSpin = new QSpinBox(engGroup);
    m_ramReserveSpin->setRange(0, 131072);
    m_ramReserveSpin->setSingleStep(256);
    m_ramReserveSpin->setSuffix(QStringLiteral(" MiB"));

    m_pleIoCombo = new QComboBox(engGroup);
    m_pleIoCombo->addItems({QStringLiteral(""), QStringLiteral("ram"), QStringLiteral("disk"), QStringLiteral("auto")});

    m_idleUnloadSpin = new QSpinBox(engGroup);
    m_idleUnloadSpin->setRange(0, 86400);
    m_idleUnloadSpin->setSingleStep(300);
    m_idleUnloadSpin->setSuffix(QStringLiteral(" s (0=off)"));

    m_promptCacheSpin = new QSpinBox(engGroup);
    m_promptCacheSpin->setRange(0, 64);

    m_residentExpertsCheck = new QCheckBox(engGroup);
    m_residentBudgetSpin = new QSpinBox(engGroup);
    m_residentBudgetSpin->setRange(0, 256);
    m_residentBudgetSpin->setSuffix(QStringLiteral(" GiB"));

    m_btnAutoTune = new QPushButton(engGroup);

    engForm->addRow(QStringLiteral("vram-reserve-mib:"), m_vramReserveSpin);
    engForm->addRow(QStringLiteral("ram-reserve-mib:"), m_ramReserveSpin);
    engForm->addRow(QStringLiteral("ple-io:"), m_pleIoCombo);
    engForm->addRow(QStringLiteral("idle-unload:"), m_idleUnloadSpin);
    engForm->addRow(QStringLiteral("prompt-cache:"), m_promptCacheSpin);
    engForm->addRow(QStringLiteral("resident-experts:"), m_residentExpertsCheck);
    engForm->addRow(QStringLiteral("resident-budget-gib:"), m_residentBudgetSpin);
    engForm->addRow(QString(), m_btnAutoTune);
    topRow->addWidget(engGroup, 1);

    root->addLayout(topRow);

    // Models config split
    auto *modelsGroup = new QGroupBox(this);
    modelsGroup->setObjectName(QStringLiteral("modelsGroup"));
    auto *modelsOuter = new QHBoxLayout(modelsGroup);

    auto *leftCol = new QVBoxLayout();
    m_modelList = new QListWidget(modelsGroup);
    m_modelList->setMinimumWidth(220);
    auto *listBtns = new QHBoxLayout();
    m_btnAddModel = new QPushButton(modelsGroup);
    m_btnRemoveModel = new QPushButton(modelsGroup);
    listBtns->addWidget(m_btnAddModel);
    listBtns->addWidget(m_btnRemoveModel);
    leftCol->addWidget(m_modelList, 1);
    leftCol->addLayout(listBtns);
    modelsOuter->addLayout(leftCol, 1);

    auto *rightForm = new QFormLayout();
    m_mAliasEdit = new QLineEdit(modelsGroup);
    m_mPathEdit = new QLineEdit(modelsGroup);
    m_mGpuEdit = new QLineEdit(modelsGroup);
    m_mGpuModeCombo = new QComboBox(modelsGroup);
    m_mGpuModeCombo->addItems({QStringLiteral(""), QStringLiteral("peer"), QStringLiteral("split")});
    m_mKvCombo = new QComboBox(modelsGroup);
    m_mKvCombo->setEditable(true);
    m_mKvCombo->addItems({QStringLiteral(""), QStringLiteral("fp16"), QStringLiteral("fp8"),
                          QStringLiteral("int8"), QStringLiteral("nvfp4"), QStringLiteral("q4_0"),
                          QStringLiteral("k8v5"), QStringLiteral("k8v4")});
    m_mMaxCtxSpin = new QSpinBox(modelsGroup);
    m_mMaxCtxSpin->setRange(0, 1048576);
    m_mMaxCtxSpin->setSingleStep(8192);
    m_mVisionCombo = new QComboBox(modelsGroup);
    m_mVisionCombo->addItems({QStringLiteral(""), QStringLiteral("dynamic"), QStringLiteral("on"), QStringLiteral("off")});
    m_mRoutePriorCheck = new QCheckBox(modelsGroup);
    m_mRouteTailCheck = new QCheckBox(modelsGroup);

    rightForm->addRow(QStringLiteral("alias:"), m_mAliasEdit);
    rightForm->addRow(QStringLiteral("model:"), m_mPathEdit);
    rightForm->addRow(QStringLiteral("gpu:"), m_mGpuEdit);
    rightForm->addRow(QStringLiteral("gpu-mode:"), m_mGpuModeCombo);
    rightForm->addRow(QStringLiteral("kv:"), m_mKvCombo);
    rightForm->addRow(QStringLiteral("max-context:"), m_mMaxCtxSpin);
    rightForm->addRow(QStringLiteral("vision:"), m_mVisionCombo);
    rightForm->addRow(QStringLiteral("route-prior:"), m_mRoutePriorCheck);
    rightForm->addRow(QStringLiteral("route-tail-skip:"), m_mRouteTailCheck);
    modelsOuter->addLayout(rightForm, 2);

    root->addWidget(modelsGroup, 1);

    // Bottom buttons
    auto *bottomRow = new QHBoxLayout();
    m_btnValidate = new QPushButton(this);
    m_btnSave = new QPushButton(this);
    m_btnSaveRestart = new QPushButton(this);
    m_statusLabel = new QLabel(this);
    bottomRow->addWidget(m_btnValidate);
    bottomRow->addWidget(m_btnSave);
    bottomRow->addWidget(m_btnSaveRestart);
    bottomRow->addSpacing(12);
    bottomRow->addWidget(m_statusLabel, 1);
    root->addLayout(bottomRow);

    connect(m_modelList, &QListWidget::currentRowChanged, this, [this](int newRow) {
        if (m_loadingUi) return;
        commitCurrentModelForm();
        m_editingModelIdx = newRow;
        loadSelectedModelIntoForm();
    });
    connect(m_btnAddModel, &QPushButton::clicked, this, &ConfigTab::addModelFromDisk);
    connect(m_btnRemoveModel, &QPushButton::clicked, this, &ConfigTab::removeSelectedModel);
    connect(m_btnAutoTune, &QPushButton::clicked, this, &ConfigTab::applyRecommendedEngineTuning);
    connect(m_btnValidate, &QPushButton::clicked, this, &ConfigTab::runConfigCheck);
    connect(m_btnSave, &QPushButton::clicked, this, [this]() {
        emit saveRequested(buildConfigFromUi(), false);
        m_statusLabel->setText(T("Configuration saved."));
    });
    connect(m_btnSaveRestart, &QPushButton::clicked, this, [this]() {
        emit saveRequested(buildConfigFromUi(), true);
        m_statusLabel->setText(T("Configuration saved and service restarted."));
    });

    retranslateUi();
}

void ConfigTab::retranslateUi() {
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("srvGroup"))) g->setTitle(T("Server Settings"));
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("engGroup"))) g->setTitle(T("Engine Defaults"));
    if (auto *g = findChild<QGroupBox *>(QStringLiteral("modelsGroup"))) g->setTitle(T("Models Configuration"));

    m_lazyCheck->setText(T("Load model on first request (lazy)"));
    m_residentExpertsCheck->setText(T("Pin active MoE experts in RAM"));
    m_btnAutoTune->setText(T("Apply Hardware Recommended"));
    m_btnAddModel->setText(T("Add .basalt..."));
    m_btnRemoveModel->setText(T("Remove"));
    m_btnValidate->setText(TQ("Validate Config"));
    m_btnSave->setText(TQ("Save"));
    m_btnSaveRestart->setText(TQ("Save & Restart Service"));
}

void ConfigTab::setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg, const HardwareInfo &hw) {
    m_appCfg = appCfg;
    m_draft = basaltCfg;
    m_hw = hw;
    loadIntoWidgets();
}

void ConfigTab::loadIntoWidgets() {
    m_loadingUi = true;
    m_hostEdit->setText(m_draft.serverHost());
    m_portSpin->setValue(m_draft.serverPort());
    m_lazyCheck->setChecked(m_draft.serverLazy());
    m_apiKeyEdit->setText(m_draft.server.value(QStringLiteral("api-key")).toString());

    m_vramReserveSpin->setValue(m_draft.engine.value(QStringLiteral("vram-reserve-mib")).toInt(1024));
    m_ramReserveSpin->setValue(m_draft.engine.value(QStringLiteral("ram-reserve-mib")).toInt(0));
    m_pleIoCombo->setCurrentText(m_draft.engine.value(QStringLiteral("ple-io")).toString());
    m_idleUnloadSpin->setValue(m_draft.engine.value(QStringLiteral("idle-unload")).toInt(0));
    m_promptCacheSpin->setValue(m_draft.engine.value(QStringLiteral("prompt-cache")).toInt(0));
    m_residentExpertsCheck->setChecked(m_draft.engine.value(QStringLiteral("resident-experts")).toBool(false));
    m_residentBudgetSpin->setValue(m_draft.engine.value(QStringLiteral("resident-budget-gib")).toInt(0));

    m_modelList->clear();
    for (const auto &m : m_draft.models) {
        const QString alias = m.value(QStringLiteral("alias")).toString();
        m_modelList->addItem(alias.isEmpty() ? QFileInfo(m.value(QStringLiteral("model")).toString()).fileName() : alias);
    }

    m_editingModelIdx = m_draft.models.isEmpty() ? -1 : 0;
    if (m_editingModelIdx >= 0) {
        m_modelList->setCurrentRow(0);
    }
    m_loadingUi = false;
    loadSelectedModelIntoForm();
}

void ConfigTab::loadSelectedModelIntoForm() {
    const bool valid = (m_editingModelIdx >= 0 && m_editingModelIdx < m_draft.models.size());
    m_mAliasEdit->setEnabled(valid);
    m_mPathEdit->setEnabled(valid);
    m_mGpuEdit->setEnabled(valid);
    m_mGpuModeCombo->setEnabled(valid);
    m_mKvCombo->setEnabled(valid);
    m_mMaxCtxSpin->setEnabled(valid);
    m_mVisionCombo->setEnabled(valid);
    m_mRoutePriorCheck->setEnabled(valid);
    m_mRouteTailCheck->setEnabled(valid);
    m_btnRemoveModel->setEnabled(valid);

    if (!valid) {
        m_mAliasEdit->clear();
        m_mPathEdit->clear();
        m_mGpuEdit->clear();
        m_mGpuModeCombo->setCurrentText(QString());
        m_mKvCombo->setCurrentText(QString());
        m_mMaxCtxSpin->setValue(0);
        m_mVisionCombo->setCurrentText(QString());
        m_mRoutePriorCheck->setChecked(false);
        m_mRouteTailCheck->setChecked(false);
        return;
    }

    const QJsonObject &m = m_draft.models[m_editingModelIdx];
    m_mAliasEdit->setText(m.value(QStringLiteral("alias")).toString());
    m_mPathEdit->setText(m.value(QStringLiteral("model")).toString());
    m_mPathEdit->setCursorPosition(0);
    m_mGpuEdit->setText(m.value(QStringLiteral("gpu")).toVariant().toString());
    m_mGpuModeCombo->setCurrentText(m.value(QStringLiteral("gpu-mode")).toString());
    m_mKvCombo->setCurrentText(m.value(QStringLiteral("kv")).toString());
    m_mMaxCtxSpin->setValue(m.value(QStringLiteral("max-context")).toInt(0));
    m_mVisionCombo->setCurrentText(m.value(QStringLiteral("vision")).toString());
    m_mRoutePriorCheck->setChecked(m.value(QStringLiteral("route-prior")).toBool(false));
    m_mRouteTailCheck->setChecked(m.value(QStringLiteral("route-tail-skip")).toBool(false));
}

void ConfigTab::commitCurrentModelForm() {
    if (m_editingModelIdx < 0 || m_editingModelIdx >= m_draft.models.size()) return;
    QJsonObject &m = m_draft.models[m_editingModelIdx];
    const QString alias = m_mAliasEdit->text().trimmed();
    if (!alias.isEmpty()) m.insert(QStringLiteral("alias"), alias);
    const QString path = m_mPathEdit->text().trimmed();
    if (!path.isEmpty()) m.insert(QStringLiteral("model"), path);

    auto setOrRemoveStr = [&](const char *key, const QString &val) {
        const QString v = val.trimmed();
        if (v.isEmpty()) m.remove(QLatin1String(key));
        else m.insert(QLatin1String(key), v);
    };
    setOrRemoveStr("gpu", m_mGpuEdit->text());
    setOrRemoveStr("gpu-mode", m_mGpuModeCombo->currentText());
    setOrRemoveStr("kv", m_mKvCombo->currentText());
    setOrRemoveStr("vision", m_mVisionCombo->currentText());

    if (m_mMaxCtxSpin->value() > 0) m.insert(QStringLiteral("max-context"), m_mMaxCtxSpin->value());
    else m.remove(QStringLiteral("max-context"));

    if (m_mRoutePriorCheck->isChecked()) m.insert(QStringLiteral("route-prior"), true);
    else m.remove(QStringLiteral("route-prior"));

    if (m_mRouteTailCheck->isChecked()) m.insert(QStringLiteral("route-tail-skip"), true);
    else m.remove(QStringLiteral("route-tail-skip"));

    if (auto *item = m_modelList->item(m_editingModelIdx)) {
        item->setText(alias.isEmpty() ? QFileInfo(path).fileName() : alias);
    }
}

BasaltConfig ConfigTab::buildConfigFromUi() {
    commitCurrentModelForm();

    m_draft.version = 2;
    m_draft.server.insert(QStringLiteral("host"), m_hostEdit->text().trimmed().isEmpty()
                                                      ? QStringLiteral("127.0.0.1")
                                                      : m_hostEdit->text().trimmed());
    m_draft.server.insert(QStringLiteral("port"), m_portSpin->value());
    m_draft.server.insert(QStringLiteral("lazy"), m_lazyCheck->isChecked());
    if (!m_apiKeyEdit->text().trimmed().isEmpty()) {
        m_draft.server.insert(QStringLiteral("api-key"), m_apiKeyEdit->text().trimmed());
    } else {
        m_draft.server.remove(QStringLiteral("api-key"));
    }

    auto setOrRemoveInt = [&](const char *key, int val) {
        if (val > 0) m_draft.engine.insert(QLatin1String(key), val);
        else m_draft.engine.remove(QLatin1String(key));
    };
    setOrRemoveInt("vram-reserve-mib", m_vramReserveSpin->value());
    setOrRemoveInt("ram-reserve-mib", m_ramReserveSpin->value());
    setOrRemoveInt("idle-unload", m_idleUnloadSpin->value());
    setOrRemoveInt("prompt-cache", m_promptCacheSpin->value());

    const QString ple = m_pleIoCombo->currentText().trimmed();
    if (!ple.isEmpty()) m_draft.engine.insert(QStringLiteral("ple-io"), ple);
    else m_draft.engine.remove(QStringLiteral("ple-io"));

    if (m_residentExpertsCheck->isChecked()) {
        m_draft.engine.insert(QStringLiteral("resident-experts"), true);
        if (m_residentBudgetSpin->value() > 0) {
            m_draft.engine.insert(QStringLiteral("resident-budget-gib"), m_residentBudgetSpin->value());
        }
    } else {
        m_draft.engine.remove(QStringLiteral("resident-experts"));
        m_draft.engine.remove(QStringLiteral("resident-budget-gib"));
    }

    return m_draft;
}

void ConfigTab::addModelFromDisk() {
    commitCurrentModelForm();
    const QString picked = QFileDialog::getOpenFileName(
        this, T("Select .basalt model pack"), m_appCfg.effectiveModelsDir(),
        QStringLiteral("Basalt packs (*.basalt);;All files (*)")
    );
    if (picked.isEmpty()) return;

    const BasaltPackMeta meta = BasaltPack::readPackMeta(picked);
    const qint64 sz = BasaltPack::packTotalSizeOnDisk(picked);
    QJsonObject entry = BasaltPack::suggestModelEntry(meta.summary.arch, meta.summary, m_hw, sz);
    const QString alias = m_draft.suggestUniqueAlias(picked);
    entry.insert(QStringLiteral("alias"), alias);
    entry.insert(QStringLiteral("model"), picked);

    m_draft.models.append(entry);
    m_modelList->addItem(alias);
    m_modelList->setCurrentRow(m_draft.models.size() - 1);
}

void ConfigTab::removeSelectedModel() {
    if (m_editingModelIdx < 0 || m_editingModelIdx >= m_draft.models.size()) return;
    m_draft.models.removeAt(m_editingModelIdx);
    m_editingModelIdx = -1;
    loadIntoWidgets();
}

void ConfigTab::applyRecommendedEngineTuning() {
    const bool hasMoe = BasaltPack::dirHasMoeModels(m_appCfg.effectiveModelsDir());
    const QJsonObject rec = m_hw.suggestEngineTuning(hasMoe);
    m_vramReserveSpin->setValue(rec.value(QStringLiteral("vram-reserve-mib")).toInt(1024));
    m_ramReserveSpin->setValue(rec.value(QStringLiteral("ram-reserve-mib")).toInt(0));
    m_pleIoCombo->setCurrentText(rec.value(QStringLiteral("ple-io")).toString());
    m_idleUnloadSpin->setValue(rec.value(QStringLiteral("idle-unload")).toInt(1800));
    m_residentExpertsCheck->setChecked(rec.value(QStringLiteral("resident-experts")).toBool(false));
    m_residentBudgetSpin->setValue(rec.value(QStringLiteral("resident-budget-gib")).toInt(0));
    m_statusLabel->setText(T("Applied hardware-recommended engine defaults (click Save to write)."));
}

void ConfigTab::runConfigCheck() {
    const BasaltConfig cfgToCheck = buildConfigFromUi();
    QString err;
    if (!cfgToCheck.save(m_appCfg.effectiveBasaltConfigPath(), &err)) {
        QMessageBox::warning(this, T("Error"), err);
        return;
    }
    m_statusLabel->setText(T("Validating config against Basalt engine..."));
    m_btnValidate->setEnabled(false);

    const AppConfig appCopy = m_appCfg;
    auto *th = QThread::create([this, appCopy]() {
        const auto res = Diagnostics::runConfigCheck(appCopy);
        QMetaObject::invokeMethod(this, [this, res]() {
            m_btnValidate->setEnabled(true);
            m_statusLabel->setText(res.ok ? T("Config validation passed.") : T("Config validation failed."));
            if (res.ok) {
                QMessageBox::information(this, T("Validate Config"), res.output);
            } else {
                QMessageBox::warning(this, T("Validate Config"), res.output);
            }
        }, Qt::QueuedConnection);
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

} // namespace bm
