#include "core/BasaltApiClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>

namespace bm {

namespace {

QString normalizeState(const QString &v) {
    return v.trimmed().toLower();
}

bool isLoadedState(const QString &s) {
    const QString n = normalizeState(s);
    return n == QStringLiteral("loaded") || n == QStringLiteral("ready") ||
           n == QStringLiteral("active") || n == QStringLiteral("running");
}

} // namespace

BasaltApiClient::BasaltApiClient(QObject *parent) : QObject(parent) {}

void BasaltApiClient::setEndpoint(const QString &baseUrl, const QString &apiKey) {
    m_baseUrl = baseUrl.trimmed();
    while (m_baseUrl.endsWith(QLatin1Char('/'))) {
        m_baseUrl.chop(1);
    }
    if (m_baseUrl.isEmpty()) {
        m_baseUrl = QStringLiteral("http://127.0.0.1:8080");
    }
    m_apiKey = apiKey.trimmed();
}

QNetworkRequest BasaltApiClient::makeRequest(const QString &path, int timeoutMs) const {
    QUrl url(m_baseUrl + path);
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("User-Agent", "basalt-manager-cpp");
    if (!m_apiKey.isEmpty()) {
        req.setRawHeader("Authorization", ("Bearer " + m_apiKey).toUtf8());
    }
    return req;
}

void BasaltApiClient::pollStatus() {
    if (m_pollInFlight) {
        return;
    }
    m_pollInFlight = true;
    m_pollPending = 3;
    m_pollAccum = LiveServerStatus{};

    // 1. /health
    auto *rHealth = m_nam.get(makeRequest(QStringLiteral("/health"), 2500));
    connect(rHealth, &QNetworkReply::finished, this, [this, rHealth]() {
        const int code = rHealth->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = rHealth->readAll();
        rHealth->deleteLater();
        if (code > 0) {
            m_pollAccum.reachable = true;
            const auto doc = QJsonDocument::fromJson(body);
            if (doc.isObject()) {
                m_pollAccum.health = doc.object();
            }
        }
        maybeFinishPoll();
    });

    // 2. /v1/models
    auto *rModels = m_nam.get(makeRequest(QStringLiteral("/v1/models"), 2500));
    connect(rModels, &QNetworkReply::finished, this, [this, rModels]() {
        const int code = rModels->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = rModels->readAll();
        rModels->deleteLater();
        if (code == 200) {
            m_pollAccum.reachable = true;
            const auto doc = QJsonDocument::fromJson(body);
            if (doc.isObject()) {
                const QJsonObject root = doc.object();
                QJsonArray rows = root.value(QStringLiteral("data")).toArray();
                if (rows.isEmpty()) {
                    rows = root.value(QStringLiteral("models")).toArray();
                }
                for (const QJsonValue &val : rows) {
                    if (!val.isObject()) continue;
                    const QJsonObject o = val.toObject();
                    const QString id = o.value(QStringLiteral("id")).toString();
                    if (id.isEmpty()) continue;
                    QString st;
                    const QJsonValue sv = o.value(QStringLiteral("status"));
                    if (sv.isObject()) {
                        st = sv.toObject().value(QStringLiteral("value")).toString();
                    } else {
                        st = sv.toString();
                    }
                    m_pollAccum.models.append({id, st});
                    const QString norm = normalizeState(st);
                    if (isLoadedState(norm)) {
                        m_pollAccum.loadedModels.append(id);
                    } else if (norm == QStringLiteral("loading") || norm == QStringLiteral("unloading")) {
                        m_pollAccum.busyModels.append({id, norm});
                    }
                }
            }
        }
        maybeFinishPoll();
    });

    // 3. /metrics
    auto *rMetrics = m_nam.get(makeRequest(QStringLiteral("/metrics"), 2500));
    connect(rMetrics, &QNetworkReply::finished, this, [this, rMetrics]() {
        const int code = rMetrics->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = rMetrics->readAll();
        rMetrics->deleteLater();
        if (code == 200) {
            m_pollAccum.reachable = true;
            const auto doc = QJsonDocument::fromJson(body);
            if (doc.isObject()) {
                m_pollAccum.metrics = doc.object();
            }
        }
        maybeFinishPoll();
    });
}

void BasaltApiClient::maybeFinishPoll() {
    --m_pollPending;
    if (m_pollPending <= 0) {
        m_pollInFlight = false;
        emit statusUpdated(m_pollAccum);
    }
}

void BasaltApiClient::loadModel(const QString &modelId) {
    QNetworkRequest req = makeRequest(QStringLiteral("/v1/load"), 60000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray payload = QJsonDocument(QJsonObject{{QStringLiteral("model"), modelId}}).toJson(QJsonDocument::Compact);
    auto *reply = m_nam.post(req, payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply, modelId]() {
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString body = QString::fromUtf8(reply->readAll()).trimmed();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        const bool ok = (code >= 200 && code < 300);
        emit modelActionFinished(QStringLiteral("load"), modelId, ok,
                                 ok ? body.left(200) : (code > 0 ? QStringLiteral("HTTP %1: %2").arg(code).arg(body.left(200)) : errStr));
    });
}

void BasaltApiClient::unloadModel(const QString &modelId) {
    QNetworkRequest req = makeRequest(QStringLiteral("/v1/unload"), 30000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray payload = QJsonDocument(QJsonObject{{QStringLiteral("model"), modelId}}).toJson(QJsonDocument::Compact);
    auto *reply = m_nam.post(req, payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply, modelId]() {
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString body = QString::fromUtf8(reply->readAll()).trimmed();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        const bool ok = (code >= 200 && code < 300);
        emit modelActionFinished(QStringLiteral("unload"), modelId, ok,
                                 ok ? body.left(200) : (code > 0 ? QStringLiteral("HTTP %1: %2").arg(code).arg(body.left(200)) : errStr));
    });
}

void BasaltApiClient::fetchLogs(qint64 afterId, int limit) {
    if (m_logsInFlight) {
        return;
    }
    m_logsInFlight = true;
    QUrl url(m_baseUrl + QStringLiteral("/api/logs"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("limit"), QString::number(qBound(10, limit, 500)));
    if (afterId > 0) {
        q.addQueryItem(QStringLiteral("after"), QString::number(afterId));
    }
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(3000);
    req.setRawHeader("User-Agent", "basalt-manager-cpp");
    if (!m_apiKey.isEmpty()) {
        req.setRawHeader("Authorization", ("Bearer " + m_apiKey).toUtf8());
    }
    auto *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        m_logsInFlight = false;
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        const QString errStr = reply->errorString();
        const auto netErr = reply->error();
        reply->deleteLater();

        if (code != 200 || netErr != QNetworkReply::NoError) {
            emit logsFetched(false, code, 0, {}, code > 0 ? QStringLiteral("HTTP %1").arg(code) : errStr);
            return;
        }
        const auto doc = QJsonDocument::fromJson(raw);
        if (!doc.isObject()) {
            emit logsFetched(false, code, 0, {}, QStringLiteral("Invalid JSON payload"));
            return;
        }
        const QJsonObject obj = doc.object();
        const qint64 last = static_cast<qint64>(obj.value(QStringLiteral("last")).toDouble(0));
        QStringList lines;
        const QJsonArray arr = obj.value(QStringLiteral("lines")).toArray();
        lines.reserve(arr.size());
        for (const QJsonValue &v : arr) {
            if (v.isString()) {
                lines.append(v.toString());
            } else if (v.isObject()) {
                const auto lo = v.toObject();
                const QString ts = lo.value(QStringLiteral("ts")).toString();
                const QString lvl = lo.value(QStringLiteral("level")).toString();
                const QString msg = lo.value(QStringLiteral("msg")).toString();
                if (!msg.isEmpty()) {
                    lines.append(QStringLiteral("[%1] %2 %3").arg(ts, lvl, msg).trimmed());
                } else {
                    lines.append(QString::fromUtf8(QJsonDocument(lo).toJson(QJsonDocument::Compact)));
                }
            }
        }
        emit logsFetched(true, code, last, lines, {});
    });
}

} // namespace bm
