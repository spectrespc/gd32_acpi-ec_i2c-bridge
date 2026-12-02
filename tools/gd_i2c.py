#!/usr/bin/env python3
"""gd_i2c.py — CLI для моста GD32E103 USB<->I2C (режим custom).

Протокол описан в docs/usb-protocols.md.
Требуется pyserial только для работы с реальным устройством:
    pip install pyserial
"""

from __future__ import annotations

import argparse
import glob
import os
import math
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
CMD_SMBUS = 0x09

SMBUS_QUICK = 0
SMBUS_SEND_BYTE = 1
SMBUS_RECEIVE_BYTE = 2
SMBUS_WRITE_BYTE = 3
SMBUS_READ_BYTE = 4
SMBUS_WRITE_WORD = 5
SMBUS_READ_WORD = 6
SMBUS_BLOCK_WRITE = 7
SMBUS_BLOCK_READ = 8
SMBUS_PROCESS_CALL = 9
SMBUS_BLOCK_PROCESS_CALL = 10

SMBUS_BLOCK_MAX = 32

# Виртуальный контроллер WS2812B + PWM-подсветки (адреса 0x30..0x60).
VIRT_ADDR_MIN = 0x30
VIRT_ADDR_MAX = 0x60
VIRT_REG_BRIGHTNESS = 0x03
VIRT_REG_COMMIT = 0x04
VIRT_REG_BACKLIGHT = 0x05
VIRT_REG_LTE_RESET = 0x08
VIRT_REG_LTE_POWER = 0x09
VIRT_REG_THERM_LO = 0x0A
VIRT_REG_LED_BASE = 0x10
VIRT_LED_MAX = 4

BOOT_MAGIC = 0x44465531
MODES = {"custom": 0, "tiny": 1, "cp2112": 2}
MODE_NAMES = {0: "custom", 1: "tiny", 2: "cp2112"}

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


def crc8(data: bytes, seed: int = 0) -> int:
    """SMBus PEC: CRC-8, полином 0x07; seed позволяет продолжить расчёт."""
    crc = seed
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x80:
                crc = ((crc << 1) ^ 0x07) & 0xFF
            else:
                crc = (crc << 1) & 0xFF
    return crc


