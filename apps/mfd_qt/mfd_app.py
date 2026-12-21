"""GVA-Vetronics-MFD — Qt 6 / QML Military Multi-Function Display (NATO STANAG 4754)."""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
import time
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT_DIR / "apps" / "mfd_qt"))
sys.path.insert(0, str(ROOT_DIR / "apps" / "vision_node"))

from PySide6.QtCore import Property, QObject, QTimer, QUrl, Signal, Slot  # noqa: E402
from PySide6.QtGui import QGuiApplication, QImage  # noqa: E402
from PySide6.QtQml import QQmlApplicationEngine  # noqa: E402
from PySide6.QtQuick import QQuickImageProvider  # noqa: E402

from eo_ir_vision import EoIrVisionNode  # noqa: E402
from ngva_client import NgvaUdpClient  # noqa: E402


class EoIrImageProvider(QQuickImageProvider):
    """Supplies live OpenCV EO/FLIR/NVG frames to QML Image elements via image://eoir/frame."""

    def __init__(self) -> None:
        super().__init__(QQuickImageProvider.ImageType.Image)
        self._image = QImage(640, 360, QImage.Format.Format_RGB888)
        self._image.fill(0x0A1014)

    def update_rgb(self, rgb_array: Any) -> None:
        h, w, ch = rgb_array.shape
        bytes_per_line = ch * w
        self._image = QImage(rgb_array.data, w, h, bytes_per_line, QImage.Format.Format_RGB888).copy()

    def requestImage(self, _id: str, _size: Any, _requested_size: Any) -> QImage:  # noqa: N802
        return self._image


