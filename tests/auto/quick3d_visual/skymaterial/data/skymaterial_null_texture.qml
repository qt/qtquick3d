// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// A sky with a texture property that is never assigned. The sky must still
// render, with the null sampler bound to a dummy texture of the declared type.
Item {
    id: root
    width: 64
    height: 64

    property int skyboxMode: SkyMaterial.Cubemap

    View3D {
        anchors.fill: parent

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.SkyMaterial
            tonemapMode: SceneEnvironment.TonemapModeNone
            skyMaterial: SkyMaterial {
                property Texture unusedTexture
                skyboxMode: root.skyboxMode
                fragmentShaderCode: "void MAIN() { FRAGCOLOR = vec4(0.0, 1.0, 0.0, 1.0); }"
            }
        }

        PerspectiveCamera { }
    }
}
