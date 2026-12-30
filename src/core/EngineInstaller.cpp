#include "core/EngineInstaller.h"

#include "core/BasaltConfig.h"
#include "core/BasaltPack.h"
#include "core/HardwareInfo.h"
#include "core/SystemdUser.h"
#include "core/XdgPaths.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>
#include <QtEndian>

namespace bm {

namespace {

QPair<QString, QString> parseGithubRepo(const QString &repoUrl) {
    QString clean = repoUrl.trimmed();
    clean.remove(QRegularExpression(QStringLiteral("^https?://github\\.com/")));
    clean.remove(QRegularExpression(QStringLiteral("\\.git$")));
    while (clean.endsWith(QLatin1Char('/'))) clean.chop(1);
    const QStringList parts = clean.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
        return {parts[0], parts[1]};
    }
    return {QStringLiteral("jesdga95"), QStringLiteral("basalt")};
}

QByteArray syncHttpGet(const QString &url, QString *errorOut, int timeoutMs = 15000) {
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("User-Agent", "basalt-manager-cpp");
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(timeoutMs);

    QEventLoop loop;
    auto *reply = nam.get(req);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->readAll();
    const auto err = reply->error();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (err != QNetworkReply::NoError || (status > 0 && status >= 400)) {
        if (errorOut) {
            *errorOut = status > 0 ? QStringLiteral("HTTP %1: %2").arg(status).arg(errStr) : errStr;
        }
        return {};
    }
    return data;
}

} // namespace

QVector<int> EngineVersionUtil::parseVersionTuple(const QString &ver) {
    QVector<int> out;
    static const QRegularExpression re(QStringLiteral("\\d+"));
    auto it = re.globalMatch(ver);
    while (it.hasNext()) {
        out.append(it.next().captured(0).toInt());
    }
    return out;
}

bool EngineVersionUtil::isNewerVersion(const QString &remote, const QString &local) {
    const QString r = remote.trimmed();
    const QString l = local.trimmed();
    if (r.isEmpty()) return false;
    if (l.isEmpty()) return true;
    if (r == l) return false;
    const auto rt = parseVersionTuple(r);
    const auto lt = parseVersionTuple(l);
    const int n = qMax(rt.size(), lt.size());
    for (int i = 0; i < n; ++i) {
        const int rv = i < rt.size() ? rt[i] : 0;
        const int lv = i < lt.size() ? lt[i] : 0;
        if (rv != lv) return rv > lv;
    }
    return false;
}

QString EngineVersionUtil::hostPlatformTag() {
    const QString arch = QSysInfo::currentCpuArchitecture().toLower();
    if (arch.contains(QStringLiteral("arm64")) || arch.contains(QStringLiteral("aarch64"))) {
        return QStringLiteral("linux-arm64");
    }
    return QStringLiteral("linux-x64");
}

bool EngineVersionUtil::verifyElfMatchesHost(const QString &binPath, QString *errorOut) {
    QFile f(binPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open binary: %1").arg(binPath);
        return false;
    }
    const QByteArray hdr = f.read(20);
    if (hdr.size() < 20 || hdr.left(4) != QByteArrayLiteral("\x7f""ELF")) {
        return true; // not an ELF (script), let it pass
    }
    const bool littleEndian = (hdr[5] == 1);
    const auto *d = reinterpret_cast<const uchar *>(hdr.constData());
    const quint16 eMachine = littleEndian ? qFromLittleEndian<quint16>(d + 18) : qFromBigEndian<quint16>(d + 18);
    const QString expected = hostPlatformTag();
    const quint16 expectedMachine = (expected == QStringLiteral("linux-arm64")) ? 0xB7 : 0x3E;
    if (eMachine != expectedMachine) {
        if (errorOut) {
            *errorOut = QStringLiteral("ELF machine mismatch (got 0x%1, expected %2)")
                            .arg(eMachine, 0, 16)
                            .arg(expected);
        }
        return false;
    }
    return true;
}

bool EngineVersionUtil::hasRollbackBackup(const AppConfig &cfg) {
    const QString backupDir = cfg.effectiveRuntimeDir() + QStringLiteral(".prev");
    return QFileInfo::exists(backupDir + QStringLiteral("/bin/basalt"));
}

