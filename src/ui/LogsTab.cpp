#include "ui/LogsTab.h"

#include "core/Diagnostics.h"
#include "core/I18n.h"
#include "core/SystemdUser.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollBar>
#include <QSplitter>
#include <QThread>
#include <QVBoxLayout>

namespace bm {

LogsTab::LogsTab(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *bar = new QHBoxLayout();
    m_sourceCombo = new QComboBox(this);
    m_sourceCombo->addItem(QStringLiteral("Auto (/api/logs → journalctl)"), QStringLiteral("auto"));
    m_sourceCombo->addItem(QStringLiteral("journalctl --user"), QStringLiteral("journal"));
    m_sourceCombo->addItem(QStringLiteral("Basalt /api/logs"), QStringLiteral("api"));

    m_filterEdit = new QLineEdit(this);
    m_followCheck = new QCheckBox(this);
    m_followCheck->setChecked(true);
    m_btnReload = new QPushButton(this);
    m_btnClear = new QPushButton(this);

    bar->addWidget(m_sourceCombo);
    bar->addWidget(m_filterEdit, 1);
    bar->addWidget(m_followCheck);
    bar->addWidget(m_btnReload);
    bar->addWidget(m_btnClear);
    root->addLayout(bar);

    auto *splitter = new QSplitter(Qt::Vertical, this);

    m_logView = new QPlainTextEdit(splitter);
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(4000);
    m_logView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto *diagPanel = new QWidget(splitter);
    auto *diagLayout = new QVBoxLayout(diagPanel);
    diagLayout->setContentsMargins(0, 4, 0, 0);
    auto *diagBar = new QHBoxLayout();
    auto *diagTitle = new QLabel(diagPanel);
    diagTitle->setObjectName(QStringLiteral("diagTitle"));
    QFont df = diagTitle->font();
    df.setBold(true);
    diagTitle->setFont(df);
    m_btnDoctor = new QPushButton(diagPanel);
    m_btnConfigCheck = new QPushButton(diagPanel);
    diagBar->addWidget(diagTitle);
    diagBar->addStretch();
    diagBar->addWidget(m_btnDoctor);
    diagBar->addWidget(m_btnConfigCheck);
    diagLayout->addLayout(diagBar);

    m_diagView = new QPlainTextEdit(diagPanel);
    m_diagView->setReadOnly(true);
    m_diagView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    diagLayout->addWidget(m_diagView, 1);

    splitter->addWidget(m_logView);
    splitter->addWidget(diagPanel);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    m_apiTimer.setInterval(1500);
    connect(&m_apiTimer, &QTimer::timeout, this, [this]() {
        m_apiClient.fetchLogs(m_lastApiLogId, 300);
    });
    connect(&m_apiClient, &BasaltApiClient::logsFetched, this,
            [this](bool ok, int httpStatus, qint64 lastId, const QStringList &lines, const QString &error) {
                Q_UNUSED(httpStatus);
                Q_UNUSED(error);
                if (!ok) {
                    ++m_apiFailCount;
                    if (m_apiFailCount >= 2 && m_sourceCombo->currentData().toString() == QStringLiteral("auto")) {
                        m_apiTimer.stop();
                        startJournalStream();
                    }
                    return;
                }
                m_apiFailCount = 0;
                if (lastId > 0) m_lastApiLogId = lastId;
                for (const QString &l : lines) {
                    appendLogLine(l);
                }
            });

    connect(m_sourceCombo, &QComboBox::currentIndexChanged, this, &LogsTab::reloadLogs);
    connect(m_btnReload, &QPushButton::clicked, this, &LogsTab::reloadLogs);
    connect(m_btnClear, &QPushButton::clicked, m_logView, &QPlainTextEdit::clear);
    connect(m_btnDoctor, &QPushButton::clicked, this, &LogsTab::runDoctor);
    connect(m_btnConfigCheck, &QPushButton::clicked, this, &LogsTab::runConfigCheck);

    retranslateUi();
}

LogsTab::~LogsTab() {
    stopStreaming();
}

void LogsTab::retranslateUi() {
    m_filterEdit->setPlaceholderText(T("Filter log lines..."));
    m_followCheck->setText(T("Auto-scroll"));
    m_btnReload->setText(T("Reload"));
    m_btnClear->setText(T("Clear"));
    m_btnDoctor->setText(T("Run Doctor"));
    m_btnConfigCheck->setText(T("Run Config Check"));
    if (auto *lbl = findChild<QLabel *>(QStringLiteral("diagTitle"))) {
        lbl->setText(T("Diagnostics (basalt doctor / config check)"));
    }
}

void LogsTab::setContext(const AppConfig &appCfg, const QString &serverUrl, const QString &apiKey) {
    m_appCfg = appCfg;
    m_apiClient.setEndpoint(serverUrl, apiKey);
}

void LogsTab::setDemoContent(const QString &logsText, const QString &diagText) {
    m_demoMode = true;
    stopStreaming();
    m_logView->setPlainText(logsText);
    m_diagView->setPlainText(diagText);
}

void LogsTab::startStreamingIfVisible() {
    if (m_demoMode) return;
    if (!m_apiTimer.isActive() && !m_journalProc) {
        reloadLogs();
    }
}

void LogsTab::stopStreaming() {
    m_apiTimer.stop();
    stopJournalStream();
}

void LogsTab::reloadLogs() {
    stopStreaming();
    m_logView->clear();
    m_lastApiLogId = 0;
    m_apiFailCount = 0;

    const QString src = m_sourceCombo->currentData().toString();
    if (src == QStringLiteral("journal")) {
        startJournalStream();
    } else {
        m_apiTimer.start();
        m_apiClient.fetchLogs(0, 300);
    }
}

void LogsTab::startJournalStream() {
    stopJournalStream();
    m_journalProc = new QProcess(this);
    m_journalProc->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_journalProc, &QProcess::readyReadStandardOutput, this, [this]() {
        const QString text = QString::fromUtf8(m_journalProc->readAllStandardOutput());
        for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            appendLogLine(line);
        }
    });
    m_journalProc->start(
        QStringLiteral("journalctl"),
        {
            QStringLiteral("--user"),
            QStringLiteral("-u"), m_appCfg.effectiveServiceUnit(),
            QStringLiteral("-n"), QStringLiteral("250"),
            QStringLiteral("-f"),
            QStringLiteral("-o"), QStringLiteral("short-iso"),
        }
    );
}

