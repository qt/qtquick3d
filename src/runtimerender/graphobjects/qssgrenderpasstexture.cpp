// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include "qssgrenderpasstexture_p.h"

QT_BEGIN_NAMESPACE

QSSGRenderPassTexture::QSSGRenderPassTexture()
    : QSSGRenderGraphObject(QSSGRenderGraphObjectUtils::RenderPassTextureType, FlagT(Flags::HasGraphicsResources))
    , command(std::make_shared<QSSGAllocateTexture>())
{
}

QSSGRenderPassTexture::~QSSGRenderPassTexture() = default;

QT_END_NAMESPACE
