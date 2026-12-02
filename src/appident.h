// SPDX-License-Identifier: GPL-3.0-or-later
// Which application a process belongs to.
//
// Plasma (and every systemd desktop) starts each application in its own
// cgroup: a unit named "app-<desktop id>@<random>.service" or
// "app-<desktop id>-<random>.scope" under the user's app.slice, and every
// process the application starts (helpers, renderers, a terminal's shells)
// stays in it. Sysquill reads /proc/<pid>/cgroup to group processes by that
// unit, and the desktop file named after the id gives the name and icon.
// Services group by their unit; kernel threads are not grouped here.
#pragma once

#include <QHash>
#include <QPair>
#include <QString>
#include <QStringList>

struct AppIdentity {
    QString key;   // "app:<desktop id>" or "unit:<unit>"; empty = not grouped
    QString name;  // from the desktop file; empty = use the main process name
    QString icon;  // icon name from the desktop file, may be empty
};

class AppResolver
{
public:
    AppResolver();

    // Cached per process, refreshed when the pid is reused. The process name
    // helps with app units whose id has no desktop file.
    AppIdentity forPid(int pid, quint64 startTicks, const QString &processName);
    // Forget processes that weren't looked up since the last call
    void endTick();

    // Pure helpers, exposed for testing
    // The unit a process runs in, from the text of /proc/<pid>/cgroup;
    // *user tells whether it is one of the user's units
    static QString unitFromCgroup(const QByteArray &cgroupFile, bool *user = nullptr);
    // Desktop ids to try for an "app-..." unit, most likely first; empty
    // when the unit isn't an application unit
    static QStringList appIdCandidates(const QString &unit);

private:
    struct Desktop { bool found = false; QString name, icon; };
    Desktop desktop(const QString &id);
    AppIdentity identify(const QString &unit, bool user, const QString &processName);

    QStringList m_dirs;
    QHash<QString, Desktop> m_desktops;
    QHash<QString, AppIdentity> m_units;
    struct Entry { quint64 start = 0; int age = 0; AppIdentity app; };
    QHash<int, Entry> m_pids, m_seen;
};
