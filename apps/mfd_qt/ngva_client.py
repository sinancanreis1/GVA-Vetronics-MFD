"""NATO NGVA (STANAG 4754) binary-framed UDP Pub/Sub client (matches libs/ngva_bus)."""

from __future__ import annotations

import json
import socket
import struct
import time
import zlib
from dataclasses import dataclass
from typing import Any, Dict, Optional, Tuple

NGVA_MAGIC = 0x4E475641  # "NGVA"
NGVA_VERSION = 1
HEADER_FMT = ">IHH I Q H"  # magic(4), ver(2), topic(2), seq(4), ts_us(8), payload_len(2)
HEADER_SIZE = struct.calcsize(HEADER_FMT)
CRC_FMT = ">I"
CRC_SIZE = 4

TOPIC_TELEMETRY_BUNDLE = 0x01FF
TOPIC_CREW_COMMAND = 0x0301


@dataclass
class NgvaRxStats:
    rx_packets: int = 0
    crc_errors: int = 0
    seq_gaps: int = 0
    last_rx_monotonic: float = 0.0
    last_seq: Optional[int] = None


def encode_ngva_packet(topic: int, seq: int, payload: Dict[str, Any], timestamp_us: Optional[int] = None) -> bytes:
    ts = int(time.monotonic() * 1_000_000) if timestamp_us is None else int(timestamp_us)
    body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    header = struct.pack(HEADER_FMT, NGVA_MAGIC, NGVA_VERSION, topic & 0xFFFF, seq & 0xFFFFFFFF, ts, len(body))
    frame_no_crc = header + body
    crc = zlib.crc32(frame_no_crc) & 0xFFFFFFFF
    return frame_no_crc + struct.pack(CRC_FMT, crc)


def decode_ngva_packet(raw: bytes) -> Optional[Tuple[int, int, int, Dict[str, Any]]]:
    if len(raw) < HEADER_SIZE + CRC_SIZE:
        return None
    magic, version, topic, seq, ts_us, payload_len = struct.unpack_from(HEADER_FMT, raw, 0)
    if magic != NGVA_MAGIC or version != NGVA_VERSION:
        return None
    if len(raw) != HEADER_SIZE + payload_len + CRC_SIZE:
        return None

    expected_crc = struct.unpack_from(CRC_FMT, raw, HEADER_SIZE + payload_len)[0]
    actual_crc = zlib.crc32(raw[: HEADER_SIZE + payload_len]) & 0xFFFFFFFF
    if actual_crc != expected_crc:
        return None

    try:
        payload = json.loads(raw[HEADER_SIZE : HEADER_SIZE + payload_len].decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError):
        return None

    return topic, seq, ts_us, payload


class NgvaUdpClient:
    """Non-blocking NGVA UDP client receiving Gateway telemetry and publishing Crew Commands."""

    def __init__(self, rx_port: int = 47540, tx_port: int = 47541, host: str = "127.0.0.1") -> None:
        self.host = host
        self.rx_port = rx_port
        self.tx_port = tx_port
        self.stats = NgvaRxStats()
        self._tx_seq = 0

        self._rx_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._rx_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._rx_sock.bind((self.host, self.rx_port))
        self._rx_sock.setblocking(False)

        self._tx_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._tx_sock.setblocking(False)

    def close(self) -> None:
        for s in (self._rx_sock, self._tx_sock):
            try:
                s.close()
            except OSError:
                pass

    def send_crew_command(self, cmd: Dict[str, Any]) -> bool:
        self._tx_seq += 1
        wire = encode_ngva_packet(TOPIC_CREW_COMMAND, self._tx_seq, cmd)
        try:
            self._tx_sock.sendto(wire, (self.host, self.tx_port))
            return True
        except OSError:
            return False

    def poll_latest_telemetry(self) -> Optional[Dict[str, Any]]:
        latest: Optional[Dict[str, Any]] = None
        while True:
            try:
                raw, _ = self._rx_sock.recvfrom(65535)
            except BlockingIOError:
                break
            except OSError:
                break

            decoded = decode_ngva_packet(raw)
            if decoded is None:
                self.stats.crc_errors += 1
                continue

            topic, seq, _ts, payload = decoded
            if topic != TOPIC_TELEMETRY_BUNDLE:
                continue

            if self.stats.last_seq is not None and seq > self.stats.last_seq + 1:
                self.stats.seq_gaps += seq - self.stats.last_seq - 1
            self.stats.last_seq = seq
            self.stats.rx_packets += 1
            self.stats.last_rx_monotonic = time.monotonic()
            latest = payload

        return latest

    def is_link_alive(self, timeout_s: float = 1.5) -> bool:
        if self.stats.last_rx_monotonic <= 0.0:
            return False
        return (time.monotonic() - self.stats.last_rx_monotonic) <= timeout_s
