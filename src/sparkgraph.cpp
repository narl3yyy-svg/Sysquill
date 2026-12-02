// SPDX-License-Identifier: GPL-3.0-or-later
#include "sparkgraph.h"

#include "history.h"

#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>

namespace {

// Children of the graph's root node, in drawing order
enum Child { Grid, Fill2, Line2, Fill1, Line1, ChildCount };

// Fill fades from this opacity at the top of the graph to the bottom one
constexpr float FillTop = 0.32f;
constexpr float FillBottom = 0.04f;

// Round the automatic scale up to a "nice" number (1, 2, 5 x 10^n)
double niceCeil(double v)
{
    if (v <= 0)
        return 1;
    const double e = std::pow(10.0, std::floor(std::log10(v)));
    const double f = v / e;
    const double n = f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10;
    return n * e;
}

void setVertex(QSGGeometry::ColoredPoint2D &v, float x, float y, const QColor &c, float alpha)
{
    // The vertex color material expects premultiplied colours
    const float a = std::clamp(alpha * float(c.alphaF()), 0.0f, 1.0f);
    v.set(x, y, uchar(c.redF() * a * 255.0f + 0.5f), uchar(c.greenF() * a * 255.0f + 0.5f),
          uchar(c.blueF() * a * 255.0f + 0.5f), uchar(a * 255.0f + 0.5f));
}

QSGGeometryNode *coloredNode(QSGGeometry::DrawingMode mode)
{
    auto *node = new QSGGeometryNode;
    auto *geo = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0, 0, QSGGeometry::UnsignedShortType);
    geo->setDrawingMode(mode);
    node->setGeometry(geo);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setMaterial(new QSGVertexColorMaterial);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

struct Pt { float x, y; };

// Points of one series in item coordinates, newest at the right edge
QVector<Pt> layout(const QVector<double> &v, const QRectF &r, int capacity, double max, double lineWidth)
{
    QVector<Pt> pts;
    if (v.size() < 2)
        return pts;
    const int cap = std::max(2, capacity);
    const double step = r.width() / double(cap - 1);
    const int n = std::min(int(v.size()), cap);
    const int start = int(v.size()) - n;
    pts.reserve(n);
    for (int i = 0; i < n; ++i) {
        const double x = r.right() - double(n - 1 - i) * step;
        const double frac = std::clamp(v[start + i] / max, 0.0, 1.0);
        const double y = r.bottom() - frac * (r.height() - lineWidth) - lineWidth / 2;
        pts.append({float(x), float(y)});
    }
    return pts;
}

// The area under the line, as a strip down to the bottom edge
void buildFill(QSGGeometryNode *node, const QVector<Pt> &pts, const QRectF &r, const QColor &c)
{
    QSGGeometry *geo = node->geometry();
    geo->allocate(pts.size() * 2);
    auto *v = geo->vertexDataAsColoredPoint2D();
    const float top = float(r.top()), h = float(r.height()), bottom = float(r.bottom());
    for (int i = 0; i < pts.size(); ++i) {
        const float t = h > 0 ? (pts[i].y - top) / h : 1.0f;
        setVertex(v[2 * i], pts[i].x, pts[i].y, c, FillTop + (FillBottom - FillTop) * t);
        setVertex(v[2 * i + 1], pts[i].x, bottom, c, FillBottom);
    }
    node->markDirty(QSGNode::DirtyGeometry);
}

// The line itself: a solid core with a one-pixel fringe that fades out on each
// side, which antialiases it without multisampling.
void buildLine(QSGGeometryNode *node, const QVector<Pt> &pts, const QColor &c, float width, float fringe)
{
    QSGGeometry *geo = node->geometry();
    const int n = int(pts.size());
    if (n < 2) {
        geo->allocate(0, 0);
        node->markDirty(QSGNode::DirtyGeometry);
        return;
    }
    geo->allocate(n * 4, (n - 1) * 18);
    auto *v = geo->vertexDataAsColoredPoint2D();
    quint16 *idx = geo->indexDataAsUShort();
    const float core = std::max(0.0f, (width - fringe) / 2.0f);

    auto unit = [](float x, float y) {
        const float len = std::sqrt(x * x + y * y);
        return len > 0 ? Pt{x / len, y / len} : Pt{1, 0};
    };
    for (int i = 0; i < n; ++i) {
        const Pt dPrev = i > 0 ? unit(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y) : Pt{0, 0};
        const Pt dNext = i < n - 1 ? unit(pts[i + 1].x - pts[i].x, pts[i + 1].y - pts[i].y) : Pt{0, 0};
        Pt t = unit(dPrev.x + dNext.x, dPrev.y + dNext.y);
        Pt nrm{-t.y, t.x};
        // Lengthen the offset at a bend so the line keeps its width (miter),
        // but not without limit on the sharp spikes live data has
        const Pt seg = i < n - 1 ? dNext : dPrev;
        const float cosA = std::fabs(nrm.x * -seg.y + nrm.y * seg.x);
        const float scale = 1.0f / std::max(cosA, 0.5f);
        const float inner = core * scale, outer = (core + fringe) * scale;
        setVertex(v[4 * i + 0], pts[i].x + nrm.x * outer, pts[i].y + nrm.y * outer, c, 0.0f);
        setVertex(v[4 * i + 1], pts[i].x + nrm.x * inner, pts[i].y + nrm.y * inner, c, 1.0f);
        setVertex(v[4 * i + 2], pts[i].x - nrm.x * inner, pts[i].y - nrm.y * inner, c, 1.0f);
        setVertex(v[4 * i + 3], pts[i].x - nrm.x * outer, pts[i].y - nrm.y * outer, c, 0.0f);
    }
    for (int i = 0; i < n - 1; ++i) {
        for (int k = 0; k < 3; ++k) {
            const quint16 a = quint16(4 * i + k), b = quint16(a + 1), c2 = quint16(a + 4), d = quint16(a + 5);
            *idx++ = a; *idx++ = b; *idx++ = c2;
            *idx++ = b; *idx++ = d; *idx++ = c2;
        }
    }
    node->markDirty(QSGNode::DirtyGeometry);
}

QVector<double> copySeries(const QString &key, int capacity)
{
    QVector<double> out;
    const HistoryStore *store = HistoryStore::instance();
    const HistoryStore::Series *s = store && !key.isEmpty() ? store->series(key) : nullptr;
    if (!s)
        return out;
    const int n = std::min(s->size(), std::max(2, capacity));
    out.reserve(n);
    for (int i = s->size() - n; i < s->size(); ++i)
        out.append(s->at(i));
    return out;
}

} // namespace

