// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// The effect replaces the red scene with what it samples from a texture
// property without a texture, which must be the opaque black dummy texture.
View3D {
    width: 400
    height: 400
    environment: SceneEnvironment {
        backgroundMode: SceneEnvironment.Color
        clearColor: "red"
        effects: Effect {
            property TextureInput tex: TextureInput {
                enabled: false
                texture: Texture { }
            }
            passes: Pass {
                shaders: Shader {
                    stage: Shader.Fragment
                    shader: "null_texture.frag"
                }
            }
        }
    }
    PerspectiveCamera { z: 300 }
}
