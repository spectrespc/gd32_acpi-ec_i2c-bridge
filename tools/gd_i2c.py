#!/usr/bin/env python3
"""gd_i2c.py — CLI для моста GD32E103 USB<->I2C (режим custom).

Протокол описан в docs/usb-protocols.md.
Требуется pyserial только для работы с реальным устройством:
    pip install pyserial
"""

from __future__ import annotations

import argparse
import glob
import struct
import sys
import time

REQ_SYNC = 0xA5
RESP_SYNC = 0x5A

STATUS_OK = 0x00
STATUS_NACK = 0x01
STATUS_TIMEOUT = 0x02
STATUS_ARB_LOST = 0x03
STATUS_PARAM = 0x04
STATUS_BUSY = 0x05

STATUS_NAMES = {
    0x00: "OK",
    0x01: "NACK",
    0x02: "TIMEOUT",
    0x03: "ARB_LOST",
    0x04: "PARAM",
    0x05: "BUSY",
}

CMD_INFO = 0x01
CMD_SET_SPEED = 0x02
CMD_WRITE = 0x03
CMD_READ = 0x04
CMD_WRITE_READ = 0x05
CMD_REBOOT_DFU = 0x06
CMD_MODE = 0x07
CMD_HOLD_DFU = 0x08

BOOT_MAGIC = 0x44465531
MODES = {"custom": 0, "tiny": 1}
MODE_NAMES = {0: "custom", 1: "tiny"}

FLAG_PEC = 0x01
FLAG_NOSTOP = 0x02


class ProtocolError(Exception):
    """Ошибка транспорта или кадра протокола."""


class DeviceNack(ProtocolError):
    """Устройство вернуло статус, отличный от OK."""

    def __init__(self, status: int, payload: bytes = b""):
        self.status = status
        self.payload = payload
        super().__init__(f"status {status:#04x} ({STATUS_NAMES.get(status, '?')})")


def crc8(data: bytes) -> int:
    """SMBus PEC: CRC-8, полином 0x07, начальное значение 0."""
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x80:
                crc = ((crc << 1) ^ 0x07) & 0xFF
            else:
                crc = (crc << 1) & 0xFF
    return crc


def parse_bytes(text: str) -> bytes:
    """Разбирает '00 ff 10', '00,ff,10' или '00ff10' в bytes."""
    cleaned = text.replace("0x", "").replace("0X", "")
    cleaned = cleaned.replace(",", " ").replace(":", " ")
    parts = cleaned.split()
    if len(parts) == 1 and len(parts[0]) > 2:
        raw = parts[0]
        if len(raw) % 2:
            raise ValueError("нечётное число hex-символов")
        parts = [raw[i:i + 2] for i in range(0, len(raw), 2)]
    try:
        return bytes(int(p, 16) for p in parts)
    except ValueError as exc:
        raise ValueError(f"некорректные hex-байты: {text!r}") from exc


