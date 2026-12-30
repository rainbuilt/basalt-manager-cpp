#include "core/BasaltConfig.h"

#include "core/HardwareInfo.h"
#include "core/XdgPaths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace bm {

QString BasaltConfig::stripJsonLineComments(const QString &raw) {
    QString out;
    out.reserve(raw.size());
    bool inStr = false;
    const qsizetype n = raw.size();
    for (qsizetype i = 0; i < n; ++i) {
        const QChar ch = raw[i];
        if (inStr) {
            out.append(ch);
            if (ch == QLatin1Char('\\') && i + 1 < n) {
                out.append(raw[++i]);
                continue;
            }
            if (ch == QLatin1Char('"')) {
                inStr = false;
            }
        } else {
            if (ch == QLatin1Char('"')) {
                inStr = true;
                out.append(ch);
            } else if (ch == QLatin1Char('/') && i + 1 < n && raw[i + 1] == QLatin1Char('/')) {
                while (i < n && raw[i] != QLatin1Char('\n')) {
                    ++i;
                }
                if (i < n) {
                    out.append(QLatin1Char('\n'));
                }
            } else {
                out.append(ch);
            }
        }
    }
    return out;
}

BasaltConfig BasaltConfig::load(const QString &filePath, QString *errorOut) {
    BasaltConfig cfg;
    cfg.server.insert(QStringLiteral("host"), QStringLiteral("127.0.0.1"));
    cfg.server.insert(QStringLiteral("port"), 8080);
    cfg.server.insert(QStringLiteral("lazy"), true);

    QFile f(filePath);
    if (!f.exists()) {
        return cfg;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = f.errorString();
        return cfg;
    }

    const QString cleaned = stripJsonLineComments(QString::fromUtf8(f.readAll()));
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(cleaned.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("JSON parse error at offset %1: %2").arg(err.offset).arg(err.errorString());
        }
        return cfg;
    }

    const QJsonObject root = doc.object();
    cfg.version = root.value(QStringLiteral("version")).toInt(2);
    if (root.value(QStringLiteral("server")).isObject()) {
        cfg.server = root.value(QStringLiteral("server")).toObject();
    }
    if (root.value(QStringLiteral("engine")).isObject()) {
        cfg.engine = root.value(QStringLiteral("engine")).toObject();
    }
    const QJsonArray arr = root.value(QStringLiteral("models")).toArray();
    cfg.models.clear();
    cfg.models.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        if (v.isObject()) {
            cfg.models.append(v.toObject());
        }
    }

    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        const QString &k = it.key();
        if (k != QStringLiteral("version") && k != QStringLiteral("server") &&
            k != QStringLiteral("engine") && k != QStringLiteral("models")) {
            cfg.extraTopLevel.insert(k, it.value());
        }
    }
    return cfg;
}

