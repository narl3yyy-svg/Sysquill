// SPDX-License-Identifier: GPL-3.0-or-later
#include "systemmonitor.h"
#include "format.h"
#include "procscan.h"
#include "sampler.h"
#include "history.h"

#include <QDate>
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QProcess>
#include <QScreen>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSet>
#include <QSysInfo>
#include <QThread>

#include <algorithm>
#include <csignal>
#include <unistd.h>

SystemMonitor *SystemMonitor::s_instance = nullptr;

namespace {
QString chipTitle(const QString &chip)
{
    if (chip == QLatin1String("coretemp") || chip == QLatin1String("k10temp") || chip == QLatin1String("zenpower"))
        return QStringLiteral("CPU");
    if (chip == QLatin1String("nvme"))
        return QStringLiteral("NVMe drive");
    if (chip == QLatin1String("drivetemp"))
        return QStringLiteral("Drive");
    if (chip == QLatin1String("acpitz"))
        return QStringLiteral("ACPI thermal zone");
    if (chip.startsWith(QLatin1String("pch_")))
        return QStringLiteral("Chipset");
    if (chip.startsWith(QLatin1String("iwlwifi")))
        return QStringLiteral("Wi-Fi");
    if (chip == QLatin1String("amdgpu") || chip == QLatin1String("i915") || chip == QLatin1String("xe")
        || chip == QLatin1String("nouveau") || chip == QLatin1String("nvidia"))
        return QStringLiteral("GPU");
    static const QRegularExpression superIo(QStringLiteral("^(it8\\d|nct6|f71|w83|asus|dell_smm|thinkpad)"));
    if (superIo.match(chip).hasMatch())
        return QStringLiteral("Motherboard");
    if (chip.startsWith(QLatin1String("r8169")) || chip.startsWith(QLatin1String("igc")))
        return QStringLiteral("Network adapter");
    return chip;
}

QString dmi(const char *field)
{
    return QString::fromUtf8(procscan::readText(QStringLiteral("/sys/class/dmi/id/") + QLatin1String(field))).simplified();
}

QString shortVendor(QString v)
{
    static const QList<QPair<const char *, const char *>> known = {
        {"ASUSTeK", "ASUS"}, {"Micro-Star", "MSI"}, {"Gigabyte", "Gigabyte"}, {"ASRock", "ASRock"},
        {"Hewlett-Packard", "HP"}, {"American Megatrends", "American Megatrends"}, {"Dell", "Dell"},
        {"LENOVO", "Lenovo"}, {"Framework", "Framework"}};
    for (const auto &k : known)
        if (v.startsWith(QLatin1String(k.first), Qt::CaseInsensitive))
            return QLatin1String(k.second);
    static const QRegularExpression tail(QStringLiteral("[ ,]*(Inc\\.?|Co\\.,? ?Ltd\\.?|Corporation|Corp\\.?|International|Ltd\\.?)$"),
                                         QRegularExpression::CaseInsensitiveOption);
    for (int i = 0; i < 3; ++i)
        v.remove(tail);
    return v.trimmed();
}

bool placeholder(const QString &v)
{
    static const QStringList junk = {QStringLiteral("System Product Name"), QStringLiteral("To Be Filled By O.E.M."),
                                     QStringLiteral("Default string"), QStringLiteral("System manufacturer"),
                                     QStringLiteral("Not Applicable"), QStringLiteral("None"), QStringLiteral("O.E.M.")};
    return v.isEmpty() || junk.contains(v, Qt::CaseInsensitive);
}

int countEntries(const QString &dir, const QStringList &filter = {})
{
    return int(QDir(dir).entryList(filter, QDir::AllEntries | QDir::NoDotAndDotDot).size());
}

QString engineLabel(const QString &e)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("render"), QStringLiteral("Render / 3D")},
        {QStringLiteral("rcs"), QStringLiteral("Render / 3D")},
        {QStringLiteral("gfx"), QStringLiteral("Graphics")},
        {QStringLiteral("video"), QStringLiteral("Video (decode / encode)")},
        {QStringLiteral("vcs"), QStringLiteral("Video (decode / encode)")},
        {QStringLiteral("video-enhance"), QStringLiteral("Video enhance")},
        {QStringLiteral("vecs"), QStringLiteral("Video enhance")},
        {QStringLiteral("copy"), QStringLiteral("Copy / blitter")},
        {QStringLiteral("bcs"), QStringLiteral("Copy / blitter")},
        {QStringLiteral("compute"), QStringLiteral("Compute")},
        {QStringLiteral("ccs"), QStringLiteral("Compute")},
        {QStringLiteral("dec"), QStringLiteral("Video decode")},
        {QStringLiteral("enc"), QStringLiteral("Video encode")},
    };
    return names.value(e, e);
}

