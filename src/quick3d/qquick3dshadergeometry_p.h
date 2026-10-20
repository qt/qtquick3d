// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef Q_QUICK3D_SHADERGEOMETRY_P_H
#define Q_QUICK3D_SHADERGEOMETRY_P_H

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

#include <QtQuick3D/private/qquick3dgeometry_p.h>

#include <QtGui/qvector3d.h>

QT_BEGIN_NAMESPACE

class Q_QUICK3D_EXPORT QQuick3DShaderGeometryBasePrivate : public QQuick3DGeometryPrivate
{
public:
    QQuick3DShaderGeometryBasePrivate() = default;
    explicit QQuick3DShaderGeometryBasePrivate(Flags flags);

    QQuick3DGeometry::PrimitiveType m_primitive = QQuick3DGeometry::PrimitiveType::Triangles;
    QVector3D m_boundsMinimum;
    QVector3D m_boundsMaximum;
    bool m_boundsSet = false;
};

class Q_QUICK3D_EXPORT QQuick3DShaderGeometryBase : public QQuick3DGeometry
{
    Q_OBJECT
    QML_ANONYMOUS
    QML_ADDED_IN_VERSION(6, 13)
    Q_PROPERTY(PrimitiveType primitiveType READ primitive WRITE setPrimitive NOTIFY primitiveChanged FINAL)
    Q_PROPERTY(QVector3D boundsMinimum READ boundsMinimum WRITE setBoundsMinimum NOTIFY boundsMinimumChanged FINAL)
    Q_PROPERTY(QVector3D boundsMaximum READ boundsMaximum WRITE setBoundsMaximum NOTIFY boundsMaximumChanged FINAL)

public:
    ~QQuick3DShaderGeometryBase() override;

    PrimitiveType primitive() const;
    void setPrimitive(PrimitiveType primitive);

    QVector3D boundsMinimum() const;
    void setBoundsMinimum(const QVector3D &boundsMinimum);

    QVector3D boundsMaximum() const;
    void setBoundsMaximum(const QVector3D &boundsMaximum);

Q_SIGNALS:
    void primitiveChanged();
    void boundsMinimumChanged();
    void boundsMaximumChanged();

protected:
    explicit QQuick3DShaderGeometryBase(QQuick3DShaderGeometryBasePrivate &dd, QQuick3DObject *parent = nullptr);
    virtual quint32 subsetCount() const = 0;
    void updateData();

private:
    Q_DECLARE_PRIVATE(QQuick3DShaderGeometryBase)
};

class QQuick3DShaderGeometryPrivate : public QQuick3DShaderGeometryBasePrivate
{
public:
    int m_vertexCount = 0;
};

class Q_QUICK3D_EXPORT QQuick3DShaderGeometry : public QQuick3DShaderGeometryBase
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ShaderGeometry)
    QML_ADDED_IN_VERSION(6, 13)
    Q_PROPERTY(int vertexCount READ vertexCount WRITE setVertexCount NOTIFY vertexCountChanged FINAL)

public:
    explicit QQuick3DShaderGeometry(QQuick3DObject *parent = nullptr);
    ~QQuick3DShaderGeometry() override;

    int vertexCount() const;
    void setVertexCount(int vertexCount);

Q_SIGNALS:
    void vertexCountChanged();

protected:
    quint32 subsetCount() const override;

private:
    Q_DECLARE_PRIVATE(QQuick3DShaderGeometry)
};

QT_END_NAMESPACE

#endif // Q_QUICK3D_SHADERGEOMETRY_P_H
