// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import QtQuick3D.AssetUtils

Item {
    id: root
    width: 200
    height: 200

    // Used by the dynamic-add test: parents a fresh Model under the group at
    // runtime so the group's late-add handling can be exercised.
    function addDynamicChild() {
        const m = modelComp.createObject(group)
        m.objectName = "dynModel"
        return m
    }

    // Parents a fresh Model deep in the subtree (under nestedModel) so the
    // targeted re-stamp path (sender() is a descendant, not the group root) is
    // exercised rather than the whole-subtree fallback.
    function addDeepChild() {
        const m = modelComp.createObject(nestedModel)
        m.objectName = "deepModel"
        return m
    }

    // Exercises isStillInThisGroup(): records nestedModel as a pending root by
    // adding a child to it, then reparents nestedModel out of the group before
    // the deferred flush runs (all synchronous, so no event loop turn happens in
    // between). The deferred flush must skip nestedModel and leave the marker
    // layer it was given here untouched.
    function reparentOutBeforeFlush() {
        nestedModel.layers = ContentLayer.Layer6
        const m = modelComp.createObject(nestedModel)
        m.objectName = "orphanChild"
        nestedModel.parent = outsideNode
    }

    // Moves an existing subtree that was built outside every group (a Model
    // with a child of its own) under outerModel, so the whole moved subtree,
    // not just its root, must pick up the group's mask.
    function reparentIn() {
        outsideModel.parent = outerModel
    }

    Component {
        id: modelComp
        Model { source: "#Cube" }
    }

    View3D {
        anchors.fill: parent

        PerspectiveCamera { z: 600 }
        DirectionalLight {}

        ContentLayerGroup {
            id: group
            objectName: "group"
            layers: ContentLayer.Layer2

            Model {
                id: outerModel
                objectName: "outerModel"
                source: "#Cube"

                Model {
                    id: nestedModel
                    objectName: "nestedModel"
                    source: "#Sphere"
                    y: 100
                }
            }

            // A direct child of the group that is unrelated to nodes added
            // elsewhere in the subtree.
            Model {
                id: siblingModel
                objectName: "siblingModel"
                source: "#Cube"
                x: -200
            }

            // A nested group must keep ownership of its own subtree.
            ContentLayerGroup {
                objectName: "innerGroup"
                layers: ContentLayer.Layer3

                Model {
                    objectName: "innerModel"
                    source: "#Cube"
                    x: 200
                }
            }
        }

        // A plain node outside every group; reparent-out targets land here so
        // they are not owned or stamped by any ContentLayerGroup.
        Node {
            id: outsideNode
            objectName: "outsideNode"
        }

        // A small subtree outside every group, used by the reparent-in test.
        Model {
            id: outsideModel
            objectName: "outsideModel"
            source: "#Cube"
            layers: ContentLayer.Layer7

            Model {
                objectName: "outsideChild"
                source: "#Sphere"
                layers: ContentLayer.Layer7
            }
        }

        // Populated after setup by the RuntimeLoader test.
        ContentLayerGroup {
            objectName: "loaderGroup"
            layers: ContentLayer.Layer5

            RuntimeLoader {
                objectName: "loader"
            }
        }
    }
}
