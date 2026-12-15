// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// A ComputePass, the buffer it writes, and the quad that shows the buffer,
// declared in each View3D of importscene_perview.qml. The pass records the
// camera it executed with, and the quad shows the record.

import QtQuick
import QtQuick3D

Node {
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
