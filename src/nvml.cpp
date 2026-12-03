// SPDX-License-Identifier: GPL-3.0-or-later
#include "nvml.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QProcess>
#include <QVector>

#include <cstdio>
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
struct Api {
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

// Direct use of libnvidia-ml. Only ever runs inside the worker process.
class NvmlLib
{
public:
    bool load();
    QString driverVersion() const { return m_driverVersion; }
    Nvml::Reading read(const QString &pciSlot);

private:
    void *device(const QString &pciSlot);

    Api *m_api = nullptr;
    bool m_tried = false;
    QString m_driverVersion;
    QHash<QString, void *> m_devices;
    struct ProcLoad { double util = 0; qint64 seenMs = 0; };
    QHash<QString, unsigned long long> m_lastSeen;  // pci slot -> last process sample timestamp
    QHash<QString, QHash<int, ProcLoad>> m_procLoad;  // pci slot -> pid -> latest sample
    // Values that don't change (one call for the max clock takes over a
    // millisecond) and the per-program lists, which are asked for every
    // other reading: per-program load keeps its samples for 3 s anyway.
    struct DevCache {
        int reads = 0;
        QString name;
        double maxMhz = -1, powerLimitW = -1;
        QHash<int, qint64> procMem;
    };
    QHash<QString, DevCache> m_cache;  // pci slot -> cache
};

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

bool NvmlLib::load()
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

void *NvmlLib::device(const QString &pciSlot)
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

Nvml::Reading NvmlLib::read(const QString &pciSlot)
{
    Nvml::Reading r;
    if (!load())
        return r;
    const auto d = static_cast<nvmlDevice_t>(device(pciSlot));
    if (!d)
        return r;
    const Api &a = *m_api;
    r.ok = true;
    DevCache &cache = m_cache[pciSlot];
    const bool staticTick = cache.reads % 60 == 0;  // name, max clock, power limit: about once a minute
    const bool procTick = cache.reads % 2 == 0;     // per-program lists: every other reading
    ++cache.reads;

    unsigned int v = 0, period = 0;
    if (staticTick) {
        char name[96] = {};
        if (a.name && a.name(d, name, sizeof name) == NVML_SUCCESS)
            cache.name = QString::fromLatin1(name);
        if (a.maxClock && a.maxClock(d, NVML_CLOCK_GRAPHICS, &v) == NVML_SUCCESS)
            cache.maxMhz = v;
        if (a.powerLimit && a.powerLimit(d, &v) == NVML_SUCCESS)
            cache.powerLimitW = v / 1000.0;
    }
    r.name = cache.name;
    r.maxMhz = cache.maxMhz;
    r.powerLimitW = cache.powerLimitW;

    nvmlUtilization_t u{};
    if (a.utilization && a.utilization(d, &u) == NVML_SUCCESS) {
        r.gpuUtil = u.gpu;
        r.memUtil = u.memory;
    }
    if (a.encoder && a.encoder(d, &v, &period) == NVML_SUCCESS)
        r.encUtil = v;
    if (a.decoder && a.decoder(d, &v, &period) == NVML_SUCCESS)
        r.decUtil = v;
    if (a.clock && a.clock(d, NVML_CLOCK_GRAPHICS, &v) == NVML_SUCCESS)
        r.curMhz = v;
    if (a.clock && a.clock(d, NVML_CLOCK_MEM, &v) == NVML_SUCCESS)
        r.memMhz = v;
    if (a.power && a.power(d, &v) == NVML_SUCCESS)
        r.powerW = v / 1000.0;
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
    if (procTick) {
        listProcs(a.graphicsProcs);
        listProcs(a.computeProcs);
        cache.procMem = r.procMem;
    } else {
        r.procMem = cache.procMem;
    }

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
        // On the other readings the samples kept from the last call are reported
        const nvmlReturn_t rc = procTick ? a.procUtil(d, nullptr, &count, last) : NVML_ERROR_INSUFFICIENT_SIZE;
        if (procTick && (rc == NVML_ERROR_INSUFFICIENT_SIZE || rc == NVML_SUCCESS) && count > 0) {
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

} // namespace

// ---------------------------------------------------------------------------
// Transport between worker and client: one compact JSON object per line.

static QJsonObject encode(const Nvml::Reading &r)
{
    QJsonObject procUtil, procMem;
    for (auto it = r.procUtil.constBegin(); it != r.procUtil.constEnd(); ++it)
        procUtil.insert(QString::number(it.key()), it.value());
    for (auto it = r.procMem.constBegin(); it != r.procMem.constEnd(); ++it)
        procMem.insert(QString::number(it.key()), double(it.value()));
    return {
        {QStringLiteral("ok"), r.ok},
        {QStringLiteral("name"), r.name},
        {QStringLiteral("gpu"), r.gpuUtil},
        {QStringLiteral("mem"), r.memUtil},
        {QStringLiteral("enc"), r.encUtil},
        {QStringLiteral("dec"), r.decUtil},
        {QStringLiteral("mhz"), r.curMhz},
        {QStringLiteral("maxMhz"), r.maxMhz},
        {QStringLiteral("memMhz"), r.memMhz},
        {QStringLiteral("w"), r.powerW},
        {QStringLiteral("wLimit"), r.powerLimitW},
        {QStringLiteral("temp"), r.tempC},
        {QStringLiteral("fan"), r.fanPct},
        {QStringLiteral("memUsed"), double(r.memUsed)},
        {QStringLiteral("memTotal"), double(r.memTotal)},
        {QStringLiteral("procUtil"), procUtil},
        {QStringLiteral("procMem"), procMem},
    };
}

static Nvml::Reading decode(const QJsonObject &o)
{
    Nvml::Reading r;
    r.ok = o.value(QStringLiteral("ok")).toBool();
    if (!r.ok)
        return r;
    auto num = [&o](const char *k) { return o.value(QLatin1String(k)).toDouble(-1); };
    r.name = o.value(QStringLiteral("name")).toString();
    r.gpuUtil = num("gpu");
    r.memUtil = num("mem");
    r.encUtil = num("enc");
    r.decUtil = num("dec");
    r.curMhz = num("mhz");
    r.maxMhz = num("maxMhz");
    r.memMhz = num("memMhz");
    r.powerW = num("w");
    r.powerLimitW = num("wLimit");
    r.tempC = num("temp");
    r.fanPct = num("fan");
    r.memUsed = qint64(num("memUsed"));
    r.memTotal = qint64(num("memTotal"));
    const QJsonObject pu = o.value(QStringLiteral("procUtil")).toObject();
    for (auto it = pu.constBegin(); it != pu.constEnd(); ++it)
        r.procUtil.insert(it.key().toInt(), it.value().toDouble());
    const QJsonObject pm = o.value(QStringLiteral("procMem")).toObject();
    for (auto it = pm.constBegin(); it != pm.constEnd(); ++it)
        r.procMem.insert(it.key().toInt(), qint64(it.value().toDouble(-1)));
    return r;
}

static void writeLine(const QJsonObject &o)
{
    const QByteArray out = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    fwrite(out.constData(), 1, size_t(out.size()), stdout);
    fflush(stdout);
}

// ---------------------------------------------------------------------------
// Worker process

int Nvml::runWorker()
{
    NvmlLib lib;
    const bool ok = lib.load();
    writeLine({{QStringLiteral("ok"), ok}, {QStringLiteral("driver"), lib.driverVersion()}});
    if (!ok)
        return 1;
    char buf[512];
    while (fgets(buf, sizeof buf, stdin)) {
        const QByteArray line = QByteArray(buf).trimmed();
        if (line.startsWith("read "))
            writeLine(encode(lib.read(QString::fromLatin1(line.mid(5)))));
        else if (line == "quit")
            break;
        else
            writeLine({{QStringLiteral("ok"), false}});
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Client

namespace {
constexpr int RetryDelayMs = 10000;
}

Nvml::~Nvml()
{
    stopWorker();
}

void Nvml::stopWorker()
{
    if (!m_proc)
        return;
    if (m_proc->state() == QProcess::Running) {
        m_proc->write("quit\n");
        m_proc->closeWriteChannel();
        if (!m_proc->waitForFinished(500)) {
            m_proc->kill();
            m_proc->waitForFinished(500);
        }
    }
    delete m_proc;
    m_proc = nullptr;
}

bool Nvml::ensureWorker()
{
    if (m_absent)
        return false;
    if (m_proc && m_proc->state() == QProcess::Running)
        return true;
    stopWorker();
    if (m_retry.isValid() && m_retry.elapsed() < RetryDelayMs)
        return false;
    m_retry.invalidate();

    m_proc = new QProcess;
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
    m_proc->setStandardErrorFile(QProcess::nullDevice());
    m_proc->start(QCoreApplication::applicationFilePath(), {QStringLiteral("--nvml-worker")});
    // nvmlInit can take a few seconds while the driver wakes the GPU up
    const QJsonObject hello = QJsonDocument::fromJson(request({}, 10000)).object();
    if (!hello.value(QStringLiteral("ok")).toBool()) {
        // The worker ran and found no usable NVML: nothing to retry. If it
        // never answered, try again later.
        if (hello.contains(QStringLiteral("ok")) && !m_everWorked)
            m_absent = true;
        stopWorker();
        m_retry.start();
        return false;
    }
    m_everWorked = true;
    m_driverVersion = hello.value(QStringLiteral("driver")).toString();
    return true;
}

// Sends one request line (none for the greeting) and waits for one line back.
QByteArray Nvml::request(const QByteArray &line, int timeoutMs)
{
    if (!m_proc)
        return {};
    if (!line.isEmpty())
        m_proc->write(line + '\n');
    QElapsedTimer t;
    t.start();
    while (!m_proc->canReadLine()) {
        const int remaining = timeoutMs - int(t.elapsed());
        if (remaining <= 0 || m_proc->state() == QProcess::NotRunning || !m_proc->waitForReadyRead(remaining))
            return {};
    }
    return m_proc->readLine().trimmed();
}

bool Nvml::available()
{
    return ensureWorker();
}

Nvml::Reading Nvml::read(const QString &pciSlot)
{
    if (!ensureWorker())
        return {};
    const QByteArray reply = request("read " + pciSlot.toLatin1(), 3000);
    const QJsonDocument doc = QJsonDocument::fromJson(reply);
    if (!doc.isObject()) {
        // Hung or crashed: drop it and start a fresh one after a pause
        stopWorker();
        m_retry.start();
        return {};
    }
    return decode(doc.object());
}
