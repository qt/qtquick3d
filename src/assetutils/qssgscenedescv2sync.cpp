// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgscenedescv2sync_p.h"
#include "qssgscenedescv2_p.h"

#include <QtQuick3D/private/qquick3dobject_p.h>
#include <QtQuick3D/qquick3dobject.h>

QT_BEGIN_NAMESPACE

namespace QSSGSceneDescV2 {

SyncAgent::SyncAgent(Object *owner, QObject *live, Component *component)
    : m_owner(owner), m_live(live), m_component(component)
{
}

SyncAgent::~SyncAgent()
{
    disconnectAll();
    unobserveChildren();
}

void SyncAgent::connectNotifySignals()
{
    if (!m_live)
        return;

    const QMetaObject *mo = m_live->metaObject();
    const int slotIndex = metaObject()->indexOfMethod("onNotified()");
    if (slotIndex < 0)
        return;

    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        // Only observe user-facing properties; internal/structural ones (parent,
        // children, ...) are DESIGNABLE false and would only add noise.
        if (!p.hasNotifySignal() || !Object::isUserFacingProperty(p) || !m_owner->observesProperty(p))
            continue;
        const int signalIndex = p.notifySignalIndex();
        m_signalToProp[signalIndex] = i;
        m_connections.push_back(
                QMetaObject::connect(m_live, signalIndex, this, slotIndex, Qt::DirectConnection));
    }
}

void SyncAgent::disconnectAll()
{
    for (const QMetaObject::Connection &c : m_connections)
        QObject::disconnect(c);
    m_connections.clear();
    m_signalToProp.clear();
}

void SyncAgent::observeChildren()
{
    if (m_observingChildren || !m_live)
        return;
    if (auto *q3d = qobject_cast<QQuick3DObject *>(m_live.data())) {
        QQuick3DObjectPrivate::get(q3d)->addItemChangeListener(this, QQuick3DObjectPrivate::Children);
        m_observingChildren = true;
    }
}

void SyncAgent::unobserveChildren()
{
    if (!m_observingChildren)
        return;
    if (auto *q3d = qobject_cast<QQuick3DObject *>(m_live.data()))
        QQuick3DObjectPrivate::get(q3d)->removeItemChangeListener(this, QQuick3DObjectPrivate::Children);
    m_observingChildren = false;
}

void SyncAgent::onNotified()
{
    if (m_guard || !m_owner)
        return;
    Guard g(this);
    const int signalIndex = senderSignalIndex();
    const auto it = m_signalToProp.find(signalIndex);
    if (it == m_signalToProp.end())
        return;
    m_owner->handleLivePropertyChanged(it->second);
}

void SyncAgent::itemChildAdded(QQuick3DObject *, QQuick3DObject *child)
{
    if (m_guard || !m_owner)
        return;
    // Only Nodes observe children, so the owner is always a Node here.
    static_cast<Node *>(m_owner)->handleLiveChildAdded(child);
}

void SyncAgent::itemChildRemoved(QQuick3DObject *parent, QQuick3DObject *child)
{
    if (m_guard || !m_owner)
        return;
    // A parent being destroyed lets go of its children first; they are not
    // removed from the scene.
    if (QQuick3DObjectPrivate::get(parent)->inDestructor)
        return;
    static_cast<Node *>(m_owner)->handleLiveChildRemoved(child);
}

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#include "moc_qssgscenedescv2sync_p.cpp"
