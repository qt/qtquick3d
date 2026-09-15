// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

// Applies a volumetric fog lit by the clustered lights. The view ray of each
// pixel is split at the depth slices of the light clusters, so each segment
// only needs the lights of the cluster it lies in. The light each light
// scatters along a segment is integrated exactly rather than sampled, so small
// moving lights do not flicker.

const float PI = 3.141592653589793;

struct Light
{
    vec4 color;
    vec4 position;
    vec4 intensity;
};

STORAGE_BUFFER(lightBuffers, "readonly") {
    Light lights[];
}

STORAGE_BUFFER(lightIndicesBuffers, "readonly") {
    uint lightIndices[];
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
    vec3 rot = 2.0 * PI * vec3(eulerRotation) / 360.0;
    return qt_fromEulerRotation(rot);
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

uint clusterIndex(uvec3 id)
{
    return id.x + id.y * uint(gridDimensions.x) + id.z * uint(gridDimensions.x) * uint(gridDimensions.y);
}

// ![scatteredAlongRay]
// The light a light scatters along the ray between the distances s0 and s1.
// The light is at the distance t0 along the ray and h2 is the square of its
// distance from the ray. The attenuation, intensity / (ax + az * r^2), is
// integrated in closed form. To make the light fade out at the edge of its
// influence radius, which the light assignment uses, the attenuation at that
// radius is subtracted, and the ray is clipped to the influence sphere.
float scatteredAlongRay(float s0, float s1, float t0, float h2, float intensity)
{
    float radius = influenceRadius(intensity) * assignmentDistance;
    float r2 = radius * radius;
    if (h2 >= r2)
        return 0.0;
    float halfChord = sqrt(r2 - h2);
    float a = max(s0, t0 - halfChord) - t0;
    float b = min(s1, t0 + halfChord) - t0;
    if (a >= b)
        return 0.0;

    float ax = max(lightAttenuation.x, 1.0e-6);
    float az = lightAttenuation.z;
    if (az <= 0.0)
        return 0.0;
    float c = sqrt(ax / az + h2);
    float integral = intensity / (az * c) * (atan(b / c) - atan(a / c));
    float edge = intensity / (ax + az * r2) * (b - a);
    return max(integral - edge, 0.0);
}
// ![scatteredAlongRay]

// Tiny ice crystals floating in the air reflect the lights as glints. Each
// cell of a world-space grid holds at most one crystal, a flat plate that acts
// as a two-sided mirror. A crystal only glints when its face is nearly
// perpendicular to the half vector between the light and the eye, so only a
// few crystals light up at a time. Plates tend to float horizontally, so with a
// small crystalTilt the glints line up above and below the lights as light
// pillars.

const int MAX_CRYSTAL_CELLS = 64;
const float CRYSTAL_SPACING = 10.0;
const float GLINT_SHARPNESS = 150.0;
const float CRYSTAL_FALL_SPEED = 15.0;

uvec3 pcg3d(uvec3 v)
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return v;
}

vec3 random3(uvec3 v)
{
    return vec3(pcg3d(v)) * (1.0 / 4294967296.0);
}

// ![glint]
// The light a light reflects towards the eye from a crystal at the view-space
// position p with the view-space plate normal n.
vec3 glint(vec3 p, vec3 n, uint offset, uint count, mat3 rv, vec3 tv)
{
    vec3 v = normalize(-p);
    float nv = dot(n, v);
    vec3 result = vec3(0.0);
    for (uint i = 0; i < count; i++) {
        Light l = lights[lightIndices[offset + i + 1]];
        vec3 toLight = rv * vec3(l.position) + tv - p;
        float d2 = dot(toLight, toLight);
        vec3 ld = toLight * inversesqrt(d2);
        // A mirror only reflects when the light and the eye are on the same side
        if (dot(n, ld) * nv <= 0.0)
            continue;
        float intensity = l.intensity.x;
        float radius = influenceRadius(intensity) * assignmentDistance;
        float ax = max(lightAttenuation.x, 1.0e-6);
        float az = lightAttenuation.z;
        float irradiance = intensity / (ax + az * d2) - intensity / (ax + az * radius * radius);
        if (irradiance <= 0.0)
            continue;
        float lobe = pow(abs(dot(n, normalize(ld + v))), GLINT_SHARPNESS);
        result += vec3(l.color) * irradiance * lobe;
    }
    return result;
}
// ![glint]

