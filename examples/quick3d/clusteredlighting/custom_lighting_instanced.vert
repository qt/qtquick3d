// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

VARYING vec3 worldPos;
VARYING vec3 viewPos;
VARYING vec3 normal;

void MAIN()
{
    worldPos = vec3(INSTANCE_MODEL_MATRIX * vec4(VERTEX, 1.0));
    normal = mat3(INSTANCE_MODEL_MATRIX) * NORMAL;
    viewPos = vec3(VIEW_MATRIX * vec4(worldPos, 1.0));
    POSITION = INSTANCE_MODELVIEWPROJECTION_MATRIX * vec4(VERTEX, 1.0);
}
