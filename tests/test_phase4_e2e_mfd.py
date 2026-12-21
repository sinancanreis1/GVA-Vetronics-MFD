"""End-to-end V&V test: Python NGVA client <-> live C++20 vetronics_gateway + OpenCV EO/IR MGRS."""

from __future__ import annotations

import os
import subprocess
import sys
import time
from pathlib import Path
from typing import Optional

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "apps" / "mfd_qt"))
sys.path.insert(0, str(ROOT / "apps" / "vision_node"))

from eo_ir_vision import EoIrVisionNode  # noqa: E402
from ngva_client import NgvaUdpClient  # noqa: E402


def spawn_gateway_process(tx_port: int, rx_port: int) -> Optional[subprocess.Popen[bytes]]:
    exe_name = "vetronics_gateway.exe" if os.name == "nt" else "vetronics_gateway"
    gw_path = ROOT / "build" / exe_name
    if not gw_path.exists():
        return None
    return subprocess.Popen(
        [str(gw_path), "--ngva-live", "--tx-port", str(tx_port), "--rx-port", str(rx_port)],
        cwd=str(ROOT),
    )


def main() -> int:
    rx_port, tx_port = 47660, 47661
    gw = spawn_gateway_process(rx_port, tx_port)
    assert gw is not None, "vetronics_gateway executable not found in build/"

    client = NgvaUdpClient(rx_port=rx_port, tx_port=tx_port)
    try:
        time.sleep(0.5)
        t1 = client.poll_latest_telemetry()
        assert t1 is not None, "No NGVA telemetry received from C++20 gateway"
        assert t1["safety_mode"] == "NORMAL"
        assert t1["active_bank"] == 0

        # Inject live TCU dropout via NGVA Crew Command -> LIMP_HOME
        client.send_crew_command({"fault_tcu_drop": True})
        time.sleep(0.6)
        t2 = client.poll_latest_telemetry()
        assert t2 is not None and t2["safety_mode"] == "LIMP_HOME"

        # Reset latch & trigger live 29-bit ISO-TP Dual-Bank Bootloader Flash
        client.send_crew_command({"reset_latch": True})
        time.sleep(0.3)
        client.send_crew_command({"uds_flash_demo": True})
        time.sleep(0.4)
        t3 = client.poll_latest_telemetry()
        assert t3 is not None
        assert t3["active_bank"] == 1
        assert t3["sw_version"] == "GVA-GW-2.1.0-ARIFIYE"
        assert client.stats.crc_errors == 0

        # Verify OpenCV EO/IR + MGRS vision pipeline
        vis = EoIrVisionNode(width=640, height=360)
        for mode in ("EO DAY", "FLIR WHOT", "NVG GRN"):
            vis.set_camera_mode(mode)
            rgb, tracks, mgrs = vis.grab_frame_and_tracks(45.0, 2.5, -1.0, 0.05)
            assert rgb.shape == (360, 640, 3)
            assert len(tracks) == 3
            assert mgrs.startswith("36T TL ")

        print(
            f"[E2E PASS] NGVA rx={client.stats.rx_packets}, crc_err={client.stats.crc_errors}, "
            f"sw={t3['sw_version']}, bank={t3['active_bank']}, tracks={len(tracks)}, mgrs={mgrs}"
        )
        return 0
    finally:
        client.close()
        gw.terminate()
        gw.wait(timeout=3)


if __name__ == "__main__":
    raise SystemExit(main())
