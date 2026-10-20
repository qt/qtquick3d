// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include "qquick3dshadergeometry_p.h"

#include <cfloat>

QT_BEGIN_NAMESPACE

/*!
    \qmltype ShaderGeometry
    \inherits Geometry
    \inqmlmodule QtQuick3D
    \since 6.13
    \brief Geometry with no vertex data, generated in the vertex shader.

    Draws \l vertexCount vertices with no vertex buffer. Each position is
    derived in the vertex shader from \c VERTEX_INDEX.

    This is for geometry that is cheaper to compute than to upload from CPU memory,
    or that is already on the GPU in some other form, e.g. a storage buffer written
    by a compute shader.

    \note ShaderGeometry must be used with a \l CustomMaterial that has a vertex shader.
    A warning will be printed otherwise.

    A subdivided plane is a simple example of where this can be useful. It does not need stored
    data, since every vertex position is a function of the index.

    \badcode
    Model {
        geometry: ShaderGeometry {
            vertexCount: 127 * 127 * 6      // two triangles per grid cell
            boundsMinimum: Qt.vector3d(-2000, -300, -2000)
            boundsMaximum: Qt.vector3d(2000, 300, 2000)
        }
        materials: CustomMaterial { vertexShader: "grid.vert" }
    }
    \endcode

    where \c grid.vert turns the index into a position:

    \badcode
    void MAIN()
    {
        int tri = VERTEX_INDEX / 3;
        int corner = VERTEX_INDEX % 3;
        // ... derive x and z from the cell, y from wherever you like
        VERTEX = vec3(x, y, z);
    }
    \endcode

    The shader above is for a \e shaded material. For an \e unshaded
    \l CustomMaterial, there is no generated code, so \c VERTEX has no effect.
    In this case, the shader has to calculate \c POSITION itself:

    \badcode
    void MAIN()
    {
        // ... derive pos from VERTEX_INDEX as above
        POSITION = MODELVIEWPROJECTION_MATRIX * vec4(pos, 1.0);
    }
    \endcode

    \note Set \l boundsMinimum and \l boundsMaximum to enable frustum
    culling, and also to let the geometry cast a shadow. If bounds are not set,
    the extent cannot be known.

    \note Morph targets, skinning, per-vertex
    \l{Model::pickable}{picking} and lightmap baking are all unavailable, since they need real
    vertex data. Ray picking hits the box given by \l boundsMinimum and
    \l boundsMaximum instead. Without bounds, or with \l ShaderInstancing, the
    model cannot be picked. Do not set
    \l{Model::usedInBakedLighting}{usedInBakedLighting} on the model: lightmap
    baking will skip it with a warning.

    \note The model does not contribute motion vectors, so effects relying on
    them, such as temporal anti-aliasing, do not see its motion.

    \sa IndirectShaderGeometry, ShaderInstancing, CustomMaterial
*/

QQuick3DShaderGeometryBasePrivate::QQuick3DShaderGeometryBasePrivate(Flags flags)
    : QQuick3DGeometryPrivate(flags)
{
}

QQuick3DShaderGeometryBase::QQuick3DShaderGeometryBase(QQuick3DShaderGeometryBasePrivate &dd, QQuick3DObject *parent)
    : QQuick3DGeometry(dd, parent)
{
}

QQuick3DShaderGeometryBase::~QQuick3DShaderGeometryBase() { }

QQuick3DShaderGeometry::QQuick3DShaderGeometry(QQuick3DObject *parent)
    : QQuick3DShaderGeometryBase(*new QQuick3DShaderGeometryPrivate, parent)
{
    updateData();
}

QQuick3DShaderGeometry::~QQuick3DShaderGeometry() { }

/*!
    \qmlproperty int ShaderGeometry::vertexCount

    The number of vertices to draw. Zero, the default, draws nothing.
*/

int QQuick3DShaderGeometry::vertexCount() const
{
    Q_D(const QQuick3DShaderGeometry);
    return d->m_vertexCount;
}

