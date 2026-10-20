// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick.Controls
import QtQuick3D
import QtQuick3D.Helpers

// Manual test for ShaderGeometry and ShaderInstancing, with nothing else
// involved: no assets, no compute passes, no buffers of any kind.
//
// Two Models, neither with a vertex buffer. The shapes are cones:
// ShaderGeometry gives them a vertex count so VERTEX_INDEX picks which facet
// to emit, and ShaderInstancing gives them an instance count so
// INSTANCE_INDEX picks which cone and where it stands. The terrain they stand
// on is a ShaderGeometry grid, flat shaded so the triangles are visible.
// Every position comes from those two integers and an animated time uniform,
// so the whole scene is a function rather than data.
//
// What to check:
//   * the shapes are there at all, and animate -- that needs both halves, and
//     with a stock material instead of the CustomMaterial nothing would be
//     visible, since there is no position attribute to fall back on;
//   * the sides slider changes the cones' facet count, which is
//     ShaderGeometry.vertexCount taking effect live: the count lives in the
//     mesh subset, so a change to it has to invalidate the cached mesh;
//   * the count slider adds and removes shapes, and reaching 0 draws nothing
//     without crashing -- a zero-instance draw is invalid on some backends and
//     has to be skipped rather than issued;
//   * the shapes are never frustum culled, because neither their geometry nor
//     their instancing declares bounds and the renderer cannot know where a
//     shader puts them; orbiting far off-centre should not make them vanish.
//     The terrain does declare bounds, since its extent is known, so it is
//     culled normally;
//   * the shapes stay planted as the wave moves. The wave is duplicated in
//     terrain.vert and shapes.vert rather than shared, so if the two ever
//     disagree the shapes float or sink.
ApplicationWindow {
    id: window
    width: 1280
    height: 800
    visible: true
    title: qsTr("ShaderGeometry and ShaderInstancing - no buffers at all")

    // Shared by both materials, since the shapes stand on the terrain.
    readonly property real amplitude: 120
    readonly property real spacing: 150
    // The shapes fill a square-ish grid, and the terrain is sized to it with
    // half a cell of margin, so the two always line up.
    readonly property int shapeCols: Math.ceil(Math.sqrt(Math.max(settings.count, 1)))
    readonly property real terrainSize: (shapeCols - 1) * spacing + spacing
    // Kept to a roughly constant triangle size as the terrain grows.
    readonly property int terrainCells: Math.max(4, Math.round(terrainSize / 50))
    property real time: 0
    NumberAnimation on time {
        from: 0
        to: 2 * Math.PI
        duration: 12000
        loops: Animation.Infinite
        running: true
    }

    View3D {
        id: view
        anchors.fill: parent
        camera: sceneCamera

        environment: SceneEnvironment {
            clearColor: "#1b2733"
            backgroundMode: SceneEnvironment.Color
            antialiasingMode: SceneEnvironment.MSAA
            antialiasingQuality: SceneEnvironment.High
        }

        Node {
            id: orbitOrigin
            eulerRotation.x: -30
            eulerRotation.y: 15

            PerspectiveCamera {
                id: sceneCamera
                z: 1400
                clipFar: 10000
            }
        }

        DirectionalLight {
            eulerRotation: Qt.vector3d(-35, -120, 0)
            brightness: 1.2
            ambientColor: "#3a4048"
        }

        // A grid, also with no vertex buffer, using the same wave as the
        // shapes. Unlike them it has a known extent, so it declares bounds and
        // is frustum culled.
        Model {
            // It exists to hold the shapes up, so it goes when they do --
            // otherwise a count of 0 leaves a sliver of terrain behind.
            visible: settings.count > 0
            geometry: ShaderGeometry {
                vertexCount: window.terrainCells * window.terrainCells * 6
                boundsMinimum: Qt.vector3d(-window.terrainSize / 2, -window.amplitude,
                                           -window.terrainSize / 2)
                boundsMaximum: Qt.vector3d(window.terrainSize / 2, window.amplitude,
                                           window.terrainSize / 2)
            }
            materials: CustomMaterial {
                vertexShader: "terrain.vert"
                fragmentShader: "terrain.frag"

                property int gridSize: window.terrainCells
                property real terrainSize: window.terrainSize
                property real amplitude: window.amplitude
                property real time: window.time
            }
        }

        // ![shader driven model]
        Model {
            // One triangle per side of the cone. Changing this re-tessellates
            // the shapes with no data uploaded and nothing reallocated.
            geometry: ShaderGeometry { vertexCount: settings.sides * 3 }
            instancing: ShaderInstancing { instanceCount: settings.count }

            // Bounds are left unset on both, so nothing is culled. That is the
            // honest answer while the placement lives in a shader the renderer
            // cannot evaluate; declaring bounds would opt back into culling.
            materials: CustomMaterial {
                vertexShader: "shapes.vert"
                fragmentShader: "shapes.frag"

                property int sides: settings.sides
                property int cols: window.shapeCols
                property real spacing: window.spacing
                property real radius: 45
                property real height: 190
                property real amplitude: window.amplitude
                property real time: window.time
            }
        }
        // ![shader driven model]
    }

    OrbitCameraController {
        origin: orbitOrigin
        camera: sceneCamera
        anchors.fill: view
    }

    Pane {
        id: settings
        anchors { left: parent.left; top: parent.top; margins: 12 }
        width: 290

        property int sides: Math.round(sidesSlider.value)
        property int count: Math.round(countSlider.value)

        background: Rectangle {
            color: Window.active ? palette.active.window : palette.inactive.window
            radius: 6
        }

        Column {
            width: parent.width
            spacing: 4

            Label {
                text: qsTr("%1 instances x %2 vertices, and not one buffer")
                          .arg(settings.count).arg(settings.sides * 3)
            }

            Label { text: qsTr("Sides per shape: %1").arg(settings.sides) }
            Slider {
                id: sidesSlider
                // Down to 3, the fewest a cone can have.
                from: 3; to: 24; value: 7
                width: parent.width
            }

            Label { text: qsTr("Shapes: %1").arg(settings.count) }
            Slider {
                id: countSlider
                // Reaches 0 deliberately: see the note at the top.
                from: 0; to: 400; value: 64
                width: parent.width
            }
        }
    }
}
