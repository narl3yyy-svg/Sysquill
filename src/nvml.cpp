// SPDX-License-Identifier: GPL-3.0-or-later
#include "nvml.h"

#include <QDateTime>
#include <QList>
#include <QVector>

#include <dlfcn.h>

namespace {
// The few NVML types and constants used here (from nvml.h, stable ABI).
using nvmlReturn_t = int;
using nvmlDevice_t = struct nvmlDevice_st *;
constexpr nvmlReturn_t NVML_SUCCESS = 0;
constexpr nvmlReturn_t NVML_ERROR_INSUFFICIENT_SIZE = 7;
constexpr int NVML_CLOCK_GRAPHICS = 0;
constexpr int NVML_CLOCK_MEM = 2;
constexpr int NVML_TEMPERATURE_GPU = 0;
constexpr unsigned long long NVML_VALUE_NOT_AVAILABLE = ~0ULL;

struct nvmlUtilization_t { unsigned int gpu, memory; };
struct nvmlMemory_t { unsigned long long total, free, used; };
struct nvmlProcessUtilizationSample_t {
    unsigned int pid;
    unsigned long long timeStamp;
    unsigned int smUtil, memUtil, encUtil, decUtil;
};
struct nvmlProcessInfo_t {  // layout shared by the _v2 and _v3 calls
    unsigned int pid;
    unsigned long long usedGpuMemory;
    unsigned int gpuInstanceId, computeInstanceId;
};
} // namespace

struct Nvml::Api {
    void *lib = nullptr;
    nvmlReturn_t (*init)() = nullptr;
    nvmlReturn_t (*driverVersion)(char *, unsigned int) = nullptr;
    nvmlReturn_t (*byBusId)(const char *, nvmlDevice_t *) = nullptr;
    nvmlReturn_t (*name)(nvmlDevice_t, char *, unsigned int) = nullptr;
    nvmlReturn_t (*utilization)(nvmlDevice_t, nvmlUtilization_t *) = nullptr;
    nvmlReturn_t (*encoder)(nvmlDevice_t, unsigned int *, unsigned int *) = nullptr;
    nvmlReturn_t (*decoder)(nvmlDevice_t, unsigned int *, unsigned int *) = nullptr;
    nvmlReturn_t (*clock)(nvmlDevice_t, int, unsigned int *) = nullptr;
    nvmlReturn_t (*maxClock)(nvmlDevice_t, int, unsigned int *) = nullptr;
    nvmlReturn_t (*power)(nvmlDevice_t, unsigned int *) = nullptr;
    nvmlReturn_t (*powerLimit)(nvmlDevice_t, unsigned int *) = nullptr;
    nvmlReturn_t (*temperature)(nvmlDevice_t, int, unsigned int *) = nullptr;
    nvmlReturn_t (*fan)(nvmlDevice_t, unsigned int *) = nullptr;
    nvmlReturn_t (*memory)(nvmlDevice_t, nvmlMemory_t *) = nullptr;
    nvmlReturn_t (*procUtil)(nvmlDevice_t, nvmlProcessUtilizationSample_t *, unsigned int *, unsigned long long) = nullptr;
    nvmlReturn_t (*graphicsProcs)(nvmlDevice_t, unsigned int *, nvmlProcessInfo_t *) = nullptr;
    nvmlReturn_t (*computeProcs)(nvmlDevice_t, unsigned int *, nvmlProcessInfo_t *) = nullptr;
};

Nvml &Nvml::instance()
{
    static Nvml n;
    return n;
}

template<typename F>
static void bind(void *lib, F &fn, std::initializer_list<const char *> names)
{
    for (const char *n : names) {
        if (void *p = dlsym(lib, n)) {
            fn = reinterpret_cast<F>(p);
            return;
        }
    }
}

