// Copyright (C) 2022 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Effects

GridView {
    width: 400
    height: 400
    cellWidth: 200
    cellHeight: 200

    model: 3

    Effect {
        id: e0
        property Texture tex: Texture { source: "../shared/maps/rgba.png" }
        passes: Pass {
            shaders: Shader {
                stage: Shader.Fragment
                shader: "custom_effect_simple_0.frag"
            }
        }
    }

    // now with no texture
    Effect {
        id: e1
        property Texture tex
        passes: Pass {
            shaders: Shader {
                stage: Shader.Fragment
                shader: "custom_effect_simple_0.frag"
            }
        }
    }

    // a texture without a source
    Effect {
        id: e2
        property Texture tex: Texture { }
        passes: Pass {
            shaders: Shader {
                stage: Shader.Fragment
                shader: "custom_effect_simple_0.frag"
            }
        }
    }

    delegate: PlainView {
        effect: index == 0 ? e0 : index == 1 ? e1 : e2
    }
}
