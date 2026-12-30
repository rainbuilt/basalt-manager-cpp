#include "core/HardwareInfo.h"

#include "core/I18n.h"
#include "core/XdgPaths.h"

#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>
#include <cmath>

namespace bm {

void HardwareInfo::queryRamOnly(qint64 &usedBytes, qint64 &totalBytes, qint64 &availBytes) {
    usedBytes = 0;
    totalBytes = 0;
    availBytes = 0;
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    qint64 memFreeKb = 0;
    qint64 memAvailKb = -1;
    qint64 memTotalKb = 0;
    static const QRegularExpression re(QStringLiteral("^(\\w+):\\s+(\\d+)"));
    const QString content = QString::fromLatin1(f.readAll());
    for (const QString &line : content.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto m = re.match(line);
        if (!m.hasMatch()) continue;
        const QString key = m.captured(1);
        const qint64 val = m.captured(2).toLongLong();
        if (key == QStringLiteral("MemTotal")) memTotalKb = val;
        else if (key == QStringLiteral("MemAvailable")) memAvailKb = val;
        else if (key == QStringLiteral("MemFree")) memFreeKb = val;
    }
    const qint64 availKb = (memAvailKb >= 0) ? memAvailKb : memFreeKb;
    totalBytes = memTotalKb * 1024LL;
    availBytes = availKb * 1024LL;
    usedBytes = qMax<qint64>(0, totalBytes - availBytes);
}

HardwareInfo HardwareInfo::detect() {
    HardwareInfo hw;
    hw.cpuCores = qMax(1, QThread::idealThreadCount());
    qint64 used = 0;
    queryRamOnly(used, hw.ramTotalBytes, hw.ramAvailBytes);

    QProcess proc;
    proc.start(
        QStringLiteral("nvidia-smi"),
        {
            QStringLiteral("--query-gpu=index,name,memory.used,memory.total,compute_cap,temperature.gpu,utilization.gpu,power.draw,power.limit,driver_version"),
            QStringLiteral("--format=csv,noheader,nounits"),
        }
    );
    if (proc.waitForFinished(5000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
        const QString out = QString::fromUtf8(proc.readAllStandardOutput());
        const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        static const QRegularExpression ccRe(QStringLiteral("^\\d+\\.\\d+$"));
        for (const QString &line : lines) {
            const QStringList parts = line.split(QLatin1Char(','));
            if (parts.size() < 5) continue;
            GpuInfo g;
            g.index = parts[0].trimmed().toInt();
            g.name = parts[1].trimmed();
            g.vramUsedBytes = static_cast<qint64>(parts[2].trimmed().toDouble()) * 1024LL * 1024LL;
            g.vramTotalBytes = static_cast<qint64>(parts[3].trimmed().toDouble()) * 1024LL * 1024LL;
            const QString cc = parts[4].trimmed();
            if (ccRe.match(cc).hasMatch()) {
                g.computeCap = cc;
            }
            if (parts.size() > 5) g.tempC = static_cast<int>(parts[5].trimmed().toDouble());
            if (parts.size() > 6) g.utilPct = static_cast<int>(parts[6].trimmed().toDouble());
            if (parts.size() > 7 && parts[7].trimmed() != QStringLiteral("[N/A]")) {
                g.powerW = parts[7].trimmed().toDouble();
            }
            if (parts.size() > 8 && parts[8].trimmed() != QStringLiteral("[N/A]")) {
                g.powerCapW = parts[8].trimmed().toDouble();
            }
            if (parts.size() > 9 && hw.driverVersion.isEmpty()) {
                hw.driverVersion = parts[9].trimmed();
            }
            hw.gpus.append(g);
        }
    }
    return hw;
}

HardwareProfile HardwareInfo::profile() const {
    HardwareProfile p;
    p.gpuKnown = !gpus.isEmpty();
    p.ramTotalBytes = ramTotalBytes;
    p.ramAvailBytes = ramAvailBytes;
    for (const GpuInfo &g : gpus) {
        if (g.isBlackwell()) {
            if (!p.hasBlackwell) {
                p.mainVramBytes = g.vramTotalBytes;
            }
            p.hasBlackwell = true;
            ++p.blackwellCount;
        }
    }
    constexpr qint64 k12GiB = 12LL * 1024 * 1024 * 1024;
    p.lowVram = p.hasBlackwell && p.mainVramBytes > 0 && p.mainVramBytes < k12GiB;
    return p;
}

QJsonObject HardwareInfo::suggestEngineTuning(bool hasMoe) const {
    QJsonObject block;
    const HardwareProfile p = profile();
    constexpr qint64 kGiB = 1024LL * 1024 * 1024;
    constexpr qint64 kMiB = 1024LL * 1024;

    qint64 totalVramMiB = 0;
    for (const GpuInfo &g : gpus) {
        totalVramMiB += g.vramTotalBytes / kMiB;
    }
    int vramReserve = 1024;
    if (totalVramMiB > 0) {
        vramReserve = qMax(512, static_cast<int>(std::round((totalVramMiB * 0.05) / 100.0)) * 100);
        // Display-attached 16 GB desktop GPU benefits from 1024 MiB desktop headroom
        if (totalVramMiB <= 16384) {
            vramReserve = qMax(vramReserve, 1024);
        }
    }
    block.insert(QStringLiteral("vram-reserve-mib"), vramReserve);
    block.insert(QStringLiteral("idle-unload"), 1800);

    if (p.ramTotalBytes >= 32 * kGiB) {
        block.insert(QStringLiteral("ple-io"), QStringLiteral("ram"));
    }
    if (hasMoe && p.ramAvailBytes > 12 * kGiB) {
        const double ramTotalGiB = static_cast<double>(p.ramTotalBytes) / static_cast<double>(kGiB);
        const double ramAvailGiB = static_cast<double>(p.ramAvailBytes) / static_cast<double>(kGiB);
        int budget = qMin(static_cast<int>(std::round(ramTotalGiB / 8.0)), qMax(2, static_cast<int>(ramAvailGiB / 2.0)));
        budget = qBound(4, budget, 16);
        block.insert(QStringLiteral("resident-experts"), true);
        block.insert(QStringLiteral("resident-budget-gib"), budget);
    }
    return block;
}

QStringList HardwareInfo::formattedSummary() const {
    QStringList lines;
    if (gpus.isEmpty()) {
        lines.append(T("GPU: not detected"));
    } else {
        for (const GpuInfo &g : gpus) {
            lines.append(TF("GPU: {gpu} — {vram} (sm {cc})", {
                {QStringLiteral("gpu"), g.name},
                {QStringLiteral("vram"), XdgPaths::formatBytes(g.vramTotalBytes)},
                {QStringLiteral("cc"), g.computeCap.isEmpty() ? QStringLiteral("?") : g.computeCap},
            }));
        }
    }
    if (ramTotalBytes > 0) {
        lines.append(TF("RAM: {free} available of {total}", {
            {QStringLiteral("free"), XdgPaths::formatBytes(ramAvailBytes)},
            {QStringLiteral("total"), XdgPaths::formatBytes(ramTotalBytes)},
        }));
    }
    if (cpuCores > 0) {
        lines.append(TF("CPU: {n} cores", {{QStringLiteral("n"), QString::number(cpuCores)}}));
    }
    return lines;
}

} // namespace bm
