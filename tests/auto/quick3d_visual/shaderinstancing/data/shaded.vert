// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Half-size squares, one per INSTANCE_INDEX, left to right. Unlike
// placement.vert this is a shaded material, so the generated code applies the
// model-view-projection to VERTEX.
void MAIN()
{
    VERTEX *= 0.5;
    VERTEX.x += (float(INSTANCE_INDEX) - 1.0) * 120.0;
}
