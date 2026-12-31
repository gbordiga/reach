import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ComboBox {
    id: picker

    property string selectedType: ""
    property string emptyLabel: qsTr("Device type: Auto")
    property string emptyIcon: "grid"
    property color mutedColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, theme.light ? 0.68 : 0.66)
    property color borderColor: theme.colors.selection || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)

    signal typeSelected(string deviceType)

    function iconFor(type) {
        switch (type) {
        case "server": return "server"
        case "pc": return "monitor"
        case "laptop": return "laptop"
        case "network": return "network"
        case "router": return "router"
        case "switch": return "switch"
        case "firewall": return "shield"
        case "ap": return "wifi"
        case "hypervisor": return "cpu"
        case "container": return "box"
        case "database": return "database"
        case "storage": return "hard-drive"
        case "printer": return "printer"
        case "camera": return "video"
        case "ups": return "zap"
        case "industrial": return "factory"
        case "cloud": return "cloud"
        default: return ""
        }
    }

    function labelFor(type) {
        switch (type) {
        case "server": return qsTr("Server")
        case "pc": return qsTr("PC / Workstation")
        case "laptop": return qsTr("Laptop")
        case "network": return qsTr("Network")
        case "router": return qsTr("Router")
        case "switch": return qsTr("Switch")
        case "firewall": return qsTr("Firewall")
        case "ap": return qsTr("Access Point")
        case "hypervisor": return qsTr("Hypervisor")
        case "container": return qsTr("Container")
        case "database": return qsTr("Database")
        case "storage": return qsTr("Storage / NAS")
        case "printer": return qsTr("Printer")
        case "camera": return qsTr("Camera / NVR")
        case "ups": return qsTr("UPS / Power")
        case "industrial": return qsTr("Industrial / PLC")
        case "cloud": return qsTr("Cloud")
        default: return ""
        }
    }

    Material.roundedScale: theme.radius
    textRole: "label"
    valueRole: "value"

    model: [
        { value: "", label: picker.emptyLabel, icon: picker.emptyIcon },
        { value: "server", label: qsTr("Server"), icon: "server" },
        { value: "pc", label: qsTr("PC / Workstation"), icon: "monitor" },
        { value: "laptop", label: qsTr("Laptop"), icon: "laptop" },
        { value: "network", label: qsTr("Network"), icon: "network" },
        { value: "router", label: qsTr("Router"), icon: "router" },
        { value: "switch", label: qsTr("Switch"), icon: "switch" },
        { value: "firewall", label: qsTr("Firewall"), icon: "shield" },
        { value: "ap", label: qsTr("Access Point"), icon: "wifi" },
        { value: "hypervisor", label: qsTr("Hypervisor"), icon: "cpu" },
        { value: "container", label: qsTr("Container"), icon: "box" },
        { value: "database", label: qsTr("Database"), icon: "database" },
        { value: "storage", label: qsTr("Storage / NAS"), icon: "hard-drive" },
        { value: "printer", label: qsTr("Printer"), icon: "printer" },
        { value: "camera", label: qsTr("Camera / NVR"), icon: "video" },
        { value: "ups", label: qsTr("UPS / Power"), icon: "zap" },
        { value: "industrial", label: qsTr("Industrial / PLC"), icon: "factory" },
        { value: "cloud", label: qsTr("Cloud"), icon: "cloud" }
    ]

    function syncIndex() {
        const m = picker.model
        let idx = 0
        for (let i = 0; i < m.length; ++i) {
            if (m[i].value === picker.selectedType) {
                idx = i
                break
            }
        }
        if (picker.currentIndex !== idx)
            picker.currentIndex = idx
    }

    onSelectedTypeChanged: syncIndex()
    onModelChanged: Qt.callLater(syncIndex)
    Component.onCompleted: syncIndex()

    onActivated: {
        picker.typeSelected(currentValue)
    }

    contentItem: RowLayout {
        spacing: 8
        IconGlyph {
            name: picker.selectedType !== "" ? picker.iconFor(picker.selectedType) : picker.emptyIcon
            size: 14
            color: picker.selectedType !== "" ? theme.accent : picker.mutedColor
            Layout.leftMargin: 10
            Layout.alignment: Qt.AlignVCenter
        }
        Label {
            Layout.fillWidth: true
            Layout.rightMargin: 28
            text: picker.selectedType !== ""
                ? picker.labelFor(picker.selectedType)
                : picker.emptyLabel
            font.pixelSize: theme.fontPx(12)
            color: theme.foreground
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }

    delegate: ItemDelegate {
        id: opt
        required property var modelData
        required property int index
        width: picker.width
        height: 34
        highlighted: picker.highlightedIndex === index
        hoverEnabled: true

        contentItem: RowLayout {
            spacing: 9
            IconGlyph {
                name: opt.modelData.icon || "grid"
                size: 14
                color: opt.modelData.value === picker.selectedType
                    ? theme.accent
                    : (opt.modelData.value === "" ? picker.mutedColor : theme.foreground)
                opacity: opt.modelData.value === "" ? 0.72 : 0.9
                Layout.alignment: Qt.AlignVCenter
            }
            Label {
                Layout.fillWidth: true
                text: opt.modelData.label
                font.pixelSize: theme.fontPx(12)
                font.bold: opt.modelData.value === picker.selectedType
                color: opt.modelData.value === picker.selectedType ? theme.accent : theme.foreground
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
            IconGlyph {
                visible: opt.modelData.value === picker.selectedType
                name: "check"
                size: 12
                color: theme.accent
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }

    popup: Popup {
        y: picker.height + 2
        width: picker.width
        implicitHeight: Math.min(340, contentItem.implicitHeight + 8)
        padding: 4
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: picker.borderColor
            radius: Math.min(6, theme.radius)
        }
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: picker.popup.visible ? picker.delegateModel : null
            currentIndex: picker.highlightedIndex
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        }
    }
}