class Device:
    """Клиент бинарного протокола поверх serial-подобного транспорта."""

    def __init__(self, transport, timeout: float = 1.0):
        self.transport = transport
        self.timeout = timeout

    def _read_exact(self, n: int) -> bytes:
        deadline = time.monotonic() + self.timeout
        data = b""
        while len(data) < n:
            chunk = self.transport.read(n - len(data))
            if chunk:
                data += chunk
            elif time.monotonic() > deadline:
                raise ProtocolError(f"таймаут чтения ({len(data)}/{n} байт)")
        return data

    def _read_response(self) -> tuple[int, bytes]:
        deadline = time.monotonic() + self.timeout
        # Ресинхронизация: ищем 0x5A с ненулевой длиной.
        while True:
            first = self._read_exact(1)[0]
            if first != RESP_SYNC:
                if time.monotonic() > deadline:
                    raise ProtocolError("нет ответа (sync 0x5A не найден)")
                continue
            length = self._read_exact(1)[0]
            if length == 0:
                continue
            break
        body = self._read_exact(length)
        return body[0], body[1:]

    def request(self, cmd: int, payload: bytes = b"") -> tuple[int, bytes]:
        length = 1 + len(payload)
        if length > 255:
            raise ValueError("слишком длинный кадр")
        frame = bytes([REQ_SYNC, length, cmd]) + payload
        self.transport.write(frame)
        status, data = self._read_response()
        if status != 0:
            raise DeviceNack(status, data)
        return status, data

    # --- команды ---

    def info(self) -> dict:
        _, data = self.request(CMD_INFO)
        if len(data) != 9:
            raise ProtocolError(f"INFO: неожиданная длина {len(data)}")
        fw = tuple(data[0:3])
        bl = tuple(data[3:6])
        mode = data[6]
        speed_khz = struct.unpack_from("<H", data, 7)[0]
        return {
            "fw": "%d.%d.%d" % fw,
            "bl": "%d.%d.%d" % bl,
            "mode": MODE_NAMES.get(mode, str(mode)),
            "speed_khz": speed_khz,
        }

    def set_speed(self, khz: int) -> None:
        code = {100: 0, 400: 1}.get(khz)
        if code is None:
            raise ValueError("скорость должна быть 100 или 400")
        self.request(CMD_SET_SPEED, bytes([code]))

    def write(self, addr: int, data: bytes, pec: bool = False,
              no_stop: bool = False) -> None:
        flags = (FLAG_PEC if pec else 0) | (FLAG_NOSTOP if no_stop else 0)
        if len(data) > 251:
            raise ValueError("максимум 251 байт на запись (с PEC — 250)")
        self.request(CMD_WRITE, bytes([addr, len(data)]) + data + bytes([flags]))

    def read(self, addr: int, length: int, pec: bool = False) -> bytes:
        if length > 251:
            raise ValueError("максимум 251 байт на чтение")
        flags = FLAG_PEC if pec else 0
        _, data = self.request(CMD_READ, bytes([addr, length, flags]))
        return data

    def write_read(self, addr: int, wdata: bytes, rlen: int,
                   pec: bool = False) -> bytes:
        if len(wdata) > 250:
            raise ValueError("слишком длинная запись")
        payload = bytes([addr, len(wdata)]) + wdata + bytes([rlen, FLAG_PEC if pec else 0])
        _, data = self.request(CMD_WRITE_READ, payload)
        return data

    def scan(self, first: int = 0x08, last: int = 0x77) -> list[int]:
        found = []
        for addr in range(first, last + 1):
            try:
                self.read(addr, 1)
            except DeviceNack:
                continue
            found.append(addr)
        return found

    def reboot_dfu(self) -> None:
        self.request(CMD_REBOOT_DFU, struct.pack("<I", BOOT_MAGIC))

    def set_mode(self, mode: str, persist: bool = False) -> None:
        if mode not in MODES:
            raise ValueError("режим должен быть custom или tiny")
        self.request(CMD_MODE, bytes([MODES[mode], 1 if persist else 0]))

    def hold_dfu(self, value: bool) -> None:
        self.request(CMD_HOLD_DFU, bytes([1 if value else 0]))


def open_serial(port: str | None, baud: int = 115200):
    try:
        import serial  # noqa: WPS433 (опциональная зависимость)
    except ImportError as exc:  # pragma: no cover - зависит от окружения
        raise SystemExit("pyserial не установлен: pip install pyserial") from exc

    if port is None:
        candidates = sorted(glob.glob("/dev/ttyACM*"))
        if not candidates:
            raise SystemExit("не найден /dev/ttyACM*, укажите --port")
        port = candidates[0]

    return serial.Serial(port, baud, timeout=0.2)


def _hex(data: bytes) -> str:
    return " ".join(f"{b:02x}" for b in data)


def cmd_info(dev: Device, args) -> int:
    info = dev.info()
    print(f"firmware : {info['fw']}")
    print(f"bootloader: {info['bl']}")
    print(f"mode     : {info['mode']}")
    print(f"speed    : {info['speed_khz']} kHz")
    return 0


def cmd_scan(dev: Device, args) -> int:
    found = dev.scan(args.first, args.last)
    if not found:
        print("устройства не найдены")
    for addr in found:
        print(f"0x{addr:02x}")
    return 0


def cmd_read(dev: Device, args) -> int:
    data = dev.read(args.addr, args.count, pec=args.pec)
    print(_hex(data))
    return 0


