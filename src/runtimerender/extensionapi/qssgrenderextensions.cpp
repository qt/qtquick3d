// Copyright (C) 2023 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default


#include "qssgrenderextensions.h"
#include "../graphobjects/qssgrenderuserpass_p.h"
#include "private/qssgassert_p.h"
#include "private/qssglayerrenderdata_p.h"
#include "private/qssgrenderimage_p.h"
#include "private/qssgrenderbuffer_p.h"
#include "private/qssgrenderbuffermanager_p.h"
#include "private/qssgrhicontext_p.h"
#include "qssgrhiresourcehandle_p.h"
#include "qssgrendercontextcore.h"

QT_BEGIN_NAMESPACE

/*!
    \class QSSGFrameData
    \inmodule QtQuick3D
    \since 6.7

    \brief Storage class containing data collected for a frame.
*/

/*!
    \enum QSSGFrameData::AttachmentSelector

    Selects an attachment of a \l {QtQuick3D::RenderPass}{RenderPass}.

    \value Attachment0 The first color attachment.
    \value Attachment1 The second color attachment.
    \value Attachment2 The third color attachment.
    \value Attachment3 The fourth color attachment.
    \value [since 6.13] DepthAttachment The depth attachment. This is a
        texture when the render pass uses a DepthTextureAttachment, otherwise
        the depth-stencil render buffer.

    \sa getRhiResource()
*/

static QSSGRhiResourceRegistry &resourceRegistry(const QSSGRenderContextInterface &ctx)
{
    return QSSGRhiContextPrivate::get(ctx.rhiContext().get())->resourceRegistry();
}

// The render target of the user pass with the given id in the layer being
// rendered, or null.
static QSSGRhiRenderableTextureV2Ptr userPassRenderTarget(const QSSGRenderContextInterface &ctx, QSSGResourceId userPassId)
{
    QSSGRenderUserPass *userPassNode = QSSGRenderGraphObjectUtils::getResource<QSSGRenderUserPass>(userPassId);
    QSSG_ASSERT(userPassNode && userPassNode->type == QSSGRenderGraphObject::Type::RenderPass, return {});

    auto *data = QSSGLayerRenderData::getCurrent(*ctx.renderer());
    if (QSSG_GUARD(data))
        return data->requestUserRenderPassManager()->getUserPassTexureResult(*userPassNode);

    return {};
}

#if QT_DEPRECATED_SINCE(6, 13)
/*!
    \deprecated [6.13] Use getRhiResource() instead.

    \return The renderable texture result from \a id. \nullptr if no matching \a id was found.

    \note Even if the function returns a non-null result, the returned QSSGRhiRenderableTexture
    might not be ready unless the pass rendering to the texture has been executed.

    \note The returned value is only valid within the current frame. On each new frame
    the renderable will be reset and should therefore be queried again.

    \sa getRhiResource()
*/
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
QSSGFrameData::Result QSSGFrameData::getRenderResult(RenderResult id) const
{
    const QSSGRhiRenderableTexture *res = nullptr;
    auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    const auto resultKey = QSSGRenderResult::toInternalRenderResultKey(id);
    if (QSSG_GUARD(data && (std::size(data->renderResults) > size_t(resultKey))))
        res = data->getRenderResult(resultKey);

    return res ? Result{ res->texture, res->depthStencil } : Result{};
}
QT_WARNING_POP
#endif // QT_DEPRECATED_SINCE(6, 13)

/*!
    Schedule the given \a results to be made available for this frame.

    This function should only be called during the prepare phase in \l QSSGRenderExtension::prepareData().

    \note The requested results might not be available if the underlying layer does not support
    them or if the layer does not contain any data that would make it necessary to produce the
    requested results, in which case \l getRhiResource() returns an invalid handle.

    \sa getRhiResource()
*/

