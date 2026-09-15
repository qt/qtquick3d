// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    width: settingsDrawer.width
    height: parent.height
    property alias drawerVisible: settingsDrawer.visible
    property bool drawerOpen: settingsDrawer.position === 1.0

    property real distance : distanceSlider.value
    property int lightCount : lightsSlider.value
    property real fogDensity : fogDensitySlider.value
    property real crystalAmount : crystalAmountSlider.value
    property real crystalTilt : crystalTiltSlider.value

    property real viewX: settingsDrawer.visible ? (settingsDrawer.x + settingsDrawer.width) : 0

    RoundButton {
        id: iconOpen
        icon.source: "sliders.svg"
        icon.width: 25
        icon.height: 25
        padding: 10
        x: padding + root.viewX
        y: padding
        onClicked: {
            settingsDrawer.visible = !settingsDrawer.visible;
        }
    }

    Drawer {
        id: settingsDrawer
        edge: Qt.LeftEdge
        interactive: false
        modal: false
        height: parent.height

        enter: Transition {
            NumberAnimation {
                property: "position"
                to: 1.0
                duration: 400
                easing.type: Easing.InOutQuad
            }
        }

        exit: Transition {
            NumberAnimation {
                property: "position"
                to: 0.0
                duration: 400
                easing.type: Easing.InOutQuad
            }
        }

        Page {
            anchors.fill: parent

            header: ToolBar {
                width: parent.width
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Settings"
                    font.pointSize: 17
                }
            }

            ScrollView {
                anchors.fill: parent
                ScrollBar.vertical.policy: ScrollBar.AlwaysOn
                padding: 10
                contentHeight: settingsArea.implicitHeight

                ColumnLayout {
                    id: settingsArea
                    width: parent.width
                    spacing: 5

                    component SliderWithValue : RowLayout {
                        id: sliderWithValue
                        property alias value: slider.value
                        property alias from: slider.from
                        property alias to: slider.to
                        property alias stepSize: slider.stepSize
                        property int numDecimals: 3
                        readonly property bool highlight: slider.hovered || slider.pressed
                        Slider {
                            id: slider
                            stepSize: 0.01
                            Layout.minimumWidth: 200
                            Layout.maximumWidth: 200
                        }
                        Label {
                            id: valueText
                            text: slider.value.toFixed(sliderWithValue.numDecimals)
                            Layout.minimumWidth: 80
                            Layout.maximumWidth: 80
                        }
                    }

                    Label {
                        text: "Light Count"
                    }

                    SliderWithValue {
                        id: lightsSlider
                        value: 100
                        from: 1
                        to: 500
                        stepSize: 1
                        numDecimals: 0
                    }

                    Label {
                        text: "Light falloff distance"
                    }

                    SliderWithValue {
                        id: distanceSlider
                        value: 1
                        from: 0.1
                        to: 5
                        numDecimals: 2
                    }

                    Label {
                        text: "Fog density"
                    }

                    SliderWithValue {
                        id: fogDensitySlider
                        value: 0
                        from: 0
                        to: 2
                        numDecimals: 2
                    }

                    Label {
                        text: "Ice crystals"
                    }

                    SliderWithValue {
                        id: crystalAmountSlider
                        value: 0
                        from: 0
                        to: 1
                        numDecimals: 2
                    }

                    Label {
                        text: "Ice crystal tilt (degrees)"
                    }

                    SliderWithValue {
                        id: crystalTiltSlider
                        value: 10
                        from: 0
                        to: 90
                        stepSize: 0.5
                        numDecimals: 1
                    }
                }
            }
        }
    }
}