def cmd_write(dev: Device, args) -> int:
    data = parse_bytes(" ".join(args.data))
    dev.write(args.addr, data, pec=args.pec, no_stop=args.no_stop)
    print(f"записано {len(data)} байт в 0x{args.addr:02x}")
    return 0


def cmd_wread(dev: Device, args) -> int:
    wdata = parse_bytes(args.data)
    data = dev.write_read(args.addr, wdata, args.count, pec=args.pec)
    print(_hex(data))
    return 0


def cmd_speed(dev: Device, args) -> int:
    dev.set_speed(args.khz)
    print(f"скорость: {args.khz} kHz")
    return 0


def cmd_mode(dev: Device, args) -> int:
    dev.set_mode(args.mode, persist=args.persist)
    scope = "постоянно" if args.persist else "до перезагрузки"
    print(f"режим {args.mode} включён ({scope}); устройство перезагружается")
    if args.mode == "tiny":
        print("ядро: modprobe i2c-tiny-usb; затем i2cdetect -l и i2cdetect -y N")
        print("возврат без persistence: переподключить USB (питание)")
    return 0


def cmd_boot(dev: Device, args) -> int:
    dev.reboot_dfu()
    print("устройство переходит в DFU; через 2-3 с проверьте: dfu-util -l")
    print("прошивка приложения: dfu-util -a 0 -D build/bridge/bridge.bin")
    return 0


def cmd_hold(dev: Device, args) -> int:
    dev.hold_dfu(args.state == "on")
    print(f"hold_in_dfu = {args.state}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="GD32E103 USB<->I2C bridge CLI")
    parser.add_argument("--port", help="последовательный порт (/dev/ttyACM*)")
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("info", help="версии, режим, скорость")
    p.set_defaults(func=cmd_info)

    p = sub.add_parser("scan", help="сканировать 7-битные адреса")
    p.add_argument("--first", type=lambda x: int(x, 0), default=0x08)
    p.add_argument("--last", type=lambda x: int(x, 0), default=0x77)
    p.set_defaults(func=cmd_scan)

    p = sub.add_parser("read", help="прочитать N байт")
    p.add_argument("addr", type=lambda x: int(x, 0))
    p.add_argument("count", type=int)
    p.add_argument("--pec", action="store_true")
    p.set_defaults(func=cmd_read)

    p = sub.add_parser("write", help="записать байты")
    p.add_argument("addr", type=lambda x: int(x, 0))
    p.add_argument("data", nargs="+", help="hex-байты, напр. '00 ff 10'")
    p.add_argument("--pec", action="store_true")
    p.add_argument("--no-stop", action="store_true")
    p.set_defaults(func=cmd_write)

    p = sub.add_parser("wread", help="write + repeated start + read")
    p.add_argument("addr", type=lambda x: int(x, 0))
    p.add_argument("data", help="hex-байты для записи, напр. '00'")
    p.add_argument("count", type=int, help="сколько байт прочитать")
    p.add_argument("--pec", action="store_true")
    p.set_defaults(func=cmd_wread)

    p = sub.add_parser("speed", help="установить скорость шины")
    p.add_argument("khz", type=int, choices=(100, 400))
    p.set_defaults(func=cmd_speed)

    p = sub.add_parser("mode", help="переключить режим моста")
    p.add_argument("mode", choices=("tiny", "custom"))
    p.add_argument("--persist", action="store_true")
    p.set_defaults(func=cmd_mode)

    p = sub.add_parser("boot", help="перезагрузиться в DFU")
    p.set_defaults(func=cmd_boot)

    p = sub.add_parser("hold", help="флаг hold_in_dfu в настройках")
    p.add_argument("state", choices=("on", "off"))
    p.set_defaults(func=cmd_hold)

    return parser


def main(argv=None) -> int:
    args = build_parser().parse_args(argv)
    transport = open_serial(args.port)
    try:
        dev = Device(transport)
        return args.func(dev, args)
    except DeviceNack as exc:
        print(f"ошибка: {exc}", file=sys.stderr)
        return 2
    except (ProtocolError, ValueError) as exc:
        print(f"ошибка: {exc}", file=sys.stderr)
        return 1
    finally:
        transport.close()


if __name__ == "__main__":
    sys.exit(main())