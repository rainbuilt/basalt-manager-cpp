#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace bm {

struct HardwareInfo;

struct BasaltConfig {
    int version = 2;
    QJsonObject server;
    QJsonObject engine;
    QVector<QJsonObject> models;
    QJsonObject extraTopLevel; // preserves any unknown top-level keys

    static QString stripJsonLineComments(const QString &raw);
    static BasaltConfig load(const QString &filePath, QString *errorOut = nullptr);
    bool save(const QString &filePath, QString *errorOut = nullptr, bool createBackup = true) const;

    QString toJsonString() const;
    QString serverHost() const;
    int serverPort() const;
    bool serverLazy() const;
    QString apiKey() const;
    QString serverBaseUrl() const;

    QString resolveModelPath(const QString &rawModelPath, const QString &configFilePath) const;
    int findModelIndexByAlias(const QString &alias) const;
    int findModelIndexByPath(const QString &modelPath, const QString &configFilePath) const;
    QStringList aliases() const;

    QString suggestUniqueAlias(const QString &modelFilePath) const;
    void upsertModel(const QJsonObject &entry, const QString &configFilePath);
    bool removeModelByPath(const QString &modelPath, const QString &configFilePath);
    bool removeModelByAlias(const QString &alias);

    static BasaltConfig makeSeedConfig(int port, const HardwareInfo &hw, bool hasMoe);
};

} // namespace bm
