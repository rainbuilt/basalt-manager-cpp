#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>

namespace bm {

struct ModelPartInfo {
    QString fileName;
    QString downloadUrl;
    QString remoteOid;
    qint64 remoteSize = -1;
    qint64 localSize = -1;
    bool presentLocally = false;
    bool needsDownload = false;
};

struct ModelRow {
    QString displayName;     // single filename or base name for multi-part
    QString primaryFileName; // file registered in basalt_config.json (part 1 for multi-part)
    QString localPath;       // absolute path to primary file (even if not downloaded yet)
    QString repo;
    bool official = true;
    bool isLocal = false;
    bool isPartial = false;
    bool hasBadPart = false;
    bool hasUpdate = false;
    bool isMultiPart = false;
    int partCount = 1;
    qint64 localSize = 0;
    qint64 remoteSize = -1;
    QString status;          // up_to_date, update_available, not_on_hf, remote_only, partial, corrupt_part
    QString mtime;
    QVector<ModelPartInfo> parts;
};

struct PartialDownloadEntry {
    QString targetName;
    QString partPath;
    qint64 currentBytes = 0;
    qint64 expectedBytes = -1;
    QString url;
    QString oid;
    QString repo;
    bool corrupt = false;
};

class HfModelManager {
public:
    static QVector<PartialDownloadEntry> findPartialDownloads(const QString &modelsDir);
    static void registerPartialSource(const QString &partPath, const QString &url,
                                      const QString &oid, qint64 expectedSize);
    static void removePartialSource(const QString &partPath);
    static int prunePreviousBackups(const QString &modelsDir, int keepPerModel, qint64 *freedBytes = nullptr);
    static QString keepPreviousVersion(const QString &destPath);
    static QString computeFileSha256(const QString &filePath, std::atomic<bool> *cancelled = nullptr);
};

class HfCatalogScanWorker : public QObject {
    Q_OBJECT
public:
    HfCatalogScanWorker(const QString &modelsDir, const QString &owner, QObject *parent = nullptr);
    void cancel() { m_cancelled.store(true); }

public slots:
    void run();

signals:
    void finished(bool ok, const QVector<bm::ModelRow> &rows, const QString &hfError);

private:
    QString m_modelsDir;
    QString m_owner;
    std::atomic<bool> m_cancelled{false};
};

class HfSearchWorker : public QObject {
    Q_OBJECT
public:
    HfSearchWorker(const QString &modelsDir, const QString &query, QObject *parent = nullptr);
    void cancel() { m_cancelled.store(true); }

public slots:
    void run();

signals:
    void progress(int done, int total);
    void finished(bool ok, const QVector<bm::ModelRow> &rows, const QString &error);

private:
    QString m_modelsDir;
    QString m_query;
    std::atomic<bool> m_cancelled{false};
};

class ModelDownloadWorker : public QObject {
    Q_OBJECT
public:
    ModelDownloadWorker(const QString &modelsDir, const ModelRow &row,
                        int keepPrevVersions, QObject *parent = nullptr);
    void cancel() { m_cancelled.store(true); }

public slots:
    void run();

signals:
    void progressChanged(double percent, const QString &statusText);
    void finished(bool ok, bool cancelled, const QString &primaryLocalPath, const QString &message);

private:
    bool downloadSinglePart(const ModelPartInfo &part, int partIdx, int totalParts,
                            qint64 priorBytes, qint64 grandTotal, QString *errorOut);

    QString m_modelsDir;
    ModelRow m_row;
    int m_keepPrevVersions = 1;
    std::atomic<bool> m_cancelled{false};
};

} // namespace bm
