#include "core/BasaltPack.h"

#include "core/HardwareInfo.h"
#include "core/I18n.h"
#include "core/XdgPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QtEndian>

namespace bm {

namespace {

constexpr qint64 kHeaderSize = 65536;
constexpr qint64 kFirstEntry = 64;
constexpr qint64 kEntrySize = 128;
constexpr qint64 kMetaMaxBytes = 24LL * 1024 * 1024;

const QMap<QString, ArchKvSpec> &archTable() {
    static const QMap<QString, ArchKvSpec> table = {
        {QStringLiteral("qwen4exp"),   {{QStringLiteral("fp16"), QStringLiteral("int8"), QStringLiteral("nvfp4"), QStringLiteral("q4_0"), QStringLiteral("k8v4"), QStringLiteral("k8v5")}, QStringLiteral("int8"), QStringLiteral("q4_0"), true, true, true}},
        {QStringLiteral("qwen35"),     {{QStringLiteral("fp16"), QStringLiteral("int8"), QStringLiteral("nvfp4"), QStringLiteral("k8v5")}, QStringLiteral("int8"), QStringLiteral("k8v5"), true, true, false}},
        {QStringLiteral("qwen35moe"),  {{QStringLiteral("fp16"), QStringLiteral("int8"), QStringLiteral("nvfp4"), QStringLiteral("k8v5")}, QStringLiteral("int8"), QStringLiteral("k8v5"), true, true, false}},
        {QStringLiteral("deepseek41"), {{QStringLiteral("fp8"), QStringLiteral("fp16")}, QStringLiteral("fp8"), QStringLiteral("fp8"), true, true, true}},
        {QStringLiteral("hy4flash"),   {{QStringLiteral("fp16"), QStringLiteral("fp8")}, QStringLiteral("fp8"), QStringLiteral("fp8"), true, true, true}},
        {QStringLiteral("inkling2"),   {{QStringLiteral("fp16"), QStringLiteral("fp8"), QStringLiteral("int8"), QStringLiteral("nvfp4")}, QStringLiteral("int8"), QStringLiteral("int8"), true, true, false}},
        {QStringLiteral("ernie55"),    {{QStringLiteral("fp8"), QStringLiteral("fp16")}, QStringLiteral("fp8"), QStringLiteral("fp8"), false, true, true}},
        {QStringLiteral("gemma4"),     {{QStringLiteral("fp16"), QStringLiteral("fp8")}, QStringLiteral("fp8"), QStringLiteral("fp8"), true, false, false}},
        {QStringLiteral("glm5next"),   {{QStringLiteral("fp16")}, QStringLiteral("fp16"), QStringLiteral("fp16"), false, true, false}},
        {QStringLiteral("mistral5"),   {{QStringLiteral("fp16"), QStringLiteral("fp8"), QStringLiteral("int8")}, QStringLiteral("fp8"), QStringLiteral("int8"), true, true, false}},
        {QStringLiteral("museglimmer"),{{QStringLiteral("fp16"), QStringLiteral("fp8"), QStringLiteral("int8")}, QStringLiteral("fp8"), QStringLiteral("int8"), true, true, false}},
    };
    return table;
}

int ggufInt(const QJsonObject &kv, const QString &arch, const QStringList &keys) {
    for (const QString &k : keys) {
        for (const QString &prefix : {arch + QLatin1Char('.'), QStringLiteral("general.")}) {
            const QJsonValue v = kv.value(prefix + k);
            if (v.isDouble()) {
                return static_cast<int>(v.toDouble());
            }
        }
    }
    return 0;
}

// Fast brace-balanced extraction of a JSON object or string value for a given key inside large meta JSON
QByteArray extractJsonValueSlice(const QByteArray &blob, const QByteArray &keyName) {
    const QByteArray marker = "\"" + keyName + "\":";
    qsizetype pos = blob.indexOf(marker);
    if (pos < 0) return {};
    pos += marker.size();
    const qsizetype n = blob.size();
    while (pos < n && (blob[pos] == ' ' || blob[pos] == '\t' || blob[pos] == '\r' || blob[pos] == '\n')) {
        ++pos;
    }
    if (pos >= n) return {};

    if (blob[pos] == '"') {
        qsizetype end = pos + 1;
        while (end < n) {
            if (blob[end] == '\\') {
                end += 2;
                continue;
            }
            if (blob[end] == '"') {
                return blob.mid(pos, end - pos + 1);
            }
            ++end;
        }
        return {};
    }

    if (blob[pos] == '{' || blob[pos] == '[') {
        const char openCh = blob[pos];
        const char closeCh = (openCh == '{') ? '}' : ']';
        int depth = 0;
        bool inStr = false;
        for (qsizetype i = pos; i < n; ++i) {
            const char c = blob[i];
            if (inStr) {
                if (c == '\\') {
                    ++i;
                    continue;
                }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == openCh) ++depth;
                else if (c == closeCh) {
                    --depth;
                    if (depth == 0) {
                        return blob.mid(pos, i - pos + 1);
                    }
                }
            }
        }
    }
    return {};
}

} // namespace

