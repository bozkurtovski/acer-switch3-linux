/*
    SPDX-FileCopyrightText: 2023 Fushan Wen <qydwhotmail@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later

    Local change for Acer Switch 3: only show the tray indicator while a camera
    is actually running. The stock applet also shows a "camera ready" icon when
    idle camera nodes exist, which is not wanted on this setup.
*/

pragma ComponentBehavior: Bound

import QtQuick

import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.pipewire.monitor as Monitor

PlasmoidItem {
    id: root

    switchWidth: Kirigami.Units.gridUnit * 12
    switchHeight: Kirigami.Units.gridUnit * 12

    property bool inEmbeddedContainment: Plasmoid.containment.containmentType === PlasmaCore.Containment.CustomEmbedded

    toolTipSubText: if (!monitor.detectionAvailable) {
        return i18nc("@info:tooltip", "Camera indicator is unavailable");
    } else if (monitor.runningCount) {
        return i18ncp("@info:tooltip", "A camera is in use", "%1 cameras are in use", monitor.runningCount);
    } else {
        return i18nc("@info:tooltip", "No camera is in use");
    }

    Plasmoid.icon: if (!monitor.detectionAvailable) {
        return "network-disconnect-symbolic";
    } else if (monitor.runningCount > 0) {
        return "camera-on-symbolic";
    } else {
        return "camera-off-symbolic";
    }
    Plasmoid.status: monitor.runningCount > 0 ? PlasmaCore.Types.ActiveStatus : inEmbeddedContainment ? PlasmaCore.Types.HiddenStatus : PlasmaCore.Types.PassiveStatus

    Monitor.MediaMonitor {
        id: monitor
        role: Monitor.MediaRole.Camera
    }

    fullRepresentation: FullRepresentation { }
}