QString BasaltConfig::toJsonString() const {
    QJsonObject root = extraTopLevel;
    root.insert(QStringLiteral("version"), version);
    root.insert(QStringLiteral("server"), server);
    if (!engine.isEmpty()) {
        root.insert(QStringLiteral("engine"), engine);
    }
    QJsonArray arr;
    for (const QJsonObject &m : models) {
        arr.append(m);
    }
    root.insert(QStringLiteral("models"), arr);
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

bool BasaltConfig::save(const QString &filePath, QString *errorOut, bool createBackup) const {
    const QByteArray payload = toJsonString().toUtf8();

    // Avoid unnecessary disk write when unchanged
    QFile existing(filePath);
    if (existing.exists() && existing.open(QIODevice::ReadOnly)) {
        if (existing.readAll() == payload) {
            return true;
        }
        existing.close();
        if (createBackup) {
            const QString bak = filePath + QStringLiteral(".bak");
            QFile::remove(bak);
            QFile::copy(filePath, bak);
        }
    }

    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QSaveFile sf(filePath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    sf.write(payload);
    if (!sf.commit()) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    return true;
}

QString BasaltConfig::serverHost() const {
    const QString h = server.value(QStringLiteral("host")).toString().trimmed();
    return h.isEmpty() ? QStringLiteral("127.0.0.1") : h;
}

int BasaltConfig::serverPort() const {
    const int p = server.value(QStringLiteral("port")).toInt(8080);
    return (p > 0 && p <= 65535) ? p : 8080;
}

bool BasaltConfig::serverLazy() const {
    return server.value(QStringLiteral("lazy")).toBool(true);
}

QString BasaltConfig::apiKey() const {
    QString key = server.value(QStringLiteral("api-key")).toString().trimmed();
    if (key.isEmpty()) {
        const QString keyFile = server.value(QStringLiteral("api-key-file")).toString().trimmed();
        if (!keyFile.isEmpty()) {
            QFile f(XdgPaths::expandPath(keyFile));
            if (f.open(QIODevice::ReadOnly)) {
                key = QString::fromUtf8(f.readAll()).trimmed();
            }
        }
    }
    return key;
}

QString BasaltConfig::serverBaseUrl() const {
    QString host = serverHost();
    if (host == QStringLiteral("0.0.0.0") || host == QStringLiteral("::") || host.isEmpty()) {
        host = QStringLiteral("127.0.0.1");
    }
    return QStringLiteral("http://%1:%2").arg(host).arg(serverPort());
}

QString BasaltConfig::resolveModelPath(const QString &rawModelPath, const QString &configFilePath) const {
    const QString expanded = XdgPaths::expandPath(rawModelPath);
    if (expanded.isEmpty()) {
        return {};
    }
    if (QDir::isAbsolutePath(expanded)) {
        return QDir::cleanPath(expanded);
    }
    const QString baseDir = QFileInfo(configFilePath).absolutePath();
    return QDir::cleanPath(QDir(baseDir).absoluteFilePath(expanded));
}

int BasaltConfig::findModelIndexByAlias(const QString &alias) const {
    for (int i = 0; i < models.size(); ++i) {
        if (models[i].value(QStringLiteral("alias")).toString() == alias) {
            return i;
        }
    }
    return -1;
}

int BasaltConfig::findModelIndexByPath(const QString &modelPath, const QString &configFilePath) const {
    const QString target = QDir::cleanPath(XdgPaths::expandPath(modelPath));
    for (int i = 0; i < models.size(); ++i) {
        const QString mPath = resolveModelPath(models[i].value(QStringLiteral("model")).toString(), configFilePath);
        if (mPath == target) {
            return i;
        }
    }
    return -1;
}

QStringList BasaltConfig::aliases() const {
    QStringList out;
    out.reserve(models.size());
    for (const QJsonObject &m : models) {
        const QString a = m.value(QStringLiteral("alias")).toString().trimmed();
        if (!a.isEmpty()) {
            out.append(a);
        } else {
            out.append(QFileInfo(m.value(QStringLiteral("model")).toString()).completeBaseName());
        }
    }
    return out;
}

QString BasaltConfig::suggestUniqueAlias(const QString &modelFilePath) const {
    QString stem = QFileInfo(modelFilePath).fileName();
    if (stem.endsWith(QStringLiteral(".basalt"), Qt::CaseInsensitive)) {
        stem.chop(7);
    }
    // Strip part suffix (-01) and common quant suffixes for readable alias
    static const QRegularExpression partRe(QStringLiteral("-\\d{2}$"));
    stem.remove(partRe);
    QString base = stem.toLower();
    base.replace(QLatin1Char('_'), QLatin1Char('-'));
    static const QRegularExpression badChars(QStringLiteral("[^a-z0-9.-]+"));
    base.replace(badChars, QStringLiteral("-"));
    base = base.trimmed();
    while (base.startsWith(QLatin1Char('-'))) base.remove(0, 1);
    while (base.endsWith(QLatin1Char('-'))) base.chop(1);
    if (base.isEmpty()) {
        base = QStringLiteral("model");
    }

    const QStringList existing = aliases();
    if (!existing.contains(base)) {
        return base;
    }
    for (int i = 2; i < 1000; ++i) {
        const QString cand = QStringLiteral("%1-%2").arg(base).arg(i);
        if (!existing.contains(cand)) {
            return cand;
        }
    }
    return base;
}

void BasaltConfig::upsertModel(const QJsonObject &entry, const QString &configFilePath) {
    const QString path = entry.value(QStringLiteral("model")).toString();
    int idx = findModelIndexByPath(path, configFilePath);
    if (idx < 0) {
        const QString alias = entry.value(QStringLiteral("alias")).toString();
        if (!alias.isEmpty()) {
            idx = findModelIndexByAlias(alias);
        }
    }
    if (idx >= 0) {
        models[idx] = entry;
    } else {
        models.append(entry);
    }
}

bool BasaltConfig::removeModelByPath(const QString &modelPath, const QString &configFilePath) {
    const int idx = findModelIndexByPath(modelPath, configFilePath);
    if (idx < 0) return false;
    models.removeAt(idx);
    return true;
}

bool BasaltConfig::removeModelByAlias(const QString &alias) {
    const int idx = findModelIndexByAlias(alias);
    if (idx < 0) return false;
    models.removeAt(idx);
    return true;
}

BasaltConfig BasaltConfig::makeSeedConfig(int port, const HardwareInfo &hw, bool hasMoe) {
    BasaltConfig cfg;
    cfg.version = 2;
    cfg.server = QJsonObject{
        {QStringLiteral("host"), QStringLiteral("127.0.0.1")},
        {QStringLiteral("port"), port > 0 ? port : 8080},
        {QStringLiteral("lazy"), true},
    };
    const auto tuning = hw.suggestEngineTuning(hasMoe);
    if (!tuning.isEmpty()) {
        cfg.engine = tuning;
    }
    return cfg;
}

} // namespace bm
