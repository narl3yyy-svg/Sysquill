// SPDX-License-Identifier: GPL-3.0-or-later
// The recent values behind every graph, kept in C++ and read by SparkGraph
// directly. Graphs name the series they draw ("cpu", "core:3",
// "gpu:0000:01:00.0", "disk:sda1:r", ...), so no history is copied into QML
// on each tick.
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>

class HistoryStore : public QObject
{
    Q_OBJECT
public:
    // Samples kept per series: 2 minutes at the default 1 s interval
    static constexpr int Capacity = 120;

    // A fixed-size ring of the most recent samples
    class Series
    {
    public:
        void push(double v);
        int size() const { return m_count; }
        // i = 0 is the oldest sample still kept
        double at(int i) const { return m_buf[(m_head + i) % Capacity]; }
        double max() const;

    private:
        double m_buf[Capacity] = {};
        int m_head = 0;   // index of the oldest sample
        int m_count = 0;
    };

    explicit HistoryStore(QObject *parent = nullptr);
    ~HistoryStore() override;
    static HistoryStore *instance() { return s_instance; }

    // Add this tick's value. Series not pushed between two endTick() calls
    // (a drive that was unplugged, an interface that went away) are dropped.
    void push(const QString &key, double value);
    void endTick();

    const Series *series(const QString &key) const;

Q_SIGNALS:
    void ticked();

private:
    static HistoryStore *s_instance;
    QHash<QString, Series *> m_series;
    QSet<QString> m_used;
};
