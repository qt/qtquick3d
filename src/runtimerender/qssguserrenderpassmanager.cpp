// Copyright (C) 2025 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default


#include "qssguserrenderpassmanager_p.h"
#include "graphobjects/qssgrenderuserpass_p.h"

#include "graphobjects/qssgrendercomputepass_p.h"
#include "resourcemanager/qssgrenderbuffermanager_p.h"

QT_BEGIN_NAMESPACE

QSSGUserRenderPassManager::QSSGUserRenderPassManager(Private)
{

}

QSSGUserRenderPassManager::~QSSGUserRenderPassManager() = default;

void QSSGUserRenderPassManager::setScheduledPasses(const UserPassSet &topLevelPasses)
{
    // The scene sync establishes the full set of top-level passes each frame.
    // The manager keeps this set ordered by nesting depth and declaration
    // order in updateUserPassOrder(), so the caller need not pre-sort it.
    m_scheduledUserPasses = topLevelPasses;
    m_passlistDirty = true;
}

void QSSGUserRenderPassManager::scheduleUserPass(QSSGRenderUserPassBase *userPasses)
{
    if (userPasses == nullptr)
        return;

    // Only top-level passes are scheduled. A sub-pass is invoked by its parent
    // and renders into the parent's target, so it must never enter the scheduled
    // list even if a provider requests its result (QTBUG-148554). This request
    // typically comes from a RenderOutputProvider; since a sub-pass produces no
    // output of its own, the provider will never get a texture, so warn (once
    // per pass; the provider path requests every frame).
    if (userPasses->isSubPass()) {
        if (!m_subPassScheduleWarned.contains(userPasses)) {
            m_subPassScheduleWarned.insert(userPasses);
            qWarning() << "Ignoring request to schedule sub-pass" << userPasses
                       << "; a sub-pass renders into its parent's render target and produces no output of its own."
                          " A RenderOutputProvider must reference a top-level RenderPass.";
        }
        return;
    }

    m_subPassScheduleWarned.remove(userPasses);

    auto it = std::find(m_scheduledUserPasses.begin(), m_scheduledUserPasses.end(), userPasses);
    if (it == m_scheduledUserPasses.end()) {
        m_scheduledUserPasses.push_back(userPasses);
        m_passlistDirty = true;
    }
}

void QSSGUserRenderPassManager::unscheduleUserPass(const QSSGRenderUserPassBase *userPasses)
{
    if (userPasses != nullptr) {
        auto it = std::find(m_scheduledUserPasses.cbegin(), m_scheduledUserPasses.cend(), userPasses);
        if (it != m_scheduledUserPasses.cend()) {
            m_scheduledUserPasses.erase(it);
            m_passlistDirty = true;
        }
    }
}

QSSGRhiRenderableTextureV2Ptr QSSGUserRenderPassManager::getOrCreateRenderableTexture(const QSSGRenderUserPass &userPass)
{
    auto it = m_renderPassRenderTargets.find(&userPass);
    if (it != m_renderPassRenderTargets.end())
        return it.value();

    auto iter = m_renderPassRenderTargets.insert(&userPass, std::make_shared<QSSGRhiRenderableTextureV2>());
    return iter.value();
}

QSSGRhiRenderableTextureV2Ptr QSSGUserRenderPassManager::getUserPassTexureResult(const QSSGRenderUserPass &userPass) const
{
    const auto foundIt = m_renderPassRenderTargets.find(&userPass);
    if (foundIt != m_renderPassRenderTargets.end())
        return foundIt.value();

    return {};
}

void QSSGUserRenderPassManager::updateUserPassOrder(bool forceUpdate)
{
    if (m_passlistDirty || forceUpdate) {
        // Deeper-nested passes render first ("children before parents"), so a
        // pass declared inside its consumer renders before it. Passes at equal
        // depth render in declaration order, independent of the order a
        // provider scheduled them.
        std::sort(m_scheduledUserPasses.begin(), m_scheduledUserPasses.end(), [](const QSSGRenderUserPassBase *a, const QSSGRenderUserPassBase *b) {
            if (a->m_nestingDepth != b->m_nestingDepth)
                return a->m_nestingDepth > b->m_nestingDepth;
            return a->m_declarationOrder < b->m_declarationOrder;
        });
        m_hasComputePasses = std::any_of(m_scheduledUserPasses.cbegin(), m_scheduledUserPasses.cend(), [](const QSSGRenderUserPassBase *pass) {
            return pass->type == QSSGRenderGraphObject::Type::ComputePass;
        });
    }

    m_passlistDirty = false;
}

