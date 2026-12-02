// SPDX-License-Identifier: GPL-3.0-or-later
#include "appmodel.h"

#include "processmodel.h"

#include <QHash>
#include <algorithm>

namespace {

// Sum of the values that are known (>= 0); -1 when none is
double sumKnown(double total, double v, bool *any)
{
    if (v < 0)
        return total;
    *any = true;
    return total + v;
}

} // namespace

AppModel::AppModel(ProcessProxy *settings, QObject *parent)
    : QAbstractTableModel(parent)
    , m_settings(settings)
{
    auto changed = [this] {
        if (m_live)
            rebuild();
        else
            m_dirty = true;
    };
    connect(m_settings, &ProcessProxy::filterChanged, this, changed);
    connect(m_settings, &ProcessProxy::sortChanged, this, changed);
}

int AppModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int AppModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ProcessModel::ColumnCount;
}

QHash<int, QByteArray> AppModel::roleNames() const
{
    return ProcessModel(nullptr).roleNames();
}

QVariant AppModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    const int c = index.column();
    switch (role) {
    case ProcessModel::RowIdRole: return r.id;
    case ProcessModel::GroupRole: return r.group;
    case ProcessModel::DepthRole: return r.depth;
    case ProcessModel::ExpandedRole: return r.group && (m_expanded.contains(r.id) || !m_settings->filterText().isEmpty());
    case ProcessModel::IconRole: return r.icon;
    case ProcessModel::ChildCountRole: return r.childCount;
    case Qt::DisplayRole:
        if (r.group) {
            switch (c) {
            case ProcessModel::Name: return QStringLiteral("%1 (%2)").arg(r.s.name).arg(r.childCount);
            case ProcessModel::Pid:
            case ProcessModel::State: return QString();
            case ProcessModel::Command: return r.command;
            default: break;
            }
        }
        break;
    default:
        break;
    }
    return ProcessModel::cellData(r.s, c, role);
}

void AppModel::update(const QList<ProcSample> &procs)
{
    m_procs = procs;
    if (m_live)
        rebuild();
    else
        m_dirty = true;
}

void AppModel::setLive(bool on)
{
    if (on == m_live)
        return;
    m_live = on;
    if (on && m_dirty)
        rebuild();
    Q_EMIT liveChanged();
}

void AppModel::rebuild()
{
    m_dirty = false;
    const QString filter = m_settings->filterText();
    const bool showKernel = m_settings->showKernel();
    const int column = m_settings->sortColumn() >= 0 ? m_settings->sortColumn() : int(ProcessModel::Cpu);
    const bool descending = m_settings->sortOrder() == Qt::DescendingOrder;
    auto before = [column, descending](const ProcSample &a, const ProcSample &b) {
        return descending ? ProcessModel::lessThan(b, a, column) : ProcessModel::lessThan(a, b, column);
    };

    // Processes by application, in the order the applications are first seen
    struct Group { QString key; QList<int> members, visible; };
    QVector<Group> groups;
    QHash<QString, int> byKey;
    for (int i = 0; i < m_procs.size(); ++i) {
        const ProcSample &p = m_procs[i];
        if (p.kernel && !showKernel)
            continue;
        const QString key = p.kernel ? QStringLiteral("kernel")
                          : p.appKey.isEmpty() ? QStringLiteral("pid:") + QString::number(p.pid)
                          : p.appKey;
        auto it = byKey.constFind(key);
        int g = it != byKey.constEnd() ? it.value() : -1;
        if (g < 0) {
            g = int(groups.size());
            byKey.insert(key, g);
            groups.append({key, {}, {}});
        }
        groups[g].members.append(i);
        if (m_settings->matches(p))
            groups[g].visible.append(i);
    }

    struct Top { Row row; QVector<Row> children; };
    QVector<Top> tops;
    QSet<QString> groupIds;
    int processCount = 0;
    for (const Group &g : std::as_const(groups)) {
        // The application's first process names it (the launcher, the main window)
        int main = g.members.first();
        for (int i : g.members) {
            const ProcSample &p = m_procs[i];
            if (p.startTicks < m_procs[main].startTicks || (p.startTicks == m_procs[main].startTicks && p.pid < m_procs[main].pid))
                main = i;
        }
        const ProcSample &mp = m_procs[main];
        const bool kernel = g.key == QLatin1String("kernel");
        const QString name = kernel ? tr("Kernel threads") : !mp.appName.isEmpty() ? mp.appName : mp.name;
        const QString icon = kernel ? QString() : !mp.appIcon.isEmpty() ? mp.appIcon : mp.name;
        const bool nameMatches = !filter.isEmpty() && name.contains(filter, Qt::CaseInsensitive);
        const QList<int> &shown = nameMatches ? g.members : g.visible;
        if (shown.isEmpty())
            continue;
        processCount += int(shown.size());

        Top t;
        if (shown.size() == 1) {
            const ProcSample &p = m_procs[shown.first()];
            t.row.id = QStringLiteral("p:") + QString::number(p.pid);
            t.row.icon = icon;
            t.row.s = p;
            t.row.pids = {p.pid};
            tops.append(t);
            continue;
        }

        Row &r = t.row;
        r.group = true;
        r.id = QStringLiteral("g:") + g.key;
        r.icon = icon;
        r.childCount = int(shown.size());
        r.command = g.key.startsWith(QLatin1String("app:")) ? g.key.mid(4)
                  : g.key.startsWith(QLatin1String("unit:user/")) ? g.key.mid(10)
                  : g.key.startsWith(QLatin1String("unit:")) ? g.key.mid(5)
                  : QString();
        groupIds.insert(r.id);
        ProcSample &s = r.s;
        s.pid = mp.pid;
        s.name = name;
        s.user = mp.user;
        s.kernel = kernel;
        s.cpu = 0;
        s.rss = 0;
        s.threads = 0;
        double read = 0, write = 0, gpu = 0;
        bool anyRead = false, anyWrite = false, anyGpu = false;
        for (int i : shown) {
            const ProcSample &p = m_procs[i];
            s.cpu += p.cpu;
            s.rss += p.rss;
            s.threads += p.threads;
            read = sumKnown(read, p.readRate, &anyRead);
            write = sumKnown(write, p.writeRate, &anyWrite);
            gpu = sumKnown(gpu, p.gpu, &anyGpu);
            Row child;
            child.id = QStringLiteral("p:") + QString::number(p.pid);
            child.depth = 1;
            child.s = p;
            child.pids = {p.pid};
            t.children.append(child);
        }
        s.readRate = anyRead ? read : -1;
        s.writeRate = anyWrite ? write : -1;
        s.gpu = anyGpu ? gpu : -1;
        for (int i : g.members)
            r.pids.append(m_procs[i].pid);
        std::stable_sort(t.children.begin(), t.children.end(), [&](const Row &a, const Row &b) { return before(a.s, b.s); });
        tops.append(t);
    }
    std::stable_sort(tops.begin(), tops.end(), [&](const Top &a, const Top &b) { return before(a.row.s, b.row.s); });

    // Applications that are gone don't stay expanded for next time
    for (auto it = m_expanded.begin(); it != m_expanded.end();)
        it = groupIds.contains(*it) ? std::next(it) : m_expanded.erase(it);

    QVector<Row> rows;
    rows.reserve(m_procs.size());
    for (const Top &t : std::as_const(tops)) {
        rows.append(t.row);
        if (t.row.group && (m_expanded.contains(t.row.id) || !filter.isEmpty()))
            rows += t.children;
    }
    apply(std::move(rows));

    if (int(tops.size()) != m_appCount || processCount != m_processCount) {
        m_appCount = int(tops.size());
        m_processCount = processCount;
        Q_EMIT countsChanged();
    }
}