def ntc_temperature_c(raw: int, beta: float = 3950.0,
                      r25: float = 10000.0, rseries: float = 10000.0,
                      ntc_to_gnd: bool = True) -> float | None:
    """10k NTC: R(T)=R25*exp(B*(1/T-1/T25)); возвращает °C."""
    if raw <= 0 or raw >= 4095:
        return None
    if ntc_to_gnd:
        r_ntc = rseries * raw / (4095.0 - raw)
    else:
        r_ntc = rseries * (4095.0 - raw) / raw
    inv_t = 1.0 / 298.15 + math.log(r_ntc / r25) / beta
    return 1.0 / inv_t - 273.15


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

    # --- SMBus ---

    def smbus(self, addr: int, stype: int, payload: bytes = b"",
              pec: bool = False) -> bytes:
        _, data = self.request(
            CMD_SMBUS, bytes([addr, stype, 1 if pec else 0]) + payload)
        return data

    def smbus_quick(self, addr: int, pec: bool = False) -> None:
        self.smbus(addr, SMBUS_QUICK, b"", pec)

    def smbus_send_byte(self, addr: int, value: int, pec: bool = False) -> None:
        self.smbus(addr, SMBUS_SEND_BYTE, bytes([value & 0xFF]), pec)

    def smbus_receive_byte(self, addr: int, pec: bool = False) -> int:
        return self.smbus(addr, SMBUS_RECEIVE_BYTE, b"", pec)[0]

    def smbus_write_byte(self, addr: int, cmd: int, value: int,
                         pec: bool = False) -> None:
        self.smbus(addr, SMBUS_WRITE_BYTE,
                   bytes([cmd & 0xFF, value & 0xFF]), pec)

    def smbus_read_byte(self, addr: int, cmd: int, pec: bool = False) -> int:
        return self.smbus(addr, SMBUS_READ_BYTE, bytes([cmd & 0xFF]), pec)[0]

    def smbus_write_word(self, addr: int, cmd: int, value: int,
                         pec: bool = False) -> None:
        self.smbus(addr, SMBUS_WRITE_WORD,
                   bytes([cmd & 0xFF, value & 0xFF, (value >> 8) & 0xFF]), pec)

    def smbus_read_word(self, addr: int, cmd: int, pec: bool = False) -> int:
        data = self.smbus(addr, SMBUS_READ_WORD, bytes([cmd & 0xFF]), pec)
        return data[0] | (data[1] << 8)

    def smbus_block_write(self, addr: int, cmd: int, data: bytes,
                          pec: bool = False) -> None:
        if len(data) > SMBUS_BLOCK_MAX:
            raise ValueError("SMBus block не более 32 байт")
        self.smbus(addr, SMBUS_BLOCK_WRITE,
                   bytes([cmd & 0xFF, len(data)]) + data, pec)

    def smbus_block_read(self, addr: int, cmd: int, pec: bool = False) -> bytes:
        return self.smbus(addr, SMBUS_BLOCK_READ, bytes([cmd & 0xFF]), pec)

    def smbus_process_call(self, addr: int, cmd: int, value: int,
                           pec: bool = False) -> int:
        data = self.smbus(
            addr, SMBUS_PROCESS_CALL,
            bytes([cmd & 0xFF, value & 0xFF, (value >> 8) & 0xFF]), pec)
        return data[0] | (data[1] << 8)

    # --- виртуальные устройства ---

    def virt_write(self, addr: int, reg: int, data: bytes) -> None:
        if not VIRT_ADDR_MIN <= addr <= VIRT_ADDR_MAX:
            raise ValueError("адрес вне виртуального диапазона 0x30..0x60")
        self.write(addr, bytes([reg & 0xFF]) + data)

    def virt_read(self, addr: int, reg: int, count: int) -> bytes:
        if not VIRT_ADDR_MIN <= addr <= VIRT_ADDR_MAX:
            raise ValueError("адрес вне виртуального диапазона 0x30..0x60")
        return self.write_read(addr, bytes([reg & 0xFF]), count)

    def led_set(self, addr: int, colors, brightness: int | None = None) -> None:
        """colors: список (r,g,b), до 4; конвертируется в GRB для WS2812B."""
        grb = bytearray(VIRT_LED_MAX * 3)
        for i, (r, g, b) in enumerate(list(colors)[:VIRT_LED_MAX]):
            grb[i * 3 + 0] = g & 0xFF
            grb[i * 3 + 1] = r & 0xFF
            grb[i * 3 + 2] = b & 0xFF
        if brightness is not None:
            self.virt_write(addr, VIRT_REG_BRIGHTNESS, bytes([brightness & 0xFF]))
        self.virt_write(addr, VIRT_REG_LED_BASE, bytes(grb))

    def lte_reset(self, addr: int) -> None:
        self.virt_write(addr, VIRT_REG_LTE_RESET, b"\x01")

    def lte_power(self, addr: int, on: bool) -> None:
        self.virt_write(addr, VIRT_REG_LTE_POWER, bytes([1 if on else 0]))

    def lte_status(self, addr: int) -> int:
        return self.virt_read(addr, VIRT_REG_LTE_POWER, 1)[0] & 1

    def therm_raw(self, addr: int) -> int:
        return int.from_bytes(self.virt_read(addr, VIRT_REG_THERM_LO, 2), "little")

    def backlight_set(self, addr: int, percent: int) -> None:
        if not 0 <= percent <= 100:
            raise ValueError("процент должен быть 0..100")
        duty = (percent * 255 + 50) // 100
        self.virt_write(addr, VIRT_REG_BACKLIGHT, bytes([duty]))

    def smbus_block_process_call(self, addr: int, cmd: int, data: bytes,
                                 pec: bool = False) -> bytes:
        if len(data) > SMBUS_BLOCK_MAX:
            raise ValueError("SMBus block не более 32 байт")
        return self.smbus(addr, SMBUS_BLOCK_PROCESS_CALL,
                          bytes([cmd & 0xFF, len(data)]) + data, pec)


