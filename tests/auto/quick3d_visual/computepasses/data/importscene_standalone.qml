// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// A ComputePass in a Node that is not in any View3D, imported by two
// View3Ds. The pass records the camera it executed with (viewA's is at
// x < 0, viewB's at x > 0), and the quad in the scene shows the record.

import QtQuick
import QtQuick3D

Item {
    width: 400
    height: 200

    Node {
        id: sharedScene

        ShaderStorageBuffer {
            id: marksBuffer
            size: 8
        }

        ComputePass {
            computeShader: "importscene_mark.comp"
            property ShaderStorageBuffer marks: marksBuffer
            commands: [ Dispatch { } ]
        }

        Model {
            source: "#Rectangle"
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                fragmentShader: "importscene_display.frag"
                property ShaderStorageBuffer marks: marksBuffer
                property int slot: 0
            }
        }
    }

    View3D {
        x: 0
        width: 200
        height: 200
        importScene: sharedScene
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "gray"
            tonemapMode: SceneEnvironment.TonemapModeNone
        }
        PerspectiveCamera {
            position: Qt.vector3d(-1, 0, 300)
        }
    }

    View3D {
        x: 200
        width: 200
        height: 200
        importScene: sharedScene
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "gray"
            tonemapMode: SceneEnvironment.TonemapModeNone
        }
        PerspectiveCamera {
            position: Qt.vector3d(1, 0, 300)
        }
    }
}
