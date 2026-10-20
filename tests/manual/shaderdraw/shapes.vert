// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Both features in one draw, and nothing behind either of them.
//
// ShaderGeometry gives this model a vertex count and no vertex buffer, so
// VERTEX_INDEX picks which facet of a cone to emit. ShaderInstancing gives it
// an instance count and no instance table, so INSTANCE_INDEX picks which cone.
// Between them the whole scene -- how many shapes, what shape they are, and
// where they go -- is a function of two integers.

// Which shape this is, as a 0..1 ramp, so the fragment shader can tint by it.
VARYING float shapeTint;

void MAIN()
{
    int i = INSTANCE_INDEX;

    // Laid out on a square-ish grid, so adding instances fills rows. cols is
    // passed in rather than derived here, so that the terrain can be sized to
    // match without the two disagreeing at perfect squares.
    vec2 cell = vec2(float(i % cols), float(i / cols)) - 0.5 * float(cols - 1);
    vec2 centre = cell * spacing;

    // Standing on an analytic wave rather than anything precomputed: this is
    // the whole point of the "no buffers" claim, and it is what the time
    // uniform animates.
    // Must match terrain.vert exactly, including the whole-number rates:
    // time sweeps 0..2*pi and restarts, so a fractional rate would jump.
    float h = amplitude * (sin(centre.x * 0.012 + time) * cos(centre.y * 0.012 - time * 2.0));

    // One triangle per side, apex up. sides comes from the model's vertexCount.
    int facet = VERTEX_INDEX / 3;
    int corner = VERTEX_INDEX % 3;
    float a0 = 6.2831853 * float(facet) / float(sides);
    float a1 = 6.2831853 * float(facet + 1) / float(sides);

    vec3 local;
    if (corner == 0)
        local = vec3(0.0, height, 0.0);                        // apex
    else if (corner == 1)
        local = vec3(cos(a1) * radius, 0.0, sin(a1) * radius);
    else
        local = vec3(cos(a0) * radius, 0.0, sin(a0) * radius);

    VERTEX = vec3(centre.x, h, centre.y) + local;

    // The true side normal of a cone of this height and radius, taken at the
    // middle of the facet. Flat shaded, which is what makes the facet count
    // visible as the sides slider moves.
    float am = 0.5 * (a0 + a1);
    NORMAL = normalize(vec3(cos(am) * height, radius, sin(am) * height));

    // Carried to the fragment shader so each shape is tinted by where it is,
    // which makes it obvious that instances differ.
    shapeTint = 0.5 + 0.5 * sin(float(i) * 0.7);
}
