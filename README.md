# <img src="pics/app-icon.svg" width="24" alt="basalt-manager-cpp"> basalt-manager-cpp

[![License: GPL v3](https://img.shields.io/badge/license-GPLv3-blue)](LICENSE)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)
![Qt6](https://img.shields.io/badge/Qt-6%20Widgets%2FNetwork%2FSvg-green)
![Platform](https://img.shields.io/badge/platform-Linux%20XDG%20%2B%20systemd%20--user-lightgrey)

A lightweight, native **C++20 + Qt6** system tray & unified 7-tab Control Center for the [**Basalt**](https://github.com/jesdga95/basalt) local LLM inference engine — forked from [s-n-alexeyev/basalt-manager](https://github.com/s-n-alexeyev/basalt-manager) and rebuilt from scratch for **rootless XDG Base Directory + `systemd --user`** setups with minimal runtime overhead.

- **No Python / PyQt6 interpreter overhead** — compiled C++20 executable (~1 MB stripped).
- **No `QtWebEngine` / Chromium bloat** — pure `Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`, `Qt6::Network`, and `Qt6::Svg`; the Basalt web console opens in your system browser.
- **Zero `sudo` required** — manages Basalt strictly in XDG user directories with a `systemd --user` service, isolated CUDA 13 shared libraries, and user-space CLI wrappers.
- **Zero external tracking** — hardware readings (`nvidia-smi` and `/proc/meminfo`) are strictly local and pause automatically whenever the window is hidden in the tray.

## Contents

- [Goal](#goal)
- [UI Walkthrough](#ui-walkthrough)
  - [System Tray](#system-tray)
  - [Dashboard](#1-dashboard)
  - [Models Manager](#2-models-manager)
  - [Config](#3-config)
  - [Logs & Diagnostics](#4-logs--diagnostics)
  - [Update Engine & First-Run Setup](#5-update-engine--first-run-setup)
  - [Benchmarks](#6-benchmarks)
  - [Settings & Live Translations](#7-settings--live-translations)
- [XDG Directory Layout](#xdg-directory-layout)
- [Build & Install](#build--install)
- [CLI Options](#cli-options)
- [Repository Layout](#repository-layout)
- [Attribution & License](#attribution--license)

## Goal

Make it simple for anyone on Linux to **install, configure, run, monitor, benchmark, and update** the latest Basalt release without touching `/opt`, root `systemd`, or system-wide CUDA packages.

---

## UI Walkthrough

Launching `basalt-manager` places a dynamic hexagonal SVG status icon in your system tray and opens the unified 7-tab **Control Center** (`Ctrl+1` through `Ctrl+7` to jump between tabs; closing the window minimizes to the tray by default).

### System Tray

- **Dynamic SVG badge:** emerald center when `basalt.service` is active, ember orange when stopped, red when failed, animated spinning arc during downloads or model load/unload, and a blue dot when a newer Basalt release is available.
- **Context menu:** live service status & loaded model line, **Start / Stop / Restart**, **Quick Load / Unload** submenu for every configured model, quick links to every Control Center tab, **Open Web Console**, and **Quit**.
- **Single-instance IPC:** launching `basalt-manager` again focuses the running Control Center instead of spawning a second instance.

### 1. Dashboard

![Dashboard](pics/dashboard.png)

- **Basalt Service (`systemd --user`):** live service state (`active` / `inactive` / `failed`), installed engine version, clickable blue **Update available** badge when a newer `jesdga95/basalt` release is detected, **Start / Stop / Restart**, **Open Web Console** (default browser), **Copy API URL** (`http://127.0.0.1:8080/v1`), and a **Start on boot (`systemd --user enable`)** toggle.
- **Local Hardware & Server Status:** local GPU model, compute capability (`sm_12.0`), temperature, utilization, power draw, VRAM bar, system RAM bar, and live `/health` + `/metrics` summary when the engine is running.
- **Registered Models:** lists every model configured in `basalt_config.json` with pack filename, size, KV/context, GPU assignment, and runtime state (`loaded` / `unloaded` / `stopped`), plus one-click **Load into Engine** (`/v1/load`) and **Unload from Engine** (`/v1/unload`).

### 2. Models Manager

![Models Manager](pics/models.png)

- **Official Catalog & HF-Wide Search:** scans local `.basalt` packs alongside the official `jesdga` Hugging Face catalog, and searches all of Hugging Face for community `.basalt` packs when you type a query and press `Enter` or click **Search Hugging Face**.
- **Multi-Part Packs:** automatically groups sharded packs (`NAME-01.basalt`, `NAME-02.basalt`, …) into a single row with combined size and downloads missing/outdated parts as one batch.
- **Resumable Verified Downloads:** streams directly to hidden `.*.part` files using HTTP `Range` with automatic reconnect on drops, verifies SHA-256 against the Hugging Face LFS `oid` (preserving corrupt parts as `.*.part.sha-bad-*`), and keeps hardlinked previous-version backups (`.*.prev-*`) pruned to your configured limit.
- **Native BASALTMF v2/v3 Inspector & Advisor:** parses binary `.basalt` headers and embedded `gguf_kv` metadata directly in C++ (architecture, layer count, context length, attention/KV heads, MoE expert counts, Vision/MTP sections), estimates KV cache size per 1024 tokens, and pre-fills hardware-tuned settings when you click **Add / Edit in Config**.

### 3. Config

![Config](pics/config.png)

- Visual editor for `$XDG_CONFIG_HOME/basalt/basalt_config.json` (`version: 2`, preserving `//` comment compatibility and unknown custom fields):
  - **Server Settings:** `host`, `port`, `lazy`, and optional `api-key`.
  - **Engine Defaults:** `vram-reserve-mib`, `ram-reserve-mib`, `ple-io`, `idle-unload`, `prompt-cache`, `resident-experts`, `resident-budget-gib`, plus **Apply Hardware Recommended**.
  - **Models Configuration:** add `.basalt` files from disk with architecture-aware defaults, edit per-model `alias`, `gpu`, `gpu-mode`, `kv`, `max-context`, `vision`, `route-prior`, and `route-tail-skip`.
- **Validate Config** runs `basalt config check` (or `serve.config` fallback on older releases) before saving atomically with a `.bak` backup; **Save & Restart Service** applies changes immediately.

### 4. Logs & Diagnostics

![Logs and Diagnostics](pics/logs.png)

- **Live Log Stream:** polls Basalt's in-memory `/api/logs` endpoint when available and falls back automatically to `journalctl --user -u basalt.service -f` (or switch sources manually), with real-time text filtering and auto-scroll.
- **Built-in Diagnostics:** one-click **Run Doctor** (`basalt doctor` + fallback checks for CUDA 13 `ldd` linkage, GPU, `.venv`, FFmpeg, `systemd --user` unit, and model files) and **Run Config Check**.

### 5. Update Engine & First-Run Setup

![Update Engine](pics/engine.png)

- **First-Run Setup Wizard:** if no local Basalt runtime is found on startup, launches a guided one-click installer targeting the latest `jesdga95/basalt` release.
- **Version Manager:** fetches releases from GitHub, highlights the installed and latest tags, displays `release.json` metadata (`CUDA` version, minimum NVIDIA driver, SHA-256) and full release notes, and lets you install, upgrade, or downgrade cleanly:
  1. Downloads the host-matched archive (`linux-x64` / `linux-arm64`) and verifies SHA-256 + ELF architecture.
  2. Checks `ldd` and automatically provisions isolated CUDA 13 libraries (`libcudart.so.13`, `libcublas.so.13`, `libcublasLt.so.13`) from PyPI wheels into `$XDG_DATA_HOME/basalt/lib` if missing.
  3. Bootstraps `.venv` via `uv sync` (Basalt `v0.8.0+`) or `requirements.txt` (`v0.7.x`).
  4. Swaps `$XDG_DATA_HOME/basalt/runtime` atomically while preserving `.runtime.prev` for one-click **Rollback Previous**, and updates the `systemd --user` unit + `~/.local/bin/basalt*` wrappers.

### 6. Benchmarks

![Benchmarks](pics/benchmarks.png)

- Runs `basalt-bench` and `basalt-probe` with ready-made presets (**Quick**, **Full**, **Probe**, **Hardware only**) plus editable custom arguments.
- Prompts to stop the live Basalt service before GPU-heavy runs so VRAM is free, streams live output, extracts headline token/s & acceptance metrics, and saves run history in `$XDG_STATE_HOME/basalt-manager/bench_history.json`.

### 7. Settings & Live Translations

![Settings](pics/settings.png)

- **Live i18n (16 Languages):** ships with all 15 community `locales/*.json` catalogs (`Korean`, `Japanese`, `Chinese`, `Russian`, `German`, `French`, `Spanish`, `Portuguese`, `Italian`, `Polish`, `Turkish`, `Ukrainian`, `Belarusian`, `Kazakh`, `Arabic`) plus built-in English fallback and optional `Extra Locales Dir` / `$BASALT_LOCALES` overrides. Switching languages updates the tray menu and all 7 tabs live.
- **Tray, Startup & XDG Paths:** configure tray icon theme (`Auto` / `Color` / `Dark Panel` / `Light Panel`), tray left-click action, desktop login autostart (`~/.config/autostart/basalt-manager.desktop`), engine autostart + default startup model, automatic update checks, backup retention count, and custom XDG path overrides.

---

## XDG Directory Layout

| Purpose | Default Path |
| --- | --- |
| Basalt runtime (`bin/`, `serve/`, `data/`, `.venv`) | `~/.local/share/basalt/runtime` |
| Previous runtime rollback backup | `~/.local/share/basalt/runtime.prev` |
| Isolated CUDA 13 runtime libs | `~/.local/share/basalt/lib` |
| `.basalt` model packs | `~/.local/share/basalt/models` |
| Basalt server config (`version: 2`) | `~/.config/basalt/basalt_config.json` |
| `systemd --user` unit | `~/.config/systemd/user/basalt.service` |
| Basalt CLI wrappers (`LD_LIBRARY_PATH`-wrapped) | `~/.local/bin/basalt`, `basalt-bench`, `basalt-probe` |
| `basalt-manager` binary & desktop entry | `~/.local/bin/basalt-manager`, `~/.local/share/applications/basalt-manager.desktop` |
| `basalt-manager` locales & config/state | `~/.local/share/basalt-manager/locales`, `~/.config/basalt-manager/config.json`, `~/.local/state/basalt-manager/` |

---

## Build & Install

### Option 1: Reproducible Podman Build (Fedora 45, zero host `-devel` packages)

```bash
./scripts/build-podman.sh
./scripts/install-user.sh
```

`build-podman.sh` builds `Containerfile.build` (`localhost/basalt-manager-builder:fc45` with `gcc-c++`, `cmake`, `ninja-build`, `qt6-qtbase-devel`, and `qt6-qtsvg-devel`), compiles a stripped Release binary at `build/basalt-manager` linked directly against the host's Qt6 runtime libraries, and leaves the host free of `-devel` packages.

### Option 2: Native CMake Build (any Linux distro)

Requires a C++20 compiler, `cmake` ≥ 3.22, `ninja` (or `make`), and Qt6 development packages (`Core`, `Gui`, `Widgets`, `Network`, `Svg`).

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./scripts/install-user.sh
```

---

## CLI Options

```bash
basalt-manager                     # Open Control Center + system tray
basalt-manager --tray              # Start minimized in the system tray
basalt-manager --tab models        # Open directly to a tab (dashboard|models|config|logs|engine|bench|settings)
basalt-manager --lang ko           # Override UI language (ISO 639-1 code)
basalt-manager --self-test         # Run non-interactive verification suite
basalt-manager --dump-screenshots <dir>  # Render tab screenshots for docs/QA
```

---

## Repository Layout

```text
CMakeLists.txt            # C++20 + Qt6 build definition
Containerfile.build       # Fedora 45 rootless Podman builder image
src/
  main.cpp                # Entrypoint, CLI parser, single-instance IPC, --self-test
  core/                   # XdgPaths, I18n, AppConfig, BasaltConfig, HardwareInfo,
                          # BasaltPack, SystemdUser, BasaltApiClient, EngineInstaller,
                          # HfModelManager, Diagnostics, BenchRunner
  ui/                     # TrayIconRenderer, TrayController, MainWindow, 7 Tabs, FirstRunWizard
resources/resources.qrc   # Bundled hexagonal SVG app icon
locales/*.json            # Editable gettext-style JSON translation catalogs (16 languages)
pics/                     # App SVG icon and live UI screenshots
scripts/
  build-podman.sh         # One-command Fedora 45 Podman container build
  install-user.sh         # XDG user-space installer (~/.local/bin + desktop entry)
```

---

## Attribution & License

Forked from [s-n-alexeyev/basalt-manager](https://github.com/s-n-alexeyev/basalt-manager), preserving its GNU GPL v3 license, hexagonal Basalt SVG icon concept, BASALTMF/hardware heuristics, and community `locales/*.json` catalogs while rewriting the application in native C++20 + Qt6 for rootless XDG + `systemd --user` workflows.

Licensed under **GNU GPL v3** — see [LICENSE](LICENSE).
