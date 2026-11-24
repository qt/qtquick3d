// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// The effect replaces the red scene with what it samples from a cube map
// whose image cannot be loaded, which must be the opaque black dummy cube map.
View3D {
    width: 400
    height: 400
    environment: SceneEnvironment {
        backgroundMode: SceneEnvironment.Color
        clearColor: "red"
        effects: Effect {
            property TextureInput cube: TextureInput {
                texture: CubeMapTexture { source: "does_not_exist.ktx" }
            }
            passes: Pass {
                shaders: Shader {
                    stage: Shader.Fragment
                    shader: "missing_cube_texture.frag"
                }
            }
        }
    }
    PerspectiveCamera { z: 300 }
}