bool EngineVersionUtil::rollbackRuntime(const AppConfig &cfg, QString *errorOut) {
    const QString runtimeDir = cfg.effectiveRuntimeDir();
    const QString backupDir = runtimeDir + QStringLiteral(".prev");
    const QString failedDir = runtimeDir + QStringLiteral(".failed");
    if (!QFileInfo::exists(backupDir + QStringLiteral("/bin/basalt"))) {
        if (errorOut) *errorOut = QStringLiteral("No previous runtime backup found at %1").arg(backupDir);
        return false;
    }
    const bool wasActive = (SystemdUser::serviceState(cfg.effectiveServiceUnit()) == QStringLiteral("active"));
    if (wasActive) {
        SystemdUser::stop(cfg.effectiveServiceUnit());
    }
    QDir(failedDir).removeRecursively();
    if (QDir(runtimeDir).exists() && !QDir().rename(runtimeDir, failedDir)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to move current runtime aside");
        return false;
    }
    if (!QDir().rename(backupDir, runtimeDir)) {
        QDir().rename(failedDir, runtimeDir);
        if (errorOut) *errorOut = QStringLiteral("Failed to restore previous runtime");
        return false;
    }
    QDir(failedDir).removeRecursively();
    SystemdUser::installCliWrappers(cfg);
    SystemdUser::writeUnitFileAndReload(cfg);
    if (wasActive) {
        SystemdUser::start(cfg.effectiveServiceUnit());
    }
    return true;
}

QStringList EngineVersionUtil::missingCudaLibs(const AppConfig &cfg) {
    QStringList missing;
    const QString bin = cfg.effectiveRuntimeDir() + QStringLiteral("/bin/basalt");
    if (!QFileInfo::exists(bin)) {
        return missing;
    }
    const auto r = SystemdUser::run(QStringLiteral("ldd"), {bin}, SystemdUser::runtimeEnv(cfg), 8000);
    for (const QString &line : r.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (line.contains(QStringLiteral("not found"))) {
            const QString libName = line.trimmed().section(QLatin1Char(' '), 0, 0);
            if (!libName.isEmpty()) missing.append(libName);
        }
    }
    return missing;
}

QString EngineVersionUtil::findUvBinary() {
    const QString localUv = XdgPaths::localBinDir() + QStringLiteral("/uv");
    if (QFileInfo::exists(localUv) && QFileInfo(localUv).isExecutable()) {
        return localUv;
    }
    return QStandardPaths::findExecutable(QStringLiteral("uv"));
}

EngineReleaseFetcher::EngineReleaseFetcher(const QString &repoUrl, QObject *parent)
    : QObject(parent), m_repoUrl(repoUrl) {}

