// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#version 440
#extension GL_GOOGLE_include_directive : enable
layout(location = 0) out vec4 FragColor;
layout(location = 0) in vec3 localPos;

layout(binding = 1) uniform samplerCube environmentMap;
layout(std140, binding = 2) uniform buf2 {
    float roughness;
    float resolution;
    uint sampleStart;       // first Hammersley index in this slice
    uint sampleEnd;         // one-past-last Hammersley index in this slice
    uint totalSampleCount;  // denominator for the Hammersley sequence
    uint _pad0;
    uint _pad1;
    uint _pad2;
} ubuf2;

// Time-sliced variant of IBL prefiltering. Each invocation evaluates a
// contiguous range [sampleStart, sampleEnd) of the full Hammersley sequence
// of length totalSampleCount and writes the partial sums (pre-divided by the
// total) so the caller can additively blend slices into an accumulator and
// normalize once.

#include "iblsampling.glsllib"

void main()
{
    vec3 N = normalize(localPos);

    vec3 up        = abs(N.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent   = normalize(cross(up, N));
    vec3 bitangent = cross(N, tangent);
    mat3 tangentToWorld = mat3(tangent, bitangent, N);

    float a = ubuf2.roughness * ubuf2.roughness;
    float saTexel = 4.0 * PI / (6.0 * ubuf2.resolution * ubuf2.resolution);

    vec3 sumColor = vec3(0.0);
    float sumWeight = 0.0;
    for (uint i = ubuf2.sampleStart; i < ubuf2.sampleEnd; ++i) {
        vec2 xi = hammersley(i, ubuf2.totalSampleCount);
        vec3 H = importanceSampleGGX(xi, a);
        vec3 L = 2.0 * H.z * H - vec3(0.0, 0.0, 1.0);
        L = normalize(L);
        float NdotL = L.z;
        if (NdotL > 0.0) {
            float d = distributionGGX(H.z, a);
            float pdf = d / 4.0 + 0.0001;
            float saSample = 1.0 / (float(ubuf2.totalSampleCount) * pdf + 0.0001);
            float mipLevel = ubuf2.roughness == 0.0 ? 0.0 : 0.5 * log2(saSample / saTexel);
            vec3 Lworld = tangentToWorld * L;
            sumColor += textureLod(environmentMap, Lworld, mipLevel).rgb * NdotL;
            sumWeight += NdotL;
        }
    }
    // Pre-divide by the total so values stay bounded for additive blending
    // into an RGBA16F accumulator. After all slices have been blended,
    // dst.rgb / dst.a recovers the correct prefiltered radiance.
    float inv = 1.0 / float(ubuf2.totalSampleCount);
    FragColor = vec4(sumColor * inv, sumWeight * inv);
}
