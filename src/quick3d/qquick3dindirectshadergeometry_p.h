// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef Q_QUICK3D_INDIRECTSHADERGEOMETRY_P_H
#define Q_QUICK3D_INDIRECTSHADERGEOMETRY_P_H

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

#include <QtQuick3D/private/qquick3dshadergeometry_p.h>
#include <QtQuick3D/private/qquick3dshaderstoragebuffer_p.h>

QT_BEGIN_NAMESPACE

class QQuick3DIndirectShaderGeometryPrivate : public QQuick3DShaderGeometryBasePrivate
{
public:
    QQuick3DIndirectShaderGeometryPrivate();

    QQuick3DShaderStorageBuffer *m_buffer = nullptr;
    int m_offset = 0;
    int m_drawCount = 1;
    int m_drawStride = 16;
};

class Q_QUICK3D_EXPORT QQuick3DIndirectShaderGeometry : public QQuick3DShaderGeometryBase
{
    Q_OBJECT
    QML_NAMED_ELEMENT(IndirectShaderGeometry)
    QML_ADDED_IN_VERSION(6, 13)
    Q_PROPERTY(QQuick3DShaderStorageBuffer *buffer READ buffer WRITE setBuffer NOTIFY bufferChanged FINAL)
    Q_PROPERTY(int offset READ offset WRITE setOffset NOTIFY offsetChanged FINAL)
    Q_PROPERTY(int drawCount READ drawCount WRITE setDrawCount NOTIFY drawCountChanged FINAL)
    Q_PROPERTY(int stride READ stride WRITE setStride NOTIFY strideChanged FINAL)

public:
    explicit QQuick3DIndirectShaderGeometry(QQuick3DObject *parent = nullptr);
    ~QQuick3DIndirectShaderGeometry() override;

    QQuick3DShaderStorageBuffer *buffer() const;
    void setBuffer(QQuick3DShaderStorageBuffer *buffer);

    int offset() const;
    void setOffset(int offset);

    int drawCount() const;
    void setDrawCount(int drawCount);

    int stride() const;
    void setStride(int stride);

Q_SIGNALS:
    void bufferChanged();
    void offsetChanged();
    void drawCountChanged();
    void strideChanged();

protected:
    QSSGRenderGraphObject *updateSpatialNode(QSSGRenderGraphObject *node) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    quint32 subsetCount() const override;

private:
    Q_DECLARE_PRIVATE(QQuick3DIndirectShaderGeometry)
};

QT_END_NAMESPACE

#endif // Q_QUICK3D_INDIRECTSHADERGEOMETRY_P_H