BasaltHeader BasaltPack::inspectHeader(const QString &filePath) {
    BasaltHeader h;
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        return h;
    }
    const QByteArray raw = f.read(kHeaderSize);
    if (raw.size() < kFirstEntry || raw.left(8) != QByteArrayLiteral("BASALTMF")) {
        return h;
    }

    const auto *data = reinterpret_cast<const uchar *>(raw.constData());
    h.version = qFromLittleEndian<quint32>(data + 8);
    const quint32 nSections = qFromLittleEndian<quint32>(data + 12);
    h.totalSize = qFromLittleEndian<quint64>(data + 16);
    if (h.version >= 3) {
        h.part = data[24];
        h.extraParts = data[25];
        h.packId = QString::fromLatin1(raw.mid(32, 32).toHex());
    }

    const quint32 maxSec = qMin<quint32>(nSections, 511);
    h.sections.reserve(static_cast<int>(maxSec));
    for (quint32 i = 0; i < maxSec; ++i) {
        const qint64 base = kFirstEntry + static_cast<qint64>(i) * kEntrySize;
        if (base + kEntrySize > raw.size()) break;
        const QByteArray nameRaw = raw.mid(base, 64);
        const qsizetype nul = nameRaw.indexOf('\0');
        const QString name = QString::fromUtf8(nul >= 0 ? nameRaw.left(nul) : nameRaw);
        if (name.isEmpty()) continue;

        BasaltSection sec;
        sec.name = name;
        sec.offset = qFromLittleEndian<quint64>(data + base + 64);
        sec.size = qFromLittleEndian<quint64>(data + base + 72);
        sec.sha256 = QString::fromLatin1(raw.mid(base + 80, 32).toHex());
        sec.part = (h.version >= 3) ? data[base + 112] : 0;
        h.sections.append(sec);
    }

    h.valid = true;
    return h;
}

bool BasaltPack::isMultiPartName(const QString &fileName) {
    return packPartNumber(fileName) > 0;
}

