// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include "resultprobe.h"

#include <ssg/qquick3dextensionhelpers.h>
#include <ssg/qssgrenderextensions.h>
#include <rhi/qrhi.h>

#include <QtCore/qmutex.h>

Q_CONSTINIT static QBasicMutex stateMutex;
static ResultProbeState state;

ResultProbeState resultProbeState()
{
    QMutexLocker locker(&stateMutex);
    return state;
}

void resetResultProbeState()
{
    QMutexLocker locker(&stateMutex);
    state = {};
}

namespace {

class ResultProbeRenderer : public QSSGRenderExtension
{
public:
    bool prepareData(QSSGFrameData &data) override
    {
        if (scheduleDepthResult)
            data.scheduleRenderResults(QSSGFrameData::RenderResult::DepthTexture);
        const qsizetype attachmentCount = data.getAttachmentCount(userPassId);
        QMutexLocker locker(&stateMutex);
        state.prepareAttachmentCount = attachmentCount;
        return true;
    }

    void prepareRender(QSSGFrameData &) override {}

    void render(QSSGFrameData &data) override
    {
        using Selector = QSSGFrameData::AttachmentSelector;
        const QSSGRhiResourceHandle depthResult = data.getRhiResource(QSSGFrameData::RenderResult::DepthTexture);
        const QSSGRhiResourceHandle color = data.getRhiResource(userPassId, Selector::Attachment0);
        const QSSGRhiResourceHandle depthStencil = data.getRhiResource(userPassId, Selector::DepthAttachment);
        const qsizetype attachmentCount = data.getAttachmentCount(userPassId);

        QMutexLocker locker(&stateMutex);
        ++state.frames;
        state.renderAttachmentCount = attachmentCount;
        state.depthResultValid = depthResult.isValid();
        track(m_depthResult, depthResult, state.depthResultChanges);
        track(m_color, color, state.colorChanges);
        track(m_depthStencil, depthStencil, state.depthStencilChanges);
        state.depthResultSize = depthResult.texture() ? depthResult.texture()->pixelSize() : QSize();
        state.colorSize = color.texture() ? color.texture()->pixelSize() : QSize();
        state.depthStencilIsTexture = depthStencil.texture() != nullptr;
        state.depthStencilIsRenderBuffer = depthStencil.renderBuffer() != nullptr;
        if (depthStencil.texture())
            state.depthStencilSize = depthStencil.texture()->pixelSize();
        else if (depthStencil.renderBuffer())
            state.depthStencilSize = depthStencil.renderBuffer()->pixelSize();
        else
            state.depthStencilSize = {};
    }

    void resetForFrame() override {}
    RenderMode mode() const override { return RenderMode::Main; }
    RenderStage stage() const override { return RenderStage::PostColor; }

    QSSGResourceId userPassId = QSSGResourceId::Invalid;
    bool scheduleDepthResult = true;

private:
    static void track(QSSGRhiResourceHandle &stored, const QSSGRhiResourceHandle &current, int &changes)
    {
        if (current == stored)
            return;
        // A default constructed handle has the id 0; the first handle is not a change.
        if (stored.globalResourceId() != 0) {
            ++changes;
            if (stored.isValid())
                state.replacedHandleStillValid = true;
        }
        stored = current;
    }

    QSSGRhiResourceHandle m_depthResult;
    QSSGRhiResourceHandle m_color;
    QSSGRhiResourceHandle m_depthStencil;
};

} // namespace

ResultProbe::ResultProbe(QQuick3DObject *parent)
    : QQuick3DRenderExtension(parent)
{
}

void ResultProbe::setRenderPass(QQuick3DObject *renderPass)
{
    if (m_renderPass == renderPass)
        return;
    m_renderPass = renderPass;
    emit renderPassChanged();
    update();
}

void ResultProbe::setScheduleDepthResult(bool schedule)
{
    if (m_scheduleDepthResult == schedule)
        return;
    m_scheduleDepthResult = schedule;
    emit scheduleDepthResultChanged();
    update();
}

QSSGRenderGraphObject *ResultProbe::updateSpatialNode(QSSGRenderGraphObject *node)
{
    auto *probe = static_cast<ResultProbeRenderer *>(node);
    if (!probe)
        probe = new ResultProbeRenderer;
    probe->userPassId = m_renderPass ? QQuick3DExtensionHelpers::getResourceId(*m_renderPass) : QSSGResourceId::Invalid;
    probe->scheduleDepthResult = m_scheduleDepthResult;
    return probe;
}