void LogsTab::stopJournalStream() {
    if (m_journalProc) {
        m_journalProc->terminate();
        if (!m_journalProc->waitForFinished(1000)) {
            m_journalProc->kill();
        }
        m_journalProc->deleteLater();
        m_journalProc = nullptr;
    }
}

void LogsTab::appendLogLine(const QString &line) {
    const QString flt = m_filterEdit->text().trimmed();
    if (!flt.isEmpty() && !line.contains(flt, Qt::CaseInsensitive)) {
        return;
    }
    m_logView->appendPlainText(line);
    if (m_followCheck->isChecked()) {
        m_logView->verticalScrollBar()->setValue(m_logView->verticalScrollBar()->maximum());
    }
}

void LogsTab::runDoctor() {
    m_btnDoctor->setEnabled(false);
    m_diagView->setPlainText(T("Running diagnostics..."));
    const AppConfig cfgCopy = m_appCfg;
    auto *th = QThread::create([this, cfgCopy]() {
        const auto res = Diagnostics::runDoctor(cfgCopy);
        QMetaObject::invokeMethod(this, [this, res]() {
            m_btnDoctor->setEnabled(true);
            m_diagView->setPlainText(res.output);
        }, Qt::QueuedConnection);
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

void LogsTab::runConfigCheck() {
    m_btnConfigCheck->setEnabled(false);
    m_diagView->setPlainText(T("Validating configuration..."));
    const AppConfig cfgCopy = m_appCfg;
    auto *th = QThread::create([this, cfgCopy]() {
        const auto res = Diagnostics::runConfigCheck(cfgCopy);
        QMetaObject::invokeMethod(this, [this, res]() {
            m_btnConfigCheck->setEnabled(true);
            m_diagView->setPlainText(res.output);
        }, Qt::QueuedConnection);
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

} // namespace bm
