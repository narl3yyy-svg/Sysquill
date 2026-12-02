// SPDX-License-Identifier: GPL-3.0-or-later
#include "history.h"

#include <algorithm>

HistoryStore *HistoryStore::s_instance = nullptr;

void HistoryStore::Series::push(double v)
{
    if (m_count < Capacity) {
        m_buf[(m_head + m_count) % Capacity] = v;
        ++m_count;
    } else {
        m_buf[m_head] = v;
        m_head = (m_head + 1) % Capacity;
    }
}

double HistoryStore::Series::max() const
{
    double m = 0;
    for (int i = 0; i < m_count; ++i)
        m = std::max(m, m_buf[i]);
    return m;
}

HistoryStore::HistoryStore(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
}

HistoryStore::~HistoryStore()
{
    qDeleteAll(m_series);
    if (s_instance == this)
        s_instance = nullptr;
}

void HistoryStore::push(const QString &key, double value)
{
    Series *&s = m_series[key];
    if (!s)
        s = new Series;
    s->push(value);
    m_used.insert(key);
}

void HistoryStore::endTick()
{
    for (auto it = m_series.begin(); it != m_series.end();) {
        if (m_used.contains(it.key())) {
            ++it;
        } else {
            delete it.value();
            it = m_series.erase(it);
        }
    }
    m_used.clear();
    Q_EMIT ticked();
}

const HistoryStore::Series *HistoryStore::series(const QString &key) const
{
    return m_series.value(key, nullptr);
}