class RawTty:
    """Минимальный Linux-транспорт без pyserial (termios/select)."""

    def __init__(self, port: str, timeout: float = 0.2):
        import select
        import termios

        self._select = select
        self._termios = termios
        self.timeout = timeout
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)

        attrs = termios.tcgetattr(self.fd)
        attrs[0] = 0
        attrs[1] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0
        attrs[4] = termios.B115200
        attrs[5] = termios.B115200
        attrs[6][termios.VMIN] = 0
        attrs[6][termios.VTIME] = 0
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)

    def write(self, data: bytes) -> None:
        view = memoryview(data)
        while view:
            n = os.write(self.fd, view)
            view = view[n:]

    def read(self, n: int) -> bytes:
        ready, _, _ = self._select.select([self.fd], [], [], self.timeout)
        if not ready:
            return b""
        try:
            return os.read(self.fd, n)
        except BlockingIOError:
            return b""

    def close(self) -> None:
        os.close(self.fd)


def open_serial(port: str | None, baud: int = 115200):
    if port is None:
        candidates = sorted(glob.glob("/dev/ttyACM*"))
        if not candidates:
            raise SystemExit("не найден /dev/ttyACM*, укажите --port")
        port = candidates[0]

    try:
        import serial  # noqa: WPS433 (опциональная зависимость)
        return serial.Serial(port, baud, timeout=0.2)
    except ImportError:
        # pyserial не обязателен: на Linux используем termios/select.
        return RawTty(port)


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
    elif args.mode == "cp2112":
        print("ядро: modprobe hid-cp2112; устройство 10c4:ea90, затем i2cdetect -l / -y N")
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


def _arg_byte(text: str) -> int:
    value = int(text, 0)
    if not 0 <= value <= 0xFF:
        raise ValueError(f"байт вне диапазона: {text}")
    return value


def _arg_word(text: str) -> int:
    value = int(text, 0)
    if not 0 <= value <= 0xFFFF:
        raise ValueError(f"слово вне диапазона: {text}")
    return value


def cmd_smbus(dev: Device, args) -> int:
    addr = args.addr
    rest = args.rest
    pec = args.pec

    def need(count):
        if len(rest) != count:
            raise ValueError(
                f"{args.action}: ожидается {count} аргумент(ов), получено {len(rest)}")

    if args.action == "quick":
        need(0)
        dev.smbus_quick(addr, pec)
        print("OK")
    elif args.action == "send-byte":
        need(1)
        dev.smbus_send_byte(addr, _arg_byte(rest[0]), pec)
        print("OK")
    elif args.action == "receive-byte":
        need(0)
        print(f"0x{dev.smbus_receive_byte(addr, pec):02x}")
    elif args.action == "write-byte":
        need(2)
        dev.smbus_write_byte(addr, _arg_byte(rest[0]), _arg_byte(rest[1]), pec)
        print("OK")
    elif args.action == "read-byte":
        need(1)
        print(f"0x{dev.smbus_read_byte(addr, _arg_byte(rest[0]), pec):02x}")
    elif args.action == "write-word":
        need(2)
        dev.smbus_write_word(addr, _arg_byte(rest[0]), _arg_word(rest[1]), pec)
        print("OK")
    elif args.action == "read-word":
        need(1)
        print(f"0x{dev.smbus_read_word(addr, _arg_byte(rest[0]), pec):04x}")
    elif args.action == "block-write":
        need(2)
        data = parse_bytes(rest[1])
        dev.smbus_block_write(addr, _arg_byte(rest[0]), data, pec)
        print(f"OK ({len(data)} байт)")
    elif args.action == "block-read":
        need(1)
        print(_hex(dev.smbus_block_read(addr, _arg_byte(rest[0]), pec)))
    elif args.action == "process-call":
        need(2)
        value = dev.smbus_process_call(addr, _arg_byte(rest[0]),
                                       _arg_word(rest[1]), pec)
        print(f"0x{value:04x}")
    elif args.action == "block-process-call":
        need(2)
        data = parse_bytes(rest[1])
        print(_hex(dev.smbus_block_process_call(addr, _arg_byte(rest[0]),
                                                data, pec)))
    else:
        raise ValueError(f"неизвестная SMBus-операция: {args.action}")
    return 0


