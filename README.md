<div align="center">

<img src="data/io.github.narl3yyy_svg.Sysquill.svg" alt="Sysquill" width="112" height="112">

# Sysquill

**A fast, native system monitor for Linux, built for KDE Plasma.**

[![Build](https://github.com/narl3yyy-svg/Sysquill/actions/workflows/build.yml/badge.svg)](https://github.com/narl3yyy-svg/Sysquill/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/narl3yyy-svg/Sysquill?label=release&cacheSeconds=3600)](https://github.com/narl3yyy-svg/Sysquill/releases/latest)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)
![Qt 6](https://img.shields.io/badge/Qt-6-41cd52?logo=qt&logoColor=white)
![Platform: Linux](https://img.shields.io/badge/platform-Linux-informational?logo=linux&logoColor=white)

[Features](#features) · [Install](#install) · [Usage](#usage) · [How it works](#how-it-works) · [Development](#development) · [Changelog](CHANGELOG.md)

</div>

---

Sysquill shows everything your machine is doing in one live view: CPU, memory, drives,
network, GPUs, temperatures and processes. It is a native Qt 6 / QML application that
follows your Plasma theme, accent colour, fonts and dark mode, and reads `/proc` and
`/sys` directly, with no background daemon.

## Highlights

- **Everything in one place.** Eight focused pages, each with live graphs and the numbers behind them.
- **Every GPU.** NVIDIA, Intel and AMD, side by side, with load and video memory per program.
- **Knows who is busy.** See which processes use the CPU, the GPU, and each drive.
- **Built to stay open.** Light on resources and designed to run for days.
- **Feels native.** Uses the KDE desktop style and your system icons, with no extra theming.

## Features

| Page | What it shows |
|---|---|
| **Overview** | CPU, memory, GPU and network at a glance, CPU and GPU temperatures, free space and temperature of every drive, the busiest processes, and a system summary (motherboard, BIOS, OS, kernel, desktop, processor, memory, graphics, displays, packages, uptime). |
| **Processes** | Grouped by app, with each app's icon and the totals of its processes, or as a flat list. Sortable and searchable, with CPU, memory, disk read/write, GPU, threads, state and full command line. End an app or a single process from the toolbar, the context menu or <kbd>Delete</kbd>. |
| **CPU** | Total and per-thread usage graphs, clock speeds, package temperature and power, load average, process and thread counts. |
| **Memory** | Usage history, an in-use / cache / free breakdown, and swap. |
| **Disks** | Every mounted drive with label, UUID, file system, model, type, capacity, temperature, live throughput, active time, and which processes have files open on it. |
| **Network** | Per-interface traffic graphs, totals, link speed, MAC and IP addresses. Virtual interfaces are hidden unless you ask for them. |
| **GPU** | Busy %, clocks, per-engine load (3D, video encode/decode, copy), per-process GPU use, and on NVIDIA also temperature, power, fan and video memory per program. A picker switches between GPUs. |
| **Sensors** | Every hardware temperature: CPU, NVMe, chipset, motherboard, Wi-Fi, and hard drives. |

Refresh every 0.5, 1, 2 or 5 seconds, or pause at any time.

> [!TIP]
> Linux only shows a normal user the disk and GPU activity of their **own** processes.
> Click **Unlock all processes** and authenticate once through polkit to see every
> process, read CPU and iGPU power, and end processes owned by other users. A small helper
> (`/usr/libexec/sysquill/sysquill-helper`) runs as root until Sysquill closes; it only reads
> `/proc` and `/sys` and can only send end, kill, stop and continue signals.

## Install

Sysquill needs **Kubuntu / Ubuntu 26.04 or newer** (Qt 6.5+).

### From a release

Download the `.deb` from the [latest release](https://github.com/narl3yyy-svg/Sysquill/releases/latest), then:

```bash
sudo apt install ./sysquill_*_amd64.deb
```

apt installs the Qt packages Sysquill needs.

### From source

```bash
git clone https://github.com/narl3yyy-svg/Sysquill.git
cd Sysquill
./install.sh
```

`install.sh` installs any missing build tools, builds Sysquill as a `.deb`, and installs it
with apt. Run it as your normal user; it asks for your password when needed.

| Command | What it does |
|---|---|
| `./install.sh` | Install missing build tools, build, and install |
| `./install.sh --skip-deps` | Build and install without checking the build tools |
| `./install.sh --uninstall` | Remove Sysquill |

**Update** from the folder you cloned into, then restart Sysquill:

```bash
git pull && ./install.sh
```

**Uninstall** with `./install.sh --uninstall`, or `sudo apt remove sysquill` from anywhere.

## Usage

Open **Sysquill** from the application launcher (search "Sysquill" or "task manager"), or run:

```bash
sysquill
```

| Option | Description |
|---|---|
| `--page <name>` | Open on a page: `overview`, `processes`, `cpu`, `memory`, `disks`, `network`, `gpu`, `sensors` |
| `--unlock` | Ask for administrator access at startup |
| `--dump` | Print every measurement as JSON and exit (useful for bug reports) |
| `--help` | Show all options |

### Tips

- **Hard-drive temperatures** need the `drivetemp` kernel module:
  ```bash
  echo drivetemp | sudo tee /etc/modules-load.d/drivetemp.conf && sudo modprobe drivetemp
  ```
- **CPU %** in the process list is a share of the whole machine: 100 % means every core is busy.
- **Per-process disk I/O** counts all drives together; the Disks page shows which drive a process uses.

## How it works

| Part | Details |
|---|---|
| **UI** | Qt 6 Quick (QML). Uses the KDE desktop style when available and falls back to Fusion elsewhere. |
| **Sampler** | One background thread reads the kernel directly: `/proc/stat`, `/proc/meminfo`, `/proc/<pid>/{stat,io,fd,fdinfo}`, `/proc/diskstats`, `/proc/self/mountinfo`, `/proc/net/dev`, and `/sys/class/{hwmon,drm,powercap}`. |
| **Apps** | Each process is matched to the systemd unit it runs in (`/proc/<pid>/cgroup`); Plasma starts every application in its own unit, and the desktop file with the same id gives its name and icon. |
| **GPU load** | Per-client DRM statistics in `/proc/<pid>/fdinfo`, the same source `nvtop` and `gputop` use. |
| **NVIDIA** | NVML (`libnvidia-ml.so.1`, shipped with the driver), loaded in a separate helper process (`sysquill --nvml-worker`) so CUDA never shares memory with the graphics driver drawing the window. Not needed to build or start Sysquill. |
| **Privileged helper** | Started through `pkexec` only when you unlock; talks to the app over a pipe, one JSON line per request. |
| **Graphs** | Drawn straight into the Qt Quick scene graph (lines and fills as GPU geometry, no painted images), reading their history from fixed-size buffers in C++. |
| **Long runs** | Histories are capped, data from devices that disappear is dropped, pages are built when first opened and skip their work while hidden, and slow details (open files, command lines) are re-read every few seconds instead of every update. Sysquill is checked with AddressSanitizer and LeakSanitizer. |

## Development

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
./build/sysquill                 # run without installing
./scripts/build-deb.sh           # build the .deb into build/
```

Written in C++17 with CMake and packaged with CPack. Every push is built by GitHub Actions,
and tagged versions (`v*`) publish the `.deb` to [Releases](https://github.com/narl3yyy-svg/Sysquill/releases).

## Latest release

**0.2.4** groups the process list by app, with each app's icon and totals and an
**End app** button. **0.2.3** draws the graphs on the GPU so Sysquill uses less CPU, and
**0.2.2** keeps the GPU stats steady instead of jumping between lines.
See the [changelog](CHANGELOG.md) for the full history.

## License

Sysquill is free software, licensed under the [GNU General Public License v3.0 or later](LICENSE).
