#include "ContactSurface.h"
#include <QSGSimpleRectNode>
#include <QSGTransformNode>
#include <QTouchEvent>

ContactSurface::ContactSurface()
{
    setFlag(ItemHasContents);
    setAcceptTouchEvents(true);
}

void ContactSurface::reset()
{
    positions.clear();
    maximum = 0;
    emit countsChanged();
    update();
}

void ContactSurface::touchUngrabEvent()
{
    positions.clear();
    emit countsChanged();
    update();
}

void ContactSurface::touchEvent(QTouchEvent *event)
{
    if (event->type() == QEvent::TouchCancel) {
        touchUngrabEvent();
        return;
    }
    const int previous = down();
    for (const auto &point : event->points()) {
        if (point.state() == QEventPoint::Released)
            positions.remove(point.id());
        else
            positions.insert(point.id(), point.position());
    }
    if (previous != down()) {
        maximum = std::max(maximum, down());
        emit countsChanged();
    }
    event->accept();
    update();
}

QSGNode *ContactSurface::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = old ? old : new QSGNode;
    auto *node = root->firstChild();
    for (const QPointF &position : std::as_const(positions)) {
        auto *marker = static_cast<QSGTransformNode *>(node);
        if (!marker) {
            marker = new QSGTransformNode;
            const QColor ink("#fa503c");
            marker->appendChildNode(new QSGSimpleRectNode(QRectF(-23, -1, 46, 2), ink));
            marker->appendChildNode(new QSGSimpleRectNode(QRectF(-1, -23, 2, 46), ink));
            marker->appendChildNode(new QSGSimpleRectNode(QRectF(-4, -4, 8, 8), Qt::white));
            root->appendChildNode(marker);
        }
        QMatrix4x4 matrix;
        matrix.translate(position.x(), position.y());
        marker->setMatrix(matrix);
        node = marker->nextSibling();
    }
    while (node) {
        auto *next = node->nextSibling();
        delete node;
        node = next;
    }
    return root;
}
