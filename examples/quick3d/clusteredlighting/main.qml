// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

import QtQuick
import QtQuick.Controls
import QtQuick3D
import QtQuick3D.Helpers
import Example

ApplicationWindow {
    id: window
    visible: true
    width: 1200
    height: 720
    title: qsTr("Clustered Lighting Example")

    readonly property real dpr: Screen.devicePixelRatio

    View3D {
        id: view
        x: settings.viewX
        y: 0
        width: parent.width - settings.viewX
        height: parent.height
        camera: camera
        renderOverrides: View3D.DisableInternalPasses
        environment: SceneEnvironment {
            clearColor: "darkGray"
            backgroundMode: SceneEnvironment.Color
            // Skip the costly fog pass when there is nothing for it to draw
            effects: settings.fogDensity > 0 || settings.crystalAmount > 0 ? [ fogEffect ] : []
        }

        // ![ShaderStorageBuffer usage]
        ShaderStorageBuffer {
            id: clusterBuffer
            size: clusterPass.gridDimensions.x * clusterPass.gridDimensions.y * clusterPass.gridDimensions.z * (2 * 4 * 4)
        }
        // ![ShaderStorageBuffer usage]



        // ![CustomLightData usage]
        ShaderStorageBuffer {
            id: lightBuffer
            bufferData: CustomLightData {
                id: lightData
                count: settings.lightCount
                extents: Qt.vector3d(5000, 500, 5000)
                position: Qt.vector3d(0, 200, -1100)
            }
        }
        // ![CustomLightData usage]

        // ![lightIndicesBuffer specification]
        ShaderStorageBuffer {
            id: lightIndicesBuffer
            size: clusterPass.gridDimensions.x * clusterPass.gridDimensions.y * clusterPass.gridDimensions.z * (lightData.count + 1) * 4
        }
        // ![lightIndicesBuffer specification]



        SimpleQuadRenderer {
            texture: Texture {
                textureProvider: mainColorPassProvider
            }
        }

        RenderPassTexture {
            id: mainColorTexture
            format: RenderPassTexture.RGBA16F
        }

        RenderOutputProvider {
            id: mainColorPassProvider
            textureSource: RenderOutputProvider.UserPassTexture
            renderPass: mainColorPass
            attachmentSelector: RenderOutputProvider.Attachment0
        }

        RenderPassTexture {
            id: mainDepthStencilTexture
            format: RenderPassTexture.Depth32
        }

        // ![Fog effect]
        RenderOutputProvider {
            id: mainDepthProvider
            textureSource: RenderOutputProvider.UserPassDepthTexture
            renderPass: mainColorPass
        }

        Effect {
            id: fogEffect
            property TextureInput depthTexture : TextureInput {
                texture: Texture {
                    textureProvider: mainDepthProvider
                    minFilter: Texture.Nearest
                    magFilter: Texture.Nearest
                    mipFilter: Texture.None
                }
            }
            // ![Fog effect]

            // ![Fog effect properties]
            property ShaderStorageBuffer lightBuffers : lightBuffer
            property ShaderStorageBuffer lightIndicesBuffers : lightIndicesBuffer
            property real zNear : camera.clipNear
            property real zFar : camera.clipFar
            property vector3d gridDimensions : clusterPass.gridDimensions
            property int numLights : lightData.count
            property vector3d lightAttenuation : lightAssignmentPass.lightAttenuation
            property real minIntensity : lightAssignmentPass.minIntensity
            property real assignmentDistance : lightAssignmentPass.assignmentDistance
            property vector3d eulerRotation : lightAssignmentPass.eulerRotation
            property vector3d clusterPosition : lightAssignmentPass.clusterPosition
            property real fogDensity : settings.fogDensity
            // Scales the light the fog scatters, to make the fog glow more
            property real lightScattering : 20
            // Ice crystals: the share of grid cells that hold a crystal, how far
            // the plates tilt away from horizontal in degrees, and the glint
            // brightness. crystalTime drives the crystals' drift and turning.
            property real crystalAmount : settings.crystalAmount
            property real crystalTilt : settings.crystalTilt
            property real crystalBrightness : 150
            property real crystalTime : 0
            // Accumulate instead of looping, so the crystals do not jump back
            // to their starting positions when the time wraps around.
            FrameAnimation {
                running: true
                onTriggered: fogEffect.crystalTime += frameTime
            }
            passes: Pass {
                shaders: Shader {
                    stage: Shader.Fragment
                    shader: "fog_effect.frag"
                }
            }
            // ![Fog effect properties]
        }

        // ![MainColorPass]
        RenderPass {
            id: mainColorPass
            clearColor: "black"

            // ![AssignmentPass usage]
            ComputePass {
                id: lightAssignmentPass

                // ![clusterPass usage]
                ComputePass {
                    id: clusterPass
                    property vector3d gridDimensions : Qt.vector3d(16, 8, 24)
                    property vector2d screenDimensions : Qt.vector2d(view.width * window.dpr,
                                                                      view.height * window.dpr)
                    commands: [
                        Dispatch {
                            groupCountX: clusterPass.gridDimensions.x
                            groupCountY: clusterPass.gridDimensions.y
                            groupCountZ: clusterPass.gridDimensions.z
                        }
                    ]
                    property ShaderStorageBuffer clusterBuffer : clusterBuffer
                    computeShader: "cluster_shader.comp"
                }
                // ![clusterPass usage]

                commands: [
                    Dispatch {
                        groupCountX: clusterPass.gridDimensions.x
                        groupCountY: clusterPass.gridDimensions.y
                        groupCountZ: clusterPass.gridDimensions.z
                    }
                ]
                property ShaderStorageBuffer lightIndicesBuffers : lightIndicesBuffer
                property ShaderStorageBuffer clusterBuffers : clusterBuffer
                property ShaderStorageBuffer lightBuffers : lightBuffer
                property int numLights : lightData.count
                // Constant, linear and quadratic terms. The fog in fog_effect.frag
                // ignores the linear term, so keep it at 0 for the fog to match.
                property vector3d lightAttenuation : Qt.vector3d(1, 0, 0.01)
                property real minIntensity : 1.0 / 200.0
                property vector3d gridDimensions : clusterPass.gridDimensions
                property vector3d eulerRotation
                property vector3d clusterPosition : lightData.position
                property real assignmentDistance : settings.distance

                computeShader: "assignment_shader.comp"

                PropertyAnimation on eulerRotation.y {
                    id: lightAnimation
                    from: 0.0
                    to: 360.0
                    duration: 30000
                    running: true
                    loops: PropertyAnimation.Infinite
                }
            }
            // ![AssignmentPass usage]

            commands: [
                ColorAttachment {
                    target: mainColorTexture
                },
                DepthTextureAttachment {
                    target: mainDepthStencilTexture
                },
                // 1. Opaque pass
                SubRenderPass {
                    renderPass: RenderPass {
                        id: opaquePass
                        materialMode: RenderPass.OriginalMaterial
                        commands: [
                            RenderablesFilter {
                                renderableTypes: RenderablesFilter.Opaque
                            },
                            PipelineStateOverride {
                                depthTestEnabled: true
                                depthWriteEnabled: true
                            }
                        ]
                    }
                },

                // 2. Skybox: render the environment behind all scene geometry.
                SubRenderPass {
                    renderPass: RenderPass {
                        id: skyboxPass
                        passMode: RenderPass.SkyboxPass
                        commands: [
                            PipelineStateOverride {
                                // The skybox is rendered "at infinity" so it must
                                // depth-test (to be hidden by geometry) but must not
                                // write depth.
                                depthTestEnabled: true
                                depthWriteEnabled: false
                            }
                        ]
                    }
                },

                // 3. 2D items: render any Qt Quick Items embedded in the 3D scene.
                SubRenderPass {
                    renderPass: RenderPass {
                        id: item2DPass
                        passMode: RenderPass.Item2DPass
                    }
                },

                // 4. Transparent objects: render blended geometry on top of everything else.
                SubRenderPass {
                    renderPass: RenderPass {
                        id: transparentItemPass
                        materialMode: RenderPass.OriginalMaterial
                        commands: [
                            RenderablesFilter {
                                renderableTypes: RenderablesFilter.Transparent
                            },
                            PipelineStateOverride {
                                // Enable alpha blending and depth testing so transparent
                                // objects sort correctly against opaque geometry.
                                blendEnabled: true
                                depthTestEnabled: true
                                targetBlend0.enable: true
                                targetBlend0.srcColor: RenderTargetBlend.SrcAlpha
                                targetBlend0.dstColor: RenderTargetBlend.OneMinusSrcAlpha
                                targetBlend0.srcAlpha: RenderTargetBlend.One
                                targetBlend0.dstAlpha: RenderTargetBlend.OneMinusSrcAlpha
                            }
                        ]
                    }
                }
            ]
        }
        // ![MainColorPass]

        PerspectiveCamera {
            id: camera
            position: Qt.vector3d(0, 300, 0)
            eulerRotation: Qt.vector3d(0, 0, 0)
            clipFar: 8000
        }

        Model {
            id: ground
            source: "#Rectangle"
            scale: Qt.vector3d(135, 135, 1)
            eulerRotation.x : -90
            z: -0
            y: -300
            materials: CustomLightingMaterial {
                baseColor: "teal"
                lightBuffers: lightBuffer
                lightIndicesBuffer: lightIndicesBuffer
                gridDimensions: clusterPass.gridDimensions
                screenDimensions: clusterPass.screenDimensions
                numLights : lightData.count
                eulerRotation: lightAssignmentPass.eulerRotation
                clusterPosition: lightAssignmentPass.clusterPosition
                lightAttenuation: lightAssignmentPass.lightAttenuation
                minIntensity: lightAssignmentPass.minIntensity
                assignmentDistance: lightAssignmentPass.assignmentDistance
            }
            castsShadows: false
        }

        RandomInstancing {
            id: randomInstancing
            instanceCount: 80

            position: InstanceRange {
                from: Qt.vector3d(-4000, 0, -4000)
                to: Qt.vector3d(4000, 1400, 4000)
            }
            scale: InstanceRange {
                from: Qt.vector3d(50, 50, 50)
                to: Qt.vector3d(100, 100, 100)
                proportional: true
            }
            rotation: InstanceRange {
                from: Qt.vector3d(0, 0, 0)
                to: Qt.vector3d(360, 360, 360)
            }
            color: InstanceRange {
                from: "grey"
                to: "white"
                proportional: true
            }

            randomSeed: 1423
        }

        Node {
            PropertyAnimation on eulerRotation.y {
                from: 0.0
                to: 360.0
                duration: lightAnimation.duration * 8
                running: true
                loops: PropertyAnimation.Infinite
            }
            // ![CustomLightingMaterial usage]
            Model {
                instancing: randomInstancing
                source: "asteroid.mesh"

                materials: [
                    CustomLightingMaterial {
                        instanced: true
                        baseColor: "turquoise"
                        lightBuffers: lightBuffer
                        lightIndicesBuffer: lightIndicesBuffer
                        gridDimensions: clusterPass.gridDimensions
                        screenDimensions: clusterPass.screenDimensions
                        numLights : lightData.count
                        eulerRotation: lightAssignmentPass.eulerRotation
                        clusterPosition: lightAssignmentPass.clusterPosition
                        lightAttenuation: lightAssignmentPass.lightAttenuation
                        minIntensity: lightAssignmentPass.minIntensity
                        assignmentDistance: lightAssignmentPass.assignmentDistance
                    }
                ]
            }
            // ![CustomLightingMaterial usage]
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            propagateComposedEvents: true
            onClicked: {
                settings.drawerVisible = false
                wasd.forceActiveFocus() // focus WASD controller for keyboard input
            }
        }
    }

    WasdController {
        id: wasd
        controlledObject: view.camera
        speed: 5
        shiftSpeed: 10
        enabled: !settings.drawerOpen
    }

    SettingsPane {
        id: settings
    }
}
