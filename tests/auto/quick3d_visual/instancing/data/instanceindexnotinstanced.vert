// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING vec3 vColor;

void MAIN()
{
    // Red for row 0, the only instance of a model that is not instanced.
    vColor = INSTANCE_INDEX == 0 ? vec3(1.0, 0.0, 0.0) : vec3(0.0);
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
