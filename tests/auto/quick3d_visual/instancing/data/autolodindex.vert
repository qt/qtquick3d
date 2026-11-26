// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING vec3 vColor;

void MAIN()
{
    // The red of an instance is 20 times its row in the instance table, plus 20.
    vColor = vec3(float(INSTANCE_INDEX + 1) * 20.0 / 255.0, 0.0, 1.0);
    POSITION = INSTANCE_MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