void EngineReleaseFetcher::run() {
    const auto [owner, repo] = parseGithubRepo(m_repoUrl);
    const QString url = QStringLiteral("https://api.github.com/repos/%1/%2/releases?per_page=25").arg(owner, repo);
    QString err;
    const QByteArray raw = syncHttpGet(url, &err, 15000);
    if (raw.isEmpty()) {
        emit finished(false, {}, err.isEmpty() ? QStringLiteral("Empty response from GitHub") : err);
        return;
    }
    const auto doc = QJsonDocument::fromJson(raw);
    if (!doc.isArray()) {
        emit finished(false, {}, QStringLiteral("Unexpected GitHub releases response"));
        return;
    }

    const QString targetPlat = EngineVersionUtil::hostPlatformTag();
    const QString oppPlat = (targetPlat == QStringLiteral("linux-arm64"))
                                ? QStringLiteral("x64")
                                : QStringLiteral("arm64");

    QVector<EngineRelease> list;
    for (const QJsonValue &val : doc.array()) {
        if (!val.isObject()) continue;
        const QJsonObject ro = val.toObject();
        EngineRelease rel;
        rel.tag = ro.value(QStringLiteral("tag_name")).toString().trimmed();
        rel.name = ro.value(QStringLiteral("name")).toString().trimmed();
        rel.publishedAt = ro.value(QStringLiteral("published_at")).toString().left(10);
        rel.notes = ro.value(QStringLiteral("body")).toString();
        rel.prerelease = ro.value(QStringLiteral("prerelease")).toBool(false);
        if (rel.tag.isEmpty()) continue;

        int bestScore = -1;
        for (const QJsonValue &av : ro.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject ao = av.toObject();
            const QString aname = ao.value(QStringLiteral("name")).toString();
            const QString lower = aname.toLower();
            const QString dl = ao.value(QStringLiteral("browser_download_url")).toString();
            if (lower == QStringLiteral("release.json")) {
                rel.manifestUrl = dl;
                continue;
            }
            if (lower.endsWith(QStringLiteral(".minisig")) || lower.endsWith(QStringLiteral(".sha256")) ||
                lower.endsWith(QStringLiteral(".json")) || lower.contains(QStringLiteral("windows"))) {
                continue;
            }
            if (lower.contains(oppPlat) && !lower.contains(targetPlat)) {
                continue;
            }
            int score = 0;
            if (lower.contains(targetPlat)) score += 20;
            if (lower.contains(QStringLiteral("linux"))) score += 5;
            if (lower.endsWith(QStringLiteral(".tar.gz")) || lower.endsWith(QStringLiteral(".tar.xz"))) score += 3;
            if (score > bestScore && !dl.isEmpty()) {
                bestScore = score;
                rel.assetName = aname;
                rel.downloadUrl = dl;
                rel.assetSize = static_cast<qint64>(ao.value(QStringLiteral("size")).toDouble(0));
            }
        }
        if (!rel.downloadUrl.isEmpty()) {
            list.append(rel);
        }
    }

    // Enrich top release manifest (release.json) if available
    if (!list.isEmpty() && !list[0].manifestUrl.isEmpty()) {
        QString merr;
        const QByteArray mraw = syncHttpGet(list[0].manifestUrl, &merr, 8000);
        const auto mdoc = QJsonDocument::fromJson(mraw);
        if (mdoc.isObject()) {
            const QJsonObject mo = mdoc.object();
            list[0].minDriver = mo.value(QStringLiteral("min_driver")).toInt(0);
            for (const QJsonValue &av : mo.value(QStringLiteral("assets")).toArray()) {
                const QJsonObject ao = av.toObject();
                if (ao.value(QStringLiteral("name")).toString() == list[0].assetName ||
                    ao.value(QStringLiteral("platform")).toString() == targetPlat) {
                    list[0].expectedSha256 = ao.value(QStringLiteral("sha256")).toString().toLower();
                    list[0].cudaVersion = ao.value(QStringLiteral("cuda_version")).toString();
                    break;
                }
            }
        }
    }

    emit finished(true, list, {});
}

EngineInstallWorker::EngineInstallWorker(const AppConfig &cfg, const EngineRelease &release,
                                         bool restartIfActive, bool ensureSeedConfig, QObject *parent)
    : QObject(parent), m_cfg(cfg), m_release(release),
      m_restartIfActive(restartIfActive), m_ensureSeedConfig(ensureSeedConfig) {}

bool EngineInstallWorker::downloadFile(const QString &url, const QString &destPath,
                                       int pctStart, int pctEnd, QString *errorOut) {
    QDir().mkpath(QFileInfo(destPath).absolutePath());
    QFile outFile(destPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = outFile.errorString();
        return false;
    }

    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("User-Agent", "basalt-manager-cpp");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60000);

    QEventLoop loop;
    auto *reply = nam.get(req);
    qint64 written = 0;
    qint64 totalExpected = m_release.assetSize;
    int lastPct = pctStart;

    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
        if (m_cancelled.load()) {
            reply->abort();
            return;
        }
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty()) {
            outFile.write(chunk);
            written += chunk.size();
            if (totalExpected > 0) {
                const int pct = pctStart + static_cast<int>((written * (pctEnd - pctStart)) / totalExpected);
                if (pct > lastPct && pct <= pctEnd) {
                    lastPct = pct;
                    emit progressChanged(pct, QStringLiteral("Downloading %1 (%2 / %3)")
                                                  .arg(m_release.assetName,
                                                       XdgPaths::formatBytes(written),
                                                       XdgPaths::formatBytes(totalExpected)));
                }
            }
        }
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&](qint64 recv, qint64 tot) {
        if (tot > 0) totalExpected = tot;
        Q_UNUSED(recv);
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto err = reply->error();
    const QString errStr = reply->errorString();
    reply->deleteLater();
    outFile.close();

    if (m_cancelled.load()) {
        QFile::remove(destPath);
        if (errorOut) *errorOut = QStringLiteral("Cancelled");
        return false;
    }
    if (err != QNetworkReply::NoError || (status > 0 && status >= 400) || written == 0) {
        QFile::remove(destPath);
        if (errorOut) {
            *errorOut = status > 0 ? QStringLiteral("HTTP %1: %2").arg(status).arg(errStr) : errStr;
        }
        return false;
    }
    return true;
}