void QSSGFrameData::scheduleRenderResults(RenderResults results) const
{
    auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    QSSG_ASSERT(data, return);

    auto &prepResult = data->layerPrepResult;

    if (prepResult.getState() != QSSGLayerRenderPreparationResult::State::DataPrep) {
        qWarning("QSSGFrameData::requestRenderResults: "
                "Requesting render results should only be done during the prepare phase in prepareData().");
        return;
    }

    if (results.testFlag(QSSGFrameData::RenderResult::DepthTexture))
        prepResult.flags.setRequiresDepthTexture(true);
    if (results.testFlag(QSSGFrameData::RenderResult::ScreenTexture))
        prepResult.flags.setRequiresScreenTexture(true);
    if (results.testFlag(RenderResult::AoTexture)) {
        // NOTE: AO depends on the depth texture
        prepResult.flags.setRequiresSsaoPass(true);
        prepResult.flags.setRequiresDepthTexture(true);
    }
    if (results.testFlag(RenderResult::NormalTexture))
        prepResult.flags.setRequiresNormalTexture(true);
}

qsizetype QSSGFrameData::getAttachmentCount(QSSGResourceId userPassId) const
{
    QSSGRenderUserPass *userPassNode = QSSGRenderGraphObjectUtils::getResource<QSSGRenderUserPass>(userPassId);
    QSSG_ASSERT(userPassNode && userPassNode->type == QSSGRenderGraphObject::Type::RenderPass, return 0);

    QSSGRhiRenderableTextureV2Ptr res;
    auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    if (QSSG_GUARD(data))
        res = data->requestUserRenderPassManager()->getUserPassTexureResult(*userPassNode);

    // There is no render target until the render pass has been prepared.
    return res ? qsizetype(res->colorAttachmentCount()) : 0;
}

#if QT_DEPRECATED_SINCE(6, 13)
/*!
    \deprecated [6.13] Use getRhiResource() instead.

    \return The renderable texture result from a user defined render pass with the given \a userPassId.
    If no matching user pass could be found, or if the user pass did not produce any renderable textures,
    an invalid Result is returned. Returns only depth texture and depth-stencil buffer if \a attachment
    is \c AttachmentSelector::DepthAttachment.

    \note Even if the function returns a non-null result, the returned QSSGRhiRenderableTexture
    might not be ready unless the pass rendering to the texture has been executed.

    \note The returned value is only valid within the current frame. On each new frame
    the renderable will be reset and should therefore be queried again.

    \sa getRhiResource()
*/
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
QSSGFrameData::Result QSSGFrameData::getRenderResult(QSSGResourceId userPassId, AttachmentSelector attachment) const
{
    const QSSGRhiRenderableTextureV2Ptr res = userPassRenderTarget(*m_ctx, userPassId);
    if (!res || !res->isValid())
        return {};

    if (attachment == AttachmentSelector::DepthAttachment)
        return { res->getDepthTexture().texture(), res->getDepthStencil().get() };

    const quint32 attachmentSelector = static_cast<quint32>(attachment);
    if (const qsizetype attachmentCount = res->colorAttachmentCount(); attachmentCount > qsizetype(attachmentSelector))
        return { res->getColorTexture(attachmentSelector).texture(), res->getDepthStencil().get() };

    qWarning() << "Requested attachment" << attachmentSelector << "but user pass only has" << res->colorAttachmentCount() << "attachments.";
    return {};
}
QT_WARNING_POP
#endif // QT_DEPRECATED_SINCE(6, 13)

// Whether the result is produced in the current frame, either because it was
// scheduled or because the renderer needs it itself.
static bool isRenderResultRequired(const QSSGLayerRenderPreparationResultFlags &flags,
                                   QSSGFrameData::RenderResult id)
{
    switch (id) {
    case QSSGFrameData::RenderResult::AoTexture:
        return flags.requiresSsaoPass();
    case QSSGFrameData::RenderResult::DepthTexture:
        return flags.requiresDepthTexture();
    case QSSGFrameData::RenderResult::ScreenTexture:
        return flags.requiresScreenTexture();
    case QSSGFrameData::RenderResult::NormalTexture:
        return flags.requiresNormalTexture();
    case QSSGFrameData::RenderResult::MotionVectorTexture:
        return flags.requiresMotionVectorPass();
    }
    return false;
}

