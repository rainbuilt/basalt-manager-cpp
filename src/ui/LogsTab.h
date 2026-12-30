#pragma once

#include "core/AppConfig.h"
#include "core/BasaltApiClient.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

namespace bm {

class LogsTab : public QWidget {
    Q_OBJECT
public:
    explicit LogsTab(QWidget *parent = nullptr);
    ~LogsTab() override;

    void setContext(const AppConfig &appCfg, const QString &serverUrl, const QString &apiKey);
    void setDemoContent(const QString &logsText, const QString &diagText);
    void startStreamingIfVisible();
    void stopStreaming();
    void retranslateUi();

private:
    void reloadLogs();
    void startJournalStream();
    void stopJournalStream();
    void appendLogLine(const QString &line);
    void runDoctor();
    void runConfigCheck();

    AppConfig m_appCfg;
    BasaltApiClient m_apiClient;
    QTimer m_apiTimer;
    QProcess *m_journalProc = nullptr;
    qint64 m_lastApiLogId = 0;
    int m_apiFailCount = 0;
    bool m_demoMode = false;

    QComboBox *m_sourceCombo = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QCheckBox *m_followCheck = nullptr;
    QPushButton *m_btnReload = nullptr;
    QPushButton *m_btnClear = nullptr;
    QPushButton *m_btnDoctor = nullptr;
    QPushButton *m_btnConfigCheck = nullptr;

    QPlainTextEdit *m_logView = nullptr;
    QPlainTextEdit *m_diagView = nullptr;
};

} // namespace bm
