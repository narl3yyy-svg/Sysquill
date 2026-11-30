// SPDX-License-Identifier: GPL-3.0-or-later
// NVIDIA's proprietary and open kernel drivers don't report GPU load through
// DRM fdinfo or sysfs. Their numbers come from NVML (libnvidia-ml.so.1, the
// library nvidia-smi uses), which ships with the driver. It is loaded at run
// time so Sysquill builds and runs without it.
//
// NVML is never loaded into the window's process. nvmlInit also loads
// libcuda and starts CUDA threads, and next to the NVIDIA OpenGL driver that
// draws the window this corrupted memory and crashed Sysquill after a while.
// The readings come from a small child process instead ("sysquill
// --nvml-worker"), which is restarted if it stops answering.
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QString>

class QProcess;

class Nvml
{
public:
    struct Reading {
        bool ok = false;
        QString name;
        double gpuUtil = -1;   // 3D / compute (SM) load, %
        double memUtil = -1;   // memory controller load, %
        double encUtil = -1;
        double decUtil = -1;
        double curMhz = -1;
        double maxMhz = -1;
        double memMhz = -1;
        double powerW = -1;
        double powerLimitW = -1;
        double tempC = -1;
        double fanPct = -1;
        qint64 memUsed = -1;   // bytes
        qint64 memTotal = -1;
        QHash<int, double> procUtil;  // pid -> % (busiest of SM, encode, decode)
        QHash<int, qint64> procMem;   // pid -> bytes, -1 = not reported
    };

    // Client side, used by the sampler thread. Not thread-safe: create and
    // use it on one thread.
    Nvml() = default;
    ~Nvml();
    Nvml(const Nvml &) = delete;
    Nvml &operator=(const Nvml &) = delete;

    bool available();
    QString driverVersion() const { return m_driverVersion; }
    Reading read(const QString &pciSlot);

    // Entry point of the worker process: answers requests on stdin until it
    // closes. Returns the process exit code.
    static int runWorker();

private:
    bool ensureWorker();
    void stopWorker();
    QByteArray request(const QByteArray &line, int timeoutMs);

    QProcess *m_proc = nullptr;
    bool m_absent = false;      // no NVML on this system, don't try again
    bool m_everWorked = false;
    QElapsedTimer m_retry;      // running while waiting to restart a failed worker
    QString m_driverVersion;
};
