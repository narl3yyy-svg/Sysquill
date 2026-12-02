// SPDX-License-Identifier: GPL-3.0-or-later
#include "appident.h"

#include "procscan.h"

#include <QFile>
#include <QStandardPaths>

#include <cstdio>

namespace {

// systemd escapes characters in unit names as \xNN ("airgap\x2ddesktop")
QString unescapeUnit(const QString &s)
{
    if (!s.contains(QLatin1String("\\x")))
        return s;
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == QLatin1Char('\\') && i + 3 < s.size() && s[i + 1] == QLatin1Char('x')) {
            bool ok = false;
            const int c = s.mid(i + 2, 2).toInt(&ok, 16);
            if (ok) {
                out += QChar(c);
                i += 3;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

// "foo@instance.service" -> "foo@.service": instances of one template unit group together
QString templateOf(const QString &unit)
{
    const int at = unit.indexOf(QLatin1Char('@'));
    const int dot = unit.lastIndexOf(QLatin1Char('.'));
    if (at < 0 || dot < at)
        return unit;
    return unit.left(at + 1) + unit.mid(dot);
}

} // namespace

AppResolver::AppResolver()
{
    m_dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
}

QString AppResolver::unitFromCgroup(const QByteArray &cgroupFile, bool *user)
{
    // cgroup v2: a single line "0::/user.slice/.../app.slice/app-foo@x.service"
    for (const QByteArray &line : cgroupFile.split('\n')) {
        if (!line.startsWith("0::"))
            continue;
        if (user)
            *user = line.contains("/user@");
        // The outermost unit, not one an app made inside its own: Konsole runs
        // in app-org.kde.konsole-123.scope/main.scope and puts each tab's
        // shell in a tab-N.scope beside it. The user's service manager
        // (user@1000.service) is the parent of the user's units, not one.
        const QList<QByteArray> parts = line.mid(3).trimmed().split('/');
        for (const QByteArray &part : parts) {
            if (part.startsWith("user@") && part.endsWith(".service"))
                continue;
            if (part.endsWith(".service") || part.endsWith(".scope"))
                return QString::fromUtf8(part);
        }
        return {};
    }
    return {};
}

QStringList AppResolver::appIdCandidates(const QString &unit)
{
    if (!unit.startsWith(QLatin1String("app-")))
        return {};
    QString s = unit.mid(4);
    if (s.endsWith(QLatin1String(".service"))) {
        s.chop(8);
        const int at = s.lastIndexOf(QLatin1Char('@'));
        if (at > 0)
            s = s.left(at);
    } else if (s.endsWith(QLatin1String(".scope"))) {
        s.chop(6);
        const int dash = s.lastIndexOf(QLatin1Char('-'));  // the random part
        if (dash > 0)
            s = s.left(dash);
    } else {
        return {};
    }
    s = unescapeUnit(s);
    if (s.isEmpty())
        return {};
    QStringList ids{s};
    // Some launchers put their own name first: "app-flatpak-org.foo.Bar-123.scope"
    const int dash = s.indexOf(QLatin1Char('-'));
    if (dash > 0 && dash + 1 < s.size())
        ids << s.mid(dash + 1);
    return ids;
}

AppResolver::Desktop AppResolver::desktop(const QString &id)
{
    auto it = m_desktops.constFind(id);
    if (it != m_desktops.constEnd())
        return it.value();
    Desktop d;
    for (const QString &dir : std::as_const(m_dirs)) {
        QFile f(dir + QLatin1Char('/') + id + QStringLiteral(".desktop"));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        d.found = true;
        bool inEntry = false;
        while (!f.atEnd()) {
            const QByteArray line = f.readLine().trimmed();
            if (line.startsWith('[')) {
                if (inEntry)
                    break;
                inEntry = line == "[Desktop Entry]";
            } else if (inEntry && d.name.isEmpty() && line.startsWith("Name=")) {
                d.name = QString::fromUtf8(line.mid(5)).trimmed();
            } else if (inEntry && d.icon.isEmpty() && line.startsWith("Icon=")) {
                d.icon = QString::fromUtf8(line.mid(5)).trimmed();
            }
        }
        break;
    }
    m_desktops.insert(id, d);
    return d;
}

AppIdentity AppResolver::identify(const QString &unit, bool user, const QString &processName)
{
    if (unit.isEmpty())
        return {};
    const QString cacheKey = (user ? QStringLiteral("user/") : QStringLiteral("system/")) + unit;
    auto cached = m_units.constFind(cacheKey);
    if (cached != m_units.constEnd())
        return cached.value();

    AppIdentity a;
    QStringList ids = appIdCandidates(unit);
    if (!ids.isEmpty()) {
        a.key = QStringLiteral("app:") + ids.first();
        // Launchers don't always use the desktop file's name for the unit
        // ("app-signal-123.scope" for signal-desktop.desktop); the program
        // name is often the right one. The first process looked up for a
        // unit is its lowest pid, usually the main process.
        if (!processName.isEmpty() && !ids.contains(processName))
            ids << processName;
        // KDE applications use reverse-DNS ids: "konsole" -> org.kde.konsole
        for (int i = 0, n = int(ids.size()); i < n; ++i)
            if (!ids[i].contains(QLatin1Char('.')))
                ids << QStringLiteral("org.kde.") + ids[i];
        for (const QString &id : std::as_const(ids)) {
            const Desktop d = desktop(id);
            if (d.found) {
                a = {QStringLiteral("app:") + id, d.name, d.icon};
                break;
            }
        }
    } else {
        const QString tmpl = templateOf(unit);
        // The system bus and the session bus are both "dbus.service"
        a.key = (user ? QStringLiteral("unit:user/") : QStringLiteral("unit:")) + tmpl;
        // Services sometimes have a desktop file too ("plasma-plasmashell" -> org.kde.plasmashell)
        QString stem = tmpl.left(tmpl.lastIndexOf(QLatin1Char('.')));
        if (stem.endsWith(QLatin1Char('@')))
            stem.chop(1);
        QStringList guesses{stem};
        if (stem.startsWith(QLatin1String("plasma-")))
            guesses << QStringLiteral("org.kde.") + stem.mid(7);
        for (const QString &g : std::as_const(guesses)) {
            const Desktop d = desktop(g);
            if (d.found) {
                a.name = d.name;
                a.icon = d.icon;
                break;
            }
        }
    }
    if (m_units.size() > 1024)  // new scopes appear with each launch; keep it bounded
        m_units.clear();
    m_units.insert(cacheKey, a);
    return a;
}

AppIdentity AppResolver::forPid(int pid, quint64 startTicks, const QString &processName)
{
    // A process can change units (a launcher starts it, then Plasma moves it
    // into the app's own scope), so each one is read again every so often
    constexpr int RereadTicks = 30;
    auto it = m_pids.constFind(pid);
    if (it != m_pids.constEnd() && it->start == startTicks && it->age < RereadTicks) {
        Entry e = it.value();
        ++e.age;
        m_seen.insert(pid, e);
        return e.app;
    }
    char path[48];
    snprintf(path, sizeof path, "/proc/%d/cgroup", pid);
    bool user = false;
    const QString unit = unitFromCgroup(procscan::slurp(path, 4096), &user);
    const AppIdentity a = identify(unit, user, processName);
    // Spread the re-reads over the ticks instead of doing them all at once
    m_seen.insert(pid, {startTicks, int(pid % RereadTicks) / 2, a});
    return a;
}

void AppResolver::endTick()
{
    m_pids.swap(m_seen);
    m_seen.clear();
}