/*!
    \return A handle to the texture of the render result \a id, or an invalid
    handle if the result is not produced in the current frame.

    The renderer only produces the results that something in the frame needs,
    so request the result with scheduleRenderResults() during
    \l QSSGRenderExtension::prepareData(), in every frame it is needed, and
    before calling this function. The texture contains the result once the
    pass producing it has run, so it is typically read by an extension with
    the \c Main \l {QSSGRenderExtension::RenderMode}{render mode}.

    The handle can be kept across frames. The renderer can replace or rebuild
    the texture, for example when the size of the View3D changes, and can
    release it once the result is no longer produced. The handle then becomes
    invalid, so compare it with the result of a new call to find out whether
    the texture has changed, see QSSGRhiResourceHandle. In a frame where the
    result is not produced, this function returns an invalid handle even if a
    handle kept from an earlier frame is still valid, and the content of the
    texture is undefined.

    \since 6.13
    \sa scheduleRenderResults(), QSSGRhiResourceHandle
*/
QSSGRhiResourceHandle QSSGFrameData::getRhiResource(RenderResult id) const
{
    const auto resultKey = QSSGRenderResult::toInternalRenderResultKey(id);
    if (size_t(resultKey) > size_t(QSSGRenderResult::Key::MotionVectorTexture)) {
        qWarning("QSSGFrameData::getRhiResource: Unknown render result %u.", quint32(id));
        return {};
    }

    auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    if (!QSSG_GUARD(data))
        return {};

    // The texture of a result is not released as soon as the result is no
    // longer produced, so only hand it out in the frames where it is, and a
    // valid handle never refers to the result of an earlier frame.
    if (!isRenderResultRequired(data->layerPrepResult.getFlags(), id))
        return {};

    return resourceRegistry(*m_ctx).handle(data->getRenderResult(resultKey)->texture);
}

/*!
    \return A handle to the \a attachment of the
    \l {QtQuick3D::RenderPass}{RenderPass} with the given \a userPassId, or
    an invalid handle if the render pass has no such attachment.

    For a color attachment, QSSGRhiResourceHandle::texture() returns the
    texture. For \l {QSSGFrameData::AttachmentSelector}{DepthAttachment}, the
    handle refers to a texture if the render pass has a DepthTextureAttachment,
    and to a render buffer, returned by QSSGRhiResourceHandle::renderBuffer(),
    otherwise.

    The handle can be kept across frames. It becomes invalid when the render
    pass replaces the attachment, for example when the size of the View3D
    changes, or when the render pass is destroyed. Compare it with the result
    of a new call to find out whether the attachment has changed, see
    QSSGRhiResourceHandle.

    \since 6.13
    \sa getAttachmentCount(), QSSGRhiResourceHandle
*/
QSSGRhiResourceHandle QSSGFrameData::getRhiResource(QSSGResourceId userPassId, AttachmentSelector attachment) const
{
    const QSSGRhiRenderableTextureV2Ptr res = userPassRenderTarget(*m_ctx, userPassId);
    if (!res || !res->isValid())
        return {};

    auto &registry = resourceRegistry(*m_ctx);
    if (attachment == AttachmentSelector::DepthAttachment) {
        if (const auto &depthTexture = res->getDepthTexture(); depthTexture.isValid())
            return registry.handle(depthTexture.texture());
        return registry.handle(res->getDepthStencil().get());
    }

    const size_t index = static_cast<size_t>(attachment);
    if (index < res->colorAttachmentCount())
        return registry.handle(res->getColorTexture(int(index)).texture());

    qWarning("QSSGFrameData::getRhiResource: Requested attachment %zu, but the render pass only has %zu.",
             index, res->colorAttachmentCount());
    return {};
}

