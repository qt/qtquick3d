// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include "qquick3dindirectshadergeometry_p.h"
#include "qquick3dobject_p.h"

#include <QtQuick3DRuntimeRender/private/qssgrendergeometry_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffer_p.h>

QT_BEGIN_NAMESPACE

/*!
    \qmltype IndirectShaderGeometry
    \inherits Geometry
    \inqmlmodule QtQuick3D
    \since 6.13
    \brief Geometry generated in the vertex shader, with the draw arguments read from a GPU buffer.

    Like \l ShaderGeometry, IndirectShaderGeometry has no vertex data: each
    position is derived in the vertex shader from \c VERTEX_INDEX. The
    difference is where the vertex count comes from. ShaderGeometry takes it
    from a property on the CPU side, whereas IndirectShaderGeometry reads it,
    together with the instance count, from a \l ShaderStorageBuffer at draw
    time. This means a \l ComputePass can decide how much to draw without the
    count having to be read back to the CPU.

    The \l buffer holds one or more draw commands in the layout used by
    \c glDrawArraysIndirect and \c vkCmdDrawIndirect, four 32-bit unsigned
    integers each:

    \badcode
    struct DrawCommand {
        uint vertexCount;
        uint instanceCount;
        uint firstVertex;
        uint firstInstance;
    };
    \endcode

    The instance count is part of the command, and \c INSTANCE_INDEX is
    available in the vertex shader. For a shaded material to place the
    instances with \c INSTANCE_TRANSFORM, set
    \l{Model::instancing}{instancing} to a \l ShaderInstancing, whose
    \l{ShaderInstancing::instanceCount}{instanceCount} is then ignored. If
    the \l Model has other \l{Model::instancing}{instancing} set, its
    per-instance data is still available to the shader, but the number of
    instances drawn is determined by the buffer.
    \note Keep \c firstInstance at zero: the behavior when \c{firstInstance != 0} differs between graphics APIs.

    The following example lets a compute shader decide the number of
    triangles, and draws them:

    \qml
    View3D {
        ShaderStorageBuffer {
            id: argsBuffer
            size: 16
        }

        Model {
            geometry: IndirectShaderGeometry { buffer: argsBuffer }
            materials: CustomMaterial { vertexShader: "triangles.vert" }

            ComputePass {
                computeShader: "count.comp"
                property ShaderStorageBuffer drawArgs: argsBuffer
                commands: [ Dispatch { groupCountX: 1 } ]
            }
        }
    }
    \endqml

    where \c count.comp writes the command:

    \badcode
    layout(local_size_x = 1) in;

    STORAGE_BUFFER(drawArgs, "writeonly") {
        uint vertexCount;
        uint instanceCount;
        uint firstVertex;
        uint firstInstance;
    }

    void main()
    {
        vertexCount = 3 * 100;
        instanceCount = 1;
        firstVertex = 0;
        firstInstance = 0;
    }
    \endcode

    \note IndirectShaderGeometry must be used with a \l CustomMaterial that has
    a vertex shader, as with \l ShaderGeometry.

    \note Indirect drawing requires a graphics API that supports it: OpenGL 4.0
    or newer, OpenGL ES 3.1 or newer, or Vulkan, Metal, or Direct3D. Otherwise
    nothing is drawn, and a warning is printed.

    \note If the \l buffer gets its content from a
    \l{ShaderStorageBuffer::bufferProvider}{bufferProvider}, the QRhiBuffer that
    the render extension supplies must have been created with the
    QRhiBuffer::IndirectBuffer usage flag.

    \note As with \l ShaderGeometry, the model is not frustum culled and casts
    no shadows unless \l boundsMinimum and \l boundsMaximum are set. Ray
    picking hits the box given by the bounds. Without bounds, or with
    \l ShaderInstancing, the model cannot be picked. Morph targets,
    skinning, lightmap baking and motion vectors are not supported.

    \sa ShaderGeometry, ShaderInstancing, ShaderStorageBuffer, ComputePass
*/

/*!
    \qmlproperty enumeration IndirectShaderGeometry::primitiveType

    How the vertices are assembled into primitives. See
    \l{ShaderGeometry::primitiveType}.
*/

/*!
    \qmlproperty vector3d IndirectShaderGeometry::boundsMinimum

    One corner of the box the generated vertices stay inside. See
    \l{ShaderGeometry::boundsMinimum}.
*/

/*!
    \qmlproperty vector3d IndirectShaderGeometry::boundsMaximum

    The opposite corner to \l boundsMinimum.
*/

// The buffer's backend node can be created after ours, see updateSpatialNode().
QQuick3DIndirectShaderGeometryPrivate::QQuick3DIndirectShaderGeometryPrivate()
    : QQuick3DShaderGeometryBasePrivate(Flags::RequiresSecondaryUpdate)
{
}

QQuick3DIndirectShaderGeometry::QQuick3DIndirectShaderGeometry(QQuick3DObject *parent)
    : QQuick3DShaderGeometryBase(*new QQuick3DIndirectShaderGeometryPrivate, parent)
{
    updateData();
}

QQuick3DIndirectShaderGeometry::~QQuick3DIndirectShaderGeometry() { }

