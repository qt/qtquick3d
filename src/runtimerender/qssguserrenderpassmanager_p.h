// Copyright (C) 2025 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default


#ifndef QSSGUSERRENDERPASSMANAGER_P_H
#define QSSGUSERRENDERPASSMANAGER_P_H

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

#include <QtQuick3DRuntimeRender/private/qssgrhicontext_p.h>

#include <QtCore/qlist.h>

#include <memory>

QT_BEGIN_NAMESPACE

class QSSGRenderUserPass;
class QSSGRenderUserPassBase;
class QSSGRenderComputePass;
class QSSGBufferManager;

class Q_QUICK3DRUNTIMERENDER_EXPORT QSSGUserRenderPassManager
{
    enum class Private { Initialize };
public:
    // A set of user passes (no duplicates)
    using UserPassSet = QList<QSSGRenderUserPassBase *>;

    explicit QSSGUserRenderPassManager(Private);
    ~QSSGUserRenderPassManager();

    [[nodiscard]] static std::shared_ptr<QSSGUserRenderPassManager> create()
    {
        return std::make_shared<QSSGUserRenderPassManager>(Private::Initialize);
    }

    // Establishes the complete set of scheduled (top-level) passes for the frame
    // in one operation. Replacing the set wholesale each sync implicitly drops
    // passes that were removed or that flipped to being a sub-pass.
    void setScheduledPasses(const UserPassSet &topLevelPasses);

    // On-demand scheduling used by the extension/provider path. A sub-pass is
    // rejected; a top-level pass is added if not already scheduled. This backs up
    // setScheduledPasses on the first frame, before the layer render data (and
    // thus the manager) exists at sync time.
    void scheduleUserPass(QSSGRenderUserPassBase *userPasses);
    void unscheduleUserPass(const QSSGRenderUserPassBase *userPasses);

    QSSGRhiRenderableTextureV2Ptr getOrCreateRenderableTexture(const QSSGRenderUserPass &userPass);
    QSSGRhiRenderableTextureV2Ptr getUserPassTexureResult(const QSSGRenderUserPass &userPass) const;

    // Should be called before scheduledUserPasses is called.
    void updateUserPassOrder(bool forceUpdate = false);

    const UserPassSet &scheduledUserPasses() const { return m_scheduledUserPasses; }

    void selectPassesForFrame(QSSGBufferManager &bufferManager, bool willRender,
                              UserPassSet &startOfFramePasses, UserPassSet &preColorPasses);
    void deferExecution(QSSGBufferManager &bufferManager, const QSSGRenderComputePass &pass);

    void releaseAll(QSSGRhiResourceRegistry *registry);

    static constexpr size_t maxUserPassSlots() { return 16; }
    qsizetype acquireUserPassSlot();

    void resetForFrame();
    // Releases what the manager holds for a pass that is going away.
    void releaseUserPass(const QSSGRenderUserPassBase *pass, QSSGRhiResourceRegistry *registry);

private:
    Q_DISABLE_COPY_MOVE(QSSGUserRenderPassManager)

    friend class QSSGBufferManager;

    bool hasPendingExecution(const QSSGBufferManager &bufferManager, const QSSGRenderComputePass &pass) const;
    void markExecuted(QSSGBufferManager &bufferManager, const QSSGRenderComputePass &pass);

    // The render targets of the passes rendered by this layer. The QRhiTextures
    // backing them are owned by the QSSGRhiContext, see QSSGManagedRhiTexture.
    QHash<const QSSGRenderUserPass *, QSSGRhiRenderableTextureV2Ptr> m_renderPassRenderTargets;
    UserPassSet m_scheduledUserPasses;

    // Sub-passes we have already warned about when a schedule request was
    // rejected; keeps the per-frame provider path from spamming the warning.
    QSet<const QSSGRenderUserPassBase *> m_subPassScheduleWarned;

    size_t m_userPassSlotsUsed = 0;

    bool m_passlistDirty = false;
    bool m_hasComputePasses = false;
};

using QSSGUserRenderPassManagerPtr = std::shared_ptr<QSSGUserRenderPassManager>;

QT_END_NAMESPACE

#endif // QSSGUSERRENDERPASSMANAGER_P_H