// Walks the crystal grid cells along the view ray, up to the distance maxDist,
// and adds up the glints of the crystals that cover this pixel.
vec3 crystalGlints(vec3 rayNormal, float pixelAngle, float maxDist, float density, uvec2 clusterXY, mat3 rv, vec3 tv)
{
    // The camera in world space, from the rigid view matrix
    mat3 viewRotation = mat3(VIEW_MATRIX);
    mat3 inverseViewRotation = transpose(viewRotation);
    vec3 cameraPos = -(inverseViewRotation * VIEW_MATRIX[3].xyz);
    vec3 dir = inverseViewRotation * rayNormal;

    // Grid coordinates; the grid moves down over time, so the crystals drift
    // slowly through the light.
    vec3 fall = vec3(0.0, crystalTime * CRYSTAL_FALL_SPEED, 0.0);
    vec3 origin = (cameraPos + fall) / CRYSTAL_SPACING;
    vec3 safeDir = mix(dir, vec3(1.0e-6), lessThan(abs(dir), vec3(1.0e-6)));
    ivec3 cell = ivec3(floor(origin));
    ivec3 cellStep = ivec3(sign(safeDir));
    vec3 tDelta = abs(1.0 / safeDir);
    vec3 tMax = (vec3(cell) + max(vec3(cellStep), 0.0) - origin) / safeDir;

    float tilt = radians(crystalTilt);
    float logDepthRange = log(zFar / zNear);
    vec3 result = vec3(0.0);
    float tCell = 0.0;
    for (int i = 0; i < MAX_CRYSTAL_CELLS && tCell * CRYSTAL_SPACING < maxDist; ++i) {
        // ![crystal]
        vec3 r0 = random3(uvec3(cell));
        if (r0.x < crystalAmount) {
            vec3 r1 = random3(uvec3(cell) ^ uvec3(0x9e3779b9u));
            // Keep the crystal away from the cell's faces, so its glint is not
            // cut off where the ray does not enter the cell.
            vec3 toCrystal = (vec3(cell) + 0.1 + 0.8 * vec3(r0.yz, r1.x) - origin) * CRYSTAL_SPACING;
            float along = dot(toCrystal, dir);
            float footprint = along * pixelAngle * 0.75;
            float perp2 = dot(toCrystal, toCrystal) - along * along;
            if (along > 0.0 && along < maxDist && perp2 < 9.0 * footprint * footprint) {
                vec3 p = viewRotation * toCrystal;
                float depth = -p.z;
                uint z = uint(clamp(floor(log(depth / zNear) / logDepthRange * gridDimensions.z), 0.0, gridDimensions.z - 1.0));
                uint offset = clusterIndex(uvec3(clusterXY, z)) * uint(numLights + 1);
                uint count = min(uint(numLights), lightIndices[offset]);

                // The plate normal is tilted away from vertical, and the
                // crystal slowly turns around the vertical axis.
                float theta = tilt * r1.y;
                float phi = 2.0 * PI * r1.z + crystalTime * (r0.y - 0.5) * 2.0;
                vec3 n = viewRotation * vec3(sin(theta) * cos(phi), cos(theta), sin(theta) * sin(phi));

                float spot = exp(-perp2 / (footprint * footprint));
                float distanceFade = 1.0 / (1.0 + along * along / (200.0 * 200.0));
                result += glint(p, n, offset, count, rv, tv) * spot * distanceFade * exp(-density * along);
            }
        }
        // ![crystal]

        // Step to the next cell along the ray
        if (tMax.x < tMax.y && tMax.x < tMax.z) {
            tCell = tMax.x;
            tMax.x += tDelta.x;
            cell.x += cellStep.x;
        } else if (tMax.y < tMax.z) {
            tCell = tMax.y;
            tMax.y += tDelta.y;
            cell.y += cellStep.y;
        } else {
            tCell = tMax.z;
            tMax.z += tDelta.z;
            cell.z += cellStep.z;
        }
    }
    return result * crystalBrightness;
}

