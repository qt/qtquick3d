// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

VARYING vec3 vColor;

void MAIN()
{
    FRAGCOLOR = vec4(vColor, 1.0);
}
