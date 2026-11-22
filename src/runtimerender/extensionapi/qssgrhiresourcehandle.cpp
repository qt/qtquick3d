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
    It gives access to the RHI resource that backs a scene resource, such as
    the QRhiTexture of a \l {QtQuick3D::ShaderImage}{ShaderImage} or the
    QRhiBuffer of a \l {QtQuick3D::ShaderStorageBuffer}{ShaderStorageBuffer}.

    \section1 Scene resources and RHI resources

    The extension API deals with two different kinds of resources, and each
    has its own kind of id:

    \list
    \li A \e{scene resource} is an object in the scene, such as a ShaderImage,
        a ShaderStorageBuffer or a RenderPass. It is identified by a
        \l QSSGResourceId, obtained with
        \l QQuick3DExtensionHelpers::getResourceId(). The id stays the same
        for as long as the object exists.
    \li An \e{RHI resource} is the QRhiTexture or QRhiBuffer the renderer
        creates for a scene resource. It is accessed through a
        QSSGRhiResourceHandle and identified by globalResourceId(), which is
        the QRhiResource::globalResourceId() of the RHI resource.
    \endlist

    A scene resource keeps its QSSGResourceId while the renderer replaces the
    RHI resource behind it, for example when the size or format of a
    ShaderImage changes. Each replacement is a new RHI resource with a new
    globalResourceId(). Pass a QSSGResourceId to
    \l QSSGFrameData::getRhiResource() to get the current RHI resource, and
    use globalResourceId(), or compare handles, to find out whether it has
    changed. The two ids are unrelated and cannot be converted into each
    other.

    \section1 Comparing handles

    Handles can be compared with \c{==} and \c{!=}. Two handles compare equal
    if they refer to the same RHI resource, that is if they have the same
    globalResourceId(). This is also the case when both handles are default
    constructed, and when both refer to the same resource after it was
    retired.

    \section1 Lifetime

    The handle does not own the RHI resource, and holding it does not keep the
    resource alive. The renderer retires the resource when it replaces it,
    when the scene resource is destroyed, and when the window's graphics
    resources are released. From then on isValid() returns \c false and
    texture() and buffer() return \nullptr. globalResourceId() keeps returning
    the id of the retired resource, so a stored handle can still be compared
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

    The pointers returned by texture() and buffer() are not tracked. When the
    renderer replaces or releases a resource during a frame, a pointer
    obtained earlier stays usable until the end of that frame, but must not be
    used after that. For a buffer registered by a buffer provider, this
    depends on the provider destroying the buffer as described for
    QSSGRenderExtensionHelpers::ResultOwnership.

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
    return d && (d->texture || d->buffer);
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
    \return The QRhiResource::globalResourceId() of the RHI resource, or 0 for
    a default constructed handle.

    This is not the \l QSSGResourceId of the scene resource. The scene
    resource keeps its QSSGResourceId when the renderer replaces the RHI
    resource behind it, while the replacement gets a new globalResourceId().
    Unlike the address of the QRhiResource, a globalResourceId() is unique
    across all QRhi instances and is never given to another RHI resource.

    The globalResourceId() is kept after the handle becomes invalid, so a
    stored handle can be compared with a new one to find out whether the
    resource was replaced.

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
