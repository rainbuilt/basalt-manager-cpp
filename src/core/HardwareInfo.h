#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace bm {

struct GpuInfo {
    int index = 0;
    QString name;
    qint64 vramUsedBytes = 0;
    qint64 vramTotalBytes = 0;
    QString computeCap;
    int tempC = 0;
    int utilPct = 0;
    double powerW = 0.0;
    double powerCapW = 0.0;

    bool isBlackwell() const { return computeCap.startsWith(QStringLiteral("12.")); }
};

struct HardwareProfile {
    bool hasBlackwell = false;
    int blackwellCount = 0;
    qint64 mainVramBytes = 0;
    bool lowVram = false;
    qint64 ramTotalBytes = 0;
    qint64 ramAvailBytes = 0;
    bool gpuKnown = false;
};

struct HardwareInfo {
    QVector<GpuInfo> gpus;
    qint64 ramTotalBytes = 0;
    qint64 ramAvailBytes = 0;
    int cpuCores = 0;
    QString driverVersion;

    static HardwareInfo detect();
    static void queryRamOnly(qint64 &usedBytes, qint64 &totalBytes, qint64 &availBytes);

    HardwareProfile profile() const;
    QJsonObject suggestEngineTuning(bool hasMoe) const;
    QStringList formattedSummary() const;
};

} // namespace bm
