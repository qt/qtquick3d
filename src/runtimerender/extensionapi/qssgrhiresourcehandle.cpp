// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgrhiresourcehandle_p.h"

#include <QtQuick3DUtils/private/qssgassert_p.h>

#include <QtCore/qthread.h>
#include <rhi/qrhi.h>

QT_BEGIN_NAMESPACE

QT_DEFINE_QESDP_SPECIALIZATION_DTOR(QSSGRhiResourceHandlePrivate)

/*!
    \class QSSGRhiResourceHandle
    \inmodule QtQuick3D
    \since 6.13

    \brief A non-owning handle to an RHI resource created by the renderer.

    A QSSGRhiResourceHandle is returned by \l QSSGFrameData::getRhiResource().
    It gives access to an RHI resource the renderer created, such as the
    QRhiTexture of a \l {QtQuick3D::ShaderImage}{ShaderImage}, the QRhiBuffer
    of a \l {QtQuick3D::ShaderStorageBuffer}{ShaderStorageBuffer}, a render
    result such as the depth texture of a View3D, or an attachment of a
    \l {QtQuick3D::RenderPass}{RenderPass}. Depending on the resource,
    either texture(), buffer() or renderBuffer() returns it.

    \section1 Scene resources and RHI resources

    The extension API deals with two different kinds of resources, and each
    has its own kind of id:

    \list
    \li A \e{scene resource} is an object in the scene, such as a ShaderImage,
        a ShaderStorageBuffer or a RenderPass. It is identified by a
        \l QSSGResourceId, obtained with
        \l QQuick3DExtensionHelpers::getResourceId(). The id stays the same
        for as long as the object exists.
    \li An \e{RHI resource} is the QRhiTexture, QRhiBuffer or
        QRhiRenderBuffer the renderer creates for a scene resource. It is accessed through a
        QSSGRhiResourceHandle and identified by globalResourceId(), which is
        the QRhiResource::globalResourceId() of the RHI resource.
    \endlist

    A scene resource keeps its QSSGResourceId while the renderer replaces the
    RHI resource behind it, for example when the size or format of a
    ShaderImage changes. Pass a QSSGResourceId to
    \l QSSGFrameData::getRhiResource() to get the current RHI resource, and
    compare the handle with one obtained earlier to find out whether the
    resource has been replaced. A replacement is usually a new RHI resource
    with a new globalResourceId(), but the renderer can also rebuild a
    resource in place, for example with a new size, which keeps the
    QRhiResource object and its globalResourceId(). The handles compare as
    different in both cases. The two ids are unrelated and cannot be
    converted into each other.

    \section1 Comparing handles

    Handles can be compared with \c{==} and \c{!=}. Two handles compare equal
    if they were obtained for the same RHI resource, without the renderer
    replacing or rebuilding it in between. Copies of a handle compare equal,
    also after the resource was retired, and so do two default constructed
    handles. A handle obtained before the resource was rebuilt in place
    compares unequal to one obtained after, even though both have the same
    globalResourceId().

    \section1 Lifetime

    The handle does not own the RHI resource, and holding it does not keep the
    resource alive. The renderer retires the resource when it replaces it,
    when the scene resource is destroyed, and when the window's graphics
    resources are released. From then on isValid() returns \c false and
    texture(), buffer() and renderBuffer() return \nullptr. A retired handle
    still compares equal to its copies, so a stored handle can be compared
    with a new one:

    \code
    void MyExtension::prepareRender(QSSGFrameData &data)
    {
        const QSSGRhiResourceHandle image = data.getRhiResource(m_imageId);
        if (image != m_boundImage) {
            // The texture was replaced, or this is the first frame.
            m_boundImage = image;
            rebuildShaderResourceBindings(image.texture());
        }
    }
    \endcode

    The pointers returned by texture(), buffer() and renderBuffer() are not
    tracked. When the renderer replaces or releases a resource during a
    frame, a pointer obtained earlier stays usable until the end of that
    frame, but must not be used after that. For a buffer registered by a
    buffer provider, this depends on the provider destroying the buffer as
    described for QSSGRenderExtensionHelpers::ResultOwnership.

    QSSGRhiResourceHandle may only be used on the render thread.

    \sa QSSGFrameData::getRhiResource(), QSSGResourceId
*/

/*!
    Constructs an invalid handle.
*/
QSSGRhiResourceHandle::QSSGRhiResourceHandle() noexcept = default;

/*!
    \internal
*/
QSSGRhiResourceHandle::QSSGRhiResourceHandle(QSSGRhiResourceHandlePrivate *dd) noexcept
    : d(dd)
{
}

/*!
    Destroys the handle. This does not affect the resource.
*/
QSSGRhiResourceHandle::~QSSGRhiResourceHandle() = default;

/*!
    Constructs a copy of \a other.
*/
QSSGRhiResourceHandle::QSSGRhiResourceHandle(const QSSGRhiResourceHandle &other) noexcept = default;

