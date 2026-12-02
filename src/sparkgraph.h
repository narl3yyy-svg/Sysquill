// SPDX-License-Identifier: GPL-3.0-or-later
// A small, fast line/area graph for live history values.
//
// It draws straight into the Qt Quick scene graph: the grid as lines, each
// series as a filled area with a vertical fade and an antialiased line made of
// triangles. Nothing is painted into an image, so a tick only updates a few
// hundred vertices instead of re-rasterising and uploading a texture per
// graph. The values come from HistoryStore by name (`source`).
#pragma once

#include <QColor>
#include <QQuickItem>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class SparkGraph : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    // HistoryStore series to draw ("cpu", "core:3", "disk:sda1:r", ...)
    Q_PROPERTY(QString source MEMBER m_source NOTIFY sourceChanged)
    Q_PROPERTY(QString source2 MEMBER m_source2 NOTIFY sourceChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY styleChanged)
    Q_PROPERTY(QColor color2 MEMBER m_color2 NOTIFY styleChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY styleChanged)
    Q_PROPERTY(double maxValue MEMBER m_maxValue NOTIFY sourceChanged)        // 0 = scale automatically
    Q_PROPERTY(double minAutoMax MEMBER m_minAutoMax NOTIFY sourceChanged)    // floor for automatic scale
    Q_PROPERTY(int capacity MEMBER m_capacity NOTIFY styleChanged)
    Q_PROPERTY(bool grid MEMBER m_grid NOTIFY styleChanged)
    Q_PROPERTY(double lineWidth MEMBER m_lineWidth NOTIFY styleChanged)
    Q_PROPERTY(double effectiveMax READ effectiveMax NOTIFY effectiveMaxChanged)
public:
    explicit SparkGraph(QQuickItem *parent = nullptr);
    double effectiveMax() const { return m_effMax; }

Q_SIGNALS:
    void sourceChanged();
    void styleChanged();
    void effectiveMaxChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void refresh();

    QString m_source, m_source2;
    QVector<double> m_d1, m_d2;  // copies taken on the GUI thread for the render pass
    QColor m_color = QColor(0x3d, 0xae, 0xe9);
    QColor m_color2 = QColor(0xf6, 0x74, 0x00);
    QColor m_gridColor = QColor(128, 128, 128, 40);
    double m_maxValue = 0;
    double m_minAutoMax = 1;
    double m_effMax = 1;
    int m_capacity = 120;
    bool m_grid = true;
    double m_lineWidth = 1.6;
    bool m_stale = true;  // data changed while hidden
};
