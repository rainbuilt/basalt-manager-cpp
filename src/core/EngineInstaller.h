#pragma once

#include "core/AppConfig.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>

namespace bm {

struct EngineRelease {
    QString tag;
    QString name;
    QString publishedAt;
    QString notes;
    QString assetName;
    QString downloadUrl;
    QString manifestUrl;
    qint64 assetSize = 0;
    QString expectedSha256;
    QString cudaVersion;
    int minDriver = 0;
    bool prerelease = false;
};

class EngineVersionUtil {
public:
    static QVector<int> parseVersionTuple(const QString &ver);
    static bool isNewerVersion(const QString &remote, const QString &local);
    static QString hostPlatformTag(); // "linux-x64" or "linux-arm64"
    static bool verifyElfMatchesHost(const QString &binPath, QString *errorOut = nullptr);
    static bool hasRollbackBackup(const AppConfig &cfg);
    static bool rollbackRuntime(const AppConfig &cfg, QString *errorOut = nullptr);
    static QStringList missingCudaLibs(const AppConfig &cfg);
    static QString findUvBinary();
};

class EngineReleaseFetcher : public QObject {
    Q_OBJECT
public:
    explicit EngineReleaseFetcher(const QString &repoUrl, QObject *parent = nullptr);
    void run();

signals:
    void finished(bool ok, const QVector<bm::EngineRelease> &releases, const QString &error);

private:
    QString m_repoUrl;
};

class EngineInstallWorker : public QObject {
    Q_OBJECT
public:
    EngineInstallWorker(const AppConfig &cfg, const EngineRelease &release,
                        bool restartIfActive, bool ensureSeedConfig, QObject *parent = nullptr);

    void cancel() { m_cancelled.store(true); }

public slots:
    void run();

signals:
    void progressChanged(int percent, const QString &stage);
    void logLine(const QString &line);
    void finished(bool ok, const QString &message);

private:
    bool downloadFile(const QString &url, const QString &destPath, int pctStart, int pctEnd, QString *errorOut);
    bool verifySha256(const QString &filePath, const QString &expectedHex, QString *errorOut);
    bool provisionCuda13Libs(const QString &libDir, QString *errorOut);
    bool bootstrapPythonVenv(const QString &runtimeDir, QString *errorOut);

    AppConfig m_cfg;
    EngineRelease m_release;
    bool m_restartIfActive = true;
    bool m_ensureSeedConfig = true;
    std::atomic<bool> m_cancelled{false};
};

} // namespace bm
