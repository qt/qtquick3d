// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// A ShaderGeometry grid, two triangles per cell, with no vertex buffer behind
// it either. The wave is duplicated from shapes.vert rather than shared: a
// Quick3D shader has no #include, and a manual test should not need a storage
// buffer just to agree with itself.

VARYING float terrainHeight;

float waveHeight(vec2 p)
{
    // Both rates must be whole numbers: time sweeps 0..2*pi and restarts, so
    // a fractional rate leaves the wave mid-cycle and the loop visibly jumps.
    return amplitude * (sin(p.x * 0.012 + time) * cos(p.y * 0.012 - time * 2.0));
}

vec3 cornerAt(ivec2 c)
{
    vec2 xz = (vec2(c) / float(gridSize) - 0.5) * terrainSize;
    return vec3(xz.x, waveHeight(xz), xz.y);
}

void MAIN()
{
    int tri = VERTEX_INDEX / 3;
    int corner = VERTEX_INDEX % 3;
    ivec2 cell = ivec2((tri / 2) % gridSize, (tri / 2) / gridSize);

    // All three corners, so the normal can be the face normal. Flat shading is
    // deliberate here: it is what makes the individual triangles visible.
    ivec2 o0, o1, o2;
    if (tri % 2 == 0) {
        o0 = ivec2(0, 0); o1 = ivec2(0, 1); o2 = ivec2(1, 0);
    } else {
        o0 = ivec2(1, 0); o1 = ivec2(0, 1); o2 = ivec2(1, 1);
    }

    vec3 p0 = cornerAt(cell + o0);
    vec3 p1 = cornerAt(cell + o1);
    vec3 p2 = cornerAt(cell + o2);

    VERTEX = (corner == 0) ? p0 : ((corner == 1) ? p1 : p2);
    NORMAL = normalize(cross(p1 - p0, p2 - p0));
    terrainHeight = VERTEX.y / max(amplitude, 0.001);
}