SparkGraph::SparkGraph(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    if (HistoryStore *store = HistoryStore::instance())
        connect(store, &HistoryStore::ticked, this, &SparkGraph::refresh);
    connect(this, &SparkGraph::sourceChanged, this, &SparkGraph::refresh);
    connect(this, &SparkGraph::styleChanged, this, &QQuickItem::update);
}

void SparkGraph::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged && value.boolValue && m_stale)
        refresh();
}

void SparkGraph::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        update();
}

void SparkGraph::refresh()
{
    // Graphs on pages that aren't shown skip the work until they are
    if (!isVisible()) {
        m_stale = true;
        return;
    }
    m_stale = false;
    m_d1 = copySeries(m_source, m_capacity);
    m_d2 = copySeries(m_source2, m_capacity);
    double mx = m_maxValue;
    if (mx <= 0) {
        mx = m_minAutoMax;
        for (double v : std::as_const(m_d1))
            mx = std::max(mx, v);
        for (double v : std::as_const(m_d2))
            mx = std::max(mx, v);
        mx = niceCeil(mx);
    }
    if (mx != m_effMax) {
        m_effMax = mx;
        Q_EMIT effectiveMaxChanged();
    }
    update();
}

// Runs on the render thread while the GUI thread is blocked, so the members
// can be read safely here.
QSGNode *SparkGraph::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    const QRectF r = boundingRect();
    if (r.width() < 4 || r.height() < 4) {
        delete old;
        return nullptr;
    }

    QSGNode *root = old;
    if (!root) {
        root = new QSGNode;
        auto *grid = new QSGGeometryNode;
        auto *geo = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 0);
        geo->setDrawingMode(QSGGeometry::DrawLines);
        geo->setLineWidth(1);
        grid->setGeometry(geo);
        grid->setFlag(QSGNode::OwnsGeometry);
        grid->setMaterial(new QSGFlatColorMaterial);
        grid->setFlag(QSGNode::OwnsMaterial);
        root->appendChildNode(grid);
        root->appendChildNode(coloredNode(QSGGeometry::DrawTriangleStrip));  // Fill2
        root->appendChildNode(coloredNode(QSGGeometry::DrawTriangles));      // Line2
        root->appendChildNode(coloredNode(QSGGeometry::DrawTriangleStrip));  // Fill1
        root->appendChildNode(coloredNode(QSGGeometry::DrawTriangles));      // Line1
    }
    auto child = [root](Child c) { return static_cast<QSGGeometryNode *>(root->childAtIndex(c)); };

    // Grid: three horizontal lines, on pixel centres so they stay crisp
    {
        QSGGeometryNode *grid = child(Grid);
        QSGGeometry *geo = grid->geometry();
        if (m_grid) {
            geo->allocate(6);
            auto *v = geo->vertexDataAsPoint2D();
            for (int i = 1; i < 4; ++i) {
                const float y = float(std::round(r.top() + r.height() * i / 4.0) + 0.5);
                v[2 * (i - 1)].set(float(r.left()), y);
                v[2 * (i - 1) + 1].set(float(r.right()), y);
            }
        } else {
            geo->allocate(0);
        }
        auto *mat = static_cast<QSGFlatColorMaterial *>(grid->material());
        if (mat->color() != m_gridColor) {
            mat->setColor(m_gridColor);
            grid->markDirty(QSGNode::DirtyMaterial);
        }
        grid->markDirty(QSGNode::DirtyGeometry);
    }

    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const float fringe = float(1.0 / std::max<qreal>(dpr, 1.0));
    const QVector<Pt> p2 = layout(m_d2, r, m_capacity, m_effMax, m_lineWidth);
    const QVector<Pt> p1 = layout(m_d1, r, m_capacity, m_effMax, m_lineWidth);
    buildFill(child(Fill2), p2, r, m_color2);
    buildLine(child(Line2), p2, m_color2, float(m_lineWidth), fringe);
    buildFill(child(Fill1), p1, r, m_color);
    buildLine(child(Line1), p1, m_color, float(m_lineWidth), fringe);
    return root;
}
