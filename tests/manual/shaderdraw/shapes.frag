// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING float shapeTint;

void MAIN()
{
    BASE_COLOR = vec4(mix(vec3(0.20, 0.52, 0.72), vec3(0.85, 0.68, 0.18), shapeTint), 1.0);
    ROUGHNESS = 0.7;
}
