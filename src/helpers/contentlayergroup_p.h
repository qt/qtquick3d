// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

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

#ifndef CONTENTLAYERGROUP_H
#define CONTENTLAYERGROUP_H

#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/private/qquick3dobjectchangelistener_p.h>
#include <QtQuick3DHelpers/qtquick3dhelpersexports.h>

#include <QtCore/qpointer.h>
#include <QtCore/qlist.h>

QT_BEGIN_NAMESPACE

class Q_QUICK3DHELPERS_EXPORT ContentLayerGroup : public QQuick3DNode, public QQuick3DObjectChangeListener
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ContentLayerGroup)
    QML_ADDED_IN_VERSION(6, 13)

public:
    ContentLayerGroup();
    ~ContentLayerGroup() override;

protected:
    void itemChildAdded(QQuick3DObject *parent, QQuick3DObject *child) override;
    void itemChildRemoved(QQuick3DObject *parent, QQuick3DObject *child) override;

private Q_SLOTS:
    void restamp();

private:
    void flushRestamp();
    void applyToSubtree(QQuick3DNode *node);
    void detachFromSubtree(QQuick3DObject *object);
    bool isStillInThisGroup(QQuick3DNode *node) const;

    QList<QPointer<QQuick3DObject>> m_pendingRoots;
    bool m_restampScheduled = false;
};

QT_END_NAMESPACE

#endif // CONTENTLAYERGROUP_H
