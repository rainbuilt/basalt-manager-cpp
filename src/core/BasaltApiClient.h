#pragma once

#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace bm {

struct ServerModelStatus {
    QString id;
    QString state; // loaded, loading, unloading, unloaded, etc.
};

struct LiveServerStatus {
    bool reachable = false;
    QJsonObject health;
    QJsonObject metrics;
    QVector<ServerModelStatus> models;
    QStringList loadedModels;
    QVector<QPair<QString, QString>> busyModels; // (id, loading/unloading)
};

class BasaltApiClient : public QObject {
    Q_OBJECT
public:
    explicit BasaltApiClient(QObject *parent = nullptr);

    void setEndpoint(const QString &baseUrl, const QString &apiKey = QString());
    QString baseUrl() const { return m_baseUrl; }

    void pollStatus();
    void loadModel(const QString &modelId);
    void unloadModel(const QString &modelId);
    void fetchLogs(qint64 afterId = 0, int limit = 300);

signals:
    void statusUpdated(const bm::LiveServerStatus &status);
    void modelActionFinished(const QString &action, const QString &modelId, bool ok, const QString &message);
    void logsFetched(bool ok, int httpStatus, qint64 lastId, const QStringList &lines, const QString &error);

private:
    QNetworkRequest makeRequest(const QString &path, int timeoutMs = 3000) const;
    void maybeFinishPoll();

    QNetworkAccessManager m_nam;
    QString m_baseUrl = QStringLiteral("http://127.0.0.1:8080");
    QString m_apiKey;

    bool m_pollInFlight = false;
    int m_pollPending = 0;
    LiveServerStatus m_pollAccum;
    bool m_logsInFlight = false;
};

} // namespace bm
