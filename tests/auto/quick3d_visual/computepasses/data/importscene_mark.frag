// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// The RenderPass counterpart of importscene_mark.comp, in mark[1].
STORAGE_BUFFER(marks, coherent) {
    uint mark[];
}

void MAIN()
{
    atomicOr(mark[1], CAMERA_POSITION.x < 0.0 ? 1u : 2u);
    FRAGCOLOR = vec4(0.0, 0.0, 1.0, 1.0);
}
