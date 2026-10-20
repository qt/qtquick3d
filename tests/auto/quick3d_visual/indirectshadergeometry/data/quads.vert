// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Three triangles at fixed positions, one per VERTEX_INDEX triple, so that a
// vertex count of 0, 3, 6 or 9 decides how many are drawn. With instancing on,
// INSTANCE_INDEX shifts them vertically as well.
//
// This is an unshaded material, so nothing is generated around MAIN() and the
// shader has to write POSITION itself -- assigning VERTEX would have no effect.
void MAIN()
{
    int tri = VERTEX_INDEX / 3;
    int corner = VERTEX_INDEX % 3;

    vec2 o;
    if (corner == 0)
        o = vec2(-24.0, -24.0);
    else if (corner == 1)
        o = vec2(24.0, -24.0);
    else
        o = vec2(0.0, 24.0);

    float cx = (float(tri) - 1.0) * 60.0;
    float cy = (float(INSTANCE_INDEX) - 1.0) * 60.0;
    POSITION = MODELVIEWPROJECTION_MATRIX * vec4(cx + o.x, cy + o.y, 0.0, 1.0);
}