QString BasaltPack::packBaseName(const QString &fileName) {
    static const QRegularExpression re(QStringLiteral("^(.+)-(\\d{2})\\.basalt$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(fileName);
    if (m.hasMatch()) {
        return m.captured(1);
    }
    return fileName;
}

int BasaltPack::packPartNumber(const QString &fileName) {
    static const QRegularExpression re(QStringLiteral("^(.+)-(\\d{2})\\.basalt$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(fileName);
    if (m.hasMatch()) {
        return m.captured(2).toInt();
    }
    return 0;
}

QString BasaltPack::part1Path(const QString &filePath) {
    QFileInfo fi(filePath);
    if (!isMultiPartName(fi.fileName())) {
        return filePath;
    }
    return fi.dir().filePath(packBaseName(fi.fileName()) + QStringLiteral("-01.basalt"));
}

QString BasaltPack::siblingPartPath(const QString &filePath, int zeroBasedPartIndex) {
    if (zeroBasedPartIndex <= 0) {
        return filePath;
    }
    QFileInfo fi(filePath);
    if (!isMultiPartName(fi.fileName())) {
        return {};
    }
    const QString partName = QStringLiteral("%1-%2.basalt")
                                 .arg(packBaseName(fi.fileName()))
                                 .arg(zeroBasedPartIndex + 1, 2, 10, QLatin1Char('0'));
    return fi.dir().filePath(partName);
}

bool BasaltPack::isPackCompleteOnDisk(const QString &filePath) {
    const QString p1 = part1Path(filePath);
    if (!QFileInfo::exists(p1)) return false;
    const BasaltHeader h = inspectHeader(p1);
    if (!h.valid) return QFileInfo::exists(filePath);
    if (h.version < 3 || h.extraParts == 0) return true;
    for (int i = 1; i <= h.extraParts; ++i) {
        const QString sib = siblingPartPath(p1, i);
        if (sib.isEmpty() || !QFileInfo::exists(sib)) {
            return false;
        }
    }
    return true;
}

qint64 BasaltPack::packTotalSizeOnDisk(const QString &filePath) {
    const QString p1 = part1Path(filePath);
    QFileInfo fi1(p1);
    if (!fi1.exists()) return QFileInfo(filePath).size();
    const BasaltHeader h = inspectHeader(p1);
    if (!h.valid || h.version < 3 || h.extraParts == 0) {
        return fi1.size();
    }
    qint64 total = fi1.size();
    for (int i = 1; i <= h.extraParts; ++i) {
        const QString sib = siblingPartPath(p1, i);
        if (!sib.isEmpty()) {
            QFileInfo sfi(sib);
            if (sfi.exists()) total += sfi.size();
        }
    }
    return total;
}

BasaltPackMeta BasaltPack::readPackMeta(const QString &filePath) {
    BasaltPackMeta meta;
    const BasaltHeader h = inspectHeader(filePath);
    if (!h.valid || h.sections.isEmpty()) {
        return meta;
    }

    const BasaltSection *metaSec = nullptr;
    for (const BasaltSection &s : h.sections) {
        if (s.name == QStringLiteral("meta")) {
            metaSec = &s;
        }
        if (s.name.startsWith(QStringLiteral("vision/"))) {
            meta.hasVision = true;
        }
        if (s.name.startsWith(QStringLiteral("mtp/"))) {
            meta.hasMtp = true;
        }
    }
    if (!metaSec) {
        return meta;
    }

    const QString sourcePath = siblingPartPath(filePath, static_cast<int>(metaSec->part));
    if (sourcePath.isEmpty()) return meta;

    QFile f(sourcePath);
    if (!f.open(QIODevice::ReadOnly)) return meta;
    if (!f.seek(static_cast<qint64>(metaSec->offset))) return meta;
    const qint64 toRead = qMin<qint64>(static_cast<qint64>(metaSec->size), kMetaMaxBytes);
    const QByteArray blob = f.read(toRead);

    QJsonObject ggufKv;
    const QByteArray kvSlice = extractJsonValueSlice(blob, QByteArrayLiteral("gguf_kv"));
    if (!kvSlice.isEmpty()) {
        const QJsonDocument kvDoc = QJsonDocument::fromJson(kvSlice);
        if (kvDoc.isObject()) {
            ggufKv = kvDoc.object();
        }
        const QByteArray nameSlice = extractJsonValueSlice(blob, QByteArrayLiteral("name"));
        if (!nameSlice.isEmpty()) {
            const QJsonDocument nd = QJsonDocument::fromJson(QByteArrayLiteral("{\"v\":") + nameSlice + '}');
            meta.packName = nd.object().value(QStringLiteral("v")).toString();
        }
        const QByteArray licSlice = extractJsonValueSlice(blob, QByteArrayLiteral("license"));
        if (!licSlice.isEmpty()) {
            const QJsonDocument ld = QJsonDocument::fromJson(licSlice);
            meta.license = ld.object().value(QStringLiteral("name")).toString();
        }
    } else {
        const QJsonDocument full = QJsonDocument::fromJson(blob);
        if (full.isObject()) {
            const QJsonObject root = full.object();
            ggufKv = root.value(QStringLiteral("gguf_kv")).toObject();
            meta.packName = root.value(QStringLiteral("name")).toString();
            meta.license = root.value(QStringLiteral("license")).toObject().value(QStringLiteral("name")).toString();
        }
    }

    if (ggufKv.isEmpty()) {
        return meta;
    }

    GgufSummary &s = meta.summary;
    s.arch = ggufKv.value(QStringLiteral("general.architecture")).toString();
    s.blockCount = ggufInt(ggufKv, s.arch, {QStringLiteral("block_count")});
    s.contextLength = ggufInt(ggufKv, s.arch, {QStringLiteral("context_length")});
    s.headCount = ggufInt(ggufKv, s.arch, {QStringLiteral("attention.head_count"), QStringLiteral("head_count")});
    s.kvHeadCount = ggufInt(ggufKv, s.arch, {QStringLiteral("attention.head_count_kv"), QStringLiteral("head_count_kv"), QStringLiteral("attention.head_count")});
    if (s.kvHeadCount <= 0) s.kvHeadCount = s.headCount;
    s.embeddingLength = ggufInt(ggufKv, s.arch, {QStringLiteral("embedding_length")});
    s.headDim = ggufInt(ggufKv, s.arch, {QStringLiteral("attention.key_length"), QStringLiteral("attention.value_length"), QStringLiteral("head_dim")});
    if (s.headDim <= 0 && s.headCount > 0 && s.embeddingLength > 0) {
        s.headDim = s.embeddingLength / s.headCount;
    }
    const int interval = qMax(1, ggufInt(ggufKv, s.arch, {QStringLiteral("full_attention_interval")}));
    s.kvLayers = (s.blockCount > 0 && interval > 1) ? (s.blockCount / interval) : s.blockCount;
    s.experts = ggufInt(ggufKv, s.arch, {QStringLiteral("expert_count")});
    s.expertUsed = ggufInt(ggufKv, s.arch, {QStringLiteral("expert_used_count")});

    meta.valid = true;
    return meta;
}

bool BasaltPack::hasArchSpec(const QString &arch) {
    return archTable().contains(arch);
}

ArchKvSpec BasaltPack::archSpec(const QString &arch) {
    return archTable().value(arch);
}

QStringList BasaltPack::allKnownKvOptions(const QString &arch) {
    if (hasArchSpec(arch)) {
        return archSpec(arch).allowed;
    }
    return {QStringLiteral("fp16"), QStringLiteral("fp8"), QStringLiteral("int8"),
            QStringLiteral("nvfp4"), QStringLiteral("q4_0"), QStringLiteral("k8v5"), QStringLiteral("k8v4")};
}

qint64 BasaltPack::estimateKvPerToken(const GgufSummary &s) {
    const int layers = s.kvLayers > 0 ? s.kvLayers : s.blockCount;
    if (layers <= 0 || s.kvHeadCount <= 0 || s.headDim <= 0) return 0;
    return 2LL * layers * s.kvHeadCount * s.headDim;
}

QJsonObject BasaltPack::suggestModelEntry(const QString &arch, const GgufSummary &s,
                                          const HardwareInfo &hw, qint64 packSizeBytes) {
    QJsonObject entry;
    const HardwareProfile prof = hw.profile();
    const bool known = hasArchSpec(arch);
    const ArchKvSpec spec = archSpec(arch);

    if (known) {
        const QString kv = prof.lowVram ? spec.small : spec.recommended;
        entry.insert(QStringLiteral("kv"), spec.allowed.contains(kv) ? kv : spec.allowed.first());
        entry.insert(QStringLiteral("max-context"), prof.lowVram ? 65536 : qMin(s.contextLength > 0 ? s.contextLength : 262144, 262144));
        if (spec.supportsVision) {
            entry.insert(QStringLiteral("vision"), QStringLiteral("dynamic"));
        }
    } else {
        entry.insert(QStringLiteral("max-context"), s.contextLength > 0 ? qMin(s.contextLength, 131072) : 8192);
    }

    if (prof.lowVram) {
        entry.insert(QStringLiteral("vram-reserve-mib"), 1024);
    }

    if (prof.hasBlackwell) {
        if (prof.blackwellCount >= 2 && known && spec.supportsPeer) {
            entry.insert(QStringLiteral("gpu"), QStringLiteral("0,1"));
            entry.insert(QStringLiteral("gpu-mode"), QStringLiteral("peer"));
        } else {
            entry.insert(QStringLiteral("gpu"), QStringLiteral("0"));
        }
    }

    const qint64 memTotal = prof.ramTotalBytes + prof.mainVramBytes;
    const bool heavyMoe = known && s.experts > 0 && memTotal > 0 && packSizeBytes > 2 * memTotal;
    if (heavyMoe) {
        entry.insert(QStringLiteral("max-context"), 65536);
        entry.insert(QStringLiteral("vram-reserve-mib"), 100);
        entry.insert(QStringLiteral("spec"), 0);
        if (spec.supportsRouteFlags) {
            entry.insert(QStringLiteral("route-prior"), true);
            entry.insert(QStringLiteral("route-tail-skip"), true);
        }
    }

    return entry;
}

QStringList BasaltPack::buildModelAdvice(qint64 packSizeBytes, const GgufSummary &s,
                                         const HardwareInfo &hw) {
    QStringList advice;
    if (hw.gpus.isEmpty()) {
        advice.append(T("GPU inference needs an NVIDIA Blackwell (sm_120) card; no GPU was detected, so this model will not run here."));
        return advice;
    }
    const HardwareProfile prof = hw.profile();
    if (!prof.hasBlackwell) {
        const auto &g = hw.gpus.first();
        advice.append(TF("{gpu} (sm {cc}) is not Blackwell: the engine runs GPU inference on Blackwell only (older cards serve as a second peer card for some models).", {
            {QStringLiteral("gpu"), g.name},
            {QStringLiteral("cc"), g.computeCap.isEmpty() ? QStringLiteral("?") : g.computeCap},
        }));
        return advice;
    }
    if (s.experts > 0) {
        advice.append(TF("MoE: {experts} experts, {active} active. The whole pack is {size} — that is the point of MoE: part of the weights stays in memory, the rest streams from disk, so speed depends on the disk.", {
            {QStringLiteral("experts"), QString::number(s.experts)},
            {QStringLiteral("active"), QString::number(s.expertUsed)},
            {QStringLiteral("size"), XdgPaths::formatBytes(packSizeBytes)},
        }));
    } else if (packSizeBytes > 0) {
        advice.append(TF("Dense model: all {size} of weights must stay in memory.", {
            {QStringLiteral("size"), XdgPaths::formatBytes(packSizeBytes)},
        }));
    }

    const qint64 kvRate = estimateKvPerToken(s);
    if (kvRate > 0) {
        advice.append(TF("KV cache estimate (--kv int8): up to {kv} per 1024 tokens.", {
            {QStringLiteral("kv"), XdgPaths::formatBytes(kvRate * 1024)},
        }));
    }
    return advice;
}

bool BasaltPack::dirHasMoeModels(const QString &modelsDir) {
    QDir d(modelsDir);
    if (!d.exists()) return false;
    const QStringList files = d.entryList({QStringLiteral("*.basalt")}, QDir::Files);
    for (const QString &f : files) {
        if (isMultiPartName(f) && packPartNumber(f) != 1) continue;
        const auto meta = readPackMeta(d.filePath(f));
        if (meta.valid && meta.summary.experts > 0) {
            return true;
        }
    }
    return false;
}

} // namespace bm