void QQuick3DShaderGeometry::setVertexCount(int vertexCount)
{
    Q_D(QQuick3DShaderGeometry);
    if (d->m_vertexCount == vertexCount)
        return;
    if (vertexCount < 0) {
        qWarning("ShaderGeometry.vertexCount cannot be negative");
        return;
    }
    d->m_vertexCount = vertexCount;
    updateData();
    update();
    emit vertexCountChanged();
}

quint32 QQuick3DShaderGeometry::subsetCount() const
{
    Q_D(const QQuick3DShaderGeometry);
    return quint32(d->m_vertexCount);
}

/*!
    \qmlproperty enumeration ShaderGeometry::primitiveType

    How the vertices are assembled into primitives. The values are
    the same as used by \l{QQuick3DGeometry::setPrimitiveType}:

    \value ShaderGeometry.Points
    \value ShaderGeometry.LineStrip
    \value ShaderGeometry.Lines
    \value ShaderGeometry.TriangleStrip
    \value ShaderGeometry.TriangleFan (not supported on all APIs)
    \value ShaderGeometry.Triangles  (default)
*/

QQuick3DGeometry::PrimitiveType QQuick3DShaderGeometryBase::primitive() const
{
    Q_D(const QQuick3DShaderGeometryBase);
    return d->m_primitive;
}

// We can't name it setPrimitiveType, because of QQuick3DGeometry::setPrimitiveType

void QQuick3DShaderGeometryBase::setPrimitive(PrimitiveType primitive)
{
    Q_D(QQuick3DShaderGeometryBase);
    if (d->m_primitive == primitive)
        return;
    d->m_primitive = primitive;
    updateData();
    update();
    emit primitiveChanged();
}

/*!
    \qmlproperty vector3d ShaderGeometry::boundsMinimum

    One corner of the box the generated vertices stay inside. Set it, together
    with \l boundsMaximum, to enable frustum culling and to let the geometry
    cast a shadow.

    \sa boundsMaximum
*/

QVector3D QQuick3DShaderGeometryBase::boundsMinimum() const
{
    Q_D(const QQuick3DShaderGeometryBase);
    return d->m_boundsMinimum;
}

void QQuick3DShaderGeometryBase::setBoundsMinimum(const QVector3D &boundsMinimum)
{
    Q_D(QQuick3DShaderGeometryBase);
    if (d->m_boundsSet && d->m_boundsMinimum == boundsMinimum)
        return;
    d->m_boundsMinimum = boundsMinimum;
    d->m_boundsSet = true;
    updateData();
    update();
    emit boundsMinimumChanged();
}

/*!
    \qmlproperty vector3d ShaderGeometry::boundsMaximum

    The opposite corner to \l boundsMinimum.

    \sa boundsMinimum
*/

QVector3D QQuick3DShaderGeometryBase::boundsMaximum() const
{
    Q_D(const QQuick3DShaderGeometryBase);
    return d->m_boundsMaximum;
}

void QQuick3DShaderGeometryBase::setBoundsMaximum(const QVector3D &boundsMaximum)
{
    Q_D(QQuick3DShaderGeometryBase);
    if (d->m_boundsSet && d->m_boundsMaximum == boundsMaximum)
        return;
    d->m_boundsMaximum = boundsMaximum;
    d->m_boundsSet = true;
    updateData();
    update();
    emit boundsMaximumChanged();
}

void QQuick3DShaderGeometryBase::updateData()
{
    Q_D(QQuick3DShaderGeometryBase);
    clear();
    setPrimitiveType(d->m_primitive);

    QVector3D min = d->m_boundsMinimum;
    QVector3D max = d->m_boundsMaximum;
    if (!d->m_boundsSet) {
        // Return an empty box, since a zero-sized one will be treated as a point.
        min = QVector3D(FLT_MAX, FLT_MAX, FLT_MAX);
        max = -min;
    }
    setBounds(min, max);

    // Add a subset with count but no data to distinguish this from an empty geometry.
    if (const quint32 count = subsetCount())
        addSubset(0, count, min, max);
}

QT_END_NAMESPACE
