"""360-degree EO/IR Situational Awareness & NATO MGRS Geolocation Node (OpenCV)."""

from __future__ import annotations

import math
import time
from dataclasses import dataclass
from typing import Dict, List, Optional, Tuple

import cv2
import numpy as np


@dataclass
class EoTargetTrack:
    track_id: int
    cls_name: str
    bearing_deg: float
    range_m: float
    mgrs: str
    confidence: float


def format_arifiye_mgrs(easting_m: float, northing_m: float) -> str:
    """Formats 10-digit NATO MGRS anchored in Sakarya / Arifiye (36T TL grid square)."""
    e_clamped = int(round(easting_m)) % 100000
    n_clamped = int(round(northing_m)) % 100000
    return f"36T TL {e_clamped:05d} {n_clamped:05d}"


class EoIrVisionNode:
    """Produces real OpenCV EO / FLIR White-Hot / NVG Green situational awareness frames + MGRS tracks."""

    def __init__(self, width: int = 640, height: int = 360) -> None:
        self.width = width
        self.height = height
        self.camera_mode = "FLIR WHOT"  # "EO DAY", "FLIR WHOT", "NVG GRN"
        self.use_webcam = False
        self._cap: Optional[cv2.VideoCapture] = None
        self._mog2 = cv2.createBackgroundSubtractorMOG2(history=120, varThreshold=32, detectShadows=False)

        # Own vehicle position anchored near BMC Arifiye (Sakarya)
        self.easting_m = 638420.0
        self.northing_m = 4507150.0
        self.heading_deg = 42.0
        self._t0 = time.monotonic()

    def set_camera_mode(self, mode: str) -> None:
        if mode in ("EO DAY", "FLIR WHOT", "NVG GRN"):
            self.camera_mode = mode

    def toggle_webcam(self) -> bool:
        if not self.use_webcam:
            cap = cv2.VideoCapture(0, cv2.CAP_DSHOW)
            if cap is not None and cap.isOpened():
                cap.set(cv2.CAP_PROP_FRAME_WIDTH, self.width)
                cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self.height)
                self._cap = cap
                self.use_webcam = True
                return True
            if cap is not None:
                cap.release()
            self.use_webcam = False
            return False
        self.release_webcam()
        return False

    def release_webcam(self) -> None:
        self.use_webcam = False
        if self._cap is not None:
            self._cap.release()
            self._cap = None

    def update_navigation(self, speed_kmh: float, dt_s: float) -> Tuple[str, float]:
        dist_m = (max(0.0, speed_kmh) / 3.6) * dt_s
        rad = math.radians(self.heading_deg)
        self.easting_m += dist_m * math.sin(rad)
        self.northing_m += dist_m * math.cos(rad)
        return format_arifiye_mgrs(self.easting_m, self.northing_m), self.heading_deg

    def _render_synthetic_scene(self, elapsed: float, pitch_deg: float, roll_deg: float) -> Tuple[np.ndarray, List[EoTargetTrack]]:
        w, h = self.width, self.height
        frame = np.zeros((h, w, 3), dtype=np.uint8)

        horizon_y = int(h * 0.44 + pitch_deg * 3.0)
        horizon_y = max(60, min(h - 80, horizon_y))

        # Sky gradient
        sky_grad = np.linspace(38, 86, horizon_y, dtype=np.uint8).reshape(-1, 1)
        frame[:horizon_y, :, 0] = sky_grad
        frame[:horizon_y, :, 1] = np.clip(sky_grad + 8, 0, 255)
        frame[:horizon_y, :, 2] = np.clip(sky_grad + 14, 0, 255)

        # Ground gradient + subtle tactical terrain ridges
        g_rows = h - horizon_y
        g_grad = np.linspace(54, 24, g_rows, dtype=np.uint8).reshape(-1, 1)
        frame[horizon_y:, :, 0] = g_grad
        frame[horizon_y:, :, 1] = np.clip(g_grad + 12, 0, 255)
        frame[horizon_y:, :, 2] = np.clip(g_grad + 6, 0, 255)

        # Distant ridgeline (Sakarya hills silhouette)
        ridge_pts = []
        for x in range(0, w + 16, 16):
            ry = horizon_y - int(18 * math.sin(x * 0.012 + 0.6) + 10 * math.cos(x * 0.027))
            ridge_pts.append([x, max(20, ry)])
        ridge_pts.extend([[w, horizon_y], [0, horizon_y]])
        cv2.fillPoly(frame, [np.array(ridge_pts, dtype=np.int32)], (48, 56, 52))

        # Ground range grid lines
        for r_idx in range(1, 5):
            y_line = horizon_y + int((g_rows * (r_idx ** 1.6)) / (5 ** 1.6))
            cv2.line(frame, (0, y_line), (w, y_line), (52, 66, 58), 1)

        # Synthetic moving armored / tactical targets with thermal hotspots
        tracks: List[EoTargetTrack] = []
        target_specs = [
            (101, "ARMORED VEH", 0.24 + 0.14 * math.sin(elapsed * 0.35), horizon_y + 52, 46, 22, 620.0 + 40.0 * math.cos(elapsed * 0.35)),
            (102, "UTILITY TRK", 0.72 + 0.11 * math.cos(elapsed * 0.28), horizon_y + 34, 34, 18, 940.0 + 65.0 * math.sin(elapsed * 0.28)),
            (103, "UAV / ROTOR", 0.50 + 0.25 * math.sin(elapsed * 0.65), max(45, horizon_y - 54 + int(12 * math.cos(elapsed * 0.9))), 22, 12, 410.0),
        ]

        for tid, cls_name, nx, cy, bw, bh, rng_m in target_specs:
            cx = int(nx * w)
            x1, y1 = max(10, cx - bw // 2), max(10, cy - bh // 2)
            x2, y2 = min(w - 10, cx + bw // 2), min(h - 10, cy + bh // 2)

            # Vehicle silhouette + warm engine thermal signature
            cv2.rectangle(frame, (x1, y1), (x2, y2), (175, 180, 175), -1)
            cv2.rectangle(frame, (x1 + 4, y1 + 3), (x1 + bw // 2, y2 - 3), (242, 245, 240), -1)

            rel_deg = ((cx - (w / 2.0)) / (w / 2.0)) * 30.0
            abs_bearing = (self.heading_deg + rel_deg) % 360.0
            brad = math.radians(abs_bearing)
            t_mgrs = format_arifiye_mgrs(
                self.easting_m + rng_m * math.sin(brad),
                self.northing_m + rng_m * math.cos(brad),
            )
            tracks.append(EoTargetTrack(tid, cls_name, abs_bearing, rng_m, t_mgrs, 0.94))

        # Apply subtle roll rotation if hull is tilted
        if abs(roll_deg) > 0.2:
            m = cv2.getRotationMatrix2D((w / 2.0, h / 2.0), -roll_deg, 1.0)
            frame = cv2.warpAffine(frame, m, (w, h), borderMode=cv2.BORDER_REPLICATE)

        return frame, tracks

    def _capture_webcam_scene(self) -> Tuple[np.ndarray, List[EoTargetTrack]]:
        assert self._cap is not None
        ok, frame = self._cap.read()
        if not ok or frame is None:
            return self._render_synthetic_scene(time.monotonic() - self._t0, 0.0, 0.0)

        frame = cv2.resize(frame, (self.width, self.height))
        fg = self._mog2.apply(frame)
        fg = cv2.morphologyEx(fg, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
        contours, _ = cv2.findContours(fg, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)

        tracks: List[EoTargetTrack] = []
        sorted_c = sorted(contours, key=cv2.contourArea, reverse=True)[:4]
        for idx, cnt in enumerate(sorted_c, start=1):
            area = cv2.contourArea(cnt)
            if area < 900:
                continue
            x, y, bw, bh = cv2.boundingRect(cnt)
            cx = x + bw / 2.0
            rel_deg = ((cx - (self.width / 2.0)) / (self.width / 2.0)) * 30.0
            abs_bearing = (self.heading_deg + rel_deg) % 360.0
            rng_m = max(15.0, min(500.0, 12000.0 / max(20.0, float(bh))))
            brad = math.radians(abs_bearing)
            t_mgrs = format_arifiye_mgrs(
                self.easting_m + rng_m * math.sin(brad),
                self.northing_m + rng_m * math.cos(brad),
            )
            tracks.append(EoTargetTrack(200 + idx, "MOTION OBJ", abs_bearing, rng_m, t_mgrs, 0.86))
            cv2.rectangle(frame, (x, y), (x + bw, y + bh), (0, 230, 118), 2)

        return frame, tracks

    def _apply_optical_mode(self, bgr: np.ndarray) -> np.ndarray:
        if self.camera_mode == "FLIR WHOT":
            gray = cv2.cvtColor(bgr, cv2.COLOR_BGR2GRAY)
            clahe = cv2.createCLAHE(clipLimit=2.2, tileGridSize=(8, 8))
            enh = clahe.apply(gray)
            return cv2.cvtColor(enh, cv2.COLOR_GRAY2BGR)
        if self.camera_mode == "NVG GRN":
            gray = cv2.cvtColor(bgr, cv2.COLOR_BGR2GRAY)
            nvg = np.zeros_like(bgr)
            nvg[:, :, 1] = np.clip(gray.astype(np.int32) + 18, 0, 255).astype(np.uint8)
            nvg[:, :, 0] = (gray // 5).astype(np.uint8)
            return nvg
        return bgr

    def grab_frame_and_tracks(
        self, speed_kmh: float, pitch_deg: float, roll_deg: float, dt_s: float = 0.05
    ) -> Tuple[np.ndarray, List[Dict[str, object]], str]:
        own_mgrs, _ = self.update_navigation(speed_kmh, dt_s)
        elapsed = time.monotonic() - self._t0

        if self.use_webcam and self._cap is not None and self._cap.isOpened():
            raw, tracks = self._capture_webcam_scene()
        else:
            raw, tracks = self._render_synthetic_scene(elapsed, pitch_deg, roll_deg)

        styled = self._apply_optical_mode(raw)

        # Draw military HUD reticle + target tracking overlays
        w, h = self.width, self.height
        cx, cy = w // 2, h // 2
        hud_col = (60, 255, 110) if self.camera_mode == "NVG GRN" else (0, 230, 255)

        # Center mil-dot crosshair
        cv2.line(styled, (cx - 28, cy), (cx - 8, cy), hud_col, 1)
        cv2.line(styled, (cx + 8, cy), (cx + 28, cy), hud_col, 1)
        cv2.line(styled, (cx, cy - 22), (cx, cy - 6), hud_col, 1)
        cv2.line(styled, (cx, cy + 6), (cx, cy + 22), hud_col, 1)
        cv2.circle(styled, (cx, cy), 3, hud_col, 1)

        # Top compass azimuth bar
        cv2.putText(
            styled,
            f"HDG {self.heading_deg:05.1f}  |  {self.camera_mode}  |  {'LIVE CAM' if self.use_webcam else 'SYNTH 360 EO/IR'}",
            (12, 22),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.48,
            hud_col,
            1,
            cv2.LINE_AA,
        )
        cv2.putText(
            styled,
            f"OWN MGRS: {own_mgrs}",
            (12, h - 12),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.48,
            hud_col,
            1,
            cv2.LINE_AA,
        )

        # Draw track brackets for synthetic targets
        track_dicts: List[Dict[str, object]] = []
        for idx, tr in enumerate(tracks):
            track_dicts.append(
                {
                    "id": tr.track_id,
                    "cls": tr.cls_name,
                    "bearing": round(tr.bearing_deg, 1),
                    "range_m": int(round(tr.range_m)),
                    "mgrs": tr.mgrs,
                    "conf": int(round(tr.confidence * 100)),
                }
            )
            if not self.use_webcam:
                rel = ((tr.bearing_deg - self.heading_deg + 540.0) % 360.0) - 180.0
                tx = int(cx + (rel / 30.0) * (w / 2.0))
                ty = int(h * 0.44 + pitch_deg * 3.0 + (52 if idx == 0 else (34 if idx == 1 else -54)))
                tx = max(30, min(w - 30, tx))
                ty = max(30, min(h - 30, ty))
                col = (0, 90, 255) if tr.cls_name == "ARMORED VEH" else hud_col
                cv2.rectangle(styled, (tx - 26, ty - 15), (tx + 26, ty + 15), col, 1)
                cv2.putText(
                    styled,
                    f"T{tr.track_id} {tr.cls_name} {int(tr.range_m)}m",
                    (tx - 38, ty - 20),
                    cv2.FONT_HERSHEY_SIMPLEX,
                    0.38,
                    col,
                    1,
                    cv2.LINE_AA,
                )

        rgb = cv2.cvtColor(styled, cv2.COLOR_BGR2RGB)
        return rgb, track_dicts, own_mgrs
