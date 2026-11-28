// SPDX-License-Identifier: GPL-3.0-or-later
// NVIDIA's proprietary and open kernel drivers don't report GPU load through
// DRM fdinfo or sysfs. Their numbers come from NVML (libnvidia-ml.so.1, the
// library nvidia-smi uses), which ships with the driver. It is loaded at run
// time so Sysquill builds and runs without it.
#pragma once

#include <QHash>
#include <QString>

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

    static Nvml &instance();

    bool available();
    QString driverVersion();
    Reading read(const QString &pciSlot);

private:
    Nvml() = default;
    Nvml(const Nvml &) = delete;
    bool load();
    void *device(const QString &pciSlot);

    struct Api;
    Api *m_api = nullptr;
    bool m_tried = false;
    QString m_driverVersion;
    QHash<QString, void *> m_devices;
    struct ProcLoad { double util = 0; qint64 seenMs = 0; };
    QHash<QString, unsigned long long> m_lastSeen;  // pci slot -> last process sample timestamp
    QHash<QString, QHash<int, ProcLoad>> m_procLoad;  // pci slot -> pid -> latest sample
};