QVariant stripHistory(const QVariant &v)
{
    if (v.typeId() == QMetaType::QVariantMap) {
        QVariantMap m = v.toMap();
        for (auto it = m.begin(); it != m.end();) {
            if (it.key().contains(QLatin1String("istory")))
                it = m.erase(it);
            else {
                it.value() = stripHistory(it.value());
                ++it;
            }
        }
        return m;
    }
    if (v.typeId() == QMetaType::QVariantList) {
        QVariantList l = v.toList();
        for (QVariant &x : l)
            x = stripHistory(x);
        return l;
    }
    return v;
}
} // namespace

SystemMonitor::SystemMonitor(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
    m_history = new HistoryStore(this);
    qRegisterMetaType<Snapshot>();
    readStaticInfo();

    m_model = new ProcessModel(this);
    m_proxy = new ProcessProxy(this);
    m_proxy->setSourceModel(m_model);
    m_apps = new AppModel(m_proxy, this);

    m_thread = new QThread(this);
    m_thread->setObjectName(QStringLiteral("sysquill-sampler"));
    m_sampler = new Sampler;
    m_sampler->moveToThread(m_thread);
    connect(m_thread, &QThread::started, m_sampler, &Sampler::start);
    connect(m_sampler, &Sampler::snapshotReady, this, &SystemMonitor::onSnapshot);
    connect(m_sampler, &Sampler::helperStateChanged, this, [this](const QString &st, const QString &msg) {
        m_helperState = st;
        m_helperMessage = msg;
        Q_EMIT helperChanged();
    });
    connect(m_sampler, &Sampler::killResult, this, &SystemMonitor::killFinished);
    // Stop sampling while the event loops still run: by the time the
    // application object deletes this monitor, Qt no longer delivers calls
    // to other threads, and the sampler would be left behind
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &SystemMonitor::shutdown);
    m_thread->start();
}

SystemMonitor::~SystemMonitor()
{
    shutdown();
    if (s_instance == this)
        s_instance = nullptr;
}

void SystemMonitor::shutdown()
{
    if (!m_sampler)
        return;
    // Delete the sampler on its own thread, where its timer and child
    // processes live, then stop the thread
    disconnect(m_sampler, nullptr, this, nullptr);
    if (m_thread->isRunning()) {
        QMetaObject::invokeMethod(m_sampler, [s = m_sampler] {
            s->stopHelper();
            delete s;
        }, Qt::BlockingQueuedConnection);
        m_thread->quit();
        m_thread->wait();
    } else {
        delete m_sampler;
    }
    m_sampler = nullptr;
}

SystemMonitor *SystemMonitor::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance)
        s_instance = new SystemMonitor(nullptr);
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString SystemMonitor::version() const
{
    return QStringLiteral(SYSQUILL_VERSION);
}

