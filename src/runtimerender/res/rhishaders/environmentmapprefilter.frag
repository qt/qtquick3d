#version 440
#extension GL_GOOGLE_include_directive : enable

#ifndef QSSG_ENABLE_RGBE_LIGHT_PROBE
#define QSSG_ENABLE_RGBE_LIGHT_PROBE 0
#endif

layout(location = 0) out vec4 FragColor;
layout(location = 0) in vec3 localPos;

layout(binding = 1) uniform samplerCube environmentMap;
layout(std140, binding = 2) uniform buf2 {
    float roughness;
    float resolution;
    float lodBias;
    int sampleCount;
    int distribution;
} ubuf2;

const int DistributionLambertian = 0;
const int DistributionGGX = 1;

#include "iblsampling.glsllib"

#if QSSG_ENABLE_RGBE_LIGHT_PROBE
vec4 decodeRGBE(in vec4 rgbe)
{
    float f = pow(2.0, 255.0 * rgbe.a - 128.0);
    return vec4(rgbe.rgb * f, 1.0);
}

vec4 encodeRGBE(in vec4 rgba)
{
    float maxMan = max(rgba.r, max(rgba.g, rgba.b));
    float maxExp = 1.0 + floor(log2(maxMan));
    return vec4(rgba.rgb / pow(2.0, maxExp), (maxExp + 128.0) / 255.0);
}
#endif

mat3 generateTBN(vec3 normal)
{
    vec3 bitangent = vec3(0.0, 1.0, 0.0);

    float NdotUp = dot(normal, vec3(0.0, 1.0, 0.0));
    float epsilon = 0.0000001;
    if (1.0 - abs(NdotUp) <= epsilon) {
        // Sampling +Y or -Y, so we need a more robust bitangent.
        if (NdotUp > 0.0)
            bitangent = vec3(0.0, 0.0, 1.0);
        else
            bitangent = vec3(0.0, 0.0, -1.0);
    }

    vec3 tangent = normalize(cross(bitangent, normal));
    bitangent = cross(normal, tangent);

    return mat3(tangent, bitangent, normal);
}

// Cosine weighted hemisphere sampling
// http://www.pbr-book.org/3ed-2018/Monte_Carlo_Integration/2D_Sampling_with_Multidimensional_Transformations.html#Cosine-WeightedHemisphereSampling
vec3 sampleLambertian(vec2 xi)
{
    float cosTheta = sqrt(1.0 - xi.y);
    float sinTheta = sqrt(xi.y);
    float phi = 2.0 * PI * xi.x;
    return vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

vec4 getImportanceSample(int sampleIndex, vec3 N, float roughness)
{
    // generate a quasi monte carlo point in the unit square [0.1)^2
    vec2 xi = hammersley(sampleIndex, ubuf2.sampleCount);

    // generate the points on the hemisphere with a fitting mapping for
    // the distribution (e.g. lambertian uses a cosine importance)
    vec3 localSpaceDirection;
    float pdf;
    if (ubuf2.distribution == DistributionLambertian) {
        localSpaceDirection = sampleLambertian(xi);
        pdf = localSpaceDirection.z / PI;
    } else {
        // Trowbridge-Reitz / GGX microfacet model (Walter et al)
        // https://www.cs.cornell.edu/~srm/publications/EGSR07-btdf.html
        float alpha = roughness * roughness;
        localSpaceDirection = importanceSampleGGX(xi, alpha);
        pdf = distributionGGX(localSpaceDirection.z, alpha) / 4.0;
    }

    // transform the hemisphere sample to the normal coordinate frame
    // i.e. rotate the hemisphere to the normal direction
    mat3 TBN = generateTBN(N);
    vec3 direction = TBN * normalize(localSpaceDirection);

    return vec4(direction, pdf);
}

float computeLod(float pdf)
{
    float lod = 0.5 * log2( 6.0 * ubuf2.resolution * ubuf2.resolution / (float(ubuf2.sampleCount) * pdf));
    return lod;
}

vec3 filterColor(vec3 N)
{
    vec3 color = vec3(0.f);
    float weight = 0.0f;

    for (int i = 0; i < ubuf2.sampleCount; ++i) {
        vec4 importanceSample = getImportanceSample(i, N, ubuf2.roughness);

        vec3 H = vec3(importanceSample.xyz);
        float pdf = importanceSample.w;

        // mipmap filtered samples (GPU Gems 3, 20.4)
        float lod = computeLod(pdf);

        // apply the bias to the lod
        lod += ubuf2.lodBias;

        if (ubuf2.distribution == DistributionLambertian) {
            // sample lambertian at a lower resolution to avoid fireflies

#if QSSG_ENABLE_RGBE_LIGHT_PROBE
            vec3 lambertian = decodeRGBE(texture(environmentMap, H)).rgb;
#else
            vec3 lambertian = textureLod(environmentMap, H, lod).rgb;
#endif
            color += lambertian;
        } else if (ubuf2.distribution == DistributionGGX) {
            // Note: reflect takes incident vector.
            vec3 V = N;
            vec3 L = normalize(reflect(-V, H));
            float NdotL = dot(N, L);

            if (NdotL > 0.0) {
                if (ubuf2.roughness == 0.0)
                    lod = ubuf2.lodBias;

#if QSSG_ENABLE_RGBE_LIGHT_PROBE
                vec3 sampleColor = decodeRGBE(texture(environmentMap, L)).rgb;
#else
                vec3 sampleColor = textureLod(environmentMap, L, lod).rgb;
#endif
                color += sampleColor * NdotL;
                weight += NdotL;
            }
        }
    }

    if (weight != 0.0f)
        color /= weight;
    else
        color /= float(ubuf2.sampleCount);

    return color.rgb ;
}

void main()
{
    vec3 direction = normalize(localPos);
    vec3 color = filterColor(direction);

#if QSSG_ENABLE_RGBE_LIGHT_PROBE
    FragColor = encodeRGBE(vec4(color, 1.0));
#else
    FragColor = vec4(color, 1.0);
#endif
}
