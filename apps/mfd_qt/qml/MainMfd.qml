import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: win
    visible: true
    width: 1280
    height: 800
    minimumWidth: 1080
    minimumHeight: 700
    title: "GVA-Vetronics-MFD | NATO STANAG 4754 Armored Vehicle Display (ARIFIYE)"
    color: themeBg

    // Illumination Modes: 0 = DAY (Tactical Dark), 1 = NVG (Green Phosphor), 2 = BLK (Blackout Red)
    property int illumMode: 0
    property int activePage: 0  // 0:PWRPK, 1:MOBIL, 2:EO/IR, 3:BIT/UDS, 4:FAULTS, 5:ALARMS

    readonly property color themeBg: illumMode === 0 ? "#090D11" : (illumMode === 1 ? "#020A03" : "#0A0202")
    readonly property color themePanel: illumMode === 0 ? "#111820" : (illumMode === 1 ? "#061908" : "#160505")
    readonly property color themeBezel: illumMode === 0 ? "#182028" : (illumMode === 1 ? "#0A240D" : "#1F0808")
    readonly property color themeBorder: illumMode === 0 ? "#2A394A" : (illumMode === 1 ? "#1E6B24" : "#6B1D1D")
    readonly property color themeText: illumMode === 0 ? "#E6EDF3" : (illumMode === 1 ? "#6BFF7B" : "#FF6B6B")
    readonly property color themeMuted: illumMode === 0 ? "#7F93A8" : (illumMode === 1 ? "#359E42" : "#A63A3A")
    readonly property color themeAccent: illumMode === 0 ? "#22C55E" : (illumMode === 1 ? "#39FF14" : "#DC2626")
    readonly property color themeCyan: illumMode === 0 ? "#38BDF8" : (illumMode === 1 ? "#5BFF70" : "#EF4444")
    readonly property color themeAmber: illumMode === 0 ? "#F59E0B" : (illumMode === 1 ? "#8BFF4D" : "#F87171")
    readonly property color themeRed: illumMode === 0 ? "#EF4444" : (illumMode === 1 ? "#B4FF4D" : "#FF3B3B")
    readonly property string illumLabel: illumMode === 0 ? "DAY" : (illumMode === 1 ? "NVG" : "BLK")

    readonly property color safetyColor: backend.safetyMode === "EMERGENCY_STOP" ? themeRed
                                      : (backend.safetyMode === "LIMP_HOME" ? themeAmber : themeAccent)

    // Physical Military MFD Keyboard Softkey Shortcuts (F1 - F8)
    Shortcut { sequence: "F1"; onActivated: win.activePage = 0 }
    Shortcut { sequence: "F2"; onActivated: win.activePage = 1 }
    Shortcut { sequence: "F3"; onActivated: win.activePage = 2 }
    Shortcut { sequence: "F4"; onActivated: win.activePage = 3 }
    Shortcut { sequence: "F5"; onActivated: win.activePage = 4 }
    Shortcut { sequence: "F6"; onActivated: win.activePage = 5 }
    Shortcut { sequence: "F7"; onActivated: win.illumMode = (win.illumMode + 1) % 3 }
    Shortcut { sequence: "F8"; onActivated: backend.ackAlarms() }

    // Reusable Ruggedized Bezel Softkey Component
    component BezelKey: Rectangle {
        property string keyCode: "F1"
        property string label: "KEY"
        property bool active: false
        property color badgeColor: "transparent"
        signal triggered()

        Layout.fillWidth: true
        Layout.preferredHeight: 84
        radius: 4
        color: active ? (win.illumMode === 0 ? "#1C3426" : win.themeBezel) : win.themeBezel
        border.width: active ? 2 : 1
        border.color: active ? win.themeAccent : win.themeBorder

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 6
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: keyCode
                    color: win.themeMuted
                    font.family: "Consolas"
                    font.pixelSize: 11
                    font.bold: true
                }
                Item { Layout.fillWidth: true }
                Rectangle {
                    visible: badgeColor !== "transparent"
                    width: 8; height: 8; radius: 4
                    color: badgeColor
                }
            }
            Text {
                text: label
                color: active ? win.themeAccent : win.themeText
                font.family: "Consolas"
                font.pixelSize: 13
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: parent.triggered()
        }
    }

    // Reusable Tactical Metric Tile
    component MetricCard: Rectangle {
        property string title: ""
        property string valueText: "--"
        property string unit: ""
        property color valueColor: win.themeText
        property real fillRatio: -1

        color: win.themePanel
        border.color: win.themeBorder
        border.width: 1
        radius: 4

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 4
            Text {
                text: title
                color: win.themeMuted
                font.family: "Consolas"
                font.pixelSize: 11
                font.bold: true
            }
            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: valueText
                    color: valueColor
                    font.family: "Consolas"
                    font.pixelSize: 24
                    font.bold: true
                }
                Text {
                    text: unit
                    color: win.themeMuted
                    font.family: "Consolas"
                    font.pixelSize: 12
                    Layout.alignment: Qt.AlignBottom
                    Layout.bottomMargin: 3
                }
            }
            Rectangle {
                visible: fillRatio >= 0
                Layout.fillWidth: true
                height: 6
                radius: 2
                color: win.themeBg
                border.color: win.themeBorder
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, fillRatio))
                    height: parent.height
                    radius: 2
                    color: valueColor
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // ================= TOP GVA STATUS BAR =================
        Rectangle {
            Layout.fillWidth: true
            height: 54
            color: win.themePanel
            border.color: win.safetyColor
            border.width: backend.safetyMode === "NORMAL" ? 1 : 2
            radius: 4

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 14

                ColumnLayout {
                    spacing: 1
                    Text {
                        text: "GVA-VETRONICS-MFD  //  ALTAY-01"
                        color: win.themeText
                        font.family: "Consolas"
                        font.pixelSize: 14
                        font.bold: true
                    }
                    Text {
                        text: "STANAG 4754  |  SW: " + backend.swVersion + " (BANK " + (backend.activeBank === 0 ? "A" : "B") + ")"
                        color: win.themeMuted
                        font.family: "Consolas"
                        font.pixelSize: 10
                    }
                }

                Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: win.themeBorder }

                // Safety Operating Mode Banner
                Rectangle {
                    Layout.preferredWidth: 195
                    height: 34
                    radius: 3
                    color: win.themeBg
                    border.color: win.safetyColor
                    border.width: 2
                    Text {
                        anchors.centerIn: parent
                        text: "ISO 26262: " + backend.safetyMode
                        color: win.safetyColor
                        font.family: "Consolas"
                        font.pixelSize: 12
                        font.bold: true
                    }
                }

                // Active Alarms Pill
                Rectangle {
                    Layout.preferredWidth: 130
                    height: 34
                    radius: 3
                    color: win.themeBg
                    border.color: backend.alarms.length > 0 ? win.themeAmber : win.themeBorder
                    Text {
                        anchors.centerIn: parent
                        text: "ALARMS: " + backend.alarms.length
                        color: backend.alarms.length > 0 ? win.themeAmber : win.themeMuted
                        font.family: "Consolas"
                        font.pixelSize: 12
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: win.activePage = 5
                    }
                }

                Item { Layout.fillWidth: true }

                ColumnLayout {
                    spacing: 2
                    Text {
                        text: "NGVA: " + (backend.ngvaLinkOk ? "ONLINE (" + backend.ngvaRxCount + ")" : "WAITING")
                        color: backend.ngvaLinkOk ? win.themeAccent : win.themeAmber
                        font.family: "Consolas"
                        font.pixelSize: 11
                        font.bold: true
                        horizontalAlignment: Text.AlignRight
                        Layout.alignment: Qt.AlignRight
                    }
                    Text {
                        text: "CAN 500k: " + backend.busLoadPct.toFixed(2) + "%  |  MGRS: " + backend.ownMgrs + "  |  " + backend.clockStr
                        color: win.themeCyan
                        font.family: "Consolas"
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        Layout.alignment: Qt.AlignRight
                    }
                }
            }
        }

        // ================= MAIN BEZEL + VIEWPORT =================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            // LEFT BEZEL SOFTKEYS (F1 - F4)
            ColumnLayout {
                Layout.fillWidth: false
                Layout.minimumWidth: 116
                Layout.preferredWidth: 116
                Layout.maximumWidth: 116
                Layout.fillHeight: true
                spacing: 8

                BezelKey { keyCode: "F1"; label: "PWRPK\n24V BUS"; active: win.activePage === 0; onTriggered: win.activePage = 0 }
                BezelKey { keyCode: "F2"; label: "MOBIL\nATTITUDE"; active: win.activePage === 1; onTriggered: win.activePage = 1 }
                BezelKey { keyCode: "F3"; label: "360 EO/IR\nMGRS"; active: win.activePage === 2; onTriggered: win.activePage = 2 }
                BezelKey { keyCode: "F4"; label: "BIT / UDS\nBOOTLDR"; active: win.activePage === 3; onTriggered: win.activePage = 3 }
                Item { Layout.fillHeight: true }
            }

            // CENTER TACTICAL SCREEN VIEWPORT
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 640
                clip: true
                color: win.themeBg
                border.color: win.themeBorder
                border.width: 2
                radius: 4

                StackLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    currentIndex: win.activePage

                    // ==================== PAGE 0: F1 POWERPACK & 24V BUS ====================
                    ColumnLayout {
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 10

                            // Custom QML Canvas Military Arc RPM Gauge
                            Rectangle {
                                Layout.fillWidth: false
                                Layout.preferredWidth: 320
                                Layout.fillHeight: true
                                color: win.themePanel
                                border.color: win.themeBorder
                                radius: 4

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    Text {
                                        text: "1500 HP POWERPACK — ENGINE RPM"
                                        color: win.themeMuted
                                        font.family: "Consolas"
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    Canvas {
                                        id: rpmCanvas
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        Connections {
                                            target: backend
                                            function onTelemetryChanged() { rpmCanvas.requestPaint() }
                                        }
                                        Connections {
                                            target: win
                                            function onIllumModeChanged() { rpmCanvas.requestPaint() }
                                        }

                                        onPaint: {
                                            var ctx = getContext("2d")
                                            ctx.reset()
                                            var cx = width / 2
                                            var cy = height * 0.56
                                            var r = Math.min(width, height) * 0.40
                                            var startA = Math.PI * 0.78
                                            var endA = Math.PI * 2.22
                                            var sweep = endA - startA
                                            var ratio = Math.max(0, Math.min(1, backend.rpm / 2400.0))

                                            // Track arc
                                            ctx.lineWidth = 16
                                            ctx.strokeStyle = win.themeBg
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, r, startA, endA)
                                            ctx.stroke()

                                            // Redline zone (2000-2400 RPM)
                                            ctx.lineWidth = 4
                                            ctx.strokeStyle = win.themeRed
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, r + 12, startA + sweep * (2000 / 2400), endA)
                                            ctx.stroke()

                                            // Value arc
                                            ctx.lineWidth = 16
                                            ctx.strokeStyle = backend.safetyMode === "EMERGENCY_STOP" ? win.themeRed
                                                            : (backend.rpm > 2000 ? win.themeAmber : win.themeAccent)
                                            ctx.beginPath()
                                            ctx.arc(cx, cy, r, startA, startA + sweep * ratio)
                                            ctx.stroke()

                                            // Digital readout
                                            ctx.fillStyle = win.themeText
                                            ctx.font = "bold 32px Consolas"
                                            ctx.textAlign = "center"
                                            ctx.fillText(Math.round(backend.rpm).toString(), cx, cy + 6)
                                            ctx.fillStyle = win.themeMuted
                                            ctx.font = "bold 12px Consolas"
                                            ctx.fillText("RPM  |  TRQ " + Math.round(backend.torquePct) + "%", cx, cy + 28)
                                        }
                                    }
                                    Text {
                                        text: "GEAR: G" + backend.gear + "   |   SPEED: " + backend.speedKmh.toFixed(1) + " km/h"
                                        color: win.themeCyan
                                        font.family: "Consolas"
                                        font.pixelSize: 13
                                        font.bold: true
                                        Layout.alignment: Qt.AlignHCenter
                                    }
                                }
                            }

                            // Powerpack & 24V Tactical Bus Metrics Grid
                            GridLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                columns: 2
                                rowSpacing: 10
                                columnSpacing: 10

                                MetricCard {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    title: "COOLANT TEMP (ET1 / SPN 110)"
                                    valueText: backend.coolantC.toFixed(1)
                                    unit: "°C"
                                    valueColor: backend.coolantC >= 108 ? win.themeRed : (backend.coolantC >= 98 ? win.themeAmber : win.themeAccent)
                                    fillRatio: (backend.coolantC - 40) / 85.0
                                }
                                MetricCard {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    title: "OIL PRESSURE (EFL/P1 / SPN 100)"
                                    valueText: Math.round(backend.oilKpa).toString()
                                    unit: "kPa"
                                    valueColor: (backend.rpm > 500 && backend.oilKpa <= 115) ? win.themeRed : win.themeAccent
                                    fillRatio: backend.oilKpa / 650.0
                                }
                                MetricCard {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    title: "24V TACTICAL BUS (VEP1 / SPN 168)"
                                    valueText: backend.batteryV.toFixed(2)
                                    unit: "V"
                                    valueColor: backend.batteryV < 21.5 ? win.themeRed : win.themeCyan
                                    fillRatio: (backend.batteryV - 18.0) / 12.0
                                }
                                MetricCard {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    title: "ALTERNATOR & NET CURRENT"
                                    valueText: backend.alternatorV.toFixed(1) + "V / " + backend.batteryA
                                    unit: "A"
                                    valueColor: win.themeText
                                    fillRatio: (backend.batteryA + 60) / 120.0
                                }
                                MetricCard {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    title: "OIL TEMP / FUEL RAIL"
                                    valueText: backend.oilTempC.toFixed(0) + "°C / " + Math.round(backend.fuelKpa)
                                    unit: "kPa"
                                    valueColor: win.themeText
                                }
                                MetricCard {
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    title: "TCU HEARTBEAT & J1939 DTC"
                                    valueText: (backend.tcuOk ? "OK" : "LOST") + "  |  " + backend.j1939DtcCount
                                    unit: "DTC"
                                    valueColor: (!backend.tcuOk || backend.j1939DtcCount > 0) ? win.themeAmber : win.themeAccent
                                }
                            }
                        }

                        // Driver Throttle & Brake Interactive HIL Bar
                        Rectangle {
                            Layout.fillWidth: true
                            height: 70
                            color: win.themePanel
                            border.color: win.themeBorder
                            radius: 4

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 14

                                Text {
                                    text: "DRIVER THROTTLE: " + Math.round(throttleSlider.value) + "%"
                                    color: win.themeText
                                    font.family: "Consolas"
                                    font.pixelSize: 13
                                    font.bold: true
                                    Layout.preferredWidth: 195
                                }
                                Slider {
                                    id: throttleSlider
                                    Layout.fillWidth: true
                                    from: 0; to: 100; value: 35
                                    onMoved: backend.setThrottle(value)
                                }
                                Button {
                                    text: backend.brakeActive ? "BRAKE: ENGAGED" : "BRAKE: RELEASED"
                                    Layout.preferredWidth: 165
                                    height: 40
                                    onClicked: backend.toggleBrake()
                                    background: Rectangle {
                                        color: backend.brakeActive ? win.themeRed : win.themeBezel
                                        border.color: win.themeBorder
                                        radius: 4
                                    }
                                    contentItem: Text {
                                        text: parent.text
                                        color: win.themeText
                                        font.family: "Consolas"
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                            }
                        }
                    }

                    // ==================== PAGE 1: F2 MOBILITY & HULL ATTITUDE ====================
                    RowLayout {
                        spacing: 10

                        // Left: Speed + 6-Speed Cross-Drive Gear Ladder + NBC
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 10

                            MetricCard {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 115
                                title: "WHEEL / TRACK SPEED (CCVS / SPN 84)"
                                valueText: backend.speedKmh.toFixed(1)
                                unit: "km/h"
                                valueColor: backend.safetyMode === "LIMP_HOME" ? win.themeAmber : win.themeCyan
                                fillRatio: backend.speedKmh / 70.0
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 120
                                color: win.themePanel
                                border.color: win.themeBorder
                                radius: 4
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    Text {
                                        text: "CROSS-DRIVE 6-SPEED TRANSMISSION (ETC2) — RATIO " + backend.gearRatio.toFixed(2)
                                        color: win.themeMuted
                                        font.family: "Consolas"
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        spacing: 6
                                        Repeater {
                                            model: [0, 1, 2, 3, 4, 5, 6]
                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                radius: 3
                                                property bool isCurr: backend.gear === modelData
                                                property bool isCapped: backend.safetyMode === "LIMP_HOME" && modelData > 2
                                                color: isCurr ? win.themeAccent : win.themeBg
                                                border.color: isCapped ? win.themeRed : win.themeBorder
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: modelData === 0 ? "N" : "G" + modelData
                                                    color: isCurr ? "#000000" : (isCapped ? win.themeRed : win.themeText)
                                                    font.family: "Consolas"
                                                    font.pixelSize: 18
                                                    font.bold: true
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            MetricCard {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                title: "NBC OVERPRESSURE & SAFETY INTERLOCKS (CHASSIS_SAFETY 0x18FF1021)"
                                valueText: backend.nbcKpa.toFixed(2) + " kPa   |   " + backend.safetyMode
                                unit: ""
                                valueColor: win.safetyColor
                            }
                        }

                        // Right: Artificial Horizon / Motorola Big-Endian Pitch & Roll Inclinometer
                        Rectangle {
                            Layout.fillWidth: false
                            Layout.preferredWidth: 390
                            Layout.fillHeight: true
                            color: win.themePanel
                            border.color: win.themeBorder
                            radius: 4

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 8

                                Text {
                                    text: "HULL INCLINOMETER (DBC MOTOROLA @0- BE)"
                                    color: win.themeMuted
                                    font.family: "Consolas"
                                    font.pixelSize: 11
                                    font.bold: true
                                }

                                Canvas {
                                    id: attitudeCanvas
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true

                                    Connections {
                                        target: backend
                                        function onTelemetryChanged() { attitudeCanvas.requestPaint() }
                                    }
                                    Connections {
                                        target: win
                                        function onIllumModeChanged() { attitudeCanvas.requestPaint() }
                                    }

                                    onPaint: {
                                        var ctx = getContext("2d")
                                        ctx.reset()
                                        var cx = width / 2
                                        var cy = height / 2
                                        var r = Math.min(width, height) * 0.42

                                        ctx.save()
                                        ctx.beginPath()
                                        ctx.arc(cx, cy, r, 0, Math.PI * 2)
                                        ctx.clip()

                                        ctx.translate(cx, cy)
                                        ctx.rotate(-backend.rollDeg * Math.PI / 180.0)
                                        var pitchPx = backend.pitchDeg * 3.5

                                        // Sky & ground halves
                                        ctx.fillStyle = win.illumMode === 0 ? "#162A3E" : win.themeBg
                                        ctx.fillRect(-r * 2, -r * 2, r * 4, r * 2 + pitchPx)
                                        ctx.fillStyle = win.illumMode === 0 ? "#241D14" : win.themePanel
                                        ctx.fillRect(-r * 2, pitchPx, r * 4, r * 2)

                                        // Horizon line
                                        ctx.strokeStyle = win.themeAccent
                                        ctx.lineWidth = 2
                                        ctx.beginPath()
                                        ctx.moveTo(-r, pitchPx)
                                        ctx.lineTo(r, pitchPx)
                                        ctx.stroke()
                                        ctx.restore()

                                        // Outer bezel ring + fixed tank hull reticle
                                        ctx.strokeStyle = win.themeBorder
                                        ctx.lineWidth = 2
                                        ctx.beginPath()
                                        ctx.arc(cx, cy, r, 0, Math.PI * 2)
                                        ctx.stroke()

                                        ctx.strokeStyle = win.themeAmber
                                        ctx.lineWidth = 3
                                        ctx.beginPath()
                                        ctx.moveTo(cx - 42, cy)
                                        ctx.lineTo(cx - 12, cy)
                                        ctx.moveTo(cx + 12, cy)
                                        ctx.lineTo(cx + 42, cy)
                                        ctx.stroke()
                                    }
                                }

                                Text {
                                    text: "PITCH: " + backend.pitchDeg.toFixed(1) + "°   |   ROLL: " + backend.rollDeg.toFixed(1) + "°"
                                    color: win.themeText
                                    font.family: "Consolas"
                                    font.pixelSize: 13
                                    font.bold: true
                                    Layout.alignment: Qt.AlignHCenter
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "PITCH"; color: win.themeMuted; font.family: "Consolas"; font.pixelSize: 11 }
                                    Slider {
                                        id: pitchSl
                                        Layout.fillWidth: true
                                        from: -25; to: 25; value: 2.4
                                        onMoved: backend.setAttitude(pitchSl.value, rollSl.value)
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "ROLL "; color: win.themeMuted; font.family: "Consolas"; font.pixelSize: 11 }
                                    Slider {
                                        id: rollSl
                                        Layout.fillWidth: true
                                        from: -30; to: 30; value: -0.8
                                        onMoved: backend.setAttitude(pitchSl.value, rollSl.value)
                                    }
                                }
                            }
                        }
                    }

                    // ==================== PAGE 2: F3 360° EO/IR VISION & NATO MGRS ====================
                    ColumnLayout {
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: "360° EO/IR SITUATIONAL AWARENESS  //  OWN: " + backend.ownMgrs
                                color: win.themeCyan
                                font.family: "Consolas"
                                font.pixelSize: 13
                                font.bold: true
                                Layout.fillWidth: true
                            }
                            Repeater {
                                model: ["EO DAY", "FLIR WHOT", "NVG GRN"]
                                Button {
                                    text: modelData
                                    onClicked: backend.setCameraMode(modelData)
                                    background: Rectangle {
                                        color: backend.cameraMode === modelData ? win.themeAccent : win.themeBezel
                                        border.color: win.themeBorder
                                        radius: 3
                                    }
                                    contentItem: Text {
                                        text: parent.text
                                        color: backend.cameraMode === modelData ? "#000000" : win.themeText
                                        font.family: "Consolas"
                                        font.pixelSize: 11
                                        font.bold: true
                                        leftPadding: 8; rightPadding: 8
                                    }
                                }
                            }
                            Button {
                                text: backend.webcamActive ? "SRC: WEBCAM" : "SRC: SYNTH EO/IR"
                                onClicked: backend.toggleCameraSource()
                                background: Rectangle { color: win.themeBezel; border.color: win.themeCyan; radius: 3 }
                                contentItem: Text {
                                    text: parent.text; color: win.themeCyan
                                    font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                    leftPadding: 8; rightPadding: 8
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 10

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: "#000000"
                                border.color: win.themeBorder
                                radius: 4
                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    fillMode: Image.PreserveAspectFit
                                    cache: false
                                    asynchronous: false
                                    source: "image://eoir/frame?" + backend.videoFrameSeq
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: false
                                Layout.preferredWidth: 300
                                Layout.fillHeight: true
                                color: win.themePanel
                                border.color: win.themeBorder
                                radius: 4
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 6
                                    Text {
                                        text: "TRACKED CONTACTS (NGVA EO_TRACKS)"
                                        color: win.themeMuted
                                        font.family: "Consolas"
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    ListView {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        spacing: 6
                                        model: backend.eoTracks
                                        delegate: Rectangle {
                                            width: ListView.view.width
                                            height: 62
                                            color: win.themeBg
                                            border.color: modelData.cls === "ARMORED VEH" ? win.themeAmber : win.themeBorder
                                            radius: 3
                                            ColumnLayout {
                                                anchors.fill: parent
                                                anchors.margins: 6
                                                spacing: 2
                                                Text {
                                                    text: "T" + modelData.id + "  " + modelData.cls + "  (" + modelData.conf + "%)"
                                                    color: win.themeText
                                                    font.family: "Consolas"; font.pixelSize: 12; font.bold: true
                                                }
                                                Text {
                                                    text: "BRG " + modelData.bearing + "°   |   RNG " + modelData.range_m + " m"
                                                    color: win.themeCyan
                                                    font.family: "Consolas"; font.pixelSize: 11
                                                }
                                                Text {
                                                    text: "MGRS: " + modelData.mgrs
                                                    color: win.themeAccent
                                                    font.family: "Consolas"; font.pixelSize: 10
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ==================== PAGE 3: F4 BIT / CAN SNIFFER / UDS BOOTLOADER ====================
                    ColumnLayout {
                        spacing: 8

                        // BIT Health Strip
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Repeater {
                                model: [
                                    {name: "TCU HB", bit: 1},
                                    {name: "COOLANT", bit: 2},
                                    {name: "OIL P", bit: 4},
                                    {name: "24V BUS", bit: 8},
                                    {name: "FIRE", bit: 16},
                                    {name: "BAM DTC", bit: 32}
                                ]
                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 36
                                    radius: 3
                                    property bool faulted: (backend.bitMask & modelData.bit) !== 0
                                    color: faulted ? win.themeRed : win.themePanel
                                    border.color: faulted ? win.themeRed : win.themeAccent
                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.name + ": " + (faulted ? "FAIL" : "PASS")
                                        color: faulted ? "#FFFFFF" : win.themeAccent
                                        font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 10

                            // Live 29-bit CAN Hex Sniffer
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: win.themePanel
                                border.color: win.themeBorder
                                radius: 4
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    Text {
                                        text: "LIVE CAN 2.0B HEX SNIFFER  (DECODED: " + backend.framesDecoded + ")"
                                        color: win.themeMuted
                                        font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                    }
                                    ListView {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        model: backend.canFrames
                                        delegate: Text {
                                            text: "0x" + modelData.id + "  [" + modelData.dlc + "]  " + modelData.hex
                                            color: win.themeCyan
                                            font.family: "Consolas"
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }

                            // ISO 14229 UDS & Dual-Bank Bootloader Console
                            Rectangle {
                                Layout.fillWidth: false
                                Layout.preferredWidth: 450
                                Layout.fillHeight: true
                                color: win.themePanel
                                border.color: win.themeBorder
                                radius: 4

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 8

                                    Text {
                                        text: "ISO 14229 UDS & DUAL-BANK BOOTLOADER (29-bit ISO-TP)"
                                        color: win.themeMuted
                                        font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                    }
                                    Text {
                                        text: "VIN: " + backend.vin + "  |  BANK: " + (backend.activeBank === 0 ? "A" : "B") + "  |  CRC32: " + backend.activeCrc32
                                        color: win.themeText
                                        font.family: "Consolas"; font.pixelSize: 11
                                    }
                                    Text {
                                        text: "SW: " + backend.swVersion + "  |  SEC: " + (backend.udsUnlocked ? "UNLOCKED" : "LOCKED") + "  |  UDS DTCs: " + backend.udsDtcCount
                                        color: backend.udsUnlocked ? win.themeAccent : win.themeAmber
                                        font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                    }

                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 2
                                        rowSpacing: 6; columnSpacing: 6
                                        Button {
                                            Layout.fillWidth: true; text: "0x22 READ VIN"
                                            onClicked: backend.sendUdsHex("22 F1 90")
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeBorder; radius: 3 }
                                            contentItem: Text { text: parent.text; color: win.themeText; font.family: "Consolas"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter }
                                        }
                                        Button {
                                            Layout.fillWidth: true; text: "0x22 LIVE TELEM"
                                            onClicked: backend.sendUdsHex("22 01 00")
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeBorder; radius: 3 }
                                            contentItem: Text { text: parent.text; color: win.themeText; font.family: "Consolas"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter }
                                        }
                                        Button {
                                            Layout.fillWidth: true; text: "0x27 SEED/KEY UNLOCK"
                                            onClicked: backend.udsUnlock()
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeAccent; radius: 3 }
                                            contentItem: Text { text: parent.text; color: win.themeAccent; font.family: "Consolas"; font.pixelSize: 11; font.bold: true; horizontalAlignment: Text.AlignHCenter }
                                        }
                                        Button {
                                            Layout.fillWidth: true; text: "0x31 IBIT SELF-TEST"
                                            onClicked: backend.sendUdsHex("31 01 02 01")
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeBorder; radius: 3 }
                                            contentItem: Text { text: parent.text; color: win.themeText; font.family: "Consolas"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter }
                                        }
                                        Button {
                                            Layout.fillWidth: true; text: "0x19 READ DTCs"
                                            onClicked: backend.sendUdsHex("19 02 08")
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeBorder; radius: 3 }
                                            contentItem: Text { text: parent.text; color: win.themeText; font.family: "Consolas"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter }
                                        }
                                        Button {
                                            Layout.fillWidth: true; text: "0x14 CLEAR DTCs"
                                            onClicked: backend.sendUdsHex("14 FF FF FF")
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeAmber; radius: 3 }
                                            contentItem: Text { text: parent.text; color: win.themeAmber; font.family: "Consolas"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter }
                                        }
                                    }

                                    // 1-Click Live Dual-Bank ECU Bootloader Flash
                                    Button {
                                        Layout.fillWidth: true
                                        height: 40
                                        text: "FLASH NEW FIRMWARE OVER 29-BIT ISO-TP (DUAL-BANK SWAP)"
                                        onClicked: backend.runBootloaderFlash()
                                        background: Rectangle { color: "#123426"; border.color: win.themeAccent; border.width: 2; radius: 4 }
                                        contentItem: Text {
                                            text: parent.text; color: win.themeAccent
                                            font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        TextField {
                                            id: udsInput
                                            Layout.fillWidth: true
                                            placeholderText: "Raw UDS Hex (e.g. 22 F1 95)"
                                            color: win.themeText
                                            font.family: "Consolas"
                                            background: Rectangle { color: win.themeBg; border.color: win.themeBorder; radius: 3 }
                                        }
                                        Button {
                                            text: "SEND"
                                            onClicked: backend.sendUdsHex(udsInput.text)
                                            background: Rectangle { color: win.themeBezel; border.color: win.themeCyan; radius: 3 }
                                            contentItem: Text { text: "SEND"; color: win.themeCyan; font.family: "Consolas"; font.bold: true; leftPadding: 10; rightPadding: 10 }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        color: win.themeBg
                                        border.color: win.themeBorder
                                        radius: 3
                                        Text {
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            text: backend.lastUdsHex
                                            color: win.themeAccent
                                            font.family: "Consolas"
                                            font.pixelSize: 11
                                            wrapMode: Text.WrapAnywhere
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ==================== PAGE 4: F5 HIL FAULT INJECTION ====================
                    ColumnLayout {
                        spacing: 12
                        Text {
                            text: "HIL FAULT INJECTION CONSOLE  (NGVA CREW COMMAND -> LIVE C++20 ECUs)"
                            color: win.themeAmber
                            font.family: "Consolas"; font.pixelSize: 14; font.bold: true
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            columns: 2
                            rowSpacing: 12; columnSpacing: 12

                            Repeater {
                                model: [
                                    {key: "fault_tcu_drop", title: "TCU CAN BUS DROPOUT (>350ms)", desc: "Stops 10 Hz ETC2 heartbeat -> triggers ISO 26262 LIMP_HOME (<=24 km/h, max G2)", active: backend.faultTcuDrop},
                                    {key: "fault_overheat", title: "POWERPACK COOLANT OVERHEAT (>=108°C)", desc: "Drives ET1 SPN 110 above 108°C -> raises CAUTION + DM1 DTC + LIMP_HOME", active: backend.faultOverheat},
                                    {key: "fault_oil", title: "LOW ENGINE OIL PRESSURE (<=115 kPa)", desc: "Drops EFL/P1 SPN 100 below 115 kPa -> triggers BAM multi-DTC if combined", active: backend.faultOil},
                                    {key: "fault_low_volt", title: "24V TACTICAL BUS UNDERVOLTAGE (<21.5V)", desc: "Drops VEP1 SPN 168 to 19.8V -> raises 24V CAUTION + LIMP_HOME", active: backend.faultLowVolt},
                                    {key: "fault_fire", title: "ENGINE BAY FIRE ALARM (EMERGENCY STOP)", desc: "Latched ISO 26262 EMERGENCY_STOP -> cuts fuel to 0 RPM, Gear N, Red Warning", active: backend.faultFire}
                                ]
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: 4
                                    color: modelData.active ? "#3A1212" : win.themePanel
                                    border.color: modelData.active ? win.themeRed : win.themeBorder
                                    border.width: modelData.active ? 2 : 1
                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 12
                                        Text {
                                            text: (modelData.active ? "[ACTIVE] " : "[NORMAL] ") + modelData.title
                                            color: modelData.active ? win.themeRed : win.themeText
                                            font.family: "Consolas"; font.pixelSize: 13; font.bold: true
                                            wrapMode: Text.WordWrap; Layout.fillWidth: true
                                        }
                                        Text {
                                            text: modelData.desc
                                            color: win.themeMuted
                                            font.family: "Consolas"; font.pixelSize: 11
                                            wrapMode: Text.WordWrap; Layout.fillWidth: true
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: backend.toggleFault(modelData.key)
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 4
                                color: "#112E1E"
                                border.color: win.themeAccent
                                border.width: 2
                                ColumnLayout {
                                    anchors.centerIn: parent
                                    Text {
                                        text: "CLEAR ALL FAULTS & RESET SAFETY LATCH"
                                        color: win.themeAccent
                                        font.family: "Consolas"; font.pixelSize: 14; font.bold: true
                                        Layout.alignment: Qt.AlignHCenter
                                    }
                                    Text {
                                        text: "Restores TCU heartbeat, clears Fire Latch, returns vehicle to NORMAL"
                                        color: win.themeText
                                        font.family: "Consolas"; font.pixelSize: 11
                                        Layout.alignment: Qt.AlignHCenter
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.resetSafetyLatch()
                                }
                            }
                        }
                    }

                    // ==================== PAGE 5: F6 PRIORITIZED GVA ALARM STACK ====================
                    ColumnLayout {
                        spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "GVA PRIORITIZED ALARM STACK  (WARNING > CAUTION > ADVISORY)"
                                color: win.themeText
                                font.family: "Consolas"; font.pixelSize: 14; font.bold: true
                                Layout.fillWidth: true
                            }
                            Button {
                                text: "ACK ALL ALARMS (F8)"
                                onClicked: backend.ackAlarms()
                                background: Rectangle { color: win.themeBezel; border.color: win.themeAmber; radius: 3 }
                                contentItem: Text { text: parent.text; color: win.themeAmber; font.family: "Consolas"; font.bold: true; leftPadding: 10; rightPadding: 10 }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: win.themePanel
                            border.color: win.themeBorder
                            radius: 4

                            Text {
                                visible: backend.alarms.length === 0
                                anchors.centerIn: parent
                                text: "NO ACTIVE ALARMS — ALL VEHICLE SUBSYSTEMS NOMINAL"
                                color: win.themeAccent
                                font.family: "Consolas"; font.pixelSize: 15; font.bold: true
                            }

                            ListView {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 8
                                clip: true
                                model: backend.alarms
                                delegate: Rectangle {
                                    width: ListView.view.width
                                    height: 54
                                    radius: 3
                                    property color sCol: modelData.sev === "WARNING" ? win.themeRed
                                                       : (modelData.sev === "CAUTION" ? win.themeAmber : win.themeCyan)
                                    color: win.themeBg
                                    border.color: sCol
                                    border.width: modelData.ack ? 1 : 2
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 12
                                        Rectangle {
                                            width: 90; height: 28; radius: 2; color: sCol
                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.sev
                                                color: "#000000"
                                                font.family: "Consolas"; font.pixelSize: 11; font.bold: true
                                            }
                                        }
                                        Text {
                                            text: modelData.code + "  —  " + modelData.msg
                                            color: win.themeText
                                            font.family: "Consolas"; font.pixelSize: 13; font.bold: true
                                            Layout.fillWidth: true
                                        }
                                        Text {
                                            text: modelData.ack ? "[ACK]" : "[UNACK]"
                                            color: modelData.ack ? win.themeMuted : sCol
                                            font.family: "Consolas"; font.pixelSize: 12; font.bold: true
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // RIGHT BEZEL SOFTKEYS (F5 - F8)
            ColumnLayout {
                Layout.fillWidth: false
                Layout.minimumWidth: 116
                Layout.preferredWidth: 116
                Layout.maximumWidth: 116
                Layout.fillHeight: true
                spacing: 8

                BezelKey {
                    keyCode: "F5"; label: "FAULTS\nHIL INJ"
                    active: win.activePage === 4
                    badgeColor: backend.safetyMode !== "NORMAL" ? win.safetyColor : "transparent"
                    onTriggered: win.activePage = 4
                }
                BezelKey {
                    keyCode: "F6"; label: "ALARMS\n(" + backend.alarms.length + ")"
                    active: win.activePage === 5
                    badgeColor: backend.alarms.length > 0 ? win.themeAmber : "transparent"
                    onTriggered: win.activePage = 5
                }
                BezelKey {
                    keyCode: "F7"; label: "ILLUM\n" + win.illumLabel
                    active: win.illumMode !== 0
                    onTriggered: win.illumMode = (win.illumMode + 1) % 3
                }
                BezelKey {
                    keyCode: "F8"; label: "MASTER\nACK"
                    badgeColor: backend.alarms.length > 0 ? win.themeRed : "transparent"
                    onTriggered: backend.ackAlarms()
                }
                Item { Layout.fillHeight: true }
            }
        }
    }
}
