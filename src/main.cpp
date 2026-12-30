#include "core/AppConfig.h"
#include "core/BasaltConfig.h"
#include "core/BasaltPack.h"
#include "core/Diagnostics.h"
#include "core/EngineInstaller.h"
#include "core/HardwareInfo.h"
#include "core/I18n.h"
#include "core/SystemdUser.h"
#include "core/XdgPaths.h"
#include "ui/BenchTab.h"
#include "ui/ConfigTab.h"
#include "ui/DashboardTab.h"
#include "ui/EngineTab.h"
#include "ui/LogsTab.h"
#include "ui/MainWindow.h"
#include "ui/ModelsTab.h"
#include "ui/SettingsTab.h"
#include "ui/TrayController.h"
#include "ui/TrayIconRenderer.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTextStream>
#include <QTimer>
#include <iostream>

namespace {

int runSelfTest() {
    using namespace bm;
    int failures = 0;
    auto check = [&](bool cond, const char *desc) {
        std::cout << (cond ? "[PASS] " : "[FAIL] ") << desc << '\n';
        if (!cond) ++failures;
    };

    // 1. XDG Paths
    check(!XdgPaths::configHome().isEmpty(), "XDG_CONFIG_HOME resolved");
    check(XdgPaths::basaltConfigFile().endsWith(QStringLiteral("/basalt/basalt_config.json")), "Basalt XDG config path");
    check(XdgPaths::systemdUnitFile(QStringLiteral("basalt")).endsWith(QStringLiteral("/systemd/user/basalt.service")), "systemd --user unit path");

    // 2. JSON // comment stripping & BasaltConfig load
    const QString sampleJson = QStringLiteral(
        "{\n"
        "  // leading comment\n"
        "  \"version\": 2,\n"
        "  \"server\": { \"host\": \"127.0.0.1\", \"port\": 8080, \"note\": \"http://keep\" },\n"
        "  \"models\": []\n"
        "}\n"
    );
    const QString stripped = BasaltConfig::stripJsonLineComments(sampleJson);
    check(!stripped.contains(QStringLiteral("leading comment")), "stripJsonLineComments removes // comment");
    check(stripped.contains(QStringLiteral("http://keep")), "stripJsonLineComments preserves // inside strings");

    // 3. Real local basalt_config.json parse (if present)
    const AppConfig appCfg = AppConfig::load();
    QString cfgErr;
    const BasaltConfig bCfg = BasaltConfig::load(appCfg.effectiveBasaltConfigPath(), &cfgErr);
    check(cfgErr.isEmpty(), "Local basalt_config.json loads without error");
    std::cout << "  -> Local basalt_config.json models: " << bCfg.models.size()
              << ", server URL: " << bCfg.serverBaseUrl().toStdString() << '\n';

    // 4. Version comparison
    check(EngineVersionUtil::isNewerVersion(QStringLiteral("v0.12.0"), QStringLiteral("v0.7.3")), "Semver v0.12.0 > v0.7.3");
    check(!EngineVersionUtil::isNewerVersion(QStringLiteral("v0.7.3"), QStringLiteral("v0.12.0")), "Semver v0.7.3 !> v0.12.0");
    check(!EngineVersionUtil::isNewerVersion(QStringLiteral("v0.12.0"), QStringLiteral("v0.12.0")), "Semver equal is not newer");

    // 5. Multi-part pack name helpers
    check(BasaltPack::isMultiPartName(QStringLiteral("DeepSeek-01.basalt")), "Multi-part detection -01");
    check(BasaltPack::packPartNumber(QStringLiteral("DeepSeek-03.basalt")) == 3, "Multi-part number == 3");
    check(BasaltPack::packBaseName(QStringLiteral("DeepSeek-01.basalt")) == QStringLiteral("DeepSeek"), "Multi-part base name");
    check(!BasaltPack::isMultiPartName(QStringLiteral("Qwen4-NVFP4.basalt")), "Single-file pack is not multi-part");

    // 6. Real local .basalt pack header + meta parsing (if present)
    QDir md(appCfg.effectiveModelsDir());
    const QStringList packs = md.entryList({QStringLiteral("*.basalt")}, QDir::Files);
    if (!packs.isEmpty()) {
        const QString firstPack = md.filePath(packs.first());
        const BasaltHeader hdr = BasaltPack::inspectHeader(firstPack);
        check(hdr.valid && hdr.version >= 2, "BASALTMF binary header parsed from real local .basalt pack");
        const BasaltPackMeta meta = BasaltPack::readPackMeta(firstPack);
        check(meta.valid && !meta.summary.arch.isEmpty(), "BASALTMF meta/gguf_kv parsed from real local .basalt pack");
        std::cout << "  -> Inspected " << packs.first().toStdString()
                  << ": version=" << hdr.version
                  << " arch=" << meta.summary.arch.toStdString()
                  << " layers=" << meta.summary.blockCount
                  << " experts=" << meta.summary.experts << '\n';
    }

    // 7. i18n catalog loading (Korean + English fallback)
    const int langs = I18n::instance().loadCatalogs(appCfg.localesDir);
    check(langs >= 1, "i18n catalogs loaded");
    I18n::instance().setLanguage(QStringLiteral("ko"));
    check(T("Settings") != QStringLiteral("Settings") || langs == 1, "Korean translation lookup works");
    std::cout << "  -> Loaded " << langs << " language catalog(s); tr('Settings') = "
              << T("Settings").toStdString() << '\n';

    // 8. Hardware detection + engine version + systemd user unit detection
    const HardwareInfo hw = HardwareInfo::detect();
    check(hw.ramTotalBytes > 0 && hw.cpuCores > 0, "Local RAM and CPU cores detected");
    const QString localVer = SystemdUser::detectLocalEngineVersion(appCfg);
    std::cout << "  -> Detected GPU count: " << hw.gpus.size()
              << ", local Basalt version: " << (localVer.isEmpty() ? "(none)" : localVer.toStdString())
              << ", service state: " << SystemdUser::serviceState(appCfg.effectiveServiceUnit()).toStdString() << '\n';

    // 9. SVG generation
    const QString svg = TrayIconRenderer::buildSvg(QStringLiteral("color"), true, false, true, 2, true);
    check(svg.startsWith(QStringLiteral("<svg")) && svg.contains(QStringLiteral("</svg>")), "Tray SVG icon rendered cleanly");

    std::cout << "Self-test finished with " << failures << " failure(s).\n";
    return failures == 0 ? 0 : 1;
}

bm::MainWindow::TabIndex parseTabArg(const QString &name) {
    const QString n = name.trimmed().toLower();
    if (n == QStringLiteral("models")) return bm::MainWindow::TabModels;
    if (n == QStringLiteral("config")) return bm::MainWindow::TabConfig;
    if (n == QStringLiteral("logs")) return bm::MainWindow::TabLogs;
    if (n == QStringLiteral("engine")) return bm::MainWindow::TabEngine;
    if (n == QStringLiteral("bench")) return bm::MainWindow::TabBench;
    if (n == QStringLiteral("settings")) return bm::MainWindow::TabSettings;
    return bm::MainWindow::TabDashboard;
}

} // namespace

