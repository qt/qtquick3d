// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#ifndef QSSGRENDERPASSTEXTURE_P_H
#define QSSGRENDERPASSTEXTURE_P_H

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

#include <QtQuick3DRuntimeRender/private/qssgrendergraphobject_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrendercommands_p.h>

QT_BEGIN_NAMESPACE

// The backend of a RenderPassTexture. The command holds the reference to the
// texture allocated for it and is shared with the attachment commands of the
// passes that render into it. Being a graphics resource, the node is released
// on the render thread, so the texture reference never goes away on the GUI
// thread.
class Q_QUICK3DRUNTIMERENDER_EXPORT QSSGRenderPassTexture : public QSSGRenderGraphObject
{
public:
    QSSGRenderPassTexture();
    ~QSSGRenderPassTexture() override;

    QSSGAllocateTexturePtr command;
};

QT_END_NAMESPACE

#endif // QSSGRENDERPASSTEXTURE_P_H
