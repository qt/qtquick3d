// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING float terrainHeight;

void MAIN()
{
    float t = clamp(terrainHeight * 0.5 + 0.5, 0.0, 1.0);
    BASE_COLOR = vec4(mix(vec3(0.16, 0.20, 0.26), vec3(0.42, 0.46, 0.40), t), 1.0);
    ROUGHNESS = 0.85;
}