/*!
    Assigns \a other to this handle.
*/
QSSGRhiResourceHandle &QSSGRhiResourceHandle::operator=(const QSSGRhiResourceHandle &other) noexcept = default;

/*!
    \return \c true if the handle refers to a resource that the renderer has
    not retired.
*/
bool QSSGRhiResourceHandle::isValid() const noexcept
{
    return d && (d->texture || d->buffer || d->renderBuffer);
}

/*!
    \return The texture, or \nullptr if the handle is invalid or does not
    refer to a texture.
*/
QRhiTexture *QSSGRhiResourceHandle::texture() const noexcept
{
    return d ? d->texture : nullptr;
}

/*!
    \return The buffer, or \nullptr if the handle is invalid or does not
    refer to a buffer.
*/
QRhiBuffer *QSSGRhiResourceHandle::buffer() const noexcept
{
    return d ? d->buffer : nullptr;
}

/*!
    \return The render buffer, or \nullptr if the handle is invalid or does
    not refer to a render buffer.

    A render buffer is returned for the depth-stencil attachment of a
    \l {QtQuick3D::RenderPass}{RenderPass} that does not sample its depth.

    \sa QSSGFrameData::AttachmentSelector
*/
QRhiRenderBuffer *QSSGRhiResourceHandle::renderBuffer() const noexcept
{
    return d ? d->renderBuffer : nullptr;
}

/*!
    \return The QRhiResource::globalResourceId() of the RHI resource, or 0 for
    a default constructed handle.

    This is not the \l QSSGResourceId of the scene resource. The scene
    resource keeps its QSSGResourceId when the renderer replaces the RHI
    resource behind it, while the replacement gets a new globalResourceId().
    Unlike the address of the QRhiResource, a globalResourceId() is unique
    across all QRhi instances and is never given to another RHI resource.

    The globalResourceId() is kept after the handle becomes invalid. To find
    out whether the resource was replaced, compare handles rather than ids,
    since a resource the renderer rebuilds in place keeps its
    globalResourceId().

    \sa {Scene resources and RHI resources}
*/
quint64 QSSGRhiResourceHandle::globalResourceId() const noexcept
{
    return d ? d->id : 0;
}

QSSGRhiResourceHandlePrivate::QSSGRhiResourceHandlePrivate(QRhiTexture *texture)
    : texture(texture)
    , id(texture->globalResourceId())
{
}

QSSGRhiResourceHandlePrivate::QSSGRhiResourceHandlePrivate(QRhiBuffer *buffer)
    : buffer(buffer)
    , id(buffer->globalResourceId())
{
}

QSSGRhiResourceHandlePrivate::QSSGRhiResourceHandlePrivate(QRhiRenderBuffer *renderBuffer)
    : renderBuffer(renderBuffer)
    , id(renderBuffer->globalResourceId())
{
}

// The records are not synchronized, so the registry must only be used on the
// thread of the QRhi that owns the resources, as for QSSGManagedRhiTexture.
// The resource itself is not used, since retire() can be given a resource the
// owner has already deleted.
static void checkRenderThread(const QRhi *rhi)
{
    QSSG_CHECK_X(!rhi || QThread::currentThread() == rhi->thread(),
                 "Render resource handle requested or retired off the render thread");
}

QSSGRhiResourceRegistry::~QSSGRhiResourceRegistry()
{
    retireAll();
}

template<typename T>
QSSGRhiResourceHandle QSSGRhiResourceRegistry::handleImpl(T *resource)
{
    if (!resource)
        return {};

    retireIfReplaced(resource);

    auto &record = m_records[resource];
    if (!record)
        record = new QSSGRhiResourceHandlePrivate(resource);

    return record->handle();
}

QSSGRhiResourceHandle QSSGRhiResourceRegistry::handle(QRhiTexture *texture)
{
    return handleImpl(texture);
}

QSSGRhiResourceHandle QSSGRhiResourceRegistry::handle(QRhiBuffer *buffer)
{
    return handleImpl(buffer);
}

QSSGRhiResourceHandle QSSGRhiResourceRegistry::handle(QRhiRenderBuffer *renderBuffer)
{
    return handleImpl(renderBuffer);
}

void QSSGRhiResourceRegistry::retire(const QRhiResource *resource)
{
    if (!resource)
        return;
    checkRenderThread(m_rhi);
    if (auto record = m_records.take(resource))
        record->invalidate();
}

void QSSGRhiResourceRegistry::retireIfReplaced(const QRhiResource *resource)
{
    if (!resource)
        return;
    checkRenderThread(m_rhi);
    // A resource that was destroyed without being retired, for example an
    // extension's buffer, can leave a record behind whose address is later
    // reused. The id tells the two apart.
    const auto it = m_records.find(resource);
    if (it != m_records.end() && it.value()->id != resource->globalResourceId()) {
        it.value()->invalidate();
        m_records.erase(it);
    }
}

void QSSGRhiResourceRegistry::retireAll()
{
    for (const auto &record : std::as_const(m_records))
        record->invalidate();
    m_records.clear();
}

QT_END_NAMESPACE