/*!
    \return A handle to the RHI resource currently backing the scene resource
    with the given \a resourceId, or an invalid handle if there is none.

    \a resourceId identifies the scene resource, a
    \l {QtQuick3D::ShaderImage}{ShaderImage} or a
    \l {QtQuick3D::ShaderStorageBuffer}{ShaderStorageBuffer}; use
    \l QQuick3DExtensionHelpers::getResourceId() to get it. For the
    attachments of a \l {QtQuick3D::RenderPass}{RenderPass}, use the overload
    that takes an AttachmentSelector instead. The returned handle refers to
    the QRhiTexture or QRhiBuffer the renderer created for it, see
    QSSGRhiResourceHandle::texture() and QSSGRhiResourceHandle::buffer().
    The scene resource keeps its id when the renderer replaces that RHI
    resource, so call this function again rather than storing the result; see
    \l {QSSGRhiResourceHandle#Scene resources and RHI resources}{Scene resources and RHI resources}.

    The resource is shared by every View3D in the window, independent of which
    one uses it. When called from \l QSSGRenderExtension::prepareData(), the
    resource is created, or recreated if the scene resource changed, before the
    handle is returned, so the handle refers to the resource used for the rest
    of the frame. For a ShaderStorageBuffer, new content from
    \l {QtQuick3D::ShaderStorageBuffer::bufferData}{bufferData} and a
    \l {QtQuick3D::ShaderStorageBuffer::requestClear()}{requestClear()} are
    applied then as well. When called later in the frame, the function only
    looks up the resource and returns an invalid handle if no pass has used it
    yet. Pending changes are not applied then, and until a pass uses the
    resource, it can still have its previous size and content.

    If the ShaderStorageBuffer has a
    \l {QtQuick3D::ShaderStorageBuffer::bufferProvider}{buffer provider} that
    has registered a buffer with
    \l QSSGRenderExtensionHelpers::registerRenderResultBuffer(), the handle
    refers to that buffer. It becomes invalid when the provider registers a
    different buffer, unregisters it or is destroyed. How long the buffer
    itself lives depends on its
    \l {QSSGRenderExtensionHelpers::ResultOwnership}{ownership}.

    The handle does not keep the resource alive. Check
    QSSGRhiResourceHandle::isValid() before using a handle kept from an
    earlier frame, and compare it with the result of a new call to find out
    whether the resource has been replaced.

    \note The content of the resource is only what the passes using it have
    written so far. To see what a ComputePass in the same View3D wrote this
    frame, read the resource from an extension that runs after the user
    passes, such as one with the \c Main
    \l {QSSGRenderExtension::RenderMode}{render mode} and the \c PostColor
    \l {QSSGRenderExtension::RenderStage}{render stage}. The order in which
    different View3Ds are rendered is not defined.

    \since 6.13
    \sa QSSGRhiResourceHandle
*/
QSSGRhiResourceHandle QSSGFrameData::getRhiResource(QSSGResourceId resourceId) const
{
    if (resourceId == QSSGResourceId::Invalid)
        return {};

    auto *object = QSSGRenderGraphObjectUtils::getResource<QSSGRenderGraphObject>(resourceId);
    QSSG_ASSERT(object, return {});

    // Only create or recreate the resource during the data preparation, which
    // runs outside of any render pass, so buffer uploads can be committed.
    const auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    const bool load = data && data->layerPrepResult.getState() == QSSGLayerRenderPreparationResult::State::DataPrep;

    const auto &bufferManager = m_ctx->bufferManager();
    switch (object->type) {
    case QSSGRenderGraphObject::Type::Image2D:
    case QSSGRenderGraphObject::Type::ImageCube:
        return bufferManager->shaderImageRhiResource(static_cast<QSSGRenderImage &>(*object), load);
    case QSSGRenderGraphObject::Type::ShaderStorageBuffer: {
        QSSGRhiResourceHandle resource = bufferManager->storageBufferRhiResource(static_cast<QSSGRenderBuffer &>(*object), load);
        // Loading can queue an upload of the buffer data. Nothing else is
        // guaranteed to commit it before an extension uses the buffer, so do
        // it here, as the mesh uploads earlier in the preparation do.
        if (load)
            bufferManager->commitBufferResourceUpdates();
        return resource;
    }
    default:
        break;
    }

    if (object->type == QSSGRenderGraphObject::Type::RenderPass)
        qWarning("QSSGFrameData::getRhiResource: The resource is a RenderPass; use the overload that takes an AttachmentSelector.");
    else
        qWarning("QSSGFrameData::getRhiResource: The resource is not a ShaderImage or a ShaderStorageBuffer.");
    return {};
}