bool EngineInstallWorker::verifySha256(const QString &filePath, const QString &expectedHex, QString *errorOut) {
    if (expectedHex.trimmed().isEmpty()) {
        return true;
    }
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) {
        if (errorOut) *errorOut = QStringLiteral("Failed reading archive for SHA-256 verification");
        return false;
    }
    const QString actual = QString::fromLatin1(hash.result().toHex()).toLower();
    if (actual != expectedHex.trimmed().toLower()) {
        if (errorOut) {
            *errorOut = QStringLiteral("SHA-256 mismatch!\nExpected: %1\nActual:   %2")
                            .arg(expectedHex.toLower(), actual);
        }
        return false;
    }
    return true;
}

bool EngineInstallWorker::provisionCuda13Libs(const QString &libDir, QString *errorOut) {
    QDir().mkpath(libDir);
    emit logLine(QStringLiteral("Provisioning isolated CUDA 13 runtime libs into %1 ...").arg(libDir));

    // Download nvidia-cuda-runtime and nvidia-cublas wheels from PyPI into temp dir and extract *.so.13*
    const QString pyScript = QStringLiteral(R"PY(
import json, pathlib, shutil, sys, tempfile, urllib.request, zipfile

lib_dir = pathlib.Path(sys.argv[1])
lib_dir.mkdir(parents=True, exist_ok=True)
wanted_pkgs = ["nvidia-cuda-runtime", "nvidia-cublas"]
wanted_libs = ("libcudart.so.13", "libcublas.so.13", "libcublasLt.so.13")

with tempfile.TemporaryDirectory(prefix="basalt-cuda13-") as td:
    tdp = pathlib.Path(td)
    for pkg in wanted_pkgs:
        meta = json.loads(urllib.request.urlopen(f"https://pypi.org/pypi/{pkg}/json", timeout=20).read())
        urls = meta.get("urls") or []
        wheel_url = None
        for u in urls:
            fn = u.get("filename", "")
            if fn.endswith(".whl") and "manylinux" in fn and ("x86_64" in fn or "aarch64" in fn):
                import platform
                arch = platform.machine()
                if arch in fn:
                    wheel_url = u["url"]
                    break
        if not wheel_url:
            raise RuntimeError(f"No matching Linux wheel found on PyPI for {pkg}")
        print(f"Downloading {pkg} wheel...", flush=True)
        whl = tdp / f"{pkg}.whl"
        with urllib.request.urlopen(wheel_url, timeout=120) as resp, whl.open("wb") as out:
            shutil.copyfileobj(resp, out)
        with zipfile.ZipFile(whl) as zf:
            for member in zf.namelist():
                base = pathlib.Path(member).name
                if any(base == w or base.startswith(w + ".") for w in wanted_libs):
                    dest = lib_dir / base
                    with zf.open(member) as src, dest.open("wb") as dst:
                        shutil.copyfileobj(src, dst)
                    dest.chmod(0o755)
                    print(f"Extracted {dest.name}", flush=True)
print("CUDA 13 isolated runtime libraries ready.", flush=True)
)PY");

    const auto r = SystemdUser::run(QStringLiteral("python3"), {QStringLiteral("-c"), pyScript, libDir},
                                    QProcessEnvironment::systemEnvironment(), 240000);
    if (!r.stdOut.trimmed().isEmpty()) {
        for (const QString &l : r.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            emit logLine(l);
        }
    }
    if (!r.ok()) {
        if (errorOut) *errorOut = r.stdErr.trimmed().isEmpty() ? r.stdOut.trimmed() : r.stdErr.trimmed();
        return false;
    }
    return true;
}

