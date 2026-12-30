#include "core/HfModelManager.h"

#include "core/BasaltPack.h"
#include "core/XdgPaths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>
#include <QUrl>
#include <unistd.h>

namespace bm {

namespace {

QByteArray hfGet(const QString &url, QString *errorOut, QByteArray *linkHeaderOut = nullptr, int timeoutMs = 15000) {
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("User-Agent", "basalt-manager-cpp");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(timeoutMs);

    QEventLoop loop;
    auto *reply = nam.get(req);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    if (linkHeaderOut) {
        *linkHeaderOut = reply->rawHeader("Link");
    }
    const auto err = reply->error();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (err != QNetworkReply::NoError || (status > 0 && status >= 400)) {
        if (errorOut) *errorOut = status > 0 ? QStringLiteral("HTTP %1: %2").arg(status).arg(errStr) : errStr;
        return {};
    }
    return body;
}

QString extractNextLink(const QByteArray &linkHdr) {
    const QString s = QString::fromLatin1(linkHdr);
    for (const QString &part : s.split(QLatin1Char(','))) {
        if (part.contains(QStringLiteral("rel=\"next\""))) {
            QString u = part.section(QLatin1Char(';'), 0, 0).trimmed();
            if (u.startsWith(QLatin1Char('<')) && u.endsWith(QLatin1Char('>'))) {
                u = u.mid(1, u.size() - 2);
            }
            if (u.startsWith(QLatin1Char('/'))) {
                u = QStringLiteral("https://huggingface.co") + u;
            }
            return u;
        }
    }
    return {};
}

QString repoFromHfUrl(const QString &url) {
    const QUrl u(url);
    const QStringList parts = u.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const int idx = parts.indexOf(QStringLiteral("resolve"));
    if (idx >= 2) {
        return parts[idx - 2] + QLatin1Char('/') + parts[idx - 1];
    }
    return {};
}

QJsonObject loadPartialsRegistry() {
    QFile f(XdgPaths::partialsStateFile());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return {};
    const auto doc = QJsonDocument::fromJson(f.readAll());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

void savePartialsRegistry(const QJsonObject &obj) {
    const QString p = XdgPaths::partialsStateFile();
    QDir().mkpath(QFileInfo(p).absolutePath());
    QSaveFile sf(p);
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        sf.commit();
    }
}

QVector<ModelRow> groupPartsIntoRows(const QString &modelsDir, const QVector<ModelPartInfo> &allParts,
                                     const QMap<QString, QString> &fileToRepo,
                                     const QMap<QString, QString> &fileToMtime,
                                     const QString &officialOwner) {
    struct Group {
        QString key;
        QString baseName;
        QString repo;
        bool isMulti = false;
        QVector<ModelPartInfo> parts;
        QString mtime;
    };

    QMap<QString, Group> groups;
    for (const ModelPartInfo &p : allParts) {
        const bool multi = BasaltPack::isMultiPartName(p.fileName);
        const QString base = multi ? BasaltPack::packBaseName(p.fileName) : p.fileName;
        const QString key = base.toLower();
        Group &g = groups[key];
        g.key = key;
        g.baseName = base;
        g.isMulti = g.isMulti || multi;
        if (g.repo.isEmpty()) g.repo = fileToRepo.value(p.fileName);
        if (g.mtime.isEmpty()) g.mtime = fileToMtime.value(p.fileName);
        g.parts.append(p);
    }

    QVector<ModelRow> rows;
    rows.reserve(groups.size());
    for (auto &g : groups) {
        std::sort(g.parts.begin(), g.parts.end(), [](const ModelPartInfo &a, const ModelPartInfo &b) {
            return BasaltPack::packPartNumber(a.fileName) < BasaltPack::packPartNumber(b.fileName);
        });

        ModelRow row;
        row.isMultiPart = g.isMulti && g.parts.size() > 1;
        row.partCount = g.parts.size();
        row.primaryFileName = g.parts.first().fileName;
        row.displayName = row.isMultiPart
                              ? QStringLiteral("%1 (%2 parts)").arg(g.baseName).arg(g.parts.size())
                              : row.primaryFileName;
        row.localPath = QDir(modelsDir).filePath(row.primaryFileName);
        row.repo = g.repo;
        row.official = g.repo.isEmpty() || g.repo.startsWith(officialOwner + QLatin1Char('/'), Qt::CaseInsensitive);
        row.mtime = g.mtime;
        row.parts = g.parts;

        bool anyLocal = false;
        bool allLocal = true;
        bool anyUpdate = false;
        bool anyRemote = false;
        qint64 locSum = 0;
        qint64 remSum = 0;
        bool remKnown = true;

        for (const ModelPartInfo &p : g.parts) {
            if (p.presentLocally) {
                anyLocal = true;
                locSum += qMax<qint64>(0, p.localSize);
            } else {
                allLocal = false;
            }
            if (p.remoteSize >= 0) {
                anyRemote = true;
                remSum += p.remoteSize;
            } else {
                remKnown = false;
            }
            if (p.needsDownload && p.presentLocally) {
                anyUpdate = true;
            }
        }

        row.isLocal = anyLocal;
        row.localSize = locSum;
        row.remoteSize = (anyRemote && remKnown) ? remSum : -1;

        if (!anyLocal) {
            row.status = QStringLiteral("remote_only");
            row.hasUpdate = false;
        } else if (!allLocal) {
            row.status = QStringLiteral("update_available");
            row.hasUpdate = true;
        } else if (!anyRemote) {
            row.status = QStringLiteral("not_on_hf");
            row.hasUpdate = false;
        } else if (anyUpdate) {
            row.status = QStringLiteral("update_available");
            row.hasUpdate = true;
        } else {
            row.status = QStringLiteral("up_to_date");
            row.hasUpdate = false;
        }
        rows.append(row);
    }

    // Sort: local first (alphabetical), then remote_only (alphabetical)
    std::sort(rows.begin(), rows.end(), [](const ModelRow &a, const ModelRow &b) {
        if (a.isLocal != b.isLocal) return a.isLocal > b.isLocal;
        return a.displayName.compare(b.displayName, Qt::CaseInsensitive) < 0;
    });
    return rows;
}

} // namespace

QVector<PartialDownloadEntry> HfModelManager::findPartialDownloads(const QString &modelsDir) {
    QVector<PartialDownloadEntry> out;
    QDir d(modelsDir);
    if (!d.exists()) return out;

    const QJsonObject reg = loadPartialsRegistry();
    const QStringList hidden = d.entryList({QStringLiteral(".*.part"), QStringLiteral(".*.part.sha-bad-*")},
                                           QDir::Files | QDir::Hidden);
    for (const QString &fname : hidden) {
        const QString fullPath = d.filePath(fname);
        QFileInfo fi(fullPath);
        PartialDownloadEntry e;
        e.partPath = fullPath;
        e.currentBytes = fi.size();
        if (fname.contains(QStringLiteral(".part.sha-bad-"))) {
            e.corrupt = true;
            const int cut = fname.indexOf(QStringLiteral(".part.sha-bad-"));
            e.targetName = fname.mid(1, cut - 1);
        } else if (fname.startsWith(QLatin1Char('.')) && fname.endsWith(QStringLiteral(".part"))) {
            e.targetName = fname.mid(1, fname.size() - 6);
            const QJsonObject info = reg.value(fullPath).toObject();
            e.url = info.value(QStringLiteral("url")).toString();
            e.oid = info.value(QStringLiteral("oid")).toString();
            e.repo = info.value(QStringLiteral("repo")).toString();
            e.expectedBytes = static_cast<qint64>(info.value(QStringLiteral("size")).toDouble(-1));
        }
        out.append(e);
    }
    return out;
}

void HfModelManager::registerPartialSource(const QString &partPath, const QString &url,
                                           const QString &oid, qint64 expectedSize) {
    if (url.isEmpty()) return;
    QJsonObject reg = loadPartialsRegistry();
    QJsonObject entry;
    entry.insert(QStringLiteral("url"), url);
    entry.insert(QStringLiteral("oid"), oid.trimmed().toLower());
    entry.insert(QStringLiteral("repo"), repoFromHfUrl(url));
    entry.insert(QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODate));
    if (expectedSize > 0) {
        entry.insert(QStringLiteral("size"), static_cast<double>(expectedSize));
    }
    reg.insert(partPath, entry);
    savePartialsRegistry(reg);
}

