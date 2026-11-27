// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// INSTANCE_INDEX is the row of the instance in the instance table, whatever order the instances
// are drawn in. Each row of the picture draws the same eight instances, colored by their
// INSTANCE_INDEX, so all four rows show the same colors at the same places:
// - the table as it is
// - a depth sorted table, drawn back to front, which is the reverse order here, as the
//   instances get nearer to the camera from right to left
// - the table with instancingLodMin, which leaves out the two nearest instances, on the left
// - the depth sorted table with instancingLodMin
Rectangle {
    width: 400
    height: 400
    color: Qt.rgba(0, 0, 0, 1)

    View3D {
        anchors.fill: parent

        environment: SceneEnvironment {
            clearColor: "#444845"
            backgroundMode: SceneEnvironment.Color
        }

        camera: OrthographicCamera {
            position: Qt.vector3d(0, 0, 600)
        }

        component Row : InstanceListEntry {
            required property int column
            position: Qt.vector3d(-175 + 50 * column, 0, 140 - 40 * column)
            scale: Qt.vector3d(0.35, 0.35, 0.35)
        }

        InstanceList {
            id: table
            instances: [
                Row { column: 0 }, Row { column: 1 }, Row { column: 2 }, Row { column: 3 },
                Row { column: 4 }, Row { column: 5 }, Row { column: 6 }, Row { column: 7 }
            ]
        }

        InstanceList {
            id: sortedTable
            depthSortingEnabled: true
            instances: [
                Row { column: 0 }, Row { column: 1 }, Row { column: 2 }, Row { column: 3 },
                Row { column: 4 }, Row { column: 5 }, Row { column: 6 }, Row { column: 7 }
            ]
        }

        component IndexModel : Model {
            source: "#Cube"
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                vertexShader: "instanceindex.vert"
                fragmentShader: "instanceindex.frag"
            }
        }

        Node {
            y: 120
            IndexModel { instancing: table }
        }

        Node {
            y: 40
            IndexModel { instancing: sortedTable }
        }

        // The two nearest instances are about 494 and 517 units from the camera here, and 507
        // and 529 in the row below, the third ones 547 and 558.
        Node {
            y: -40
            IndexModel { instancing: table; instancingLodMin: 535 }
        }

        Node {
            y: -120
            IndexModel { instancing: sortedTable; instancingLodMin: 535 }
        }
    }
}
