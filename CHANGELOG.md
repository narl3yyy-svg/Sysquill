# Changelog

All notable changes to Sysquill. Versions follow [semantic versioning](https://semver.org).
Downloads are on the [releases page](https://github.com/narl3yyy-svg/Sysquill/releases).

## 0.2.5 — 2026-12-02

### Improved
- **About half the CPU and less memory.** Side by side with 0.2.4 under the same load,
  Sysquill and its NVIDIA helper together use about 45% less CPU, and the heap is 37%
  smaller on the Overview (85 → 54 MB) and 20% smaller on the Processes page.
- The list of each process's open files (the slowest thing Sysquill reads) is walked
  every 5 seconds instead of every update; I/O and GPU counters are still read every
  update. The command line and user of each process are kept the same way.
- Pages are built the first time they are opened instead of all at startup.
- The NVIDIA helper reads the values that don't change (name, maximum clock, power limit)
  about once a minute, and the per-program lists every other update.
- Sorting the process list compares the values directly instead of through temporary
  objects.

### Fixed
- The sampler and everything it held were never freed when Sysquill closed, and the
  NVIDIA helper was not told to stop. Sampling now stops cleanly while the application
  is quitting; a leak checker reports nothing left behind.

## 0.2.4 — 2026-12-01

### Added
- **Processes grouped by app.** The process list shows one row per application with the
  totals of its processes (CPU, memory, disk, GPU, threads) and its icon; click the arrow
  or double-click to see the processes inside. Applications are recognised by the systemd
  unit Plasma starts them in, so helpers, renderers and a terminal's shells count towards
  the app that started them. Services group by their unit. Search opens the apps that
  have matching processes.
- **End app** ends every process of an application at once.
- **Group by app** can be switched off for the flat list, and Sysquill remembers the
  choice. The flat list now shows each process's app icon too.

## 0.2.3 — 2026-12-01

### Improved
- **Graphs are drawn on the GPU.** Each graph used to be painted into an image on the
  CPU and uploaded as a new texture every second. They are now built from a few hundred
  vertices in the Qt Quick scene graph, with the same antialiased lines and fading fill.
- **Graph data stays in C++.** The history behind every graph lives in one store of
  fixed-size buffers that the graphs read directly, instead of being copied into new QML
  lists on every update.

## 0.2.2 — 2026-11-29

### Fixed
- The GPU stats no longer jump around. The row reflowed whenever a value changed width
  (for example a clock going from 585 MHz to 1.86 GHz), which pushed the PCI slot back and
  forth between the end of the row and the next line. Every stat now keeps a steady width,
  and the PCI slot sits on its own line under **Busy**. The same applies to the stat rows on
  the CPU, Memory and Disks pages.
- Clocks no longer flash `-2147483648 MHz` for a moment before the first reading arrives.

### Improved for long runs
- Graph histories of drives and network interfaces that disappear (USB drives, container
  and VPN interfaces) are now dropped instead of being kept forever.
- The process list only re-sorts while the Processes page is open.
- Graphs on pages that aren't shown skip their work until the page is opened.

## 0.2.1 — 2026-11-29

### Fixed
- **Crash on NVIDIA systems after running for a while.** Loading NVML into the window's
  process also loaded CUDA next to the NVIDIA OpenGL driver that draws the window, and
  memory got corrupted. NVML now runs in a small helper process
  (`sysquill --nvml-worker`, started and stopped automatically), which is restarted if it
  ever fails without affecting the window.
- Sysquill ran two copies of its sampler, so every reading was taken twice. Only one runs
  now, halving the background work.
- A rare crash in the process list when processes exit during an update.

### Added
- `install.sh` builds and installs Sysquill in one step.
- GPU temperature and power draw on the Overview GPU card.
- Drive temperatures on the Overview and Disks pages, with the hottest drive in the Drives
  card header.
- A fuller system summary on the Overview: motherboard, BIOS, desktop and Plasma version,
  processor, memory, every graphics card and display, installed packages, Qt version,
  uptime and boot time.

## 0.2.0 — 2026-11-27

### Added
- **NVIDIA GPUs.** Load, video encode and decode, clocks, power and power limit,
  temperature, fan, video memory, and per-program load and video memory, read through NVML
  (the library behind `nvidia-smi`).
- **More than one GPU.** Every GPU is listed, the discrete card first, with a picker on the
  GPU page. Each GPU lists only the programs that use it.
- NVIDIA GPU temperature on the Sensors page; video memory and temperature on the Overview.

### Fixed
- The Intel uncore power reading only shows for the Intel GPU it belongs to.
- `scripts/build-deb.sh` works after the source folder is moved or copied.

## 0.1.0 — 2026-11-10

First release: Overview, Processes, CPU, Memory, Disks, Network, GPU and Sensors pages,
ending processes, and the optional polkit helper that shows every user's processes.
