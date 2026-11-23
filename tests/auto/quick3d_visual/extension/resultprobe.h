// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#ifndef RESULTPROBE_H
#define RESULTPROBE_H

#include <QQuick3DRenderExtension>
#include <QtQmlIntegration>

// Reads the depth texture render result and the attachments of a render pass
// through QSSGFrameData::getRhiResource() on every frame, and records what it
// sees in a ResultProbeState.
class ResultProbe : public QQuick3DRenderExtension
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QQuick3DObject *renderPass READ renderPass WRITE setRenderPass NOTIFY renderPassChanged)
    Q_PROPERTY(bool scheduleDepthResult READ scheduleDepthResult WRITE setScheduleDepthResult NOTIFY scheduleDepthResultChanged)

public:
    explicit ResultProbe(QQuick3DObject *parent = nullptr);

    QQuick3DObject *renderPass() const { return m_renderPass; }
    void setRenderPass(QQuick3DObject *renderPass);

    bool scheduleDepthResult() const { return m_scheduleDepthResult; }
    void setScheduleDepthResult(bool schedule);

signals:
    void renderPassChanged();
    void scheduleDepthResultChanged();

protected:
    QSSGRenderGraphObject *updateSpatialNode(QSSGRenderGraphObject *node) override;

private:
    QQuick3DObject *m_renderPass = nullptr;
    bool m_scheduleDepthResult = true;
};

struct ResultProbeState
{
    int frames = 0;
    // getAttachmentCount() as seen from prepareData(), where the render pass
    // has not been prepared yet on the first frame, and from render().
    qsizetype prepareAttachmentCount = -1;
    qsizetype renderAttachmentCount = -1;
    // Whether the depth texture result was valid in the last frame.
    bool depthResultValid = false;
    QSize depthResultSize;
    QSize colorSize;
    QSize depthStencilSize;
    bool depthStencilIsTexture = false;
    bool depthStencilIsRenderBuffer = false;
    int depthResultChanges = 0;
    int colorChanges = 0;
    int depthStencilChanges = 0;
    // Set when a handle compared unequal to a new one but was still valid.
    bool replacedHandleStillValid = false;
};

ResultProbeState resultProbeState();
void resetResultProbeState();

#endif // RESULTPROBE_H