void MAIN()
{
    // The same screen tiling as the light clusters
    vec2 xy = gl_FragCoord.xy / OUTPUT_SIZE;
    if (FRAMEBUFFER_Y_UP < 0.0)
        xy.y = 1.0 - xy.y;
    uvec2 clusterXY = uvec2(min(xy * gridDimensions.xy, gridDimensions.xy - 1.0));

    // The view ray, scaled to advance by one unit of view depth. xy.y grows
    // upwards on the screen, NDC_Y_UP flips it where the projection's Y
    // points down (Vulkan).
    vec2 ndc = xy * 2.0 - 1.0;
    ndc.y *= NDC_Y_UP;
    vec4 nearPoint = INVERSE_PROJECTION_MATRIX * vec4(ndc, NEAR_CLIP_VALUE, 1.0);
    vec3 rayDir = nearPoint.xyz / -nearPoint.z;
    float rayScale = length(rayDir);
    vec3 rayNormal = rayDir / rayScale;

    // The depth texture is rendered at the same size as the effect's output,
    // so the fragment coordinate addresses the matching texel directly.
    // Where nothing was drawn, the depth is 1.0, which gives the far plane.
    float depth = texelFetch(depthTexture, ivec2(gl_FragCoord.xy), 0).r;
    float pixelDepth = zNear * zFar / (zFar - depth * (zFar - zNear));

    // Rotates the lights around clusterPosition and takes them to view space.
    // qt_fromEulerRotation() returns the transposed matrix, hence transpose().
    mat3 rv = mat3(VIEW_MATRIX) * transpose(rotationMatrix());
    vec3 tv = vec3(VIEW_MATRIX * vec4(clusterPosition, 1.0)) - rv * clusterPosition;

    // ![slice loop]
    vec3 scattered = vec3(0.0);
    float transmittance = 1.0;
    int sliceCount = int(gridDimensions.z);
    for (int z = 0; z < sliceCount; ++z) {
        // The depth slice of the clusters, cut short at the pixel's depth
        float sliceStart = zNear * pow(zFar / zNear, float(z) / gridDimensions.z);
        if (sliceStart >= pixelDepth)
            break;
        float sliceEnd = min(zNear * pow(zFar / zNear, float(z + 1) / gridDimensions.z), pixelDepth);
        float s0 = sliceStart * rayScale;
        float s1 = sliceEnd * rayScale;

        float density = fogDensity * 0.0005;

        uint offset = clusterIndex(uvec3(clusterXY, z)) * uint(numLights + 1);
        uint count = min(uint(numLights), lightIndices[offset]);
        vec3 light = vec3(0.0);
        for (uint i = 0; i < count; i++) {
            Light l = lights[lightIndices[offset + i + 1]];
            vec3 p = rv * vec3(l.position) + tv;
            float t0 = dot(p, rayNormal);
            float h2 = max(dot(p, p) - t0 * t0, 0.0);
            light += vec3(l.color) * scatteredAlongRay(s0, s1, t0, h2, l.intensity.x);
        }

        // Isotropic scattering, attenuated by the fog up to the segment's middle
        float segmentTransmittance = exp(-density * (s1 - s0));
        scattered += transmittance * sqrt(segmentTransmittance) * density * light * lightScattering;
        transmittance *= segmentTransmittance;
    }
    scattered /= (4.0 * PI);
    // ![slice loop]

    if (crystalAmount > 0.0) {
        // The angle between the view rays of neighboring pixels, so that a
        // crystal covers about the same number of pixels at any distance
        vec4 nextPoint = INVERSE_PROJECTION_MATRIX * vec4(ndc + vec2(2.0 / OUTPUT_SIZE.x, 0.0), NEAR_CLIP_VALUE, 1.0);
        float pixelAngle = length(normalize(nextPoint.xyz / -nextPoint.z) - rayNormal);
        scattered += crystalGlints(rayNormal, pixelAngle, pixelDepth * rayScale, fogDensity * 0.0005, clusterXY, rv, tv);
    }

    // Attenuate the scene and add the light the fog scatters towards the
    // camera in front of it.
    vec4 color = texture(INPUT, INPUT_UV);
    FRAGCOLOR = vec4(color.rgb * transmittance + scattered, color.a);
}