bool EngineInstallWorker::bootstrapPythonVenv(const QString &runtimeDir, QString *errorOut) {
    const QString uvBin = EngineVersionUtil::findUvBinary();
    const bool hasUvLock = QFileInfo::exists(runtimeDir + QStringLiteral("/uv.lock")) ||
                           QFileInfo::exists(runtimeDir + QStringLiteral("/pyproject.toml"));
    const bool hasReqs = QFileInfo::exists(runtimeDir + QStringLiteral("/requirements.txt"));

    if (!hasUvLock && !hasReqs) {
        emit logLine(QStringLiteral("No Python manifest in archive; skipping .venv sync."));
        return true;
    }

    QProcess proc;
    proc.setWorkingDirectory(runtimeDir);
    proc.setProcessEnvironment(SystemdUser::runtimeEnv(m_cfg));

    if (!uvBin.isEmpty()) {
        if (hasUvLock) {
            emit logLine(QStringLiteral("Running `uv sync` in %1 ...").arg(runtimeDir));
            proc.start(uvBin, {QStringLiteral("sync")});
        } else {
            emit logLine(QStringLiteral("Running `uv venv` + `uv pip install -r requirements.txt` ..."));
            const auto r1 = SystemdUser::run(uvBin, {QStringLiteral("venv"), runtimeDir + QStringLiteral("/.venv")},
                                             SystemdUser::runtimeEnv(m_cfg), 60000);
            if (!r1.ok()) {
                if (errorOut) *errorOut = r1.stdErr.trimmed();
                return false;
            }
            proc.start(uvBin, {QStringLiteral("pip"), QStringLiteral("install"),
                               QStringLiteral("--python"), runtimeDir + QStringLiteral("/.venv/bin/python"),
                               QStringLiteral("-r"), runtimeDir + QStringLiteral("/requirements.txt")});
        }
    } else {
        emit logLine(QStringLiteral("`uv` not found; falling back to python3 -m venv + pip ..."));
        const auto r1 = SystemdUser::run(QStringLiteral("python3"),
                                         {QStringLiteral("-m"), QStringLiteral("venv"), runtimeDir + QStringLiteral("/.venv")},
                                         SystemdUser::runtimeEnv(m_cfg), 60000);
        if (!r1.ok()) {
            if (errorOut) *errorOut = r1.stdErr.trimmed();
            return false;
        }
        const QString pip = runtimeDir + QStringLiteral("/.venv/bin/pip");
        if (hasReqs) {
            proc.start(pip, {QStringLiteral("install"), QStringLiteral("-r"), QStringLiteral("requirements.txt")});
        } else {
            proc.start(pip, {QStringLiteral("install"), QStringLiteral(".")});
        }
    }

    if (!proc.waitForStarted(5000)) {
        if (errorOut) *errorOut = proc.errorString();
        return false;
    }
    if (!proc.waitForFinished(300000)) {
        proc.kill();
        if (errorOut) *errorOut = QStringLiteral("Python environment sync timed out");
        return false;
    }
    const QString out = QString::fromUtf8(proc.readAllStandardOutput());
    const QString err = QString::fromUtf8(proc.readAllStandardError());
    for (const QString &l : (out + QLatin1Char('\n') + err).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        emit logLine(l);
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (errorOut) *errorOut = err.trimmed().isEmpty() ? out.trimmed() : err.trimmed();
        return false;
    }
    return true;
}

