#include "core/BenchRunner.h"

#include "core/I18n.h"
#include "core/SystemdUser.h"
#include "core/XdgPaths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace bm {

namespace {

void walkMetricsJson(const QJsonValue &val, QVector<QPair<QString, QString>> &out) {
    if (out.size() >= 8) return;
    if (val.isObject()) {
        const QJsonObject obj = val.toObject();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (out.size() >= 8) return;
            const QString k = it.key();
            const QString kl = k.toLower();
            if (it.value().isDouble() &&
                (kl.contains(QStringLiteral("tps")) || kl.contains(QStringLiteral("tokens_per")) ||
                 kl.contains(QStringLiteral("accept")) || kl.contains(QStringLiteral("draft")))) {
                out.append({k, QString::number(it.value().toDouble(), 'f', 2)});
            } else if (it.value().isObject() || it.value().isArray()) {
                walkMetricsJson(it.value(), out);
            }
        }
    } else if (val.isArray()) {
        const QJsonArray arr = val.toArray();
        for (int i = 0; i < qMin<qsizetype>(arr.size(), 25); ++i) {
            walkMetricsJson(arr[i], out);
        }
    }
}

} // namespace

BenchRunner::BenchRunner(QObject *parent) : QObject(parent) {}

QVector<BenchPreset> BenchRunner::presets() {
    return {
        {QStringLiteral("quick"), T("Quick"),
         T("One 16k prefill and the conv/struct/prose fixtures: a fast decode-and-prefill picture."),
         QStringLiteral("bench"),
         {QStringLiteral("-p"), QStringLiteral("16384"), QStringLiteral("-t"), QStringLiteral("conv,struct,prose"), QStringLiteral("-o"), QStringLiteral("json")},
         true, true},
        {QStringLiteral("full"), T("Full"),
         T("Prefills 16k/32k/65k over 2 repeats: slower, with mean ± standard deviation."),
         QStringLiteral("bench"),
         {QStringLiteral("-p"), QStringLiteral("16384,32768,65536"), QStringLiteral("-t"), QStringLiteral("conv,struct,prose"), QStringLiteral("-o"), QStringLiteral("json"), QStringLiteral("-r"), QStringLiteral("2")},
         true, true},
        {QStringLiteral("probe"), T("Probe"),
         T("basalt-probe: rates, decode speeds and recommended values for this machine and model. Nothing is saved."),
         QStringLiteral("probe"),
         {},
         true, false},
        {QStringLiteral("hardware"), T("Hardware only"),
         T("basalt-bench --hardware: CPU, RAM read speed, PCIe and copy speed per GPU. The engine is not started."),
         QStringLiteral("bench"),
         {QStringLiteral("--hardware")},
         false, false},
    };
}

bool BenchRunner::toolAvailable(const AppConfig &cfg, const QString &binaryKind) {
    const QString name = (binaryKind == QStringLiteral("probe")) ? QStringLiteral("basalt-probe") : QStringLiteral("basalt-bench");
    const QString p = cfg.effectiveRuntimeDir() + QStringLiteral("/bin/") + name;
    return QFileInfo::exists(p) && QFileInfo(p).isExecutable();
}

QString BenchRunner::fixturesDir(const AppConfig &cfg) {
    return cfg.effectiveRuntimeDir() + QStringLiteral("/data/bench");
}

bool BenchRunner::fixturesAvailable(const AppConfig &cfg) {
    const QString dir = fixturesDir(cfg);
    return QFileInfo::exists(dir + QStringLiteral("/conv.ids")) &&
           QFileInfo::exists(dir + QStringLiteral("/struct.ids")) &&
           QFileInfo::exists(dir + QStringLiteral("/prose.ids"));
}

QVector<BenchHistoryItem> BenchRunner::loadHistory() {
    QVector<BenchHistoryItem> out;
    QFile f(XdgPaths::benchHistoryFile());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return out;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        BenchHistoryItem it;
        it.timestamp = o.value(QStringLiteral("ts")).toString();
        it.presetId = o.value(QStringLiteral("preset")).toString();
        it.modelName = o.value(QStringLiteral("model")).toString();
        it.headline = o.value(QStringLiteral("headline")).toString();
        it.exitCode = o.value(QStringLiteral("exit_code")).toInt();
        it.elapsedSec = o.value(QStringLiteral("elapsed_sec")).toInt();
        out.append(it);
    }
    return out;
}