/*!
  \internal
*/
void QSSGFrameData::scheduleRenderResults(QSSGResourceId userPassId) const
{
    QSSGRenderUserPassBase *userPassNode = QSSGRenderGraphObjectUtils::getResource<QSSGRenderUserPassBase>(userPassId);
    QSSG_ASSERT(userPassNode && QSSGRenderGraphObjectUtils::isUserRenderPass(userPassNode->type), return);

    QSSGLayerRenderData *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    if (QSSG_GUARD(data))
        data->requestUserRenderPassManager()->scheduleUserPass(userPassNode);
}

/*!
    \return Base pipeline state for this frame
 */
QSSGRhiGraphicsPipelineState QSSGFrameData::getPipelineState() const
{
    auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    QSSG_ASSERT(data, return {});
    return data->getPipelineState();
}

/*!
    \return The active camera for the scene, or null if non could be found.
*/
QSSGCameraId QSSGFrameData::activeCamera() const
{
    QSSGCameraId ret { QSSGCameraId::Invalid };
    auto *data = QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
    QSSG_ASSERT(data, return ret);
    if (auto *ac = data->activeCamera())
        ret = QSSGRenderGraphObjectUtils::getCameraId(*ac);

    return ret;
}

QSSGRenderContextInterface *QSSGFrameData::contextInterface() const
{
    return m_ctx;
}

/*!
  \return A list of layer nodes that match the \a layerMask and \a typeMask.
 */
QSSGNodeIdList QSSGFrameData::getLayerNodes(quint32 layerMask, TypeMask typeMask) const
{
    QSSG_ASSERT(m_ctx, return {});

    auto *layer = getCurrent();
    QSSG_ASSERT_X(layer, "No active layer for renderer!", return {});
    const auto &layerNodes = layer->layerNodes;

    return QSSGLayerRenderData::filter(layerNodes, layerMask, typeMask);;
}

/*!
    \return A list of layer nodes for the given \a cameraId that match the \a typeMask.
    If the camera does not have a layer mask, an empty list is returned.
*/
QSSGNodeIdList QSSGFrameData::getLayerNodes(QSSGCameraId cameraId, TypeMask typeMask) const
{
    auto *camera = QSSGRenderGraphObjectUtils::getNode<QSSGRenderCamera>(QSSGNodeId(cameraId));
    const quint32 layerMask = camera ? camera->tag.value() : 0 /* LayerNone */;

    return (layerMask != 0) ? getLayerNodes(layerMask, typeMask) : QSSGNodeIdList{};
}

void QSSGFrameData::clear()
{

}

QSSGLayerRenderData *QSSGFrameData::getCurrent() const
{
    return QSSGLayerRenderData::getCurrent(*m_ctx->renderer());
}

QSSGFrameData::QSSGFrameData(QSSGRenderContextInterface *ctx)
    : m_ctx(ctx)
{

}

/*!
    \class QSSGRenderExtension
    \inmodule QtQuick3D
    \since 6.7

    \brief Base class for extension backend node implementations.

    \sa QQuick3DRenderExtension
*/

/*!
    Constructor that allows users to specifying a user-type and flags for an extension.

    \note For user-defined extensions the type must be a combination of QSSGRenderGraphObject::BaseType::User
    and a value between 0 and 4095.

    \note The QSSGRenderGraphObject::BaseType::Extension type is automatically added to the given \a inType.

    \note The \a inFlags must include Flags::HasGraphicsResources if the extension
          allocates graphics resources.

 */
QSSGRenderExtension::QSSGRenderExtension(Type inType, FlagT inFlags)
    : QSSGRenderGraphObject(static_cast<Type>(TypeT(inType) | TypeT(QSSGRenderGraphObject::BaseType::Extension)), inFlags)
{
    Q_ASSERT_X((QSSGRenderGraphObjectUtils::getBaseType(type) == QSSGRenderGraphObject::BaseType::Extension) ||
                  (QSSGRenderGraphObjectUtils::getBaseType(type) == (QSSGRenderGraphObject::BaseType::Extension | QSSGRenderGraphObject::BaseType::User)),
                  "QSSGRenderExtension()",
                  "The type must be a combination of QSSGRenderGraphObject::BaseType::Extension "
                  "and optionally QSSGRenderGraphObject::BaseType::User.");
}

