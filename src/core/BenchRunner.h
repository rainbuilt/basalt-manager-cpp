#pragma once

#include "core/AppConfig.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVector>

namespace bm {

struct BenchPreset {
    QString id;
    QString label;
    QString description;
    QString binary; // "bench" or "probe"
    QStringList defaultArgs;
    bool needsModel = true;
    bool needsFixtures = true;
};

struct BenchHistoryItem {
    QString timestamp;
    QString presetId;
    QString modelName;
    QString headline;
    int exitCode = 0;
    int elapsedSec = 0;
};

class BenchRunner : public QObject {
    Q_OBJECT
public:
    explicit BenchRunner(QObject *parent = nullptr);

    static QVector<BenchPreset> presets();
    static bool toolAvailable(const AppConfig &cfg, const QString &binaryKind);
    static QString fixturesDir(const AppConfig &cfg);
    static bool fixturesAvailable(const AppConfig &cfg);

    static QVector<BenchHistoryItem> loadHistory();
    static void appendHistory(const BenchHistoryItem &item);
    static QString extractHeadlineMetrics(const QString &rawOutput);

    bool isRunning() const;
    bool startPreset(const AppConfig &cfg, const BenchPreset &preset,
                     const QString &modelPath, const QString &customArgs,
                     QString *errorOut = nullptr);
    void stop();

signals:
    void outputChunk(const QString &text);
    void finished(int exitCode, int elapsedSec, const QString &headline);

private:
    QProcess *m_proc = nullptr;
    QString m_buffer;
    QString m_activePresetId;
    QString m_activeModelName;
    qint64 m_startedMs = 0;
};

} // namespace bm
