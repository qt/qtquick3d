// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 640
    height: 480
    visible: true

    // Drives the Loader below. Toggled from the test to remove the importing
    // View3D from the window and load a new one.
    property bool loadView: true

    Node {
        id: sharedScene

        PerspectiveCamera {
            z: 300
        }

        DirectionalLight {
            eulerRotation.x: -45
        }

        Model {
            source: "#Cube"
            materials: PrincipledMaterial { baseColor: "white" }
        }

        // Transparent, so the order independent transparency passes run.
        Model {
            source: "#Sphere"
            x: 100
            materials: PrincipledMaterial {
                baseColor: "red"
                opacity: 0.5
                alphaMode: PrincipledMaterial.Blend
            }
        }
    }

    Loader {
        id: viewLoader
        anchors.fill: parent
        sourceComponent: root.loadView ? viewComponent : null
    }

    Component {
        id: viewComponent

        Item {
            anchors.fill: parent

            // Each of these layer features caches an srb that is built around
            // the uniform buffer of draw call data owned by the layer, the
            // effect system or the renderer, or that only binds textures owned
            // by them, all of which are torn down with the view.
            View3D {
                anchors.fill: parent
                importScene: sharedScene

                environment: SceneEnvironment {
                    backgroundMode: SceneEnvironment.SkyBox
                    lightProbe: Texture {
                        textureData: ProceduralSkyTextureData {}
                    }
                    aoStrength: 50
                    aoDistance: 5
                    temporalAAEnabled: true
                    oitMethod: SceneEnvironment.OITWeightedBlended
                    effects: Effect {
                        passes: Pass {
                            shaders: Shader {
                                stage: Shader.Fragment
                                shader: "passthrough.frag"
                            }
                        }
                    }

                    InfiniteGrid {}
                }
            }

            // The renderer of an underlay view resolves the supersampling and
            // composites the result into the window, binding only textures it
            // owns for both.
            View3D {
                anchors.fill: parent
                importScene: sharedScene
                renderMode: View3D.Underlay

                environment: SceneEnvironment {
                    backgroundMode: SceneEnvironment.Color
                    clearColor: "black"
                    antialiasingMode: SceneEnvironment.SSAA
                }
            }
        }
    }
}