void HfModelManager::removePartialSource(const QString &partPath) {
    QJsonObject reg = loadPartialsRegistry();
    if (reg.contains(partPath)) {
        reg.remove(partPath);
        savePartialsRegistry(reg);
    }
}

QString HfModelManager::keepPreviousVersion(const QString &destPath) {
    QFileInfo fi(destPath);
    if (!fi.isFile()) return {};
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString prevPath = fi.dir().filePath(QStringLiteral(".%1.prev-%2").arg(fi.fileName(), ts));
    if (::link(destPath.toUtf8().constData(), prevPath.toUtf8().constData()) == 0) {
        return prevPath;
    }
    if (QFile::rename(destPath, prevPath)) {
        return prevPath;
    }
    return {};
}

int HfModelManager::prunePreviousBackups(const QString &modelsDir, int keepPerModel, qint64 *freedBytes) {
    QDir d(modelsDir);
    if (!d.exists()) return 0;
    const int keep = qMax(0, keepPerModel);
    const QStringList backups = d.entryList({QStringLiteral(".*.prev-*")}, QDir::Files | QDir::Hidden, QDir::Name | QDir::Reversed);

    QMap<QString, QStringList> grouped;
    for (const QString &fname : backups) {
        const int idx = fname.lastIndexOf(QStringLiteral(".prev-"));
        if (idx <= 1) continue;
        const QString modelName = fname.mid(1, idx - 1);
        grouped[modelName].append(d.filePath(fname));
    }

    int removed = 0;
    qint64 freed = 0;
    for (auto it = grouped.constBegin(); it != grouped.constEnd(); ++it) {
        const QStringList &files = it.value();
        for (int i = keep; i < files.size(); ++i) {
            QFileInfo fi(files[i]);
            const qint64 sz = fi.size();
            if (QFile::remove(files[i])) {
                ++removed;
                freed += sz;
            }
        }
    }
    if (freedBytes) *freedBytes = freed;
    return removed;
}

