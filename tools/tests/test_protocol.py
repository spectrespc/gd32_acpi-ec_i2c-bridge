"""Проверки протокола gd_i2c на mock-устройстве (без железа).

MockFirmware повторяет логику bridge/protocol.c: кадры A5/5A, статусы,
PEC, I2C-модель (регистровый указатель на устройство).
"""

import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import gd_i2c  # noqa: E402


class MockFirmware:
    def __init__(self):
        self.mode = 0
        self.speed_hz = 100000
        self.rx = bytearray()
        self.need = 0
        self.events = []
        # 0x21/0x20 — нормальные устройства; 0x22 — отдаёт неверный PEC.
        self.mem = {
            0x20: bytearray(256),
            0x21: bytearray(256),
            0x22: bytearray(256),
            0x23: bytearray(256),  # отдаёт NACK при PEC (эмуляция ошибки)
        }
        self.ptr = {addr: 0 for addr in self.mem}
        self.block = {}

        # Виртуальный контроллер WS2812B/PWM (один адрес 0x30).
        self.vreg = bytearray(0x20)
        self.vreg[0] = 0x57
        self.vreg[1] = 0x01
        self.vreg[2] = 4
        self.vreg[3] = 255
        self.vreg[6] = 1
        self.vptr = 0
        self.vpower = 0
        self.therm = 2048

    @staticmethod
    def is_virt(addr):
        return addr == 0x30

    def vwrite(self, data):
        if not data:
            return
        reg = data[0]
        self.vptr = reg
        for byte in data[1:]:
            if reg == 0x08:
                if byte:
                    self.events.append("lte_reset")
            elif reg == 0x09:
                self.vpower = byte & 1
            elif reg in (0x0A, 0x0B):
                pass
            else:
                self.vreg[reg & 0x1F] = byte
            reg = (reg + 1) & 0x1F
            self.vptr = reg

    def vread(self, n):
        out = bytearray()
        for _ in range(n):
            reg = self.vptr & 0x1F
            if reg == 0x08:
                out.append(0)
            elif reg == 0x09:
                out.append(self.vpower)
            elif reg == 0x0A:
                out.append(self.therm & 0xFF)
            elif reg == 0x0B:
                out.append((self.therm >> 8) & 0xFF)
            else:
                out.append(self.vreg[reg])
            self.vptr = (self.vptr + 1) & 0x1F
        return bytes(out)

    # --- транспорт ---

    def feed(self, data: bytes, out: bytearray) -> None:
        self.rx.extend(data)
        while True:
            if self.need == 0:
                if len(self.rx) < 2:
                    return
                if self.rx[0] != 0xA5:
                    del self.rx[0]
                    continue
                self.need = self.rx[1]
                if self.need == 0:
                    del self.rx[0:2]
                    continue
                del self.rx[0:2]
            if len(self.rx) < self.need:
                return
            frame = bytes(self.rx[:self.need])
            del self.rx[:self.need]
            self.need = 0
            out.extend(self.handle(frame))

    # --- протокол ---

    @staticmethod
    def frame(status, payload=b""):
        return bytes([0x5A, 1 + len(payload), status]) + payload

    def handle(self, frame: bytes) -> bytes:
        cmd = frame[0]
        pl = frame[1:]
        if cmd == gd_i2c.CMD_INFO:
            if pl:
                return self.frame(gd_i2c.STATUS_PARAM)
            khz = self.speed_hz // 1000
            payload = bytes([0, 1, 0, 0, 1, 0, self.mode,
                             khz & 0xFF, (khz >> 8) & 0xFF])
            return self.frame(0, payload)
        if cmd == gd_i2c.CMD_SET_SPEED:
            if len(pl) != 1 or pl[0] > 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.speed_hz = 400000 if pl[0] else 100000
            return self.frame(0)
        if cmd == gd_i2c.CMD_WRITE:
            return self.do_write(pl)
        if cmd == gd_i2c.CMD_READ:
            return self.do_read(pl)
        if cmd == gd_i2c.CMD_WRITE_READ:
            return self.do_write_read(pl)
        if cmd == gd_i2c.CMD_REBOOT_DFU:
            if len(pl) != 4 or struct.unpack("<I", pl)[0] != gd_i2c.BOOT_MAGIC:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.events.append("boot")
            return self.frame(0)
        if cmd == gd_i2c.CMD_MODE:
            if len(pl) != 2 or pl[0] > 2 or pl[1] > 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.events.append(("mode", pl[0], pl[1]))
            return self.frame(0)
        if cmd == gd_i2c.CMD_HOLD_DFU:
            if len(pl) != 1 or pl[0] > 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.events.append(("hold", pl[0]))
            return self.frame(0)
        if cmd == gd_i2c.CMD_SMBUS:
            return self.do_smbus(pl)
        return self.frame(gd_i2c.STATUS_PARAM)

    def _pec(self, addr, data, read):
        header = bytes([(addr << 1) | (1 if read else 0)])
        return gd_i2c.crc8(header + data)

    def do_write(self, pl):
        if len(pl) < 3:
            return self.frame(gd_i2c.STATUS_PARAM)
        addr, dlen = pl[0], pl[1]
        if len(pl) != dlen + 3:
            return self.frame(gd_i2c.STATUS_NACK)
        data = pl[2:2 + dlen]
        flags = pl[2 + dlen]
        if self.is_virt(addr):
            if flags & gd_i2c.FLAG_PEC:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes(data))
            return self.frame(0)
        if addr not in self.mem:
            return self.frame(gd_i2c.STATUS_NACK)
        # PEC добавляет сама прошивка на шину; до slave доходит data + PEC.
        if flags & gd_i2c.FLAG_PEC:
            _ = self._pec(addr, data, read=False)
        if data:
            self.ptr[addr] = data[0]
            for byte in data[1:]:
                self.mem[addr][self.ptr[addr]] = byte
                self.ptr[addr] = (self.ptr[addr] + 1) & 0xFF
        return self.frame(0)

    def do_read(self, pl):
        if len(pl) != 3:
            return self.frame(gd_i2c.STATUS_PARAM)
        addr, dlen, flags = pl
        if self.is_virt(addr):
            if flags & gd_i2c.FLAG_PEC:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0, self.vread(dlen))
        if addr not in self.mem:
            return self.frame(gd_i2c.STATUS_NACK)
        start = self.ptr[addr]
        data = bytes(self.mem[addr][start:start + dlen])
        if len(data) < dlen:
            data += bytes(dlen - len(data))
        self.ptr[addr] = (start + dlen) & 0xFF
        # Прошивка проверяет PEC и отдаёт только полезные данные.
        return self.frame(0, data)

    def do_smbus(self, pl):
        if len(pl) < 3:
            return self.frame(gd_i2c.STATUS_PARAM)
        addr, stype, flags = pl[0], pl[1], pl[2]
        req = pl[3:]
        pec = bool(flags & 1)
        if self.is_virt(addr):
            return self.do_smbus_virt(addr, stype, req, pec)
        if addr not in self.mem:
            return self.frame(gd_i2c.STATUS_NACK)
        if addr == 0x23 and pec:
            return self.frame(gd_i2c.STATUS_NACK)

        if stype == gd_i2c.SMBUS_QUICK:
            if req:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0)
        if stype == gd_i2c.SMBUS_SEND_BYTE:
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.mem[addr][0] = req[0]
            self.ptr[addr] = 0
            return self.frame(0)
        if stype == gd_i2c.SMBUS_RECEIVE_BYTE:
            if req:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0, bytes([self.mem[addr][self.ptr[addr]]]))
        if stype == gd_i2c.SMBUS_WRITE_BYTE:
            if len(req) != 2:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.mem[addr][req[0]] = req[1]
            return self.frame(0)
        if stype == gd_i2c.SMBUS_READ_BYTE:
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0, bytes([self.mem[addr][req[0]]]))
        if stype == gd_i2c.SMBUS_WRITE_WORD:
            if len(req) != 3:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.mem[addr][req[0]] = req[1]
            self.mem[addr][req[0] + 1] = req[2]
            return self.frame(0)
        if stype == gd_i2c.SMBUS_READ_WORD:
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0, bytes([self.mem[addr][req[0]],
                                        self.mem[addr][req[0] + 1]]))
        if stype == gd_i2c.SMBUS_BLOCK_WRITE:
            if len(req) < 2 or req[1] != len(req) - 2 or req[1] > 32:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.block[addr] = bytes(req[2:])
            return self.frame(0)
        if stype == gd_i2c.SMBUS_BLOCK_READ:
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            data = self.block.get(addr, b"\x11\x22\x33")
            return self.frame(0, data[:32])
        if stype == gd_i2c.SMBUS_PROCESS_CALL:
            if len(req) != 3:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0, bytes(req[1:3]))
        if stype == gd_i2c.SMBUS_BLOCK_PROCESS_CALL:
            if len(req) < 2 or req[1] != len(req) - 2 or req[1] > 32:
                return self.frame(gd_i2c.STATUS_PARAM)
            return self.frame(0, bytes(req[2:]))
        return self.frame(gd_i2c.STATUS_PARAM)

    def do_smbus_virt(self, addr, stype, req, pec):
        if pec:
            return self.frame(gd_i2c.STATUS_PARAM)
        if stype == gd_i2c.SMBUS_QUICK:
            return self.frame(0) if not req else self.frame(gd_i2c.STATUS_PARAM)
        if stype == gd_i2c.SMBUS_SEND_BYTE:
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes(req))
            return self.frame(0)
        if stype == gd_i2c.SMBUS_RECEIVE_BYTE:
            return self.frame(0, self.vread(1)) if not req else self.frame(gd_i2c.STATUS_PARAM)
        if stype in (gd_i2c.SMBUS_WRITE_BYTE, gd_i2c.SMBUS_WRITE_WORD):
            if len(req) not in (2, 3):
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes(req))
            return self.frame(0)
        if stype in (gd_i2c.SMBUS_READ_BYTE, gd_i2c.SMBUS_READ_WORD):
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            n = 1 if stype == gd_i2c.SMBUS_READ_BYTE else 2
            self.vwrite(bytes(req))
            return self.frame(0, self.vread(n))
        if stype == gd_i2c.SMBUS_BLOCK_WRITE:
            if len(req) < 2 or req[1] != len(req) - 2:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes([req[0]]) + bytes(req[2:]))
            return self.frame(0)
        if stype == gd_i2c.SMBUS_BLOCK_READ:
            if len(req) != 1:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes(req))
            count = 8 if req[0] == 0 else (12 if req[0] == 0x10 else 0)
            return self.frame(0, bytes([count]) + self.vread(count))
        if stype == gd_i2c.SMBUS_PROCESS_CALL:
            if len(req) != 3:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes(req))
            return self.frame(0, self.vread(2))
        if stype == gd_i2c.SMBUS_BLOCK_PROCESS_CALL:
            if len(req) < 2 or req[1] != len(req) - 2:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes([req[0]]) + bytes(req[2:]))
            count = 8 if req[0] == 0 else (12 if req[0] == 0x10 else 0)
            return self.frame(0, bytes([count]) + self.vread(count))
        return self.frame(gd_i2c.STATUS_PARAM)

    def do_write_read(self, pl):
        if len(pl) < 4:
            return self.frame(gd_i2c.STATUS_PARAM)
        addr, wlen = pl[0], pl[1]
        if len(pl) < wlen + 4:
            return self.frame(gd_i2c.STATUS_PARAM)
        wdata = pl[2:2 + wlen]
        rlen, flags = pl[2 + wlen], pl[3 + wlen]
        if self.is_virt(addr):
            if flags & gd_i2c.FLAG_PEC:
                return self.frame(gd_i2c.STATUS_PARAM)
            self.vwrite(bytes(wdata))
            return self.frame(0, self.vread(rlen))
        if addr not in self.mem:
            return self.frame(gd_i2c.STATUS_NACK)
        if flags & gd_i2c.FLAG_PEC:
            _ = self._pec(addr, wdata, read=False)
        if wdata:
            self.ptr[addr] = wdata[0]
        start = self.ptr[addr]
        data = bytes(self.mem[addr][start:start + rlen])
        data += bytes(rlen - len(data))
        # Прошивка проверяет PEC и отдаёт только полезные данные.
        return self.frame(0, data)