void BenchRunner::appendHistory(const BenchHistoryItem &item) {
    auto list = loadHistory();
    list.prepend(item);
    while (list.size() > 50) list.removeLast();

    QJsonArray arr;
    for (const auto &it : list) {
        arr.append(QJsonObject{
            {QStringLiteral("ts"), it.timestamp},
            {QStringLiteral("preset"), it.presetId},
            {QStringLiteral("model"), it.modelName},
            {QStringLiteral("headline"), it.headline},
            {QStringLiteral("exit_code"), it.exitCode},
            {QStringLiteral("elapsed_sec"), it.elapsedSec},
        });
    }
    const QString path = XdgPaths::benchHistoryFile();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile sf(path);
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        sf.commit();
    }
}

QString BenchRunner::extractHeadlineMetrics(const QString &rawOutput) {
    const qsizetype start = rawOutput.indexOf(QLatin1Char('{'));
    if (start >= 0) {
        const QJsonDocument doc = QJsonDocument::fromJson(rawOutput.mid(start).toUtf8());
        if (!doc.isNull()) {
            QVector<QPair<QString, QString>> found;
            walkMetricsJson(doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array()), found);
            if (!found.isEmpty()) {
                QStringList parts;
                for (const auto &[k, v] : found) {
                    parts.append(QStringLiteral("%1=%2").arg(k, v));
                }
                return parts.join(QStringLiteral(" | "));
            }
        }
    }
    // Fallback: last non-empty summary line
    const QStringList lines = rawOutput.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    return lines.isEmpty() ? QString() : lines.last().trimmed().left(160);
}

bool BenchRunner::isRunning() const {
    return m_proc && m_proc->state() != QProcess::NotRunning;
}

bool BenchRunner::startPreset(const AppConfig &cfg, const BenchPreset &preset,
                              const QString &modelPath, const QString &customArgs,
                              QString *errorOut) {
    if (isRunning()) {
        if (errorOut) *errorOut = QStringLiteral("A benchmark is already running.");
        return false;
    }
    if (!toolAvailable(cfg, preset.binary)) {
        if (errorOut) *errorOut = T("basalt-bench / basalt-probe not found next to the engine binary.");
        return false;
    }
    if (preset.needsModel && (modelPath.isEmpty() || !QFileInfo::exists(modelPath))) {
        if (errorOut) *errorOut = T("The model file is not available.");
        return false;
    }
    if (preset.needsFixtures && !fixturesAvailable(cfg)) {
        if (errorOut) *errorOut = T("Benchmark fixtures are missing (data/bench: conv.ids, struct.ids, prose.ids).");
        return false;
    }

    const QString binName = (preset.binary == QStringLiteral("probe"))
                                ? QStringLiteral("basalt-probe")
                                : QStringLiteral("basalt-bench");
    const QString binPath = cfg.effectiveRuntimeDir() + QStringLiteral("/bin/") + binName;

    QStringList args = customArgs.trimmed().isEmpty()
                           ? preset.defaultArgs
                           : QProcess::splitCommand(customArgs.trimmed());
    if (preset.needsModel) {
        args << QStringLiteral("--model") << modelPath;
    }
    if (preset.needsFixtures) {
        args << QStringLiteral("--fixtures") << fixturesDir(cfg);
    }

    m_buffer.clear();
    m_activePresetId = preset.id;
    m_activeModelName = preset.needsModel ? QFileInfo(modelPath).fileName() : QStringLiteral("hardware");
    m_startedMs = QDateTime::currentMSecsSinceEpoch();

    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(cfg.effectiveRuntimeDir());
    m_proc->setProcessEnvironment(SystemdUser::runtimeEnv(cfg));
    m_proc->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        const QString chunk = QString::fromUtf8(m_proc->readAllStandardOutput());
        m_buffer += chunk;
        emit outputChunk(chunk);
    });
    connect(m_proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus status) {
                const int exitCode = (status == QProcess::NormalExit) ? code : -1;
                const int elapsed = static_cast<int>((QDateTime::currentMSecsSinceEpoch() - m_startedMs) / 1000);
                const QString headline = extractHeadlineMetrics(m_buffer);
                if (m_activePresetId != QStringLiteral("probe")) {
                    appendHistory({
                        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                        m_activePresetId,
                        m_activeModelName,
                        headline,
                        exitCode,
                        elapsed,
                    });
                }
                m_proc->deleteLater();
                m_proc = nullptr;
                emit finished(exitCode, elapsed, headline);
            });

    emit outputChunk(QStringLiteral("$ %1 %2\n").arg(binPath, args.join(QLatin1Char(' '))));
    m_proc->start(binPath, args);
    return true;
}

void BenchRunner::stop() {
    if (isRunning()) {
        m_proc->terminate();
        if (!m_proc->waitForFinished(3000)) {
            m_proc->kill();
        }
    }
}

} // namespace bm