def cmd_led(dev: Device, args) -> int:
    colors = []
    for token in args.colors:
        text = token.lstrip("#")
        if len(text) != 6:
            raise ValueError(f"цвет должен быть RRGGBB: {token}")
        colors.append((int(text[0:2], 16), int(text[2:4], 16), int(text[4:6], 16)))
    if not 1 <= len(colors) <= VIRT_LED_MAX:
        raise ValueError(f"ожидается 1..{VIRT_LED_MAX} цветов")
    dev.led_set(args.addr, colors, args.brightness)
    extra = "" if args.brightness is None else f", brightness={args.brightness}"
    print(f"LED {len(colors)} шт. обновлены на 0x{args.addr:02x}{extra}")
    return 0


def cmd_backlight(dev: Device, args) -> int:
    dev.backlight_set(args.addr, args.percent)
    print(f"подсветка {args.percent}% на 0x{args.addr:02x}")
    return 0


def cmd_lte(dev: Device, args) -> int:
    if args.action == "on":
        dev.lte_power(args.addr, True)
        print("LTE: включён")
    elif args.action == "off":
        dev.lte_power(args.addr, False)
        print("LTE: выключен")
    elif args.action == "reset":
        dev.lte_reset(args.addr)
        print("LTE: импульс сброса 100 мс")
    else:
        state = dev.lte_status(args.addr)
        print(f"LTE: {'включён' if state else 'выключен'}")
    return 0


def cmd_temp(dev: Device, args) -> int:
    raw = dev.therm_raw(args.addr)
    temp = ntc_temperature_c(raw, beta=args.beta, r25=args.r25,
                             rseries=args.rseries, ntc_to_gnd=not args.ntc_top)
    if temp is None:
        print(f"ADC={raw}: обрыв или КЗ датчика")
        return 2
    print(f"ADC={raw}  T={temp:.1f} °C")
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
    p.add_argument("mode", choices=("tiny", "cp2112", "custom"))
    p.add_argument("--persist", action="store_true")
    p.set_defaults(func=cmd_mode)

    p = sub.add_parser("boot", help="перезагрузиться в DFU")
    p.set_defaults(func=cmd_boot)

    p = sub.add_parser("hold", help="флаг hold_in_dfu в настройках")
    p.add_argument("state", choices=("on", "off"))
    p.set_defaults(func=cmd_hold)

    p = sub.add_parser("led", help="WS2812B: записать цвета (RRGGBB)")
    p.add_argument("addr", type=lambda x: int(x, 0),
                   help="адрес виртуального устройства (0x30..0x60)")
    p.add_argument("colors", nargs="+", help="RRGGBB, до 4 штук")
    p.add_argument("--brightness", type=int, default=None,
                   help="общая яркость 0..255")
    p.set_defaults(func=cmd_led)

    p = sub.add_parser("backlight", help="PWM-подсветка, 0..100%%")
    p.add_argument("addr", type=lambda x: int(x, 0))
    p.add_argument("percent", type=int)
    p.set_defaults(func=cmd_backlight)

    p = sub.add_parser("lte", help="LTE модем: on/off/reset/status")
    p.add_argument("addr", type=lambda x: int(x, 0))
    p.add_argument("action", choices=("on", "off", "reset", "status"))
    p.set_defaults(func=cmd_lte)

    p = sub.add_parser("temp", help="термодатчик 10k (NTC) на PB1")
    p.add_argument("addr", type=lambda x: int(x, 0))
    p.add_argument("--beta", type=float, default=3950.0)
    p.add_argument("--r25", type=float, default=10000.0, help="R25, Ом")
    p.add_argument("--rseries", type=float, default=10000.0, help="резистор делителя, Ом")
    p.add_argument("--ntc-top", action="store_true",
                   help="NTC к VCC (по умолчанию NTC к GND)")
    p.set_defaults(func=cmd_temp)

    p = sub.add_parser(
        "smbus",
        help="SMBus-транзакция: quick|send-byte|receive-byte|write-byte|"
             "read-byte|write-word|read-word|block-write|block-read|"
             "process-call|block-process-call")
    p.add_argument("--pec", action="store_true", help="SMBus PEC (CRC-8)")
    p.add_argument("action", choices=(
        "quick", "send-byte", "receive-byte", "write-byte", "read-byte",
        "write-word", "read-word", "block-write", "block-read",
        "process-call", "block-process-call"))
    p.add_argument("addr", type=lambda x: int(x, 0), help="7-битный адрес")
    p.add_argument("rest", nargs="*",
                   help="cmd/value/data; например: read-word 0x50 0x00")
    p.set_defaults(func=cmd_smbus)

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