bool Nvml::load()
{
    if (m_tried)
        return m_api != nullptr;
    m_tried = true;
    void *lib = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib)
        return false;
    auto *a = new Api;
    a->lib = lib;
    bind(lib, a->init, {"nvmlInit_v2", "nvmlInit"});
    bind(lib, a->driverVersion, {"nvmlSystemGetDriverVersion"});
    bind(lib, a->byBusId, {"nvmlDeviceGetHandleByPciBusId_v2", "nvmlDeviceGetHandleByPciBusId"});
    bind(lib, a->name, {"nvmlDeviceGetName"});
    bind(lib, a->utilization, {"nvmlDeviceGetUtilizationRates"});
    bind(lib, a->encoder, {"nvmlDeviceGetEncoderUtilization"});
    bind(lib, a->decoder, {"nvmlDeviceGetDecoderUtilization"});
    bind(lib, a->clock, {"nvmlDeviceGetClockInfo"});
    bind(lib, a->maxClock, {"nvmlDeviceGetMaxClockInfo"});
    bind(lib, a->power, {"nvmlDeviceGetPowerUsage"});
    bind(lib, a->powerLimit, {"nvmlDeviceGetEnforcedPowerLimit"});
    bind(lib, a->temperature, {"nvmlDeviceGetTemperature"});
    bind(lib, a->fan, {"nvmlDeviceGetFanSpeed"});
    bind(lib, a->memory, {"nvmlDeviceGetMemoryInfo"});
    bind(lib, a->procUtil, {"nvmlDeviceGetProcessUtilization"});
    bind(lib, a->graphicsProcs, {"nvmlDeviceGetGraphicsRunningProcesses_v3", "nvmlDeviceGetGraphicsRunningProcesses_v2"});
    bind(lib, a->computeProcs, {"nvmlDeviceGetComputeRunningProcesses_v3", "nvmlDeviceGetComputeRunningProcesses_v2"});
    if (!a->init || !a->byBusId || a->init() != NVML_SUCCESS) {
        dlclose(lib);
        delete a;
        return false;
    }
    m_api = a;
    char buf[96] = {};
    if (a->driverVersion && a->driverVersion(buf, sizeof buf) == NVML_SUCCESS)
        m_driverVersion = QString::fromLatin1(buf);
    return true;
}

bool Nvml::available()
{
    return load();
}

QString Nvml::driverVersion()
{
    load();
    return m_driverVersion;
}

void *Nvml::device(const QString &pciSlot)
{
    auto it = m_devices.constFind(pciSlot);
    if (it != m_devices.constEnd())
        return it.value();
    nvmlDevice_t d = nullptr;
    if (m_api->byBusId(pciSlot.toLatin1().constData(), &d) != NVML_SUCCESS)
        d = nullptr;
    m_devices.insert(pciSlot, d);
    return d;
}