/*!
    \qmlproperty ShaderStorageBuffer IndirectShaderGeometry::buffer

    The buffer containing the draw commands. If this is not set,
    nothing is drawn.
*/

QQuick3DShaderStorageBuffer *QQuick3DIndirectShaderGeometry::buffer() const
{
    Q_D(const QQuick3DIndirectShaderGeometry);
    return d->m_buffer;
}

void QQuick3DIndirectShaderGeometry::setBuffer(QQuick3DShaderStorageBuffer *buffer)
{
    Q_D(QQuick3DIndirectShaderGeometry);
    if (d->m_buffer == buffer)
        return;
    QQuick3DObjectPrivate::attachWatcher(this, &QQuick3DIndirectShaderGeometry::setBuffer, buffer, d->m_buffer);
    d->m_buffer = buffer;
    updateData();
    update();
    emit bufferChanged();
}

/*!
    \qmlproperty int IndirectShaderGeometry::offset

    The byte offset of the first draw command in \l buffer. It must be a
    multiple of 4. The default value is 0.
*/

int QQuick3DIndirectShaderGeometry::offset() const
{
    Q_D(const QQuick3DIndirectShaderGeometry);
    return d->m_offset;
}

void QQuick3DIndirectShaderGeometry::setOffset(int offset)
{
    Q_D(QQuick3DIndirectShaderGeometry);
    if (d->m_offset == offset)
        return;
    if (offset < 0 || offset % 4 != 0) {
        qWarning("IndirectShaderGeometry.offset must be a non-negative multiple of 4");
        return;
    }
    d->m_offset = offset;
    update();
    emit offsetChanged();
}

/*!
    \qmlproperty int IndirectShaderGeometry::drawCount

    The number of draw commands to read from \l buffer. Zero draws nothing.
    The default value is 1.

    Values greater than 1 will be emulated by separate draw calls if the
    GPU does not support multi-draw indirect.
*/

int QQuick3DIndirectShaderGeometry::drawCount() const
{
    Q_D(const QQuick3DIndirectShaderGeometry);
    return d->m_drawCount;
}

void QQuick3DIndirectShaderGeometry::setDrawCount(int drawCount)
{
    Q_D(QQuick3DIndirectShaderGeometry);
    if (d->m_drawCount == drawCount)
        return;
    if (drawCount < 0) {
        qWarning("IndirectShaderGeometry.drawCount cannot be negative");
        return;
    }
    d->m_drawCount = drawCount;
    updateData();
    update();
    emit drawCountChanged();
}

/*!
    \qmlproperty int IndirectShaderGeometry::stride

    The distance in bytes between consecutive draw commands in \l buffer. It
    must be a multiple of 4, and at least 16, the size of one command. The
    default value is 16.
*/

int QQuick3DIndirectShaderGeometry::stride() const
{
    Q_D(const QQuick3DIndirectShaderGeometry);
    return d->m_drawStride;
}

void QQuick3DIndirectShaderGeometry::setStride(int stride)
{
    Q_D(QQuick3DIndirectShaderGeometry);
    if (d->m_drawStride == stride)
        return;
    if (stride < 16 || stride % 4 != 0) {
        qWarning("IndirectShaderGeometry.stride must be a multiple of 4 and at least 16");
        return;
    }
    d->m_drawStride = stride;
    update();
    emit strideChanged();
}

// A placeholder count: it only marks the geometry as drawable, the real
// count is read from the buffer on the GPU.
quint32 QQuick3DIndirectShaderGeometry::subsetCount() const
{
    Q_D(const QQuick3DIndirectShaderGeometry);
    return (d->m_buffer && d->m_drawCount > 0) ? 1 : 0;
}

void QQuick3DIndirectShaderGeometry::itemChange(ItemChange change, const ItemChangeData &value)
{
    Q_D(QQuick3DIndirectShaderGeometry);
    QQuick3DShaderGeometryBase::itemChange(change, value);
    if (change == QQuick3DObject::ItemSceneChange && d->m_buffer) {
        if (value.sceneManager)
            QQuick3DObjectPrivate::refSceneManager(d->m_buffer, *value.sceneManager);
        else
            QQuick3DObjectPrivate::derefSceneManager(d->m_buffer);
    }
}

QSSGRenderGraphObject *QQuick3DIndirectShaderGeometry::updateSpatialNode(QSSGRenderGraphObject *node)
{
    Q_D(QQuick3DIndirectShaderGeometry);
    node = QQuick3DShaderGeometryBase::updateSpatialNode(node);
    auto *geometry = static_cast<QSSGRenderGeometry *>(node);

    QSSGRenderGeometry::IndirectDraw indirectDraw;
    indirectDraw.enabled = true;
    if (d->m_buffer) {
        indirectDraw.buffer = static_cast<QSSGRenderBuffer *>(QQuick3DObjectPrivate::get(d->m_buffer)->spatialNode);
        if (!indirectDraw.buffer)
            d->requestSecondaryUpdate();
    }
    indirectDraw.offset = quint32(d->m_offset);
    indirectDraw.drawCount = quint32(d->m_drawCount);
    indirectDraw.stride = quint32(d->m_drawStride);
    geometry->setIndirectDraw(indirectDraw);

    return node;
}

QT_END_NAMESPACE
