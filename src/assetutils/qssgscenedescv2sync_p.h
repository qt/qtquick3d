// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGSCENEDESCRIPTION_V2_SYNC_P_H
#define QSSGSCENEDESCRIPTION_V2_SYNC_P_H

//
//  W A R N I N G
//  -------------
//
// This file is not part of the Qt API.  It exists purely as an
// implementation detail.  This header file may change from version to
// version without notice, or even be removed.
//
// We mean it.
//

#include <QtQuick3DAssetUtils/private/qtquick3dassetutilsglobal_p.h>

#include <QtQuick3D/private/qquick3dobjectchangelistener_p.h>

#include <QtCore/qobject.h>
#include <QtCore/qpointer.h>

#include <unordered_map>
#include <vector>

QT_BEGIN_NAMESPACE

class QQuick3DObject;

namespace QSSGSceneDescV2 {

class Object;
class Node;
class Component;

// Observes an attached Object's live object, so Object itself need not be a
// QObject. One guard against echoes covers property and child changes, since
// everything runs synchronously on the GUI thread.
class Q_QUICK3DASSETUTILS_EXPORT SyncAgent : public QObject, public QQuick3DObjectChangeListener
{
    Q_OBJECT
public:
    SyncAgent(Object *owner, QObject *live, Component *component);
    ~SyncAgent() override;

    QObject *live() const { return m_live; }

    // obj -> desc property direction: connect to every NOTIFY signal of the live
    // object's properties and remember which signal maps to which property.
    void connectNotifySignals();
    void disconnectAll();

    // obj -> desc structural direction: observe spatial child add/remove.
    void observeChildren();
    void unobserveChildren();

    // Re-entrancy guard shared by both directions.
    bool inSync() const { return m_guard; }
    struct Guard
    {
        SyncAgent *agent;
        explicit Guard(SyncAgent *a) : agent(a)
        {
            if (agent)
                agent->m_guard = true;
        }
        ~Guard()
        {
            if (agent)
                agent->m_guard = false;
        }
        Q_DISABLE_COPY(Guard)
    };

    // QQuick3DObjectChangeListener. QtQuick3D does not call itemDestroyed(), so
    // destruction of a tracked child is observed via the parent's
    // itemChildRemoved() (the destructor reparents children to null), and a
    // destroyed object we hold is nulled by our QPointer. Removals from a
    // parent that is itself being destroyed are ignored.
    void itemChildAdded(QQuick3DObject *parent, QQuick3DObject *child) override;
    void itemChildRemoved(QQuick3DObject *parent, QQuick3DObject *child) override;

private Q_SLOTS:
    // Universal slot connected to every property NOTIFY signal; uses
    // senderSignalIndex() to learn which property changed.
    void onNotified();

private:
    Object *m_owner = nullptr;
    QPointer<QObject> m_live;
    Component *m_component = nullptr;
    std::unordered_map<int, int> m_signalToProp; // notify signal index -> property index
    std::vector<QMetaObject::Connection> m_connections;
    bool m_guard = false;
    bool m_observingChildren = false;
};

} // namespace QSSGSceneDescV2

QT_END_NAMESPACE

#endif // QSSGSCENEDESCRIPTION_V2_SYNC_P_H