class VetronicsBackend(QObject):
    """Reactive QML bridge between C++20 NGVA Vetronics Gateway and Qt 6 MFD UI."""

    telemetryChanged = Signal()
    videoFrameChanged = Signal()
    uiStateChanged = Signal()

    def __init__(
        self,
        ngva: NgvaUdpClient,
        vision: EoIrVisionNode,
        img_provider: EoIrImageProvider,
        parent: Optional[QObject] = None,
    ) -> None:
        super().__init__(parent)
        self._ngva = ngva
        self._vision = vision
        self._img_provider = img_provider

        self._data: Dict[str, Any] = {
            "sim_time_s": 0.0,
            "safety_mode": "NORMAL",
            "rpm": 680.0,
            "torque_pct": 12.0,
            "throttle_pct": 35.0,
            "speed_kmh": 0.0,
            "gear": 1,
            "gear_ratio": 3.85,
            "coolant_c": 84.0,
            "oil_temp_c": 92.0,
            "oil_kpa": 410.0,
            "fuel_kpa": 450.0,
            "coolant_lvl_pct": 98.0,
            "battery_v": 27.9,
            "alternator_v": 28.4,
            "battery_a": 28,
            "pitch_deg": 2.4,
            "roll_deg": -0.8,
            "nbc_kpa": 0.45,
            "fire_alarm": False,
            "tcu_ok": True,
            "bit_mask": 0,
            "j1939_dtc_count": 0,
            "uds_dtc_count": 0,
            "bus_load_pct": 0.0,
            "frames_decoded": 0,
            "vin": "TRBMCALTAY2026001",
            "sw_version": "GVA-GW-1.0.0",
            "active_bank": 0,
            "active_crc32": "00000000",
            "uds_session": 1,
            "uds_unlocked": False,
            "speed_limiter": 70,
            "last_uds_hex": "NGVA LINK WAITING...",
            "alarms": [],
            "can_frames": [],
        }

        self._faults: Dict[str, bool] = {
            "fault_tcu_drop": False,
            "fault_overheat": False,
            "fault_oil": False,
            "fault_low_volt": False,
            "fault_fire": False,
        }

        self._video_seq = 0
        self._eo_tracks: List[Dict[str, Any]] = []
        self._own_mgrs = "36T TL 38420 07150"
        self._brake_active = False
        self._clock_str = time.strftime("%H:%M:%S")

        self._timer = QTimer(self)
        self._timer.setInterval(50)  # 20 Hz MFD refresh
        self._timer.timeout.connect(self._on_tick)
        self._timer.start()

    def _on_tick(self) -> None:
        self._clock_str = time.strftime("%H:%M:%S")
        latest = self._ngva.poll_latest_telemetry()
        if latest is not None:
            self._data.update(latest)
        self.telemetryChanged.emit()

        rgb, tracks, mgrs = self._vision.grab_frame_and_tracks(
            float(self._data.get("speed_kmh", 0.0)),
            float(self._data.get("pitch_deg", 0.0)),
            float(self._data.get("roll_deg", 0.0)),
            0.05,
        )
        self._img_provider.update_rgb(rgb)
        self._eo_tracks = tracks
        self._own_mgrs = mgrs
        self._video_seq += 1
        self.videoFrameChanged.emit()

    # --- Telemetry Properties ---
    @Property(str, notify=telemetryChanged)
    def safetyMode(self) -> str:
        return str(self._data.get("safety_mode", "NORMAL"))

    @Property(float, notify=telemetryChanged)
    def rpm(self) -> float:
        return float(self._data.get("rpm", 0.0))

    @Property(float, notify=telemetryChanged)
    def torquePct(self) -> float:
        return float(self._data.get("torque_pct", 0.0))

    @Property(float, notify=telemetryChanged)
    def throttlePct(self) -> float:
        return float(self._data.get("throttle_pct", 0.0))

    @Property(float, notify=telemetryChanged)
    def speedKmh(self) -> float:
        return float(self._data.get("speed_kmh", 0.0))

    @Property(int, notify=telemetryChanged)
    def gear(self) -> int:
        return int(self._data.get("gear", 0))

    @Property(float, notify=telemetryChanged)
    def gearRatio(self) -> float:
        return float(self._data.get("gear_ratio", 0.0))

    @Property(float, notify=telemetryChanged)
    def coolantC(self) -> float:
        return float(self._data.get("coolant_c", 0.0))

    @Property(float, notify=telemetryChanged)
    def oilTempC(self) -> float:
        return float(self._data.get("oil_temp_c", 0.0))

    @Property(float, notify=telemetryChanged)
    def oilKpa(self) -> float:
        return float(self._data.get("oil_kpa", 0.0))

    @Property(float, notify=telemetryChanged)
    def fuelKpa(self) -> float:
        return float(self._data.get("fuel_kpa", 0.0))

    @Property(float, notify=telemetryChanged)
    def coolantLvlPct(self) -> float:
        return float(self._data.get("coolant_lvl_pct", 0.0))

    @Property(float, notify=telemetryChanged)
    def batteryV(self) -> float:
        return float(self._data.get("battery_v", 0.0))

    @Property(float, notify=telemetryChanged)
    def alternatorV(self) -> float:
        return float(self._data.get("alternator_v", 0.0))

    @Property(int, notify=telemetryChanged)
    def batteryA(self) -> int:
        return int(self._data.get("battery_a", 0))

    @Property(float, notify=telemetryChanged)
    def pitchDeg(self) -> float:
        return float(self._data.get("pitch_deg", 0.0))

    @Property(float, notify=telemetryChanged)
    def rollDeg(self) -> float:
        return float(self._data.get("roll_deg", 0.0))

    @Property(float, notify=telemetryChanged)
    def nbcKpa(self) -> float:
        return float(self._data.get("nbc_kpa", 0.0))

    @Property(bool, notify=telemetryChanged)
    def tcuOk(self) -> bool:
        return bool(self._data.get("tcu_ok", True))

    @Property(bool, notify=telemetryChanged)
    def fireAlarm(self) -> bool:
        return bool(self._data.get("fire_alarm", False))

    @Property(int, notify=telemetryChanged)
    def bitMask(self) -> int:
        return int(self._data.get("bit_mask", 0))

    @Property(int, notify=telemetryChanged)
    def j1939DtcCount(self) -> int:
        return int(self._data.get("j1939_dtc_count", 0))

    @Property(int, notify=telemetryChanged)
    def udsDtcCount(self) -> int:
        return int(self._data.get("uds_dtc_count", 0))

    @Property(float, notify=telemetryChanged)
    def busLoadPct(self) -> float:
        return float(self._data.get("bus_load_pct", 0.0))

    @Property(int, notify=telemetryChanged)
    def framesDecoded(self) -> int:
        return int(self._data.get("frames_decoded", 0))

    @Property(str, notify=telemetryChanged)
    def vin(self) -> str:
        return str(self._data.get("vin", ""))

    @Property(str, notify=telemetryChanged)
    def swVersion(self) -> str:
        return str(self._data.get("sw_version", ""))

    @Property(int, notify=telemetryChanged)
    def activeBank(self) -> int:
        return int(self._data.get("active_bank", 0))

    @Property(str, notify=telemetryChanged)
    def activeCrc32(self) -> str:
        return str(self._data.get("active_crc32", ""))

    @Property(bool, notify=telemetryChanged)
    def udsUnlocked(self) -> bool:
        return bool(self._data.get("uds_unlocked", False))

    @Property(str, notify=telemetryChanged)
    def lastUdsHex(self) -> str:
        return str(self._data.get("last_uds_hex", ""))

    @Property("QVariantList", notify=telemetryChanged)
    def alarms(self) -> List[Dict[str, Any]]:
        return list(self._data.get("alarms", []))

    @Property("QVariantList", notify=telemetryChanged)
    def canFrames(self) -> List[Dict[str, Any]]:
        return list(self._data.get("can_frames", []))

    @Property(bool, notify=telemetryChanged)
    def ngvaLinkOk(self) -> bool:
        return self._ngva.is_link_alive()

    @Property(int, notify=telemetryChanged)
    def ngvaRxCount(self) -> int:
        return self._ngva.stats.rx_packets

    @Property(str, notify=telemetryChanged)
    def clockStr(self) -> str:
        return self._clock_str

    @Property(int, notify=videoFrameChanged)
    def videoFrameSeq(self) -> int:
        return self._video_seq

    @Property("QVariantList", notify=videoFrameChanged)
    def eoTracks(self) -> List[Dict[str, Any]]:
        return self._eo_tracks

    @Property(str, notify=videoFrameChanged)
    def ownMgrs(self) -> str:
        return self._own_mgrs

    @Property(str, notify=uiStateChanged)
    def cameraMode(self) -> str:
        return self._vision.camera_mode

    @Property(bool, notify=uiStateChanged)
    def webcamActive(self) -> bool:
        return self._vision.use_webcam

    @Property(bool, notify=uiStateChanged)
    def brakeActive(self) -> bool:
        return self._brake_active

    @Property(bool, notify=uiStateChanged)
    def faultTcuDrop(self) -> bool:
        return self._faults["fault_tcu_drop"]

    @Property(bool, notify=uiStateChanged)
    def faultOverheat(self) -> bool:
        return self._faults["fault_overheat"]

    @Property(bool, notify=uiStateChanged)
    def faultOil(self) -> bool:
        return self._faults["fault_oil"]

    @Property(bool, notify=uiStateChanged)
    def faultLowVolt(self) -> bool:
        return self._faults["fault_low_volt"]

    @Property(bool, notify=uiStateChanged)
    def faultFire(self) -> bool:
        return self._faults["fault_fire"]

    # --- Crew Command Slots (MFD -> NGVA UDP -> C++20 Gateway -> CAN) ---
    @Slot(float)
    def setThrottle(self, pct: float) -> None:
        self._ngva.send_crew_command({"throttle": round(float(pct), 1)})

    @Slot()
    def toggleBrake(self) -> None:
        self._brake_active = not self._brake_active
        self._ngva.send_crew_command({"brake": self._brake_active})
        self.uiStateChanged.emit()

    @Slot(float, float)
    def setAttitude(self, pitch_deg: float, roll_deg: float) -> None:
        self._ngva.send_crew_command({"pitch": round(float(pitch_deg), 1), "roll": round(float(roll_deg), 1)})

    @Slot(str)
    def toggleFault(self, key: str) -> None:
        if key not in self._faults:
            return
        self._faults[key] = not self._faults[key]
        self._ngva.send_crew_command({key: self._faults[key]})
        self.uiStateChanged.emit()

    @Slot()
    def resetSafetyLatch(self) -> None:
        for k in self._faults:
            self._faults[k] = False
        self._ngva.send_crew_command({"reset_latch": True})
        self.uiStateChanged.emit()

    @Slot()
    def ackAlarms(self) -> None:
        self._ngva.send_crew_command({"ack_alarms": True})

    @Slot(str)
    def sendUdsHex(self, hex_str: str) -> None:
        cleaned = hex_str.strip()
        if cleaned:
            self._ngva.send_crew_command({"uds_hex": cleaned})

    @Slot()
    def udsUnlock(self) -> None:
        self._ngva.send_crew_command({"uds_unlock": True})

    @Slot()
    def runBootloaderFlash(self) -> None:
        self._ngva.send_crew_command({"uds_flash_demo": True})

    @Slot(str)
    def setCameraMode(self, mode: str) -> None:
        self._vision.set_camera_mode(mode)
        self.uiStateChanged.emit()

    @Slot()
    def toggleCameraSource(self) -> None:
        self._vision.toggle_webcam()
        self.uiStateChanged.emit()