class MockTransport:
    def __init__(self):
        self.fw = MockFirmware()
        self.out = bytearray()
        self.closed = False

    def write(self, data):
        self.fw.feed(data, self.out)

    def read(self, n):
        take = min(n, len(self.out))
        data = bytes(self.out[:take])
        del self.out[:take]
        return data

    def close(self):
        self.closed = True


class ProtocolTest(unittest.TestCase):
    def setUp(self):
        self.transport = MockTransport()
        self.dev = gd_i2c.Device(self.transport, timeout=0.05)

    def test_crc8_vectors(self):
        self.assertEqual(gd_i2c.crc8(b""), 0x00)
        self.assertEqual(gd_i2c.crc8(b"123456789"), 0xF4)
        self.assertEqual(gd_i2c.crc8(b"\x21\x00"), gd_i2c.crc8(bytes([0x21, 0x00])))

    def test_parse_bytes(self):
        self.assertEqual(gd_i2c.parse_bytes("00 ff 10"), b"\x00\xff\x10")
        self.assertEqual(gd_i2c.parse_bytes("00ff10"), b"\x00\xff\x10")
        self.assertEqual(gd_i2c.parse_bytes("00,ff,10"), b"\x00\xff\x10")
        with self.assertRaises(ValueError):
            gd_i2c.parse_bytes("0g")

    def test_info(self):
        info = self.dev.info()
        self.assertEqual(info["fw"], "0.1.0")
        self.assertEqual(info["bl"], "0.1.0")
        self.assertEqual(info["mode"], "custom")
        self.assertEqual(info["speed_khz"], 100)

    def test_write_then_read(self):
        self.dev.write(0x21, b"\x00\x12\x34")
        self.assertEqual(self.dev.write_read(0x21, b"\x00", 2), b"\x12\x34")

    def test_read_pointer_advance(self):
        self.dev.write(0x21, b"\x00\x12\x34")
        self.dev.write(0x21, b"\x00")
        self.assertEqual(self.dev.read(0x21, 2), b"\x12\x34")

    def test_write_read(self):
        self.dev.write(0x21, b"\x00\xaa\xbb\xcc")
        self.assertEqual(self.dev.write_read(0x21, b"\x01", 2), b"\xbb\xcc")

    def test_scan(self):
        expected = [0x20, 0x21, 0x22, 0x23, 0x30]
        self.assertEqual(self.dev.scan(0x08, 0x77), expected)

    def test_nack_on_missing_device(self):
        with self.assertRaises(gd_i2c.DeviceNack) as ctx:
            self.dev.read(0x70, 1)
        self.assertEqual(ctx.exception.status, gd_i2c.STATUS_NACK)

    def test_set_speed(self):
        self.dev.set_speed(400)
        self.assertEqual(self.dev.info()["speed_khz"], 400)
        self.dev.set_speed(100)
        self.assertEqual(self.dev.info()["speed_khz"], 100)

    def test_mode_and_boot(self):
        self.dev.set_mode("tiny", persist=True)
        self.dev.set_mode("cp2112")
        self.dev.reboot_dfu()
        self.assertIn(("mode", 1, 1), self.transport.fw.events)
        self.assertIn(("mode", 2, 0), self.transport.fw.events)
        self.assertIn("boot", self.transport.fw.events)

    def test_hold(self):
        self.dev.hold_dfu(True)
        self.dev.hold_dfu(False)
        self.assertEqual(self.transport.fw.events, [("hold", 1), ("hold", 0)])

    def test_pec_write_read_ok(self):
        self.dev.write(0x21, b"\x00\x55", pec=True)
        self.assertEqual(self.dev.write_read(0x21, b"\x00", 1, pec=True), b"\x55")

    def test_resync_skips_garbage(self):
        self.transport.out.extend(b"\x00\xff\x5a\x00")
        info = self.dev.info()
        self.assertEqual(info["fw"], "0.1.0")

    def test_smbus_quick(self):
        self.dev.smbus_quick(0x21)

    def test_smbus_send_receive_byte(self):
        self.dev.smbus_send_byte(0x21, 0x42)
        self.assertEqual(self.dev.smbus_receive_byte(0x21), 0x42)

    def test_smbus_byte_read_write(self):
        self.dev.smbus_write_byte(0x21, 0x10, 0xAB)
        self.assertEqual(self.dev.smbus_read_byte(0x21, 0x10), 0xAB)

    def test_smbus_word_read_write(self):
        self.dev.smbus_write_word(0x21, 0x20, 0x1234)
        self.assertEqual(self.dev.smbus_read_word(0x21, 0x20), 0x1234)

    def test_smbus_block_read_write(self):
        self.dev.smbus_block_write(0x21, 0x30, b"\x01\x02\x03\x04")
        self.assertEqual(self.dev.smbus_block_read(0x21, 0x30),
                         b"\x01\x02\x03\x04")

    def test_smbus_process_call(self):
        self.assertEqual(self.dev.smbus_process_call(0x21, 0x40, 0xCAFE), 0xCAFE)

    def test_smbus_block_process_call(self):
        self.assertEqual(
            self.dev.smbus_block_process_call(0x21, 0x41, b"\xde\xad"),
            b"\xde\xad")

    def test_smbus_pec_ok(self):
        self.dev.smbus_write_byte(0x21, 0x11, 0x5A, pec=True)
        self.assertEqual(self.dev.smbus_read_byte(0x21, 0x11, pec=True), 0x5A)
        self.dev.smbus_block_write(0x21, 0x31, b"\xaa\xbb", pec=True)
        self.assertEqual(self.dev.smbus_block_read(0x21, 0x31, pec=True),
                         b"\xaa\xbb")

    def test_smbus_pec_error(self):
        with self.assertRaises(gd_i2c.DeviceNack):
            self.dev.smbus_read_byte(0x23, 0x00, pec=True)
        self.assertEqual(self.dev.smbus_read_byte(0x23, 0x00), 0x00)

    def test_smbus_block_too_long(self):
        with self.assertRaises(ValueError):
            self.dev.smbus_block_write(0x21, 0x00, bytes(33))

    def test_virtual_address_only(self):
        self.assertEqual(self.dev.virt_read(0x30, 0x00, 1), b"\x57")
        for addr in (0x31, 0x45, 0x60):
            with self.assertRaises(ValueError):
                self.dev.virt_read(addr, 0x00, 1)
            with self.assertRaises(gd_i2c.DeviceNack):
                self.dev.write_read(addr, b"\x00", 1)

    def test_virtual_led_regs(self):
        self.dev.led_set(0x30, [(255, 0, 0), (0, 255, 0)], brightness=128)
        self.assertEqual(self.dev.virt_read(0x30, 0x03, 1), b"\x80")
        grb = self.dev.virt_read(0x30, 0x10, 12)
        self.assertEqual(grb[0:3], b"\x00\xff\x00")   # LED0: G=0,R=255,B=0
        self.assertEqual(grb[3:6], b"\xff\x00\x00")   # LED1: G=255

    def test_virtual_backlight(self):
        self.dev.backlight_set(0x30, 50)
        self.assertEqual(self.dev.virt_read(0x30, 0x05, 1), b"\x80")

    def test_virtual_smbus_block_read(self):
        self.dev.led_set(0x30, [(0, 0, 255)])
        self.assertEqual(self.dev.smbus_block_read(0x30, 0x10)[1:4],
                         b"\x00\x00\xff")

    def test_lte_control(self):
        self.assertEqual(self.dev.lte_status(0x30), 0)
        self.dev.lte_power(0x30, True)
        self.assertEqual(self.dev.lte_status(0x30), 1)
        self.dev.lte_reset(0x30)
        self.assertIn("lte_reset", self.transport.fw.events)
        self.dev.lte_power(0x30, False)
        self.assertEqual(self.dev.lte_status(0x30), 0)

    def test_thermistor(self):
        self.assertEqual(self.dev.therm_raw(0x30), 2048)
        self.assertAlmostEqual(gd_i2c.ntc_temperature_c(2048), 25.0, delta=0.2)
        self.assertIsNone(gd_i2c.ntc_temperature_c(0))
        self.assertIsNone(gd_i2c.ntc_temperature_c(4095))
        self.assertAlmostEqual(
            gd_i2c.ntc_temperature_c(2048, ntc_to_gnd=False), 25.0, delta=0.2)

    def test_virtual_pec_rejected(self):
        with self.assertRaises(gd_i2c.DeviceNack) as ctx:
            self.dev.virt_read(0x30, 0x00, 1) if False else self.dev.write(
                0x30, b"\x00", pec=True)
        self.assertEqual(ctx.exception.status, gd_i2c.STATUS_PARAM)

    def test_param_error(self):
        with self.assertRaises(gd_i2c.DeviceNack) as ctx:
            self.dev.request(gd_i2c.CMD_SET_SPEED, b"\x05")
        self.assertEqual(ctx.exception.status, gd_i2c.STATUS_PARAM)

    def test_speed_validation(self):
        with self.assertRaises(ValueError):
            self.dev.set_speed(200)


if __name__ == "__main__":
    unittest.main()