void SystemMonitor::readStaticInfo()
{
    m_hostname = QSysInfo::machineHostName();
    m_osName = QSysInfo::prettyProductName();
    m_kernel = QSysInfo::kernelVersion();
    m_logicalCpus = int(qMax(1L, sysconf(_SC_NPROCESSORS_ONLN)));

    QSet<QString> cores;
    QString physId;
    for (const QByteArray &line : procscan::slurp("/proc/cpuinfo").split('\n')) {
        const int c = line.indexOf(':');
        if (c < 0)
            continue;
        const QByteArray k = line.left(c).trimmed();
        const QString v = QString::fromUtf8(line.mid(c + 1).trimmed());
        if (k == "model name" && m_cpuModel.isEmpty())
            m_cpuModel = v;
        else if (k == "physical id")
            physId = v;
        else if (k == "core id")
            cores.insert(physId + QLatin1Char(':') + v);
    }
    m_cpuModel.remove(QStringLiteral("(R)")).remove(QStringLiteral("(TM)"));
    m_cpuModel = m_cpuModel.simplified();
    if (m_cpuModel.isEmpty())
        m_cpuModel = QSysInfo::currentCpuArchitecture();
    m_physicalCores = cores.isEmpty() ? m_logicalCpus : int(cores.size());

    const quint64 khz = procscan::readText(QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq")).toULongLong();
    if (khz > 0)
        m_cpuMaxMhz = double(khz) / 1000.0;

    // Computer, board and firmware (readable without root)
    const QString sysVendor = dmi("sys_vendor"), product = dmi("product_name"), family = dmi("product_version");
    if (!placeholder(product))
        m_computer = (placeholder(sysVendor) ? QString() : shortVendor(sysVendor) + QLatin1Char(' ')) + product
                     + (placeholder(family) || product.contains(family) ? QString() : QStringLiteral(" (") + family + QLatin1Char(')'));
    const QString boardVendor = dmi("board_vendor"), boardName = dmi("board_name");
    if (!placeholder(boardName))
        m_board = (placeholder(boardVendor) ? QString() : shortVendor(boardVendor) + QLatin1Char(' ')) + boardName;
    const QString biosVendor = dmi("bios_vendor"), biosVersion = dmi("bios_version");
    if (!biosVersion.isEmpty()) {
        const QDate date = QDate::fromString(dmi("bios_date"), QStringLiteral("MM/dd/yyyy"));
        m_bios = (biosVendor.isEmpty() ? QString() : shortVendor(biosVendor) + QLatin1Char(' ')) + biosVersion
                 + (date.isValid() ? QStringLiteral(" (") + date.toString(Qt::ISODate) + QLatin1Char(')') : QString());
    }

    for (const QByteArray &line : procscan::slurp("/proc/meminfo", 4096).split('\n')) {
        if (line.startsWith("MemTotal:")) {
            m_memTotal = line.mid(9).trimmed().split(' ').value(0).toDouble() * 1024.0;
            break;
        }
    }

    // Desktop session; Plasma's version needs plasmashell, so ask it in the background
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':')).value(0);
    QString session = qEnvironmentVariable("XDG_SESSION_TYPE");
    if (!session.isEmpty())
        session[0] = session[0].toUpper();
    m_desktop = desktop == QLatin1String("KDE") ? QStringLiteral("KDE Plasma") : desktop;
    if (!session.isEmpty())
        m_desktop += (m_desktop.isEmpty() ? QString() : QStringLiteral(" on ")) + session;
    if (desktop == QLatin1String("KDE")) {
        auto *proc = new QProcess(this);
        proc->setStandardErrorFile(QProcess::nullDevice());
        connect(proc, &QProcess::finished, this, [this, proc, session] {
            const QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
            const QString ver = out.section(QLatin1Char(' '), -1);
            if (!ver.isEmpty() && ver.at(0).isDigit()) {
                m_desktop = QStringLiteral("KDE Plasma ") + ver + (session.isEmpty() ? QString() : QStringLiteral(" on ") + session);
                rebuildSystemInfo();
            }
            proc->deleteLater();
        });
        connect(proc, &QProcess::errorOccurred, proc, &QObject::deleteLater);
        proc->start(QStringLiteral("plasmashell"), {QStringLiteral("--version")});
    }

    QStringList pkgs;
    const int deb = countEntries(QStringLiteral("/var/lib/dpkg/info"), {QStringLiteral("*.list")});
    if (deb > 0)
        pkgs << QStringLiteral("%1 (deb)").arg(deb);
    const int flat = countEntries(QStringLiteral("/var/lib/flatpak/app"))
                     + countEntries(QDir::homePath() + QStringLiteral("/.local/share/flatpak/app"));
    if (flat > 0)
        pkgs << QStringLiteral("%1 (flatpak)").arg(flat);
    const int snaps = countEntries(QStringLiteral("/snap")) - (QFile::exists(QStringLiteral("/snap/bin")) ? 1 : 0)
                      - (QFile::exists(QStringLiteral("/snap/README")) ? 1 : 0);
    if (snaps > 0)
        pkgs << QStringLiteral("%1 (snap)").arg(snaps);
    m_packages = pkgs.join(QStringLiteral(", "));

    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::screenAdded, this, [this](QScreen *) { rebuildSystemInfo(); });
        connect(app, &QGuiApplication::screenRemoved, this, [this](QScreen *) { rebuildSystemInfo(); });
    }
    rebuildSystemInfo();
}

