#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace bm {

struct HardwareInfo;

struct BasaltSection {
    QString name;
    quint64 offset = 0;
    quint64 size = 0;
    QString sha256;
    quint8 part = 0;
};

struct BasaltHeader {
    bool valid = false;
    quint32 version = 0;
    quint64 totalSize = 0;
    quint8 part = 0;
    quint8 extraParts = 0;
    QString packId;
    QVector<BasaltSection> sections;
};

struct GgufSummary {
    QString arch;
    int blockCount = 0;
    int kvLayers = 0;
    int contextLength = 0;
    int headCount = 0;
    int kvHeadCount = 0;
    int headDim = 0;
    int embeddingLength = 0;
    int experts = 0;
    int expertUsed = 0;
};

struct BasaltPackMeta {
    bool valid = false;
    QString packName;
    QString license;
    bool hasVision = false;
    bool hasMtp = false;
    GgufSummary summary;
};

struct ArchKvSpec {
    QStringList allowed;
    QString recommended;
    QString small;
    bool supportsVision = false;
    bool supportsPeer = false;
    bool supportsRouteFlags = false;
};

class BasaltPack {
public:
    static BasaltHeader inspectHeader(const QString &filePath);
    static BasaltPackMeta readPackMeta(const QString &filePath);

    // Multi-part pack helpers (NAME-01.basalt, NAME-02.basalt, ...)
    static bool isMultiPartName(const QString &fileName);
    static QString packBaseName(const QString &fileName);
    static int packPartNumber(const QString &fileName); // 1-based, 0 if single-file
    static QString part1Path(const QString &filePath);
    static QString siblingPartPath(const QString &filePath, int zeroBasedPartIndex);
    static bool isPackCompleteOnDisk(const QString &filePath);
    static qint64 packTotalSizeOnDisk(const QString &filePath);

    // Architecture & hardware recommendation
    static bool hasArchSpec(const QString &arch);
    static ArchKvSpec archSpec(const QString &arch);
    static QStringList allKnownKvOptions(const QString &arch);
    static qint64 estimateKvPerToken(const GgufSummary &s);
    static QJsonObject suggestModelEntry(const QString &arch, const GgufSummary &s,
                                         const HardwareInfo &hw, qint64 packSizeBytes = 0);
    static QStringList buildModelAdvice(qint64 packSizeBytes, const GgufSummary &s,
                                        const HardwareInfo &hw);
    static bool dirHasMoeModels(const QString &modelsDir);
};

} // namespace bm
