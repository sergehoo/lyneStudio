#include "outputs/OutputMirror.h"

#include "outputs/OutputTap.h"

#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>

namespace lyne {

OutputMirror::OutputMirror(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

OutputMirror::~OutputMirror()
{
    if (m_viewing && m_tap)
        m_tap->removeViewer();
}

QObject *OutputMirror::tapObject() const
{
    return m_tap.data();
}

void OutputMirror::setTap(QObject *object)
{
    auto *tap = qobject_cast<OutputTap *>(object);
    if (tap == m_tap.data())
        return;
    if (m_viewing && m_tap)
        m_tap->removeViewer();
    m_viewing = false;
    disconnect(m_frameConnection);
    m_tap = tap;
    if (m_tap) {
        m_frameConnection = connect(m_tap, &OutputTap::frameChanged, this, [this] {
            m_textureDirty = true;
            update();
            emit frameChanged();
        });
    }
    m_textureDirty = true;
    updateViewing();
    update();
    emit tapChanged();
    emit frameChanged();
}

bool OutputMirror::hasFrame() const
{
    return m_tap && !m_tap->frame().isNull();
}

int OutputMirror::frameSerial() const
{
    return m_tap ? m_tap->frameSerial() : 0;
}

void OutputMirror::componentComplete()
{
    QQuickItem::componentComplete();
    updateViewing();
}

void OutputMirror::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged || change == ItemSceneChange)
        updateViewing();
}

// La prise d'image ne tourne que pour un cadre réellement visible dans une fenêtre.
void OutputMirror::updateViewing()
{
    const bool viewing = m_tap && isComponentComplete() && isVisible() && window();
    if (viewing == m_viewing)
        return;
    m_viewing = viewing;
    if (viewing)
        m_tap->addViewer();
    else if (m_tap)
        m_tap->removeViewer();
}

QSGNode *OutputMirror::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(oldNode);
    const QImage frame = m_tap ? m_tap->frame() : QImage();
    if (frame.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setFiltering(QSGTexture::Linear);
        node->setOwnsTexture(true);
        m_textureDirty = true;
    }
    if (m_textureDirty || m_shownSerial != m_tap->frameSerial()) {
        node->setTexture(window()->createTextureFromImage(frame));
        m_shownSerial = m_tap->frameSerial();
        m_textureDirty = false;
    }
    // Image entière, centrée, à ses proportions.
    const QSizeF shown = QSizeF(frame.size()).scaled(size(), Qt::KeepAspectRatio);
    node->setRect(QRectF(QPointF((width() - shown.width()) / 2, (height() - shown.height()) / 2), shown));
    return node;
}

} // namespace lyne