void SystemMonitor::rebuildSystemInfo()
{
    QVariantList rows;
    auto add = [&rows](const QString &label, const QString &value) {
        if (!value.isEmpty())
            rows.append(QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}});
    };
    add(tr("Computer"), m_computer);
    add(tr("Motherboard"), m_board);
    add(tr("BIOS"), m_bios);
    add(tr("System"), m_osName);
    add(tr("Kernel"), QStringLiteral("Linux %1 (%2)").arg(m_kernel, QSysInfo::currentCpuArchitecture()));
    add(tr("Desktop"), m_desktop);
    add(tr("Processor"), m_cpuModel);
    add(tr("Cores"), tr("%1 cores, %2 threads").arg(m_physicalCores).arg(m_logicalCpus)
                         + (m_cpuMaxMhz > 0 ? tr(", up to %1").arg(fmt::mhz(m_cpuMaxMhz)) : QString()));
    add(tr("Memory"), m_memTotal > 0 ? fmt::bytes(m_memTotal) : QString());
    add(tr("Graphics"), m_gpuNames.join(QLatin1Char('\n')));
    // Identical screens are listed once with a count: "1920 × 1080 @ 60 Hz  ×3"
    QStringList modes;
    QHash<QString, int> modeCount;
    int screenCount = 0;
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        for (QScreen *sc : QGuiApplication::screens()) {
            const QSize px = sc->size() * sc->devicePixelRatio();
            const QString m = QStringLiteral("%1 × %2 @ %3 Hz").arg(px.width()).arg(px.height()).arg(qRound(sc->refreshRate()));
            if (!modeCount.contains(m))
                modes << m;
            ++modeCount[m];
            ++screenCount;
        }
    }
    QStringList screens;
    for (const QString &m : std::as_const(modes))
        screens << (modeCount.value(m) > 1 ? m + QStringLiteral("  ×%1").arg(modeCount.value(m)) : m);
    add(screenCount == 1 ? tr("Display") : tr("Displays (%1)").arg(screenCount), screens.join(QLatin1Char('\n')));
    add(tr("Packages"), m_packages);
    add(tr("Qt"), QString::fromLatin1(qVersion()));
    m_systemInfo = rows;
    Q_EMIT systemInfoChanged();
}

void SystemMonitor::setInterval(int ms)
{
    ms = qBound(250, ms, 10000);
    if (ms == m_interval)
        return;
    m_interval = ms;
    if (!m_sampler)
        return;
    QMetaObject::invokeMethod(m_sampler, [s = m_sampler, ms] { s->setIntervalMs(ms); }, Qt::QueuedConnection);
    Q_EMIT intervalChanged();
}

void SystemMonitor::setPaused(bool p)
{
    if (p == m_paused)
        return;
    m_paused = p;
    if (!m_sampler)
        return;
    QMetaObject::invokeMethod(m_sampler, [s = m_sampler, p] { s->setPaused(p); }, Qt::QueuedConnection);
    Q_EMIT pausedChanged();
}