void EngineInstallWorker::run() {
    QString err;
    emit progressChanged(2, QStringLiteral("Preparing installation of Basalt %1...").arg(m_release.tag));

    // Fetch release.json SHA-256 if not yet loaded
    QString expectedSha = m_release.expectedSha256;
    if (expectedSha.isEmpty() && !m_release.manifestUrl.isEmpty()) {
        emit logLine(QStringLiteral("Fetching release.json manifest..."));
        const QByteArray mraw = syncHttpGet(m_release.manifestUrl, nullptr, 10000);
        const auto mdoc = QJsonDocument::fromJson(mraw);
        if (mdoc.isObject()) {
            for (const QJsonValue &av : mdoc.object().value(QStringLiteral("assets")).toArray()) {
                const QJsonObject ao = av.toObject();
                if (ao.value(QStringLiteral("name")).toString() == m_release.assetName ||
                    ao.value(QStringLiteral("platform")).toString() == EngineVersionUtil::hostPlatformTag()) {
                    expectedSha = ao.value(QStringLiteral("sha256")).toString().toLower();
                    break;
                }
            }
        }
    }

    const QString cacheDir = XdgPaths::managerCacheDir();
    QDir().mkpath(cacheDir);
    const QString archivePath = cacheDir + QLatin1Char('/') +
                                (m_release.assetName.isEmpty() ? QStringLiteral("basalt-release.tar.gz") : m_release.assetName);

    emit logLine(QStringLiteral("Downloading %1 ...").arg(m_release.downloadUrl));
    if (!downloadFile(m_release.downloadUrl, archivePath, 5, 55, &err)) {
        emit finished(false, err);
        return;
    }

    if (!expectedSha.isEmpty()) {
        emit progressChanged(58, QStringLiteral("Verifying SHA-256 checksum..."));
        emit logLine(QStringLiteral("Verifying SHA-256 against release.json..."));
        if (!verifySha256(archivePath, expectedSha, &err)) {
            QFile::remove(archivePath);
            emit finished(false, err);
            return;
        }
        emit logLine(QStringLiteral("SHA-256 verified OK."));
    }

    const QString runtimeDir = m_cfg.effectiveRuntimeDir();
    const QString parentDir = QFileInfo(runtimeDir).absolutePath();
    const QString stagingDir = parentDir + QStringLiteral("/.runtime-staging-") + m_release.tag;
    const QString backupDir = runtimeDir + QStringLiteral(".prev");

    QDir().mkpath(parentDir);
    QDir(stagingDir).removeRecursively();
    QDir().mkpath(stagingDir);

    emit progressChanged(62, QStringLiteral("Extracting release archive..."));
    emit logLine(QStringLiteral("Extracting into %1 ...").arg(stagingDir));

    // Check if archive has a single top-level directory
    auto tarRes = SystemdUser::run(QStringLiteral("tar"),
                                   {QStringLiteral("-xf"), archivePath, QStringLiteral("-C"), stagingDir, QStringLiteral("--strip-components=1")},
                                   QProcessEnvironment::systemEnvironment(), 120000);
    if (!tarRes.ok() || !QFileInfo::exists(stagingDir + QStringLiteral("/bin/basalt"))) {
        QDir(stagingDir).removeRecursively();
        QDir().mkpath(stagingDir);
        tarRes = SystemdUser::run(QStringLiteral("tar"),
                                  {QStringLiteral("-xf"), archivePath, QStringLiteral("-C"), stagingDir},
                                  QProcessEnvironment::systemEnvironment(), 120000);
        if (!tarRes.ok()) {
            QFile::remove(archivePath);
            emit finished(false, QStringLiteral("Archive extraction failed: %1").arg(tarRes.stdErr.trimmed()));
            return;
        }
    }
    QFile::remove(archivePath);

    // Ensure bin/basalt exists (handle nested single folder if needed)
    if (!QFileInfo::exists(stagingDir + QStringLiteral("/bin/basalt"))) {
        const QStringList subdirs = QDir(stagingDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (subdirs.size() == 1 && QFileInfo::exists(stagingDir + QLatin1Char('/') + subdirs.first() + QStringLiteral("/bin/basalt"))) {
            const QString nested = stagingDir + QLatin1Char('/') + subdirs.first();
            const QString flatTmp = stagingDir + QStringLiteral("-flat");
            QDir(flatTmp).removeRecursively();
            QDir().rename(nested, flatTmp);
            QDir(stagingDir).removeRecursively();
            QDir().rename(flatTmp, stagingDir);
        }
    }

    const QString stagedBin = stagingDir + QStringLiteral("/bin/basalt");
    if (!QFileInfo::exists(stagedBin)) {
        emit finished(false, QStringLiteral("bin/basalt not found inside release archive."));
        return;
    }
    if (!EngineVersionUtil::verifyElfMatchesHost(stagedBin, &err)) {
        QDir(stagingDir).removeRecursively();
        emit finished(false, err);
        return;
    }

    // Write VERSION file for instant local version detection
    {
        QFile vf(stagingDir + QStringLiteral("/VERSION"));
        if (vf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            vf.write((m_release.tag + QLatin1Char('\n')).toUtf8());
        }
    }

    // Check CUDA 13 shared libraries via ldd
    emit progressChanged(70, QStringLiteral("Checking CUDA 13 runtime libraries..."));
    {
        auto lddRes = SystemdUser::run(QStringLiteral("ldd"), {stagedBin}, SystemdUser::runtimeEnv(m_cfg), 8000);
        if (lddRes.stdOut.contains(QStringLiteral("libcudart.so.13 => not found")) ||
            lddRes.stdOut.contains(QStringLiteral("libcublas.so.13 => not found")) ||
            lddRes.stdOut.contains(QStringLiteral("libcublasLt.so.13 => not found"))) {
            if (!provisionCuda13Libs(m_cfg.effectiveLibDir(), &err)) {
                emit logLine(QStringLiteral("Warning: isolated CUDA 13 provisioning failed: %1").arg(err));
            }
        } else {
            emit logLine(QStringLiteral("CUDA 13 shared libraries resolved OK."));
        }
    }

    // Sync Python runtime .venv
    emit progressChanged(78, QStringLiteral("Setting up Basalt runtime .venv..."));
    if (!bootstrapPythonVenv(stagingDir, &err)) {
        QDir(stagingDir).removeRecursively();
        emit finished(false, QStringLiteral("Python runtime setup failed: %1").arg(err));
        return;
    }

    // Stop active service before atomic swap
    const QString unit = m_cfg.effectiveServiceUnit();
    const bool wasActive = (SystemdUser::serviceState(unit) == QStringLiteral("active"));
    if (wasActive) {
        emit progressChanged(88, QStringLiteral("Stopping active Basalt service for upgrade..."));
        SystemdUser::stop(unit);
    }

    emit progressChanged(91, QStringLiteral("Swapping runtime directory atomically..."));
    QDir(backupDir).removeRecursively();
    if (QDir(runtimeDir).exists()) {
        if (!QDir().rename(runtimeDir, backupDir)) {
            emit finished(false, QStringLiteral("Failed to back up existing runtime to %1").arg(backupDir));
            return;
        }
    }
    if (!QDir().rename(stagingDir, runtimeDir)) {
        if (QDir(backupDir).exists()) QDir().rename(backupDir, runtimeDir);
        emit finished(false, QStringLiteral("Failed to move staged runtime into %1").arg(runtimeDir));
        return;
    }

    // Ensure XDG directories, seed config, systemd user unit, and CLI wrappers
    emit progressChanged(95, QStringLiteral("Updating systemd --user unit & CLI wrappers..."));
    QDir().mkpath(m_cfg.effectiveModelsDir());
    QDir().mkpath(XdgPaths::basaltCacheDir());

    const QString cfgPath = m_cfg.effectiveBasaltConfigPath();
    if (m_ensureSeedConfig && !QFileInfo::exists(cfgPath)) {
        const HardwareInfo hw = HardwareInfo::detect();
        const bool hasMoe = BasaltPack::dirHasMoeModels(m_cfg.effectiveModelsDir());
        const BasaltConfig seed = BasaltConfig::makeSeedConfig(8080, hw, hasMoe);
        seed.save(cfgPath, nullptr, false);
        emit logLine(QStringLiteral("Created seed config at %1").arg(cfgPath));
    }

    QString unitErr;
    if (!SystemdUser::writeUnitFileAndReload(m_cfg, &unitErr)) {
        emit logLine(QStringLiteral("Warning: unit update: %1").arg(unitErr));
    }
    QString wrapErr;
    if (!SystemdUser::installCliWrappers(m_cfg, &wrapErr)) {
        emit logLine(QStringLiteral("Warning: CLI wrapper install: %1").arg(wrapErr));
    }

    if (wasActive && m_restartIfActive) {
        emit progressChanged(98, QStringLiteral("Restarting Basalt service..."));
        const auto sr = SystemdUser::start(unit);
        if (!sr.ok()) {
            emit finished(true, QStringLiteral("Basalt %1 installed, but service restart failed: %2")
                                    .arg(m_release.tag, sr.stdErr.trimmed()));
            return;
        }
    }

    emit progressChanged(100, QStringLiteral("Basalt %1 installed successfully.").arg(m_release.tag));
    emit finished(true, QStringLiteral("Basalt %1 installed into %2").arg(m_release.tag, runtimeDir));
}

} // namespace bm
