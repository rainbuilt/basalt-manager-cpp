#pragma once

#include "core/AppConfig.h"
#include "core/BasaltConfig.h"
#include "core/HardwareInfo.h"
#include "core/HfModelManager.h"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTextEdit>
#include <QThread>
#include <QWidget>

namespace bm {

class ModelsTab : public QWidget {
    Q_OBJECT
public:
    explicit ModelsTab(QWidget *parent = nullptr);
    ~ModelsTab() override;

    void setContext(const AppConfig &appCfg, const BasaltConfig &basaltCfg, const HardwareInfo &hw);
    void setHardwareInfo(const HardwareInfo &hw);
    void setLoadedModels(const QStringList &loadedAliases);
    void loadDemoRows(const QString &displayDir, const QVector<ModelRow> &rows, const QString &inspectorHtml);
    void refreshCatalog();
    void retranslateUi();

signals:
    void basaltConfigChanged(const bm::BasaltConfig &updatedCfg, bool promptRestart);
    void loadModelRequested(const QString &alias);
    void unloadModelRequested(const QString &alias);
    void downloadActivityChanged(bool active, const QString &summary);
    void catalogScanFinished();

private:
    void populateTable();
    void onSelectionChanged();
    void startHfSearch();
    void startDownloadSelected();
    void stopDownload();
    void registerSelectedInConfig();
    void deleteSelectedLocal();
    void computeSelectedSha256();
    int selectedRowDataIndex() const;
    QString registeredAliasForRow(const ModelRow &r) const;

    AppConfig m_appCfg;
    BasaltConfig m_basaltCfg;
    HardwareInfo m_hw;
    QStringList m_loadedAliases;

    QVector<ModelRow> m_rows;
    QVector<int> m_visibleIndices;

    QLineEdit *m_searchEdit = nullptr;
    QPushButton *m_btnSearchHf = nullptr;
    QPushButton *m_btnRefresh = nullptr;
    QCheckBox *m_chkLocalOnly = nullptr;
    QLabel *m_statusLabel = nullptr;

    QTableWidget *m_table = nullptr;
    QTextEdit *m_inspector = nullptr;

    QProgressBar *m_dlProgress = nullptr;
    QLabel *m_dlLabel = nullptr;
    QPushButton *m_btnDownload = nullptr;
    QPushButton *m_btnStopDl = nullptr;
    QPushButton *m_btnRegister = nullptr;
    QPushButton *m_btnDelete = nullptr;
    QPushButton *m_btnSha256 = nullptr;
    QPushButton *m_btnLoad = nullptr;
    QPushButton *m_btnUnload = nullptr;

    QThread *m_scanThread = nullptr;
    HfCatalogScanWorker *m_scanWorker = nullptr;
    QThread *m_searchThread = nullptr;
    HfSearchWorker *m_searchWorker = nullptr;
    QThread *m_dlThread = nullptr;
    ModelDownloadWorker *m_dlWorker = nullptr;
};

} // namespace bm
