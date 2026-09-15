// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

import QtQuick
import QtQuick3D

CustomMaterial {
    property bool instanced: false
    property vector3d gridDimensions
    property vector2d screenDimensions
    property color baseColor
    property real metalness : 0.3
    property real roughness : 1.0 - metalness
    property int numLights
    property vector3d lightAttenuation : Qt.vector3d(1, 0, 0.01)
    property real minIntensity : 1.0 / 50.0
    property real assignmentDistance : 1.0
    property real probeAmount: 0.0
    property vector3d eulerRotation
    property vector3d clusterPosition
    property ShaderStorageBuffer lightBuffers
    property ShaderStorageBuffer lightIndicesBuffer
    shadingMode: CustomMaterial.Unshaded
    fragmentShader: "custom_lighting.frag"
    vertexShader: instanced ? "custom_lighting_instanced.vert" : "custom_lighting.vert"
}
