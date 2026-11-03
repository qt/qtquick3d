// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Particles3D

Item {
    width: 200
    height: 200

    View3D {
        anchors.fill: parent

        PerspectiveCamera { z: 600 }

        ParticleSystem3D {
            objectName: "psystem"

            LineParticle3D {
                id: lineParticle
                objectName: "lineParticle"
                segmentCount: 1
                length: 20
                maxAmount: 1024
                color: "orange"
            }

            // Particles are only emitted by explicit bursts from the test,
            // and live for the whole test.
            ParticleEmitter3D {
                objectName: "emitter"
                particle: lineParticle
                emitRate: 0
                lifeSpan: 600000
                velocity: VectorDirection3D {
                    direction: Qt.vector3d(0, 0, 0)
                    directionVariation: Qt.vector3d(100, 100, 100)
                }
            }
        }
    }
}