void AppModel::apply(QVector<Row> rows)
{
    QHash<QString, int> next;
    next.reserve(rows.size());
    for (int i = 0; i < rows.size(); ++i)
        next.insert(rows[i].id, i);

    // 1. Remove rows that are gone, in contiguous ranges from the end
    for (int r = int(m_rows.size()) - 1; r >= 0;) {
        if (next.contains(m_rows[r].id)) {
            --r;
            continue;
        }
        int first = r;
        while (first > 0 && !next.contains(m_rows[first - 1].id))
            --first;
        beginRemoveRows({}, first, r);
        m_rows.remove(first, r - first + 1);
        endRemoveRows();
        r = first - 1;
    }

    // 2. Add the new ones at the end
    QSet<QString> have;
    have.reserve(m_rows.size());
    for (const Row &r : std::as_const(m_rows))
        have.insert(r.id);
    QVector<Row> added;
    for (const Row &r : std::as_const(rows))
        if (!have.contains(r.id))
            added.append(r);
    if (!added.isEmpty()) {
        beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + added.size()) - 1);
        m_rows += added;
        endInsertRows();
    }

    // 3. Same rows now: move them into the new order, then refresh the values
    bool reordered = false;
    for (int i = 0; i < m_rows.size() && !reordered; ++i)
        reordered = m_rows[i].id != rows[i].id;
    if (reordered) {
        Q_EMIT layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
        const QModelIndexList from = persistentIndexList();
        QModelIndexList to;
        to.reserve(from.size());
        for (const QModelIndex &idx : from) {
            const int row = next.value(m_rows[idx.row()].id, -1);
            to.append(row < 0 ? QModelIndex() : index(row, idx.column()));
        }
        m_rows = std::move(rows);
        changePersistentIndexList(from, to);
        Q_EMIT layoutChanged({}, QAbstractItemModel::VerticalSortHint);
    } else {
        m_rows = std::move(rows);
    }
    if (!m_rows.isEmpty())
        Q_EMIT dataChanged(index(0, 0), index(int(m_rows.size()) - 1, ProcessModel::ColumnCount - 1));
}

const AppModel::Row *AppModel::find(const QString &rowId) const
{
    for (const Row &r : m_rows)
        if (r.id == rowId)
            return &r;
    return nullptr;
}

void AppModel::toggle(const QString &rowId)
{
    if (!rowId.startsWith(QLatin1String("g:")))
        return;
    if (!m_expanded.remove(rowId))
        m_expanded.insert(rowId);
    rebuild();
}

QVariantList AppModel::pidsOf(const QString &rowId) const
{
    QVariantList out;
    if (const Row *r = find(rowId))
        for (int pid : r->pids)
            out.append(pid);
    return out;
}

QString AppModel::nameOf(const QString &rowId) const
{
    const Row *r = find(rowId);
    return r ? r->s.name : QString();
}

QString AppModel::userOf(const QString &rowId) const
{
    const Row *r = find(rowId);
    return r ? r->s.user : QString();
}
