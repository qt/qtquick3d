// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// A red/green checker of 20 px cells in FRAGCOORD space, with the first 10 px
// from the view's origin marked in blue.
void MAIN()
{
    vec2 c = FRAGCOORD.xy;
    float chk = mod(floor(c.x / 20.0) + floor(c.y / 20.0), 2.0);
    float edge = (c.x < 10.0 || c.y < 10.0) ? 1.0 : 0.0;
    FRAGCOLOR = vec4(chk, 1.0 - chk, edge, 1.0);
}
