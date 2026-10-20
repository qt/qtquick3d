// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// A single quad, floating above the ground, built entirely from VERTEX_INDEX.
// Shaded, so VERTEX is the thing to write and the generated pipeline takes it
// from there -- including into the shadow map pass.
void MAIN()
{
    int corner = VERTEX_INDEX % 6;
    vec2 q;
    if (corner == 0)      q = vec2(-1.0, -1.0);
    else if (corner == 1) q = vec2( 1.0, -1.0);
    else if (corner == 2) q = vec2(-1.0,  1.0);
    else if (corner == 3) q = vec2( 1.0, -1.0);
    else if (corner == 4) q = vec2( 1.0,  1.0);
    else                  q = vec2(-1.0,  1.0);

    VERTEX = vec3(q.x * 120.0, 160.0, q.y * 120.0);
    NORMAL = vec3(0.0, 1.0, 0.0);
}