def spawn_gateway_process(tx_port: int, rx_port: int) -> Optional[subprocess.Popen[bytes]]:
    exe_name = "vetronics_gateway.exe" if os.name == "nt" else "vetronics_gateway"
    gw_path = ROOT_DIR / "build" / exe_name
    if not gw_path.exists():
        return None
    creation_flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    return subprocess.Popen(
        [str(gw_path), "--ngva-live", "--tx-port", str(tx_port), "--rx-port", str(rx_port)],
        cwd=str(ROOT_DIR),
        creationflags=creation_flags,
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="GVA-Vetronics-MFD Qt 6 Military Display")
    parser.add_argument("--rx-port", type=int, default=47540, help="NGVA telemetry UDP port (default: 47540)")
    parser.add_argument("--tx-port", type=int, default=47541, help="NGVA crew command UDP port (default: 47541)")
    parser.add_argument("--no-spawn-gateway", action="store_true", help="Do not auto-launch C++20 vetronics_gateway")
    parser.add_argument("--smoke-test-ms", type=int, default=0, help="Auto-close after N ms (for automated CI/V&V)")
    args = parser.parse_args()

    gw_proc: Optional[subprocess.Popen[bytes]] = None
    if not args.no_spawn_gateway:
        gw_proc = spawn_gateway_process(args.rx_port, args.tx_port)

    app = QGuiApplication(sys.argv)
    app.setApplicationName("GVA-Vetronics-MFD")

    ngva = NgvaUdpClient(rx_port=args.rx_port, tx_port=args.tx_port)
    vision = EoIrVisionNode(width=640, height=360)
    img_provider = EoIrImageProvider()
    backend = VetronicsBackend(ngva, vision, img_provider)

    engine = QQmlApplicationEngine()
    engine.addImageProvider("eoir", img_provider)
    engine.rootContext().setContextProperty("backend", backend)

    qml_path = ROOT_DIR / "apps" / "mfd_qt" / "qml" / "MainMfd.qml"
    engine.load(QUrl.fromLocalFile(str(qml_path)))
    if not engine.rootObjects():
        ngva.close()
        vision.release_webcam()
        if gw_proc is not None:
            gw_proc.terminate()
        return 1

    if args.smoke_test_ms > 0:
        QTimer.singleShot(args.smoke_test_ms, app.quit)

    exit_code = app.exec()

    vision.release_webcam()
    ngva.close()
    if gw_proc is not None:
        gw_proc.terminate()
        try:
            gw_proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            gw_proc.kill()

    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