Nvml::Reading Nvml::read(const QString &pciSlot)
{
    Reading r;
    if (!load())
        return r;
    const auto d = static_cast<nvmlDevice_t>(device(pciSlot));
    if (!d)
        return r;
    const Api &a = *m_api;
    r.ok = true;

    char name[96] = {};
    if (a.name && a.name(d, name, sizeof name) == NVML_SUCCESS)
        r.name = QString::fromLatin1(name);

    nvmlUtilization_t u{};
    if (a.utilization && a.utilization(d, &u) == NVML_SUCCESS) {
        r.gpuUtil = u.gpu;
        r.memUtil = u.memory;
    }
    unsigned int v = 0, period = 0;
    if (a.encoder && a.encoder(d, &v, &period) == NVML_SUCCESS)
        r.encUtil = v;
    if (a.decoder && a.decoder(d, &v, &period) == NVML_SUCCESS)
        r.decUtil = v;
    if (a.clock && a.clock(d, NVML_CLOCK_GRAPHICS, &v) == NVML_SUCCESS)
        r.curMhz = v;
    if (a.clock && a.clock(d, NVML_CLOCK_MEM, &v) == NVML_SUCCESS)
        r.memMhz = v;
    if (a.maxClock && a.maxClock(d, NVML_CLOCK_GRAPHICS, &v) == NVML_SUCCESS)
        r.maxMhz = v;
    if (a.power && a.power(d, &v) == NVML_SUCCESS)
        r.powerW = v / 1000.0;
    if (a.powerLimit && a.powerLimit(d, &v) == NVML_SUCCESS)
        r.powerLimitW = v / 1000.0;
    if (a.temperature && a.temperature(d, NVML_TEMPERATURE_GPU, &v) == NVML_SUCCESS)
        r.tempC = v;
    if (a.fan && a.fan(d, &v) == NVML_SUCCESS)
        r.fanPct = v;
    nvmlMemory_t m{};
    if (a.memory && a.memory(d, &m) == NVML_SUCCESS) {
        r.memUsed = qint64(m.used);
        r.memTotal = qint64(m.total);
    }

    // Programs with a context on the GPU, and their video memory
    auto listProcs = [&](decltype(a.graphicsProcs) fn) {
        if (!fn)
            return;
        unsigned int count = 0;
        nvmlReturn_t rc = fn(d, &count, nullptr);
        if (rc != NVML_ERROR_INSUFFICIENT_SIZE && rc != NVML_SUCCESS)
            return;
        if (count == 0)
            return;
        QVector<nvmlProcessInfo_t> buf(int(count) + 16);
        count = unsigned(buf.size());
        if (fn(d, &count, buf.data()) != NVML_SUCCESS)
            return;
        for (unsigned int i = 0; i < count; ++i) {
            const qint64 bytes = buf[i].usedGpuMemory == NVML_VALUE_NOT_AVAILABLE ? -1 : qint64(buf[i].usedGpuMemory);
            const int pid = int(buf[i].pid);
            r.procMem[pid] = qMax(r.procMem.value(pid, -1), bytes);
        }
    };
    listProcs(a.graphicsProcs);
    listProcs(a.computeProcs);

    // Per-program load. The driver adds a sample for a process only while it
    // keeps the GPU busy, and less often for short bursts, so the latest
    // sample of each program is kept for a few seconds instead of dropping to
    // zero between samples.
    if (a.procUtil) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        unsigned long long &last = m_lastSeen[pciSlot];
        if (last == 0)  // the first call would return samples from long ago
            last = (unsigned long long)(nowMs - 2000) * 1000ULL;
        QHash<int, ProcLoad> &loads = m_procLoad[pciSlot];
        unsigned int count = 0;
        nvmlReturn_t rc = a.procUtil(d, nullptr, &count, last);
        if ((rc == NVML_ERROR_INSUFFICIENT_SIZE || rc == NVML_SUCCESS) && count > 0) {
            QVector<nvmlProcessUtilizationSample_t> buf(int(count) + 16);
            count = unsigned(buf.size());
            if (a.procUtil(d, buf.data(), &count, last) == NVML_SUCCESS) {
                unsigned long long newest = last;
                QHash<int, unsigned long long> newestPerPid;
                for (unsigned int i = 0; i < count; ++i) {
                    const auto &smp = buf[i];
                    if (smp.timeStamp <= last || smp.timeStamp < newestPerPid.value(int(smp.pid)))
                        continue;
                    newest = qMax(newest, smp.timeStamp);
                    newestPerPid.insert(int(smp.pid), smp.timeStamp);
                    // unused counters read back as large values on some drivers
                    auto pct = [](unsigned int x) { return x <= 100 ? double(x) : 0.0; };
                    loads[int(smp.pid)] = {qMax(pct(smp.smUtil), qMax(pct(smp.encUtil), pct(smp.decUtil))), nowMs};
                }
                last = newest;
            }
        }
        for (auto it = loads.begin(); it != loads.end();) {
            if (nowMs - it->seenMs > 3000) {
                it = loads.erase(it);
            } else {
                r.procUtil.insert(it.key(), it->util);
                ++it;
            }
        }
    }
    return r;
}
