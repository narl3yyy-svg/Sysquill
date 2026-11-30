<div align="center">

<img src="data/io.github.narl3yyy_svg.Sysquill.svg" alt="Sysquill" width="128" height="128">

# Sysquill

**A fast, modern system monitor for Linux, built for KDE Plasma.**

[![Build](https://github.com/narl3yyy-svg/Sysquill/actions/workflows/build.yml/badge.svg)](https://github.com/narl3yyy-svg/Sysquill/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/narl3yyy-svg/Sysquill?label=release&cacheSeconds=3600)](https://github.com/narl3yyy-svg/Sysquill/releases/latest)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)
![Qt 6](https://img.shields.io/badge/Qt-6-41cd52?logo=qt&logoColor=white)

[Features](#features) · [What's new](#whats-new) · [Install](#install) · [Usage](#usage) · [How it works](#how-it-works) · [Building](#building-from-source)

</div>

---

Sysquill shows everything your machine is doing in one live view: CPU, memory, every
drive, network, GPU, temperatures and processes. It is a native Qt 6 / QML application,
so it follows your Plasma theme, accent colour, fonts and dark mode automatically, and it
reads `/proc` and `/sys` directly, with no background daemon and no extra tools.

## Features

| Page | What it shows |
|---|---|
| **Overview** | CPU, memory, GPU and network at a glance with CPU and GPU temperatures, free space and temperature of every drive, the busiest processes, and a system summary: motherboard, BIOS, OS, kernel, desktop and Plasma version, processor, memory, graphics cards, displays, installed packages, uptime and boot time. |
| **Processes** | Sortable, searchable table with CPU, memory, disk read/write, GPU, threads, state and full command line. End or force-kill from the toolbar, the context menu or the <kbd>Delete</kbd> key. |
| **CPU** | Total and per-thread usage graphs, clock speeds, package temperature and power, load average, and process and thread counts. |
| **Memory** | Usage history, an in-use / cache / free breakdown, and swap. |
| **Disks** | Every mounted drive with label, UUID, file system, model, HDD/SSD type, capacity, temperature, live throughput, active time, and **which processes have files open on it**. |
| **Network** | Per-interface traffic graphs, totals, link speed, MAC and IP addresses. Virtual interfaces (Docker, bridges, VPNs) are hidden unless you ask for them. |
| **GPU** | NVIDIA, Intel (i915 / xe), AMD and other DRM GPUs, with a picker when there is more than one: busy %, clocks, per-engine load (3D, video decode/encode, video enhance, copy), per-process GPU use, and on NVIDIA also video memory per program, temperature, power, and fan. |
| **Sensors** | All hardware temperatures: CPU, NVMe, chipset, motherboard, Wi-Fi, and hard drives via `drivetemp`. |

Refresh every 0.5, 1, 2 or 5 seconds, or pause at any time.

### Unlock all processes

Linux only lets a normal user see disk and GPU activity of their **own** processes, so
system services show "–" in those columns at first. Click **Unlock all processes** and
authenticate once through the standard polkit dialog. A small helper then runs as root
until Sysquill closes, and you get:

- disk I/O, open files and GPU use for every process
- CPU and iGPU power readings
- the ability to end processes owned by other users

The helper (`/usr/libexec/sysquill/sysquill-helper`) only reads `/proc` and `/sys` and can
only send end, kill, stop and continue signals.

## What's new

### Unreleased

- **Crash fix for NVIDIA systems.** Sysquill could crash after running for a while (hours to
  a day) on computers with an NVIDIA card. Loading NVML into the window's process also
  loaded CUDA next to the NVIDIA OpenGL driver drawing the window, and memory got
  corrupted. NVML now runs in a small separate process (`sysquill --nvml-worker`, started
  and stopped automatically), and if it ever fails it is restarted without affecting the
  window.
- **Half the background work.** Sysquill accidentally ran two copies of its sampler, so
  every reading was taken twice. Only one runs now.
- Fixed a rare crash in the process list when processes exit while it updates.
- **`./install.sh`** builds and installs Sysquill in one step (see [From source](#from-source)).
- **Overview temperatures:** the GPU card shows the GPU temperature next to its clock, like
  the CPU card, and its power draw. The Drives card shows each drive's temperature and the
  hottest drive. Hard disks need the `drivetemp` module for this (see [Tips](#tips)).
- **System summary:** the System card on the Overview now shows the motherboard, BIOS,
  desktop and Plasma version, processor, memory, every graphics card and display,
  installed packages, Qt version, uptime and boot time.
- Drive temperatures also show on the Disks page.

### 0.2.0

- **NVIDIA GPUs now work.** The NVIDIA driver doesn't report load through the kernel
  statistics Sysquill used, so NVIDIA cards showed 0 % and no clocks. Sysquill now reads
  them through NVML (the library `nvidia-smi` uses, installed with the driver):
  graphics, video encode and video decode load, clocks, power and power limit,
  temperature, fan, video memory, and load and video memory per program.
- **More than one GPU.** Every GPU is listed, the discrete card first, with a picker at
  the top of the GPU page. Each GPU only lists the programs that use it, so a laptop or
  desktop with an Intel iGPU and a dedicated card no longer mixes the two.
- The NVIDIA GPU temperature shows on the Sensors page, and the Overview GPU card shows
  video memory and temperature.
- The Intel uncore power reading is only shown for the Intel GPU it belongs to.
- `scripts/build-deb.sh` now works after the source folder is moved or copied.

Files changed for the GPU fix:

| File | Change |
|---|---|
| [`src/nvml.h`](src/nvml.h), [`src/nvml.cpp`](src/nvml.cpp) | New. Loads `libnvidia-ml.so.1` at run time and reads the NVIDIA card. |
| [`src/sampler.cpp`](src/sampler.cpp), [`src/sampler.h`](src/sampler.h) | Finds every GPU, reads NVIDIA cards through NVML and matches programs to the GPU they use. |
| [`src/snapshot.h`](src/snapshot.h) | Holds a list of GPUs, with video memory, temperature, fan, power limit and per-program data. |
| [`src/systemmonitor.cpp`](src/systemmonitor.cpp), [`src/systemmonitor.h`](src/systemmonitor.h) | Gives the UI every GPU (`Sys.gpus`) and the selected one (`Sys.gpu`, `Sys.gpuIndex`). |
| [`qml/GpuPage.qml`](qml/GpuPage.qml) | GPU picker, video memory, temperature, power, fan and a per-program video memory column. |
| [`qml/OverviewPage.qml`](qml/OverviewPage.qml), [`qml/Sidebar.qml`](qml/Sidebar.qml) | Video memory and temperature on the Overview card. |
| [`CMakeLists.txt`](CMakeLists.txt) | Builds the NVML code and links `libdl`. |

## Install

Sysquill needs **Kubuntu / Ubuntu 26.04 or newer** (Qt 6.5+).

### From a release (recommended)

Download the `.deb` from the [latest release](https://github.com/narl3yyy-svg/Sysquill/releases/latest) and install it:

```bash
sudo apt install ./sysquill_*_amd64.deb
```

apt installs the Qt packages Sysquill needs automatically.

> [!NOTE]
> If apt ends with *"Download is performed unsandboxed as root … Permission denied"*, the
> install still succeeded. apt's download user just can't read your home folder.

### From source

```bash
git clone https://github.com/narl3yyy-svg/Sysquill.git
cd Sysquill
./install.sh
```

`install.sh` installs any missing build tools with apt, builds Sysquill as a `.deb` and
installs it with apt, which also pulls in the Qt packages it needs. Run it as your normal
user (not with `sudo`); it asks for your password when it needs it.

| Command | What it does |
|---|---|
| `./install.sh` | Install missing build tools, build, and install |
| `./install.sh --skip-deps` | Build and install without checking the build tools |
| `./install.sh --uninstall` | Remove Sysquill |

**Update** an installed copy (run it in the folder you cloned into). The new version
replaces the old one; close Sysquill first, or restart it afterwards:

```bash
git pull && ./install.sh
```

**Uninstall:**

```bash
./install.sh --uninstall
```

or `sudo apt remove sysquill` from anywhere.

To only build the `.deb` (for example to install it on another computer), run
`./scripts/build-deb.sh`; the package ends up in `build/`.

## Usage

Open **Sysquill** from the application launcher (search "Sysquill" or "task manager"), or
from a terminal:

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
- **CPU %** in the process list is a share of the whole machine, so 100 % means every core is busy.
- **Per-process disk I/O** counts all drives together. The *Disks* page shows which drive a process is using.

## How it works

- **C++17 and Qt 6 Quick**, built with CMake and packaged as a `.deb` with CPack.
- **A background sampler thread** reads the kernel directly: `/proc/stat`, `/proc/meminfo`,
  `/proc/<pid>/{stat,io,fd,fdinfo}`, `/proc/diskstats`, `/proc/self/mountinfo`,
  `/proc/net/dev`, and `/sys/class/{hwmon,drm,powercap}`.
- **GPU engine load** comes from the kernel's per-client DRM statistics in
  `/proc/<pid>/fdinfo`, the same source `nvtop` and `gputop` use.
- **NVIDIA GPUs** are read through NVML (`libnvidia-ml.so.1`, the library behind
  `nvidia-smi`), which comes with the NVIDIA driver. Sysquill does not need it to build or
  start. NVML is loaded in a small child process (`sysquill --nvml-worker`) rather than in
  the window's process, so the CUDA libraries it brings in never share memory with the
  graphics driver drawing the window; readings come back as one JSON line per request.
- **Native look:** Sysquill uses the KDE desktop style when available and falls back to
  Qt's Fusion style elsewhere.

## Building from source

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
./build/sysquill              # run without installing
```

Every push is built by GitHub Actions, and tagged versions (`v*`) publish the `.deb` to
[Releases](https://github.com/narl3yyy-svg/Sysquill/releases).

## License

Sysquill is free software, licensed under the [GNU General Public License v3.0 or later](LICENSE).