QSSGRenderExtension::QSSGRenderExtension()
    : QSSGRenderGraphObject(QSSGRenderGraphObject::Type::RenderExtension, FlagT(Flags::HasGraphicsResources))
{

}

QSSGRenderExtension::~QSSGRenderExtension()
{

}

/*!
    \enum QSSGRenderExtension::RenderMode

    Specifies the render extension mode.

    \value Standalone The rendering code is recorded in full during the render prepare phase.
    This will usually imply that there are some output crated for a preceding render extension(s).
    When this mode is used the \l prepareRender() and \l render() functions are both called during
    the frame's prepare phase.

    \value Main The rendering code is recorded within the main render pass. In this mode the
    \l prepareRender() is called in the frame's prepare phase while \l render() is called the frame's render phase.

*/

/*!
    \enum QSSGRenderExtension::RenderStage

    Specifies the order the extension will be called.

    \value PreColor The rendering code is recorded and executed before the main (color) pass.
    \value PostColor The rendering code is recorded and executed after the main (color) pass.

    \note The \l RenderStage is only relevant when the \l RenderMode is set to \l {RenderMode::Main}{Main}.
*/


/*!
    Called after scene \a data is collected, but before any render data or rendering in the current
    frame has been done.

    \return Dirty state. Return \c true if the there are dirty data
    that needs to be rendered.

    \note Much of the data created/collected from the engine during the prepare and render phases
    is per-frame and should be released or assumed released at the start of the next frame

    \sa QSSGFrameData
*/
bool QSSGRenderExtension::prepareData(QSSGFrameData &data)
{
    Q_UNUSED(data);
    return false;
}

/*!
    Prepare data for rendering. Build and collect \a data needed for rendering. Any render extension
    scheduled before this one has been processed. In addition; any render extension of
    mode \l RenderMode::Standalone will, if successful, have been completed in full.

    \note Much of the data created/collected from the engine during the prepare and render phases
    is per-frame and should be released or assumed released at the start of the next frame

    \sa QSSGFrameData
*/
void QSSGRenderExtension::prepareRender(QSSGFrameData &data)
{
    Q_UNUSED(data);
}

/*!
    Record the render pass. Depending on the extensions \l {RenderMode}{mode} this function will be called
    during the frame's prepare or render phase.

    Use \a data to gain access to the render context from which the active QRhi object can be queried.

    \sa QSSGRenderExtension::RenderMode
*/
void QSSGRenderExtension::render(QSSGFrameData &data)
{
    Q_UNUSED(data);
}

/*!
    Called each time a new frame starts. Any data from the previous frame should be cleared at
    this point.
*/
void QSSGRenderExtension::resetForFrame()
{

}

/*!
    \return The render mode used for this extension.
 */
QSSGRenderExtension::RenderMode QSSGRenderExtension::mode() const
{
    return RenderMode::Main;
}

/*!
    \return The stage in which this render extension will be used.
*/
QSSGRenderExtension::RenderStage QSSGRenderExtension::stage() const
{
    return RenderStage::PostColor;
}

/*!
    \class QSSGRenderTextureProviderExtension
    \inmodule QtQuick3D
    \since 6.11

    \brief Base class for texture providers backend node implementations.

    \note This class is meant to be used together with \l QQuick3DTextureProviderExtension.
    and the \l mode and \l stage is always \c Standalone and \c PostColor respectively.

    \sa QQuick3DTextureProviderExtension
*/

QSSGRenderTextureProviderExtension::QSSGRenderTextureProviderExtension()
    : QSSGRenderExtension(QSSGRenderGraphObject::Type::TextureProvider, FlagT(Flags::HasGraphicsResources) | FlagT(QSSGRenderGraphObjectUtils::InternalFlags::AutoRegisterExtension))
{

}

QSSGRenderTextureProviderExtension::~QSSGRenderTextureProviderExtension()
{

}

QSSGRenderExtension::RenderStage QSSGRenderTextureProviderExtension::stage() const { return QSSGRenderExtension::RenderStage::PreColor; }

QSSGRenderExtension::RenderMode QSSGRenderTextureProviderExtension::mode() const { return QSSGRenderExtension::RenderMode::Standalone; }

QT_END_NAMESPACE
