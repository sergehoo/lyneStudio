#pragma once

#include <QPointer>
#include <QQuickItem>

namespace lyne {

class OutputTap;

// Le cadre de sortie : montre, à la régie, la dernière image relue sur une
// sortie (OutputTap). Tant qu'il est visible, il demande la prise d'image ;
// caché, il la laisse s'arrêter. L'image est montrée entière, sans déformation.
class OutputMirror : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *tap READ tapObject WRITE setTap NOTIFY tapChanged)
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY frameChanged)
    Q_PROPERTY(int frameSerial READ frameSerial NOTIFY frameChanged)

public:
    explicit OutputMirror(QQuickItem *parent = nullptr);
    ~OutputMirror() override;

    QObject *tapObject() const;
    void setTap(QObject *tap);
    bool hasFrame() const;
    int frameSerial() const;

signals:
    void tapChanged();
    void frameChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void componentComplete() override;

private:
    void updateViewing();

    QPointer<OutputTap> m_tap;
    QMetaObject::Connection m_frameConnection;
    bool m_viewing = false;
    bool m_textureDirty = true;
    int m_shownSerial = -1;
};

} // namespace lyne
