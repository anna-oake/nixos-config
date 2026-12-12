#pragma once
#include <QQuickItem>

class ContactSurface : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int down READ down NOTIFY countsChanged FINAL)
    Q_PROPERTY(int peak READ peak NOTIFY countsChanged FINAL)
public:
    ContactSurface();
    int down() const { return positions.size(); }
    int peak() const { return maximum; }
    Q_INVOKABLE void reset();
signals:
    void countsChanged();

protected:
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QHash<int, QPointF> positions;
    int maximum = 0;
};