void SystemMonitor::setGpuIndex(int i)
{
    if (i < 0 || i >= m_gpus.size() || i == m_gpuIndex)
        return;
    m_gpuIndex = i;
    m_gpu = m_gpus[i].toMap();
    m_gpuSlot = m_gpu.value(QStringLiteral("slot")).toString();
    Q_EMIT updated();
}

void SystemMonitor::unlock()
{
    if (!m_sampler)
        return;
    QMetaObject::invokeMethod(m_sampler, &Sampler::startHelper, Qt::QueuedConnection);
}

void SystemMonitor::endProcess(int pid)
{
    if (!m_sampler)
        return;
    QMetaObject::invokeMethod(m_sampler, [s = m_sampler, pid] { s->requestKill(pid, SIGTERM); }, Qt::QueuedConnection);
}

void SystemMonitor::killProcess(int pid)
{
    if (!m_sampler)
        return;
    QMetaObject::invokeMethod(m_sampler, [s = m_sampler, pid] { s->requestKill(pid, SIGKILL); }, Qt::QueuedConnection);
}

void SystemMonitor::endProcesses(const QVariantList &pids, bool force)
{
    QList<int> list;
    for (const QVariant &v : pids)
        list.append(v.toInt());
    const int sig = force ? SIGKILL : SIGTERM;
    if (!m_sampler)
        return;
    QMetaObject::invokeMethod(m_sampler, [s = m_sampler, list, sig] {
        for (int pid : list)
            s->requestKill(pid, sig, true);
    }, Qt::QueuedConnection);
}

QString SystemMonitor::formatBytes(double v) const { return fmt::bytes(v); }
QString SystemMonitor::formatRate(double v) const { return fmt::rate(v); }
QString SystemMonitor::formatDuration(double s) const { return fmt::duration(s); }
QString SystemMonitor::formatMhz(double m) const { return fmt::mhz(m); }

QString SystemMonitor::debugDump() const
{
    QVariantMap out;
    const QMetaObject *mo = metaObject();
    for (int i = mo->propertyOffset(); i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        if (QByteArray(p.name()) == "processes" || QByteArray(p.name()).contains("istory"))
            continue;
        out.insert(QString::fromLatin1(p.name()), stripHistory(p.read(this)));
    }
    QVariantList procs;
    for (int r = 0; r < qMin(15, m_proxy->rowCount()); ++r) {
        QVariantMap m;
        for (int c = 0; c < ProcessModel::ColumnCount; ++c)
            m.insert(ProcessModel::columnTitle(c), m_proxy->index(r, c).data(Qt::DisplayRole));
        procs.append(m);
    }
    out.insert(QStringLiteral("processes(top 15 by CPU)"), procs);
    return QString::fromUtf8(QJsonDocument::fromVariant(out).toJson(QJsonDocument::Indented));
}

