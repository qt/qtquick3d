// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "contentlayergroup_p.h"

#include <QtQuick3D/private/qquick3dobject_p.h>

#include <utility>

QT_BEGIN_NAMESPACE

/*!
    \qmltype ContentLayerGroup
    \inqmlmodule QtQuick3D.Helpers
    \inherits Node
    \brief A grouping node that propagates its content layers to all descendants.
    \since 6.13

    ContentLayerGroup is a convenience node that assigns its own
    \l {Node::layers}{layers} value to every descendant node in its subtree. It
    exists because \l {Node::layers}{layers} is otherwise a strictly per-node
    property; assigning a whole sub-scene, such as an imported model, to a layer
    would normally require tagging each node individually.

    Any value set on \l {Node::layers}{layers} is stamped onto the descendants
    when it changes, and onto any node added to the subtree afterwards. This
    makes the group work with content created at runtime, such as a
    \l RuntimeLoader populating its children when a model is loaded. Additions
    are processed on the next event loop iteration, after construction of the
    new subtree has completed.

    \qml
    ContentLayerGroup {
        layers: ContentLayer.Layer2

        RuntimeLoader {
            source: "car.gltf"
        }
    }
    \endqml

    Only the subtree of a newly added node is stamped. A \l {Node::layers}{layers}
    value set explicitly on a node after it has been stamped is kept when other
    nodes are added to or removed from the group, until the group's own
    \l {Node::layers}{layers} value changes.

    \note Assignment is one-way and sticky: removing a node from the group, or
    reparenting it elsewhere, does not restore its previous layer value.

    \note A nested ContentLayerGroup owns its own subtree. The outer group does
    not stamp the inner group or its descendants, allowing layer assignments to
    be scoped.

    \note Changing \l {Node::layers}{layers} after the scene is set up re-stamps
    every descendant and is comparatively expensive. It is intended for initial
    configuration, not for frequent or per-frame changes.

    \sa ContentLayer, {Node::layers}
*/

ContentLayerGroup::ContentLayerGroup() : QQuick3DNode()
{
    // Re-stamp the whole subtree whenever the group's layer mask changes.
    connect(this, &QQuick3DNode::layersChanged, this, &ContentLayerGroup::restamp);
    // Listen for children added to the group itself; descendants get the listener
    // when they are stamped.
    QQuick3DObjectPrivate::get(this)->updateOrAddItemChangeListener(this, QQuick3DObjectPrivate::Children);
}

ContentLayerGroup::~ContentLayerGroup()
{
    // The listener is stored as a raw pointer on every node in the subtree, and the
    // subtree may outlive the group, so remove it everywhere while the tree is still
    // intact. This also covers the group itself, as ~QQuick3DObject() unparents our
    // children and would otherwise call back into a partially destroyed object.
    detachFromSubtree(this);
}

void ContentLayerGroup::restamp()
{
    applyToSubtree(this);
}

void ContentLayerGroup::itemChildAdded(QQuick3DObject *parent, QQuick3DObject *child)
{
    Q_UNUSED(parent);

    // Only the added child's subtree is stamped, so layers set on other nodes after
    // they were stamped are left alone. The child might still be in its base class
    // constructor at this point (for example when created with new QQuick3DNode(parent)),
    // so the type check and the walk are deferred until construction has completed.
    m_pendingRoots.append(child);

    if (m_restampScheduled)
        return;
    m_restampScheduled = true;

    QMetaObject::invokeMethod(this, [this]() { flushRestamp(); }, Qt::QueuedConnection);
}

void ContentLayerGroup::itemChildRemoved(QQuick3DObject *parent, QQuick3DObject *child)
{
    Q_UNUSED(parent);

    // The child is no longer part of the group, so stop listening to it and its
    // descendants. Removal does not change any layer values.
    detachFromSubtree(child);
}

void ContentLayerGroup::flushRestamp()
{
    m_restampScheduled = false;
    const auto roots = std::exchange(m_pendingRoots, { });

    for (const QPointer<QQuick3DObject> &root : roots) {
        // Skip objects destroyed, reparented out of the group, or now owned by a nested
        // group between the change and this deferred flush.
        auto *node = qobject_cast<QQuick3DNode *>(root.data());
        if (node && isStillInThisGroup(node))
            applyToSubtree(node);
    }
}

bool ContentLayerGroup::isStillInThisGroup(QQuick3DNode *node) const
{
    for (QQuick3DObject *p = node->parentItem(); p != nullptr; p = p->parentItem()) {
        if (p == this)
            return true;
        // A nested ContentLayerGroup now owns this node; it is no longer ours to stamp.
        if (qobject_cast<ContentLayerGroup *>(p) != nullptr)
            return false;
    }
    return false;
}

void ContentLayerGroup::applyToSubtree(QQuick3DNode *node)
{
    // A nested ContentLayerGroup is responsible for its own subtree, so leave it,
    // and everything below it, untouched.
    if (node != this && qobject_cast<ContentLayerGroup *>(node) != nullptr)
        return;

    // The group node itself already carries the mask...
    if (node != this)
        node->setLayers(layers());

    // Listen for future additions to this part of the subtree. The update variant
    // avoids registering twice when a node is stamped again.
    QQuick3DObjectPrivate::get(node)->updateOrAddItemChangeListener(this, QQuick3DObjectPrivate::Children);

    const auto childObjects = node->childItems();
    for (QQuick3DObject *child : childObjects) {
        if (auto *childNode = qobject_cast<QQuick3DNode *>(child))
            applyToSubtree(childNode);
    }
}

void ContentLayerGroup::detachFromSubtree(QQuick3DObject *object)
{
    // Nothing below a nested group carries our listener.
    if (object != this && qobject_cast<ContentLayerGroup *>(object) != nullptr)
        return;

    QQuick3DObjectPrivate *d = QQuick3DObjectPrivate::get(object);
    d->removeItemChangeListener(this, QQuick3DObjectPrivate::Children);

    const auto childObjects = d->childItems;
    for (QQuick3DObject *child : childObjects)
        detachFromSubtree(child);
}

QT_END_NAMESPACE
