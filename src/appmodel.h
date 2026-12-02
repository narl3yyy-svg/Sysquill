// SPDX-License-Identifier: GPL-3.0-or-later
// The process list grouped by application.
//
// Each application (see appident.h) is one row with the totals of its
// processes, which can be expanded to list them. An application with a single
// process is shown as that process. Search, the kernel thread switch and the
// sort column come from the flat list's ProcessProxy, so both views always
// agree. The rows are updated in place (removed, added, then reordered) so the
// table keeps its scroll position and selection while the numbers change.
#pragma once

#include "snapshot.h"

#include <QAbstractTableModel>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class ProcessProxy;

class AppModel : public QAbstractTableModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use Sys.apps")
    // Rebuild on every update only while the grouped list is on screen
    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
    Q_PROPERTY(int appCount READ appCount NOTIFY countsChanged)          // rows at the top level
    Q_PROPERTY(int processCount READ processCount NOTIFY countsChanged)  // processes they hold
public:
    AppModel(ProcessProxy *settings, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void update(const QList<ProcSample> &procs);

    bool live() const { return m_live; }
    void setLive(bool on);
    int appCount() const { return m_appCount; }
    int processCount() const { return m_processCount; }

    // rowId is "g:<app key>" for an application, "p:<pid>" for a process
    Q_INVOKABLE void toggle(const QString &rowId);
    Q_INVOKABLE QVariantList pidsOf(const QString &rowId) const;  // every process of the row
    Q_INVOKABLE QString nameOf(const QString &rowId) const;
    Q_INVOKABLE QString userOf(const QString &rowId) const;

Q_SIGNALS:
    void liveChanged();
    void countsChanged();

private:
    struct Row {
        QString id;
        bool group = false;
        int depth = 0;
        int childCount = 0;
        QString icon;
        QString command;   // group rows: the desktop id or unit
        ProcSample s;      // group rows: totals, named after the application
        QList<int> pids;
    };

    void rebuild();
    void apply(QVector<Row> rows);
    const Row *find(const QString &rowId) const;

    ProcessProxy *m_settings;
    QList<ProcSample> m_procs;
    QVector<Row> m_rows;
    QSet<QString> m_expanded;
    bool m_live = false;
    bool m_dirty = false;
    int m_appCount = 0;
    int m_processCount = 0;
};
