// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

#if !(QSSG_ENABLE_DEPTH_PASS || QSSG_ENABLE_ORTHO_SHADOW_PASS || QSSG_ENABLE_PERSPECTIVE_SHADOW_PASS || QSSG_ENABLE_OPAQUE_DEPTH_PRE_PASS)
#define LIGHTING_PASS
#endif

#if defined (LIGHTING_PASS)
#include "tonemapping.glsllib"
#include "funcdiffuseLambertBRDF.glsllib"
#include "funcspecularGGXBSDF.glsllib"

#if QSSG_ENABLE_LIGHT_PROBE
#include "sampleProbe.glsllib"
#endif

#endif // LIGHTING_PASS

VARYING vec3 worldPos;
VARYING vec3 viewPos;
VARYING vec3 normal;

struct Light
{
    vec4 color;
    vec4 position;
    vec4 intensity;
};

STORAGE_BUFFER(lightBuffers, "readonly") {
    Light lights[];
}

STORAGE_BUFFER(lightIndicesBuffer, "readonly") {
    uint lightIndices[];
}


// Simple Fresnel F0 helper
vec3 computeF0(vec3 baseColor, float metalness)
{
    // 4 % default specular for dielectrics
    vec3 dielectricF0 = vec3(0.04);
    return mix(dielectricF0, baseColor, metalness);
}


mat3 qt_fromEulerRotation(in vec3 rotation)
{
    float a = cos(rotation.x);
    float b = sin(rotation.x);
    float c = cos(rotation.y);
    float d = sin(rotation.y);
    float e = cos(rotation.z);
    float f = sin(rotation.z);
    mat3 ret;
    float bd = b * d;
    float ad = a * d;
    ret[0][0] = c * e;
    ret[0][1] = -c * f;
    ret[0][2] = d;
    ret[1][0] = bd * e + a * f;
    ret[1][1] = a * e - bd * f;
    ret[1][2] = -b * c;
    ret[2][0] = b * f - ad * e;
    ret[2][1] = ad * f + b * e;
    ret[2][2] = a * c;
    return ret;
}

mat3 rotationMatrix()
{
    vec3 rot = 2.0 * 3.141592653589793 * vec3(eulerRotation) / 360.0;
    mat3 rmat = qt_fromEulerRotation(rot);
    return rmat;
}

uint clusterIndex(vec3 viewPos)
{
    float zFar = CAMERA_PROPERTIES.y;
    float zNear = CAMERA_PROPERTIES.x;
    float slice = (log(max(abs(viewPos.z), zNear) / zNear) * gridDimensions.z) / log(zFar / zNear);
    uint z = uint(clamp(slice, 0.0, gridDimensions.z - 1.0));
    uvec3 uid = uvec3(clamp(gl_FragCoord.xy / screenDimensions * gridDimensions.xy, vec2(0.0), gridDimensions.xy - vec2(1.0)), z);
    if (FRAMEBUFFER_Y_UP < 0.0)
        uid.y = uint(gridDimensions.y) - 1u - uid.y;
    return uid.x + (uid.y * uint(gridDimensions.x)) + (uid.z * uint(gridDimensions.x * gridDimensions.y));
}

float influenceRadius(float intensity)
{
    float target = intensity / max(minIntensity, 1.0e-6);
    float ax = lightAttenuation.x;
    float ay = lightAttenuation.y;
    float az = lightAttenuation.z;

    float r;
    if (az > 0.0) {
        float disc = ay * ay - 4.0 * az * (ax - target);
        r = (-ay + sqrt(max(disc, 0.0))) / (2.0 * az);
    } else if (ay > 0.0) {
        r = (target - ax) / ay;
    } else {
        r = 1.0e6; // no distance falloff: influence never drops off
    }
    return max(r, 0.0);
}

vec3 lightPosition(in vec4 pos, in mat3 rmat)
{
    // qt_fromEulerRotation() returns the transposed matrix, so multiply from
    // the left to rotate the same way as a Node with the same eulerRotation.
    vec3 lpos = ((vec3(pos) - clusterPosition) * rmat) + clusterPosition;
    return lpos;
}

void accumulateLights(inout vec3 diff, inout vec3 spec, in uint offset/*, in vec4 ambient*/)
{
    uint count = min(numLights, lightIndices[offset]);

    vec3 N = normalize(normal);
    mat3 rmat = rotationMatrix();
    vec3 F0 = computeF0(vec3(baseColor), metalness);
    // View vector (from fragment to camera)
    vec3 V = normalize(CAMERA_POSITION - worldPos);

    for (uint i = 0; i < count; i++)
    {
        const Light light = lights[lightIndices[offset + i + 1]];
        vec3 ltop = worldPos - lightPosition(light.position, rmat);
        float r = max(length(ltop), 0.0001); // a fragment can sit on a light
        vec3 L = -ltop / r;                  // == -normalize(ltop)
        float att = light.intensity.x / (lightAttenuation.x + lightAttenuation.y * r + lightAttenuation.z * r * r);

        float rr = r / (influenceRadius(light.intensity.x) * assignmentDistance);
        float rr4 = rr * rr;   rr4 = rr4 * rr4;    // (r/R)^4
        float rr16 = rr4 * rr4; rr16 = rr16 * rr16; // (r/R)^16
        float window = clamp(1.0 - rr16, 0.0, 1.0);
        att *= window * window;

        vec4 diffuse = att * qt_diffuseLambertBRDF(N, L, vec3(light.color));
        vec4 specular = att * qt_specularGGXBSDF(N, L, V, vec3(light.color), F0, vec3(1.0), roughness);
        diff += vec3(diffuse) * baseColor.rgb;
        spec += vec3(specular);
    }
}

void MAIN()
{
#if defined (LIGHTING_PASS)
    uint index = clusterIndex(viewPos);
    uint offset = index * (numLights + 1);

    vec3 diffuseAccum = vec3(0.0);
    vec3 specAccum    = vec3(0.0);

    accumulateLights(diffuseAccum, specAccum, offset);

    vec3 color = diffuseAccum + specAccum;

    // Clamp a bit so you do not get wild values before you add tone mapping
    color = max(color, vec3(0.0));

    FRAGCOLOR = vec4(qt_tonemap(color), 1.0);
#endif
}
