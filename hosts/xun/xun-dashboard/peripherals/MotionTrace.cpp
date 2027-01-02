#include "MotionTrace.h"
#include "PeripheralTests.h"
#include <QQmlEngine>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>

MotionTrace::MotionTrace() { setFlag(ItemHasContents); }

void MotionTrace::componentComplete()
{
    QQuickItem::componentComplete();
    tests = qmlEngine(this)->singletonInstance<PeripheralTests *>("Xun", "PeripheralTests");
    connect(tests, &PeripheralTests::samplesChanged, this, &QQuickItem::update);
}

QSGNode *MotionTrace::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (!tests || axis < 0 || axis >= 3 || tests->history().empty()) {
        delete old;
        return nullptr;
    }
    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *line = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), PeripheralTests::sampleLimit);
        line->setDrawingMode(QSGGeometry::DrawLineStrip);
        line->setLineWidth(2);
        node->setGeometry(line);
        node->setFlag(QSGNode::OwnsGeometry);
        auto *material = new QSGFlatColorMaterial;
        material->setColor(ink);
        node->setMaterial(material);
        node->setFlag(QSGNode::OwnsMaterial);
    }
    // Qt blocks the GUI thread during scene graph synchronization.
    const auto &samples = tests->history();
    auto *line = node->geometry();
    line->setVertexCount(samples.size());
    auto *vertex = line->vertexDataAsPoint2D();
    const auto start = samples.back().time - PeripheralTests::historyMicros;
    for (const auto &sample : samples) {
        vertex->set(width() * (sample.time - start) / PeripheralTests::historyMicros,
                    height() * (.5 - sample.axis[axis] / 40.));
        ++vertex;
    }
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
