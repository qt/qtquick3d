// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING vec3 vColor;

void MAIN()
{
    // A color of its own for each row of the instance table.
    int row = INSTANCE_INDEX;
    vColor = vec3(float(row & 1), float((row >> 1) & 1), float((row >> 2) & 1)) * 0.8 + 0.2;
    POSITION = INSTANCE_MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