void SystemMonitor::onSnapshot(const Snapshot &s)
{
    // Graph series are pushed to m_history; graphs read them by key
    auto key = [](const char *prefix, const QString &id) { return QLatin1String(prefix) + id; };

    // CPU
    m_cpuUsage = s.cpuUsage;
    m_history->push(QStringLiteral("cpu"), s.cpuUsage);
    QVariantList cores;
    double mhzSum = 0;
    int mhzN = 0;
    for (int i = 0; i < s.cores.size(); ++i) {
        const QString hk = key("core:", QString::number(i));
        m_history->push(hk, s.cores[i].usage);
        cores.append(QVariantMap{{QStringLiteral("usage"), s.cores[i].usage},
                                 {QStringLiteral("mhz"), s.cores[i].mhz},
                                 {QStringLiteral("historyKey"), hk}});
        if (s.cores[i].mhz > 0) {
            mhzSum += s.cores[i].mhz;
            ++mhzN;
        }
    }
    m_cores = cores;
    m_cpuMhz = mhzN ? mhzSum / mhzN : -1;
    m_cpuTemp = s.cpuTemp;
    m_cpuPower = s.cpuPowerW;
    m_loadAvg = {s.load1, s.load5, s.load15};
    m_procCount = s.procCount;
    m_threadCount = s.threadCount;
    m_uptime = s.uptime;

    // Memory
    const double total = double(s.memTotal);
    const double used = s.memTotal > s.memAvailable ? double(s.memTotal - s.memAvailable) : 0.0;
    const double swapUsed = s.swapTotal > s.swapFree ? double(s.swapTotal - s.swapFree) : 0.0;
    m_memory = QVariantMap{
        {QStringLiteral("total"), total},
        {QStringLiteral("used"), used},
        {QStringLiteral("available"), double(s.memAvailable)},
        {QStringLiteral("free"), double(s.memFree)},
        {QStringLiteral("cached"), double(s.memCached)},
        {QStringLiteral("buffers"), double(s.memBuffers)},
        {QStringLiteral("shmem"), double(s.memShmem)},
        {QStringLiteral("dirty"), double(s.memDirty)},
        {QStringLiteral("swapTotal"), double(s.swapTotal)},
        {QStringLiteral("swapUsed"), swapUsed},
        {QStringLiteral("swapCached"), double(s.swapCached)},
    };
    m_history->push(QStringLiteral("memory"), total > 0 ? used / total * 100.0 : 0);
    m_history->push(QStringLiteral("swap"), s.swapTotal > 0 ? swapUsed / double(s.swapTotal) * 100.0 : 0);

    QHash<int, const ProcSample *> byPid;
    for (const ProcSample &p : s.procs)
        byPid.insert(p.pid, &p);

    // Disks
    QVariantList disks;
    for (const DiskSample &d : s.disks) {
        const QString hk = key("disk:", d.kname);
        m_history->push(hk + QStringLiteral(":r"), d.readRate);
        m_history->push(hk + QStringLiteral(":w"), d.writeRate);
        QList<const ProcSample *> users;
        for (int pid : d.pids)
            if (const ProcSample *p = byPid.value(pid))
                users.append(p);
        std::sort(users.begin(), users.end(), [](const ProcSample *a, const ProcSample *b) {
            const double ia = qMax(0.0, a->readRate) + qMax(0.0, a->writeRate);
            const double ib = qMax(0.0, b->readRate) + qMax(0.0, b->writeRate);
            if (ia != ib)
                return ia > ib;
            return a->name.compare(b->name, Qt::CaseInsensitive) < 0;
        });
        QVariantList procs;
        for (const ProcSample *p : std::as_const(users))
            procs.append(QVariantMap{{QStringLiteral("pid"), p->pid},
                                     {QStringLiteral("name"), p->name},
                                     {QStringLiteral("user"), p->user},
                                     {QStringLiteral("read"), p->readRate},
                                     {QStringLiteral("write"), p->writeRate}});
        disks.append(QVariantMap{
            {QStringLiteral("device"), d.source},
            {QStringLiteral("kname"), d.kname},
            {QStringLiteral("parent"), d.parent},
            {QStringLiteral("label"), d.label},
            {QStringLiteral("uuid"), d.uuid},
            {QStringLiteral("fstype"), d.fstype},
            {QStringLiteral("model"), d.model},
            {QStringLiteral("mountPoints"), d.mountPoints},
            {QStringLiteral("mount"), d.mountPoints.value(0)},
            {QStringLiteral("total"), double(d.total)},
            {QStringLiteral("used"), double(d.used)},
            {QStringLiteral("avail"), double(d.avail)},
            {QStringLiteral("usedFraction"), d.total ? double(d.used) / double(d.used + d.avail) : 0.0},
            {QStringLiteral("readRate"), d.readRate},
            {QStringLiteral("writeRate"), d.writeRate},
            {QStringLiteral("busy"), d.busy},
            {QStringLiteral("tempC"), d.tempC},
            {QStringLiteral("rotational"), d.rotational},
            {QStringLiteral("removable"), d.removable},
            {QStringLiteral("historyKey"), hk},  // + ":r" / ":w"
            {QStringLiteral("processes"), procs},
        });
    }
    m_disks = disks;
    m_diskRead = s.diskRead;
    m_diskWrite = s.diskWrite;
    m_history->push(QStringLiteral("disks:r"), s.diskRead);
    m_history->push(QStringLiteral("disks:w"), s.diskWrite);

    // Network
    QVariantList nets;
    double rx = 0, tx = 0, rxAll = 0, txAll = 0;
    bool anyPhysical = false;
    for (const NetSample &n : s.nets) {
        const QString hk = key("net:", n.name);
        m_history->push(hk + QStringLiteral(":rx"), n.rxRate);
        m_history->push(hk + QStringLiteral(":tx"), n.txRate);
        rxAll += n.rxRate;
        txAll += n.txRate;
        if (n.physical) {
            anyPhysical = true;
            rx += n.rxRate;
            tx += n.txRate;
        }
        nets.append(QVariantMap{
            {QStringLiteral("name"), n.name},
            {QStringLiteral("mac"), n.mac},
            {QStringLiteral("state"), n.state},
            {QStringLiteral("addresses"), n.addresses},
            {QStringLiteral("rxRate"), n.rxRate},
            {QStringLiteral("txRate"), n.txRate},
            {QStringLiteral("rxTotal"), double(n.rxTotal)},
            {QStringLiteral("txTotal"), double(n.txTotal)},
            {QStringLiteral("speed"), n.speedMbps},
            {QStringLiteral("physical"), n.physical},
            {QStringLiteral("wireless"), n.wireless},
            {QStringLiteral("historyKey"), hk},  // + ":rx" / ":tx"
        });
    }
    m_nets = nets;
    m_netRx = anyPhysical ? rx : rxAll;
    m_netTx = anyPhysical ? tx : txAll;
    m_history->push(QStringLiteral("network:rx"), m_netRx);
    m_history->push(QStringLiteral("network:tx"), m_netTx);

    // Sensors, grouped by chip
    QVariantList groups;
    QString lastKey;
    QVariantMap group;
    QVariantList list;
    auto flush = [&] {
        if (!lastKey.isEmpty()) {
            group.insert(QStringLiteral("sensors"), list);
            groups.append(group);
        }
    };
    for (const SensorSample &t : s.sensors) {
        const QString key = t.chip + QLatin1Char('|') + t.device;
        if (key != lastKey) {
            flush();
            lastKey = key;
            list.clear();
            group = QVariantMap{{QStringLiteral("chip"), t.chip},
                                {QStringLiteral("title"), chipTitle(t.chip)},
                                {QStringLiteral("device"), t.device}};
        }
        list.append(QVariantMap{{QStringLiteral("label"), t.label},
                                {QStringLiteral("celsius"), t.celsius},
                                {QStringLiteral("crit"), t.crit}});
    }
    flush();
    m_sensorGroups = groups;
    m_sensorCount = int(s.sensors.size());

    // GPUs
    {
        QHash<int, const ProcSample *> byPid;
        for (const ProcSample &p : s.procs)
            byPid.insert(p.pid, &p);
        QVariantList gpus;
        for (const GpuSample &g : s.gpus) {
            const QString gk = key("gpu:", g.slot);
            m_history->push(gk, g.busy);
            QVariantList engines;
            for (const EngineSample &e : g.engines) {
                const QString ek = gk + QLatin1Char('|') + e.name;
                m_history->push(ek, e.util);
                engines.append(QVariantMap{{QStringLiteral("name"), e.name},
                                           {QStringLiteral("label"), engineLabel(e.name)},
                                           {QStringLiteral("util"), e.util},
                                           {QStringLiteral("historyKey"), ek}});
            }
            QList<GpuProc> gp = g.procs;
            std::sort(gp.begin(), gp.end(), [&byPid](const GpuProc &a, const GpuProc &b) {
                if (a.util != b.util)
                    return a.util > b.util;
                if (a.mem != b.mem)
                    return a.mem > b.mem;
                const ProcSample *pa = byPid.value(a.pid), *pb = byPid.value(b.pid);
                return (pa ? pa->name : QString()).compare(pb ? pb->name : QString(), Qt::CaseInsensitive) < 0;
            });
            QVariantList gprocs;
            bool anyMem = false;
            for (const GpuProc &p : std::as_const(gp)) {
                const ProcSample *ps = byPid.value(p.pid);
                if (!ps)
                    continue;
                anyMem = anyMem || p.mem >= 0;
                gprocs.append(QVariantMap{{QStringLiteral("pid"), p.pid},
                                          {QStringLiteral("name"), ps->name},
                                          {QStringLiteral("user"), ps->user},
                                          {QStringLiteral("gpu"), p.util},
                                          {QStringLiteral("mem"), double(p.mem)}});
            }
            gpus.append(QVariantMap{
                {QStringLiteral("present"), g.present},
                {QStringLiteral("integrated"), g.integrated},
                {QStringLiteral("name"), g.name},
                {QStringLiteral("driver"), g.driver},
                {QStringLiteral("driverVersion"), g.driverVersion},
                {QStringLiteral("card"), g.card},
                {QStringLiteral("slot"), g.slot},
                {QStringLiteral("curMhz"), g.curMhz},
                {QStringLiteral("maxMhz"), g.maxMhz},
                {QStringLiteral("memMhz"), g.memMhz},
                {QStringLiteral("busy"), g.busy},
                {QStringLiteral("memUtil"), g.memUtil},
                {QStringLiteral("powerW"), g.powerW},
                {QStringLiteral("powerLimitW"), g.powerLimitW},
                {QStringLiteral("powerLabel"), g.powerLabel},
                {QStringLiteral("tempC"), g.tempC},
                {QStringLiteral("fanPct"), g.fanPct},
                {QStringLiteral("memUsed"), double(g.memUsed)},
                {QStringLiteral("memTotal"), double(g.memTotal)},
                {QStringLiteral("allProcsVisible"), g.allProcsVisible},
                {QStringLiteral("engines"), engines},
                {QStringLiteral("processes"), gprocs},
                {QStringLiteral("processMemory"), anyMem},
                {QStringLiteral("historyKey"), gk},
            });
        }
        QStringList names;
        for (const GpuSample &g : s.gpus)
            names << g.name;
        if (names != m_gpuNames) {
            m_gpuNames = names;
            rebuildSystemInfo();
        }
        m_gpus = gpus;
        m_gpuIndex = 0;
        for (int i = 0; i < m_gpus.size(); ++i) {
            if (m_gpus[i].toMap().value(QStringLiteral("slot")).toString() == m_gpuSlot) {
                m_gpuIndex = i;
                break;
            }
        }
        m_gpu = m_gpus.isEmpty() ? QVariantMap{{QStringLiteral("present"), false}} : m_gpus[m_gpuIndex].toMap();
    }

    // Top processes for the overview
    {
        QList<const ProcSample *> all;
        for (const ProcSample &p : s.procs)
            all.append(&p);
        std::partial_sort(all.begin(), all.begin() + qMin<qsizetype>(6, all.size()), all.end(),
                          [](const ProcSample *a, const ProcSample *b) {
                              if (a->cpu != b->cpu)
                                  return a->cpu > b->cpu;
                              return a->rss > b->rss;
                          });
        QVariantList top;
        for (int i = 0; i < qMin<qsizetype>(6, all.size()); ++i)
            top.append(QVariantMap{{QStringLiteral("pid"), all[i]->pid},
                                   {QStringLiteral("name"), all[i]->name},
                                   {QStringLiteral("cpu"), all[i]->cpu},
                                   {QStringLiteral("rss"), double(all[i]->rss)}});
        m_topProcesses = top;
    }

    m_history->endTick();  // drops series of devices that went away, redraws the graphs

    m_privileged = s.privileged;
    m_model->update(s.procs);
    m_apps->update(s.procs);
    Q_EMIT updated();
}