int main(int argc, char *argv[]) {
    // Allow --self-test without an X11/Wayland display
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--self-test")) {
            QCoreApplication coreApp(argc, argv);
            coreApp.setApplicationName(QStringLiteral("basalt-manager"));
            coreApp.setApplicationVersion(QStringLiteral(BASALT_MANAGER_VERSION));
            return runSelfTest();
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("basalt-manager"));
    app.setApplicationDisplayName(QStringLiteral("Basalt Manager"));
    app.setApplicationVersion(QStringLiteral(BASALT_MANAGER_VERSION));
    app.setDesktopFileName(QStringLiteral("basalt-manager"));
    app.setWindowIcon(bm::TrayIconRenderer::renderAppIcon());
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Lightweight C++20/Qt6 tray & control center for Basalt (XDG + systemd --user)"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption trayOpt(QStringLiteral("tray"), QStringLiteral("Start minimized in the system tray."));
    QCommandLineOption tabOpt(QStringLiteral("tab"), QStringLiteral("Open a specific tab (dashboard, models, config, logs, engine, bench, settings)."), QStringLiteral("name"), QStringLiteral("dashboard"));
    QCommandLineOption langOpt(QStringLiteral("lang"), QStringLiteral("Override UI language code (e.g. ko, en)."), QStringLiteral("code"));
    QCommandLineOption selfTestOpt(QStringLiteral("self-test"), QStringLiteral("Run non-interactive smoke tests and exit."));
    QCommandLineOption dumpShotsOpt(QStringLiteral("dump-screenshots"), QStringLiteral("Render UI tab screenshots into directory and exit."), QStringLiteral("dir"));
    QCommandLineOption demoOpt(QStringLiteral("demo"), QStringLiteral("Use anonymized demo data (for --dump-screenshots)."));
    QCommandLineOption exportIconsOpt(QStringLiteral("export-icons"), QStringLiteral("Export multi-size hicolor PNG app icons into directory and exit."), QStringLiteral("dir"));
    parser.addOption(trayOpt);
    parser.addOption(tabOpt);
    parser.addOption(langOpt);
    parser.addOption(selfTestOpt);
    parser.addOption(dumpShotsOpt);
    parser.addOption(demoOpt);
    parser.addOption(exportIconsOpt);
    parser.process(app);

    if (parser.isSet(exportIconsOpt)) {
        return bm::TrayIconRenderer::exportAppIconPngs(parser.value(exportIconsOpt)) ? 0 : 1;
    }

    const QString langOverride = parser.isSet(langOpt) ? parser.value(langOpt) : QString();

    if (parser.isSet(dumpShotsOpt)) {
        const QString outDir = parser.value(dumpShotsOpt);
        if (parser.isSet(demoOpt)) {
            bm::I18n::instance().setLanguage(langOverride.isEmpty() ? QStringLiteral("en") : langOverride);

            bm::AppConfig appCfg;
            appCfg.serviceName = QStringLiteral("basalt");
            appCfg.runtimeDir = QStringLiteral("/home/user/.local/share/basalt/runtime");
            appCfg.libDir = QStringLiteral("/home/user/.local/share/basalt/lib");
            appCfg.modelsDir = QStringLiteral("/home/user/.local/share/basalt/models");
            appCfg.basaltConfigPath = QStringLiteral("/home/user/.config/basalt/basalt_config.json");

            bm::BasaltConfig bCfg;
            bCfg.version = 2;
            bCfg.server = QJsonObject{
                {QStringLiteral("host"), QStringLiteral("127.0.0.1")},
                {QStringLiteral("port"), 8080},
                {QStringLiteral("lazy"), true},
            };
            bCfg.engine = QJsonObject{
                {QStringLiteral("vram-reserve-mib"), 1024},
                {QStringLiteral("ple-io"), QStringLiteral("ram")},
                {QStringLiteral("idle-unload"), 1800},
            };
            bCfg.models = {
                QJsonObject{
                    {QStringLiteral("alias"), QStringLiteral("qwen4-35b-a3b")},
                    {QStringLiteral("model"), QStringLiteral("/home/user/.local/share/basalt/models/Qwen4-35B-A3B-NVFP4.basalt")},
                    {QStringLiteral("gpu"), QStringLiteral("0")},
                    {QStringLiteral("kv"), QStringLiteral("int8")},
                    {QStringLiteral("max-context"), 131072},
                    {QStringLiteral("vision"), QStringLiteral("dynamic")},
                    {QStringLiteral("_demo_size"), 34384266387.0},
                },
                QJsonObject{
                    {QStringLiteral("alias"), QStringLiteral("gemma-4-26b-a4b")},
                    {QStringLiteral("model"), QStringLiteral("/home/user/.local/share/basalt/models/Gemma-4-26B-A4B-it-NVFP4-F8.basalt")},
                    {QStringLiteral("gpu"), QStringLiteral("0")},
                    {QStringLiteral("kv"), QStringLiteral("fp8")},
                    {QStringLiteral("max-context"), 262144},
                    {QStringLiteral("vision"), QStringLiteral("dynamic")},
                    {QStringLiteral("_demo_size"), 18425220163.0},
                },
            };

            bm::HardwareInfo hw;
            hw.cpuCores = 16;
            hw.ramTotalBytes = 64LL * 1024 * 1024 * 1024;
            hw.ramAvailBytes = 49LL * 1024 * 1024 * 1024;
            bm::GpuInfo gpu;
            gpu.index = 0;
            gpu.name = QStringLiteral("NVIDIA GeForce RTX 5090");
            gpu.computeCap = QStringLiteral("12.0");
            gpu.vramTotalBytes = 32LL * 1024 * 1024 * 1024;
            gpu.vramUsedBytes = 14LL * 1024 * 1024 * 1024;
            gpu.tempC = 44;
            gpu.utilPct = 12;
            gpu.powerW = 58.0;
            gpu.powerCapW = 450.0;
            hw.gpus.append(gpu);

            bm::LiveServerStatus live;
            live.reachable = true;
            live.health = QJsonObject{{QStringLiteral("status"), QStringLiteral("ok")}};
            live.metrics = QJsonObject{{QStringLiteral("requests_total"), 42}, {QStringLiteral("decode_tps"), 96.4}};
            live.models = {{QStringLiteral("qwen4-35b-a3b"), QStringLiteral("loaded")},
                           {QStringLiteral("gemma-4-26b-a4b"), QStringLiteral("unloaded")}};
            live.loadedModels = {QStringLiteral("qwen4-35b-a3b")};

            bm::MainWindow win;
            win.setMinimizeToTray(false);
            win.syncState(appCfg, bCfg, QStringLiteral("active"), false,
                          QStringLiteral("v0.11.0"), QStringLiteral("v0.12.0"), live, hw);

            // Clean demo Models list (official jesdga packs only)
            QVector<bm::ModelRow> demoRows;
            auto addRow = [&](const QString &disp, const QString &primary, const QString &repo,
                              const QString &status, bool local, qint64 lsz, qint64 rsz, int parts = 1) {
                bm::ModelRow r;
                r.displayName = disp;
                r.primaryFileName = primary;
                r.localPath = QStringLiteral("/home/user/.local/share/basalt/models/") + primary;
                r.repo = repo;
                r.isLocal = local;
                r.localSize = lsz;
                r.remoteSize = rsz;
                r.status = status;
                r.isMultiPart = parts > 1;
                r.partCount = parts;
                demoRows.append(r);
            };
            addRow(QStringLiteral("Qwen4-35B-A3B-NVFP4.basalt"), QStringLiteral("Qwen4-35B-A3B-NVFP4.basalt"),
                   QStringLiteral("jesdga/Qwen4-35B-A3B-Basalt"), QStringLiteral("up_to_date"), true,
                   34384266387LL, 34384266387LL);
            addRow(QStringLiteral("Gemma-4-26B-A4B-it-NVFP4-F8.basalt"), QStringLiteral("Gemma-4-26B-A4B-it-NVFP4-F8.basalt"),
                   QStringLiteral("jesdga/Gemma-4-Basalt"), QStringLiteral("up_to_date"), true,
                   18425220163LL, 18425220163LL);
            addRow(QStringLiteral("DeepSeek-V4.1-Flash-1214 (2 parts)"), QStringLiteral("DeepSeek-V4.1-Flash-1214-01.basalt"),
                   QStringLiteral("jesdga/DeepSeek-V4.1-Flash-1214-Basalt"), QStringLiteral("remote_only"), false,
                   0, 510746673152LL, 2);
            addRow(QStringLiteral("Gemma-4-12B-it-F8.basalt"), QStringLiteral("Gemma-4-12B-it-F8.basalt"),
                   QStringLiteral("jesdga/Gemma-4-Basalt"), QStringLiteral("remote_only"), false,
                   0, 14388140441LL);
            addRow(QStringLiteral("Gemma-4-31B-it-NVFP4-F8.basalt"), QStringLiteral("Gemma-4-31B-it-NVFP4-F8.basalt"),
                   QStringLiteral("jesdga/Gemma-4-Basalt"), QStringLiteral("remote_only"), false,
                   0, 26124138905LL);
            addRow(QStringLiteral("Hy4.1-flash-NVFP4.basalt"), QStringLiteral("Hy4.1-flash-NVFP4.basalt"),
                   QStringLiteral("jesdga/Hy4.1-flash-Basalt"), QStringLiteral("remote_only"), false,
                   0, 158763464294LL);
            addRow(QStringLiteral("Inkling-2-Mini-NVFP4-MX8.basalt"), QStringLiteral("Inkling-2-Mini-NVFP4-MX8.basalt"),
                   QStringLiteral("jesdga/Inkling-2-Mini-Basalt"), QStringLiteral("remote_only"), false,
                   0, 19606526361LL);

            win.modelsTab()->loadDemoRows(
                QStringLiteral("/home/user/.local/share/basalt/models"),
                demoRows,
                QStringLiteral(
                    "<b>Qwen4-35B-A3B-NVFP4.basalt</b> (jesdga/Qwen4-35B-A3B-Basalt)<br>"
                    "Arch: <b>qwen4exp</b> | Layers: 40 | Context: 1048576 | Heads: 16/2 | MoE: 256 (8 active) | Vision | MTP<br>"
                    "MoE: 256 experts, 8 active. The whole pack is 32.02 GiB — part of the weights stays in memory, the rest streams from disk.<br>"
                    "KV cache estimate (--kv int8): up to 10.0 MiB per 1024 tokens.")
            );

            win.logsTab()->setDemoContent(
                QStringLiteral(
                    "2026-12-30T10:00:01+00:00 [INFO] Basalt v0.11.0 starting (config: /home/user/.config/basalt/basalt_config.json)\n"
                    "2026-12-30T10:00:01+00:00 [INFO] Listening on http://127.0.0.1:8080 (lazy mode enabled)\n"
                    "2026-12-30T10:00:12+00:00 [INFO] Loading model 'qwen4-35b-a3b' (gpu=0, kv=int8, max-context=131072)\n"
                    "2026-12-30T10:00:15+00:00 [INFO] Model 'qwen4-35b-a3b' ready (VRAM: 14.0 GiB, RAM tier: 18.0 GiB)\n"
                    "2026-12-30T10:01:04+00:00 [INFO] POST /v1/chat/completions 200 OK — 512 tokens @ 96.4 tok/s"),
                QStringLiteral(
                    "[OK] Basalt binary: /home/user/.local/share/basalt/runtime/bin/basalt (v0.11.0)\n"
                    "[OK] Shared libraries (CUDA 13 / cuBLAS 13): all resolved\n"
                    "[OK] GPU 0: NVIDIA GeForce RTX 5090 (14.0 GiB / 32.0 GiB VRAM, sm 12.0, 44°C)\n"
                    "[OK] Runtime Python .venv: /home/user/.local/share/basalt/runtime/.venv/bin/python\n"
                    "[OK] systemd --user unit: /home/user/.config/systemd/user/basalt.service (state=active)\n"
                    "[OK] Model 'qwen4-35b-a3b': Qwen4-35B-A3B-NVFP4.basalt (32.02 GiB)\n"
                    "[OK] Model 'gemma-4-26b-a4b': Gemma-4-26B-A4B-it-NVFP4-F8.basalt (17.16 GiB)")
            );

            win.benchTab()->setDemoContent(
                QStringLiteral("qwen4-35b-a3b (Qwen4-35B-A3B-NVFP4.basalt)"),
                QStringLiteral(
                    "$ /home/user/.local/share/basalt/runtime/bin/basalt-bench -p 16384 -t conv,struct,prose -o json --model /home/user/.local/share/basalt/models/Qwen4-35B-A3B-NVFP4.basalt\n"
                    "{\"prefill_tps\": 14820.5, \"decode_tps\": 96.4, \"draft_accept\": 0.78}\n"
                    "--- Exit 0 (42s) prefill_tps=14820.50 | decode_tps=96.40 | draft_accept=0.78 ---"),
                {
                    {QStringLiteral("2026-12-30 10:05"), QStringLiteral("quick"), QStringLiteral("Qwen4-35B-A3B-NVFP4.basalt"),
                     QStringLiteral("prefill_tps=14820.50 | decode_tps=96.40 | draft_accept=0.78"), 0, 42},
                    {QStringLiteral("2026-12-29 21:14"), QStringLiteral("hardware"), QStringLiteral("hardware"),
                     QStringLiteral("RAM 68.4 GB/s | PCIe H2D 26.2 GB/s"), 0, 8},
                }
            );

            win.engineTab()->setDemoSummary(
                QStringLiteral(
                    "<b>Installed:</b> v0.11.0  |  <b>Platform:</b> linux-x64  |  <b>Runtime:</b> /home/user/.local/share/basalt/runtime<br>"
                    "<b>CUDA 13 Libs (/home/user/.local/share/basalt/lib):</b> OK  |  <b>.venv:</b> OK  |  <b>uv:</b> /home/user/.local/bin/uv  |  <b>systemd unit:</b> Installed")
            );

            // Wait briefly for public GitHub jesdga95/basalt release list to populate EngineTab
            QTimer::singleShot(3000, &app, [&win, &app, outDir]() {
                const bool ok = win.captureScreenshots(outDir);
                app.exit(ok ? 0 : 1);
            });
            return app.exec();
        }

        bm::TrayController controller(false, bm::MainWindow::TabDashboard, langOverride);
        bool done = false;
        auto captureNow = [&]() {
            if (done) return;
            done = true;
            const bool ok = controller.mainWindow()->captureScreenshots(outDir);
            app.exit(ok ? 0 : 1);
        };
        QObject::connect(controller.mainWindow()->modelsTab(), &bm::ModelsTab::catalogScanFinished, &app, [captureNow]() {
            QTimer::singleShot(400, captureNow);
        });
        QTimer::singleShot(14000, &app, captureNow);
        return app.exec();
    }

    // Single-instance IPC via QLocalServer in XDG_RUNTIME_DIR
    const QString socketName = QStringLiteral("basalt-manager-cpp-%1").arg(qEnvironmentVariable("USER", QStringLiteral("user")));
    {
        QLocalSocket probe;
        probe.connectToServer(socketName, QIODevice::WriteOnly);
        if (probe.waitForConnected(400)) {
            const QString targetTab = parser.isSet(trayOpt) ? QStringLiteral("dashboard") : parser.value(tabOpt);
            probe.write(targetTab.toUtf8());
            probe.flush();
            probe.waitForBytesWritten(400);
            probe.disconnectFromServer();
            return 0;
        }
    }

    QLocalServer::removeServer(socketName);
    QLocalServer server;
    server.listen(socketName);

    bm::TrayController controller(parser.isSet(trayOpt), parseTabArg(parser.value(tabOpt)), langOverride);
    QObject::connect(&server, &QLocalServer::newConnection, &controller, [&]() {
        while (auto *sock = server.nextPendingConnection()) {
            QObject::connect(sock, &QLocalSocket::readyRead, &controller, [&controller, sock]() {
                const QString tab = QString::fromUtf8(sock->readAll()).trimmed();
                controller.handleExternalActivate(tab);
            });
            QObject::connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
        }
    });

    return app.exec();
}
