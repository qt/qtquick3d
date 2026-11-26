// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// An instanced model whose mesh has levels of detail, which gets the level of each
// instance selected automatically. lod_digits.mesh has ten levels, and there is an
// instance in the middle of the distances where each level is shown, seen from the
// origin in a view of 800x480, when the instances have a scale of 1.
Item {
    id: root
    width: 800
    height: 480

    property bool depthSorting: false
    property bool culling: false
    property bool secondView: false
    property bool inlineViews: false
    property bool modelVisible: true
    property bool mirroredTable: false
    // A table of 30 instances spread over the view, near and off the view direction.
    property bool spreadTable: false
    // Draw the first view with an orthographic camera, at the z of the perspective one.
    property bool orthographic: false
    // Show what the depth or the normal pass drew, as a white silhouette, instead of the scene.
    property bool depthSilhouette: false
    property bool normalSilhouette: false
    property real lodMax: -1
    // Color each instance by its INSTANCE_INDEX, see autolodindex.vert.
    property bool instanceIndexMaterial: false
    property vector3d instanceScale: Qt.vector3d(1, 1, 1)
    // Changed to render a frame of the first view without changing what the levels depend on.
    property color clearColor: "black"

    Node {
        id: scene

        InstanceList {
            id: instanceList
            depthSortingEnabled: root.depthSorting
            instances: [
                InstanceListEntry { position: Qt.vector3d(-155.3, 0, -179.2); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-192.0, 0, -285.0); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-210.7, 0, -438.0); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-166.4, 0, -576.4); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-71.3, 0, -740.7); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(89.1, 0, -925.9); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(321.2, 0, -1112.7); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(627.1, 0, -1303.4); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(1015.9, 0, -1508.3); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(1470.6, 0, -1698.1); scale: root.instanceScale }
            ]
        }

        InstanceList {
            id: mirroredList
            depthSortingEnabled: root.depthSorting
            instances: [
                InstanceListEntry { position: Qt.vector3d(155.3, 0, -179.2); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(192.0, 0, -285.0); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(210.7, 0, -438.0); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(166.4, 0, -576.4); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(71.3, 0, -740.7); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-89.1, 0, -925.9); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-321.2, 0, -1112.7); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-627.1, 0, -1303.4); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-1015.9, 0, -1508.3); scale: root.instanceScale },
                InstanceListEntry { position: Qt.vector3d(-1470.6, 0, -1698.1); scale: root.instanceScale }
            ]
        }

        InstanceList {
            id: spreadList
            depthSortingEnabled: root.depthSorting
            Component.onCompleted: {
                let entries = [];
                for (const z of [-150, -300, -500, -800, -1200, -1700]) {
                    for (const x of [-1500, -750, 0, 750, 1500])
                        entries.push(spreadEntry.createObject(spreadList, { position: Qt.vector3d(x, 0, z), scale: root.instanceScale }));
                }
                instances = entries;
            }
        }

        Component {
            id: spreadEntry
            InstanceListEntry { }
        }

        Model {
            objectName: "model"
            visible: root.modelVisible
            source: "lod_digits.mesh"
            instancing: root.spreadTable ? spreadList : root.mirroredTable ? mirroredList : instanceList
            instancingLodMax: root.lodMax
            materials: root.instanceIndexMaterial ? [instanceIndexMaterial] : [whiteMaterial]
            PrincipledMaterial {
                id: whiteMaterial
                baseColor: "white"
                lighting: PrincipledMaterial.NoLighting
            }
            CustomMaterial {
                id: instanceIndexMaterial
                shadingMode: CustomMaterial.Unshaded
                vertexShader: "autolodindex.vert"
                fragmentShader: "autolodindex.frag"
            }
        }
    }

    View3D {
        width: 800
        height: root.secondView ? 240 : 480
        importScene: scene
        renderMode: root.inlineViews ? View3D.Inline : View3D.Offscreen
        camera: root.orthographic ? orthographicCamera : perspectiveCamera
        PerspectiveCamera {
            id: perspectiveCamera
            objectName: "camera"
            clipFar: 100000
            frustumCullingEnabled: root.culling
        }
        OrthographicCamera {
            id: orthographicCamera
            z: perspectiveCamera.z
            clipFar: 100000
            frustumCullingEnabled: root.culling
        }
        environment: SceneEnvironment {
            clearColor: root.clearColor
            backgroundMode: SceneEnvironment.Color
            effects: root.depthSilhouette ? [depthSilhouetteEffect]
                                          : root.normalSilhouette ? [normalSilhouetteEffect] : []
        }
    }

    // Selects coarser levels than the first view for the same instances.
    View3D {
        objectName: "secondView"
        y: 240
        width: 800
        height: 240
        visible: root.secondView
        importScene: scene
        renderMode: root.inlineViews ? View3D.Inline : View3D.Offscreen
        camera: PerspectiveCamera {
            clipFar: 100000
            levelOfDetailBias: 2
            frustumCullingEnabled: root.culling
        }
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
        }
    }

    Effect {
        id: depthSilhouetteEffect
        passes: Pass {
            shaders: Shader {
                stage: Shader.Fragment
                shader: "depthsilhouette.frag"
            }
        }
    }

    Effect {
        id: normalSilhouetteEffect
        passes: Pass {
            shaders: Shader {
                stage: Shader.Fragment
                shader: "normalsilhouette.frag"
            }
        }
    }
}
