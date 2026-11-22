// Copyright (C) 2025 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default


#include "qssguserrenderpassmanager_p.h"
#include "graphobjects/qssgrenderuserpass_p.h"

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
    }

    m_passlistDirty = false;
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
