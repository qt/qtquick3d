// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// A model with instancingLodMin/Max, which keeps its own copy of the instances, switches
// between a table with a red and a table with a blue instance. Both tables are set once, so
// their update counters are the same.
Item {
    id: root
    width: 400
    height: 400

    property bool useBlue: false
    property Model model: model

    View3D {
        anchors.fill: parent
        camera: camera
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
        }

        OrthographicCamera { id: camera; z: 1000 }

        InstanceList {
            id: red
            instances: [ InstanceListEntry { color: "red" } ]
        }

        InstanceList {
            id: blue
            instances: [ InstanceListEntry { color: "blue" } ]
        }

        Model {
            id: model
            source: "#Cube"
            instancing: root.useBlue ? blue : red
            instancingLodMax: 100000
            materials: PrincipledMaterial { lighting: PrincipledMaterial.NoLighting }
        }
    }
}
