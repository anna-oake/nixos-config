#pragma once
#include <QQuickItem>
class PeripheralTests;

class MotionTrace : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int axis MEMBER axis REQUIRED FINAL)
    Q_PROPERTY(QColor ink MEMBER ink REQUIRED FINAL)
public:
    MotionTrace();

protected:
    void componentComplete() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    PeripheralTests *tests = nullptr;
    int axis = 0;
    QColor ink;
};