QString HfModelManager::computeFileSha256(const QString &filePath, std::atomic<bool> *cancelled) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buf(1024 * 1024, Qt::Uninitialized);
    while (!f.atEnd()) {
        if (cancelled && cancelled->load()) return {};
        const qint64 n = f.read(buf.data(), buf.size());
        if (n < 0) return {};
        if (n > 0) hash.addData(QByteArrayView(buf.constData(), n));
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

HfCatalogScanWorker::HfCatalogScanWorker(const QString &modelsDir, const QString &owner, QObject *parent)
    : QObject(parent), m_modelsDir(modelsDir), m_owner(owner) {}

void HfCatalogScanWorker::run() {
    QDir d(m_modelsDir);
    if (!d.exists()) {
        QDir().mkpath(m_modelsDir);
    }

    QString hfErr;
    QMap<QString, ModelPartInfo> partsByFile;
    QMap<QString, QString> fileToRepo;
    QMap<QString, QString> fileToMtime;

    // 1. Fetch official HF owner catalog
    const QString reposUrl = QStringLiteral("https://huggingface.co/api/models?author=%1&limit=100").arg(m_owner);
    const QByteArray reposRaw = hfGet(reposUrl, &hfErr, nullptr, 15000);
    if (!reposRaw.isEmpty() && !m_cancelled.load()) {
        const auto rdoc = QJsonDocument::fromJson(reposRaw);
        for (const QJsonValue &rv : rdoc.array()) {
            if (m_cancelled.load()) break;
            const QString repoId = rv.toObject().value(QStringLiteral("id")).toString();
            if (repoId.isEmpty()) continue;
            QString terr;
            const QByteArray treeRaw = hfGet(QStringLiteral("https://huggingface.co/api/models/%1/tree/main").arg(repoId),
                                             &terr, nullptr, 12000);
            if (treeRaw.isEmpty()) continue;
            const auto tdoc = QJsonDocument::fromJson(treeRaw);
            for (const QJsonValue &fv : tdoc.array()) {
                const QJsonObject fo = fv.toObject();
                const QString path = fo.value(QStringLiteral("path")).toString();
                if (!path.endsWith(QStringLiteral(".basalt")) || path.contains(QLatin1Char('/'))) continue;
                if (partsByFile.contains(path)) continue;
                const QJsonObject lfs = fo.value(QStringLiteral("lfs")).toObject();
                ModelPartInfo pi;
                pi.fileName = path;
                pi.remoteSize = static_cast<qint64>(lfs.contains(QStringLiteral("size"))
                                                        ? lfs.value(QStringLiteral("size")).toDouble(-1)
                                                        : fo.value(QStringLiteral("size")).toDouble(-1));
                pi.remoteOid = lfs.value(QStringLiteral("oid")).toString().toLower();
                pi.downloadUrl = QStringLiteral("https://huggingface.co/%1/resolve/main/%2").arg(repoId, path);
                pi.needsDownload = true;
                partsByFile.insert(path, pi);
                fileToRepo.insert(path, repoId);
            }
        }
    }

    // 2. Scan local modelsDir/*.basalt
    const QString metaDir = m_modelsDir + QStringLiteral("/.cache/huggingface/download");
    const QStringList localFiles = d.entryList({QStringLiteral("*.basalt")}, QDir::Files, QDir::Name);
    for (const QString &fname : localFiles) {
        const QFileInfo fi(d.filePath(fname));
        fileToMtime.insert(fname, fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));

        QString etag;
        QString metaUrl;
        QString metaRepo;
        QFile mf(metaDir + QLatin1Char('/') + fname + QStringLiteral(".metadata"));
        if (mf.exists() && mf.open(QIODevice::ReadOnly)) {
            const QStringList lines = QString::fromUtf8(mf.readAll()).split(QLatin1Char('\n'));
            if (lines.size() > 0) metaUrl = lines[0].trimmed();
            if (lines.size() > 1) etag = lines[1].trimmed().remove(QLatin1Char('"')).toLower();
            metaRepo = repoFromHfUrl(metaUrl);
        }

        ModelPartInfo &pi = partsByFile[fname];
        pi.fileName = fname;
        pi.presentLocally = true;
        pi.localSize = fi.size();
        if (pi.downloadUrl.isEmpty() && metaUrl.startsWith(QStringLiteral("http"))) {
            pi.downloadUrl = metaUrl;
        }
        if (fileToRepo.value(fname).isEmpty() && !metaRepo.isEmpty()) {
            fileToRepo.insert(fname, metaRepo);
        }
        if (pi.remoteSize >= 0) {
            const bool sizeOk = (pi.localSize == pi.remoteSize);
            const bool oidOk = etag.isEmpty() || pi.remoteOid.isEmpty() || (etag == pi.remoteOid);
            pi.needsDownload = !(sizeOk && oidOk);
        } else {
            pi.needsDownload = false;
        }
    }

    QVector<ModelPartInfo> allParts;
    allParts.reserve(partsByFile.size());
    for (const auto &p : partsByFile) {
        allParts.append(p);
    }

    QVector<ModelRow> rows = groupPartsIntoRows(m_modelsDir, allParts, fileToRepo, fileToMtime, m_owner);

    // Mark partial/corrupt indicators
    const auto partials = HfModelManager::findPartialDownloads(m_modelsDir);
    for (const auto &pe : partials) {
        const QString base = BasaltPack::isMultiPartName(pe.targetName) ? BasaltPack::packBaseName(pe.targetName) : pe.targetName;
        for (auto &row : rows) {
            const QString rowBase = BasaltPack::isMultiPartName(row.primaryFileName) ? BasaltPack::packBaseName(row.primaryFileName) : row.primaryFileName;
            if (rowBase.compare(base, Qt::CaseInsensitive) == 0) {
                if (pe.corrupt) row.hasBadPart = true;
                else row.isPartial = true;
            }
        }
    }

    emit finished(true, rows, hfErr);
}