static void warnIfStartOfFramePassUsesSceneTextures(QSSGRenderComputePass &pass)
{
    // The shader's needs are only known once it is finalized.
    if (!pass.isReady() || std::exchange(pass.startOfFrameChecked, true))
        return;
    const QSSGUserComputeShader &shader = pass.computeShader;
    if (shader.needsScreenTextures || shader.needsShadowsDirectional || shader.needsShadowsPositional) {
        qWarning("ComputePass: a pass in the StartOfFrame stage, including one nested in a StartOfFrame pass, "
                 "executes before the screen, depth, ambient occlusion, normal and shadow map textures are rendered, "
                 "and cannot rely on them.");
    }
}

// A request is only consumed when the pass will execute: the frame is
// rendered, and the pass can dispatch. A pass that cannot is still selected,
// so that prepareComputePass() warns about why.
void QSSGUserRenderPassManager::selectPassesForFrame(QSSGBufferManager &bufferManager, bool willRender,
                                                     UserPassSet &startOfFramePasses, UserPassSet &preColorPasses)
{
    startOfFramePasses.clear();
    if (!m_hasComputePasses) {
        preColorPasses = m_scheduledUserPasses;
        return;
    }

    preColorPasses.clear();
    for (QSSGRenderUserPassBase *userPass : std::as_const(m_scheduledUserPasses)) {
        auto *computePass = userPass->type == QSSGRenderGraphObject::Type::ComputePass
                ? static_cast<QSSGRenderComputePass *>(userPass)
                : nullptr;
        if (computePass) {
            if (computePass->executionMode == QSSGRenderComputePass::ExecutionMode::OnRequest
                && !hasPendingExecution(bufferManager, *computePass)) {
                continue;
            }
            if (willRender && computePass->willDispatch())
                markExecuted(bufferManager, *computePass);
        }
        if (userPass->m_executionStage == QSSGRenderUserPassBase::ExecutionStage::StartOfFrame) {
            if (computePass)
                warnIfStartOfFramePassUsesSceneTextures(*computePass);
            startOfFramePasses.push_back(userPass);
        } else {
            // Check again if the pass moves to the StartOfFrame stage later.
            if (computePass)
                computePass->startOfFrameChecked = false;
            preColorPasses.push_back(userPass);
        }
    }
}

// The serial rather than a per-frame flag, so that a request is kept until
// the pass executes. It is kept per window, with the buffers the pass writes,
// so that it outlives the layer, and View3Ds sharing a scene execute a request
// once.
bool QSSGUserRenderPassManager::hasPendingExecution(const QSSGBufferManager &bufferManager,
                                                    const QSSGRenderComputePass &pass) const
{
    return bufferManager.lastExecutionSerial(pass) != pass.executionSerial;
}

void QSSGUserRenderPassManager::markExecuted(QSSGBufferManager &bufferManager, const QSSGRenderComputePass &pass)
{
    bufferManager.setLastExecutionSerial(pass, pass.executionSerial);
}

// Any serial other than the current one leaves the execution pending.
void QSSGUserRenderPassManager::deferExecution(QSSGBufferManager &bufferManager, const QSSGRenderComputePass &pass)
{
    bufferManager.setLastExecutionSerial(pass, pass.executionSerial - 1);
}

qsizetype QSSGUserRenderPassManager::acquireUserPassSlot()
{
    if (m_userPassSlotsUsed < maxUserPassSlots() - 1)
        return qsizetype(m_userPassSlotsUsed++);

    qWarning() << "Exceeded maximum number of user render passes(" << QSSGUserRenderPassManager::maxUserPassSlots() << ")";

    return -1;
}

void QSSGUserRenderPassManager::resetForFrame()
{
    m_userPassSlotsUsed = 0;
}

void QSSGUserRenderPassManager::releaseAll(QSSGRhiResourceRegistry *registry)
{
    m_scheduledUserPasses.clear();
    m_subPassScheduleWarned.clear();

    // NOTE: We own these so we'll invalidate them, meaning they drop the references they
    //       hold to their textures. Any shared pointers to them held elsewhere will become
    //       invalid, as in they will get their internal QRhiTexture released and set to
    //       nullptr. A texture that is still referenced elsewhere, e.g. by a
    //       QSSGAllocateTexture command, stays alive until that reference is gone; the
    //       QSSGRhiContext deletes it once the last reference is dropped.
    for (auto &rt : m_renderPassRenderTargets)
        rt->invalidate(registry);

    m_renderPassRenderTargets.clear();
}

void QSSGUserRenderPassManager::releaseUserPass(const QSSGRenderUserPassBase *pass, QSSGRhiResourceRegistry *registry)
{
    if (pass->type == QSSGRenderGraphObject::Type::RenderPass) {
        auto upass = static_cast<const QSSGRenderUserPass*>(pass);
        if (auto rt = m_renderPassRenderTargets.take(upass))
            rt->invalidate(registry);
    }
    m_subPassScheduleWarned.remove(pass);
}

QT_END_NAMESPACE