HfSearchWorker::HfSearchWorker(const QString &modelsDir, const QString &query, QObject *parent)
    : QObject(parent), m_modelsDir(modelsDir), m_query(query.trimmed()) {}

void HfSearchWorker::run() {
    if (m_query.isEmpty()) {
        emit finished(true, {}, {});
        return;
    }

    QStringList tokens = m_query.toLower().split(QRegularExpression(QStringLiteral("[^0-9a-zA-Z]+")), Qt::SkipEmptyParts);
    if (tokens.isEmpty()) {
        emit finished(true, {}, {});
        return;
    }

    QStringList repos;
    QString firstErr;
    auto collectSource = [&](const QString &queryParam) {
        QString url = QStringLiteral("https://huggingface.co/api/models?%1&sort=downloads&direction=-1&limit=100").arg(queryParam);
        for (int page = 0; page < 4 && !url.isEmpty() && !m_cancelled.load(); ++page) {
            QByteArray linkHdr;
            QString err;
            const QByteArray raw = hfGet(url, &err, &linkHdr, 12000);
            if (raw.isEmpty()) {
                if (firstErr.isEmpty()) firstErr = err;
                return;
            }
            const auto doc = QJsonDocument::fromJson(raw);
            for (const QJsonValue &v : doc.array()) {
                const QString id = v.toObject().value(QStringLiteral("id")).toString();
                if (!id.isEmpty() && !repos.contains(id)) {
                    repos.append(id);
                }
            }
            url = extractNextLink(linkHdr);
        }
    };

    collectSource(QStringLiteral("search=%1").arg(QString::fromUtf8(QUrl::toPercentEncoding(m_query + QStringLiteral(" basalt")))));
    collectSource(QStringLiteral("search=%1").arg(QString::fromUtf8(QUrl::toPercentEncoding(m_query))));

    if (repos.isEmpty()) {
        emit finished(firstErr.isEmpty(), {}, firstErr);
        return;
    }

    // Cap search scan at 60 top repos by downloads for responsiveness
    if (repos.size() > 60) {
        repos = repos.mid(0, 60);
    }

    QMap<QString, ModelPartInfo> partsByFile;
    QMap<QString, QString> fileToRepo;
    QMap<QString, QString> fileToMtime;
    const QDir modelsDirObj(m_modelsDir);

    const QString qLower = m_query.toLower();
    for (int i = 0; i < repos.size(); ++i) {
        if (m_cancelled.load()) break;
        emit progress(i + 1, repos.size());
        const QString &r = repos[i];
        const QString rl = r.toLower();
        bool allTokensInRepo = true;
        for (const QString &t : tokens) {
            if (!rl.contains(t)) {
                allTokensInRepo = false;
                break;
            }
        }
        const bool keepAll = rl.contains(qLower) || allTokensInRepo;

        const QByteArray raw = hfGet(QStringLiteral("https://huggingface.co/api/models/%1/tree/main").arg(r),
                                     nullptr, nullptr, 10000);
        if (raw.isEmpty()) continue;
        const auto doc = QJsonDocument::fromJson(raw);
        for (const QJsonValue &fv : doc.array()) {
            const QJsonObject fo = fv.toObject();
            const QString path = fo.value(QStringLiteral("path")).toString();
            if (!path.endsWith(QStringLiteral(".basalt")) || path.contains(QLatin1Char('/'))) continue;
            const QString pl = path.toLower();
            bool tokenMatch = keepAll;
            if (!tokenMatch) {
                for (const QString &t : tokens) {
                    if (pl.contains(t)) {
                        tokenMatch = true;
                        break;
                    }
                }
            }
            if (!tokenMatch || partsByFile.contains(path)) continue;

            const QJsonObject lfs = fo.value(QStringLiteral("lfs")).toObject();
            ModelPartInfo pi;
            pi.fileName = path;
            pi.remoteSize = static_cast<qint64>(lfs.contains(QStringLiteral("size"))
                                                    ? lfs.value(QStringLiteral("size")).toDouble(-1)
                                                    : fo.value(QStringLiteral("size")).toDouble(-1));
            pi.remoteOid = lfs.value(QStringLiteral("oid")).toString().toLower();
            pi.downloadUrl = QStringLiteral("https://huggingface.co/%1/resolve/main/%2").arg(r, path);

            QFileInfo lfi(modelsDirObj.filePath(path));
            if (lfi.exists()) {
                pi.presentLocally = true;
                pi.localSize = lfi.size();
                pi.needsDownload = (pi.remoteSize >= 0 && pi.localSize != pi.remoteSize);
                fileToMtime.insert(path, lfi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
            } else {
                pi.needsDownload = true;
            }
            partsByFile.insert(path, pi);
            fileToRepo.insert(path, r);
        }
    }

    QVector<ModelPartInfo> allParts;
    allParts.reserve(partsByFile.size());
    for (const auto &p : partsByFile) allParts.append(p);

    const auto rows = groupPartsIntoRows(m_modelsDir, allParts, fileToRepo, fileToMtime, QStringLiteral("jesdga"));
    emit finished(true, rows, {});
}

ModelDownloadWorker::ModelDownloadWorker(const QString &modelsDir, const ModelRow &row,
                                         int keepPrevVersions, QObject *parent)
    : QObject(parent), m_modelsDir(modelsDir), m_row(row), m_keepPrevVersions(keepPrevVersions) {}

bool ModelDownloadWorker::downloadSinglePart(const ModelPartInfo &part, int partIdx, int totalParts,
                                             qint64 priorBytes, qint64 grandTotal, QString *errorOut) {
    QDir().mkpath(m_modelsDir);
    const QString destPath = QDir(m_modelsDir).filePath(part.fileName);
    const QString partPath = QDir(m_modelsDir).filePath(QStringLiteral(".%1.part").arg(part.fileName));

    HfModelManager::registerPartialSource(partPath, part.downloadUrl, part.remoteOid, part.remoteSize);

    constexpr int kMaxRetries = 6;
    for (int attempt = 0; attempt <= kMaxRetries; ++attempt) {
        if (m_cancelled.load()) {
            if (errorOut) *errorOut = QStringLiteral("Cancelled");
            return false;
        }

        qint64 resumeFrom = QFileInfo::exists(partPath) ? QFileInfo(partPath).size() : 0;
        if (part.remoteSize > 0 && resumeFrom > part.remoteSize) {
            QFile::remove(partPath);
            resumeFrom = 0;
        }
        if (part.remoteSize > 0 && resumeFrom == part.remoteSize) {
            break; // already completely downloaded into .part
        }

        QFile outFile(partPath);
        const auto openFlags = (resumeFrom > 0) ? (QIODevice::WriteOnly | QIODevice::Append)
                                                : (QIODevice::WriteOnly | QIODevice::Truncate);
        if (!outFile.open(openFlags)) {
            if (errorOut) *errorOut = outFile.errorString();
            return false;
        }

        QNetworkAccessManager nam;
        QNetworkRequest req{QUrl(part.downloadUrl)};
        req.setRawHeader("User-Agent", "basalt-manager-cpp");
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(45000);
        if (resumeFrom > 0) {
            req.setRawHeader("Range", QStringLiteral("bytes=%1-").arg(resumeFrom).toLatin1());
        }

        QEventLoop loop;
        auto *reply = nam.get(req);
        QElapsedTimer speedTimer;
        speedTimer.start();
        qint64 sessionBytes = 0;
        qint64 currentFileBytes = resumeFrom;
        qint64 partTotal = part.remoteSize;
        bool rangeChecked = false;
        qint64 lastEmitMs = 0;

        QObject::connect(reply, &QNetworkReply::metaDataChanged, &loop, [&]() {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (resumeFrom > 0 && status == 200 && !rangeChecked) {
                // Server ignored Range header; restart from 0 cleanly
                rangeChecked = true;
                outFile.resize(0);
                outFile.seek(0);
                currentFileBytes = 0;
                resumeFrom = 0;
            }
            const qint64 cl = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
            if (cl > 0) {
                partTotal = (status == 206) ? (resumeFrom + cl) : cl;
            }
        });

        QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
            if (m_cancelled.load()) {
                reply->abort();
                return;
            }
            const QByteArray chunk = reply->readAll();
            if (chunk.isEmpty()) return;
            if (outFile.write(chunk) != chunk.size()) {
                reply->abort();
                return;
            }
            sessionBytes += chunk.size();
            currentFileBytes += chunk.size();

            const qint64 elapsed = speedTimer.elapsed();
            if (elapsed - lastEmitMs >= 250) {
                lastEmitMs = elapsed;
                const double speedBps = elapsed > 0 ? (static_cast<double>(sessionBytes) * 1000.0 / elapsed) : 0.0;
                const qint64 denom = (grandTotal > 0) ? grandTotal : partTotal;
                const qint64 numer = (grandTotal > 0) ? (priorBytes + currentFileBytes) : currentFileBytes;
                const double pct = (denom > 0) ? qBound(0.0, (static_cast<double>(numer) * 100.0) / denom, 99.5) : 0.0;
                const QString partPrefix = totalParts > 1
                                               ? QStringLiteral("[%1/%2] ").arg(partIdx + 1).arg(totalParts)
                                               : QString();
                emit progressChanged(
                    pct,
                    QStringLiteral("%1%2 / %3 (%4/s)")
                        .arg(partPrefix,
                             XdgPaths::formatBytes(numer),
                             denom > 0 ? XdgPaths::formatBytes(denom) : QStringLiteral("?"),
                             XdgPaths::formatBytes(static_cast<qint64>(speedBps)))
                );
            }
        });

        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();

        outFile.flush();
        outFile.close();

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (m_cancelled.load()) {
            if (errorOut) *errorOut = QStringLiteral("Cancelled");
            return false;
        }

        const bool complete = (err == QNetworkReply::NoError && (status == 200 || status == 206) &&
                               (partTotal <= 0 || currentFileBytes >= partTotal));
        if (complete) {
            break;
        }

        // Non-retryable 4xx error
        if (status >= 400 && status < 500) {
            if (errorOut) *errorOut = QStringLiteral("HTTP %1: %2").arg(status).arg(errStr);
            return false;
        }

        if (attempt == kMaxRetries) {
            if (errorOut) *errorOut = errStr.isEmpty() ? QStringLiteral("Download interrupted") : errStr;
            return false;
        }

        emit progressChanged(
            grandTotal > 0 ? qBound(0.0, (static_cast<double>(priorBytes + currentFileBytes) * 100.0) / grandTotal, 99.0) : 0.0,
            QStringLiteral("Reconnecting after drop (attempt %1/%2)...").arg(attempt + 1).arg(kMaxRetries)
        );
        QThread::sleep(qMin(10, 2 * (attempt + 1)));
    }

    // Verify SHA-256 against HF LFS oid if present (64 hex chars)
    if (part.remoteOid.size() == 64) {
        emit progressChanged(99.5, QStringLiteral("Verifying SHA-256 for %1...").arg(part.fileName));
        const QString actual = HfModelManager::computeFileSha256(partPath, &m_cancelled);
        if (m_cancelled.load()) {
            if (errorOut) *errorOut = QStringLiteral("Cancelled");
            return false;
        }
        if (actual != part.remoteOid.toLower()) {
            const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
            const QString badPath = partPath + QStringLiteral(".sha-bad-") + ts;
            QFile::rename(partPath, badPath);
            HfModelManager::removePartialSource(partPath);
            if (errorOut) {
                *errorOut = QStringLiteral("SHA-256 mismatch on %1 (kept as %2)").arg(part.fileName, QFileInfo(badPath).fileName());
            }
            return false;
        }
    }

    // Preserve previous version via hardlink before atomic swap
    if (QFileInfo::exists(destPath)) {
        HfModelManager::keepPreviousVersion(destPath);
        QFile::remove(destPath);
    }
    if (!QFile::rename(partPath, destPath)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to move completed file into %1").arg(destPath);
        return false;
    }
    HfModelManager::removePartialSource(partPath);

    // Write HF metadata marker so future scans verify OID instantaneously
    const QString metaDir = m_modelsDir + QStringLiteral("/.cache/huggingface/download");
    QDir().mkpath(metaDir);
    QFile mf(metaDir + QLatin1Char('/') + part.fileName + QStringLiteral(".metadata"));
    if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        mf.write((part.downloadUrl + QLatin1Char('\n') + part.remoteOid + QLatin1Char('\n')).toUtf8());
    }

    HfModelManager::prunePreviousBackups(m_modelsDir, m_keepPrevVersions);
    return true;
}

void ModelDownloadWorker::run() {
    QVector<ModelPartInfo> toFetch;
    qint64 grandTotal = 0;
    for (const ModelPartInfo &p : m_row.parts) {
        if (!p.presentLocally || p.needsDownload) {
            toFetch.append(p);
            if (p.remoteSize > 0) grandTotal += p.remoteSize;
        }
    }
    if (toFetch.isEmpty()) {
        emit progressChanged(100.0, QStringLiteral("Already up to date."));
        emit finished(true, false, m_row.localPath, QStringLiteral("Already up to date."));
        return;
    }

    qint64 priorBytes = 0;
    for (int i = 0; i < toFetch.size(); ++i) {
        QString err;
        if (!downloadSinglePart(toFetch[i], i, toFetch.size(), priorBytes, grandTotal, &err)) {
            emit finished(false, m_cancelled.load(), m_row.localPath, err);
            return;
        }
        if (toFetch[i].remoteSize > 0) {
            priorBytes += toFetch[i].remoteSize;
        }
    }

    emit progressChanged(100.0, QStringLiteral("Completed."));
    emit finished(true, false, m_row.localPath, QStringLiteral("Downloaded %1").arg(m_row.displayName));
}

} // namespace bm
