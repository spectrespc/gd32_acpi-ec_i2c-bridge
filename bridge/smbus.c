/*
 * SMBus 2.0 master-транзакции поверх I2C1.
 *
 * Реализованы: Quick Command, Send/Receive Byte, Write/Read Byte,
 * Write/Read Word, Block Write/Read, Process Call, Block Process Call.
 * PEC (CRC-8, полином 0x07) считается непрерывно по всем байтам транзакции,
 * включая адресные байты и обе фазы (write + repeated START + read).
 *
 * Ограничения: 7-битная адресация, блок не более 32 байт (SMBus spec).
 */
#include "smbus.h"

#include <string.h>

#include "virtual_i2c.h"

static uint8_t crc_addr(uint8_t addr7, int read)
{
    uint8_t header = (uint8_t)((addr7 << 1) | (read ? 1u : 0u));
    return i2c_crc8_update(0u, &header, 1u);
}

static uint8_t crc_read_hdr(uint8_t crc, uint8_t addr7)
{
    uint8_t header = (uint8_t)((addr7 << 1) | 1u);
    return i2c_crc8_update(crc, &header, 1u);
}

static i2c_result_t check_pec(uint8_t crc, const uint8_t *data,
                              uint16_t len, uint8_t expected)
{
    crc = i2c_crc8_update(crc, data, len);
    return (crc == expected) ? I2C_RES_OK : I2C_RES_NAK;
}

static i2c_result_t smbus_write_with_pec(uint8_t addr7, const uint8_t *req,
                                         uint16_t reqlen, int pec)
{
    uint8_t buf[SMBUS_BLOCK_MAX + 3u];

    memcpy(buf, req, reqlen);
    if (pec) {
        buf[reqlen] = i2c_crc8_update(crc_addr(addr7, 0), req, reqlen);
        reqlen++;
    }
    return i2c_segment_write(addr7, buf, reqlen, 1);
}

/* Запись команды без STOP, затем repeated START и чтение n байт (+PEC). */
static i2c_result_t smbus_read_after_cmd(uint8_t addr7, uint8_t cmd,
                                         uint8_t *data, uint16_t n, int pec)
{
    i2c_result_t res;
    uint16_t total = (uint16_t)(n + (pec ? 1u : 0u));
    uint8_t crc;

    res = i2c_segment_write(addr7, &cmd, 1u, 0);
    if (res != I2C_RES_OK) {
        return res;
    }
    res = i2c_read_after_write(addr7, data, total, 1, 0);
    if ((res != I2C_RES_OK) || !pec) {
        return res;
    }

    crc = i2c_crc8_update(crc_addr(addr7, 0), &cmd, 1u);
    crc = crc_read_hdr(crc, addr7);
    return check_pec(crc, data, n, data[n]);
}

i2c_result_t smbus_xfer(uint8_t addr7, uint8_t type,
                        const uint8_t *req, uint16_t reqlen,
                        uint8_t *resp, uint16_t *resplen, int pec)
{
    i2c_result_t res = I2C_RES_PARAM;
    uint8_t buf[SMBUS_BLOCK_MAX + 3u];
    uint8_t crc;
    uint16_t rlen = 0u;

    if (addr7 >= 0x80u) {
        return I2C_RES_PARAM;
    }

    if (virt_i2c_claimed(addr7)) {
        if (pec) {
            return I2C_RES_PARAM; /* PEC для виртуальных не поддержан */
        }
        return virt_i2c_smbus(addr7, type, req, reqlen, resp, resplen);
    }

    switch (type) {
    case SMBUS_QUICK:
        if (reqlen != 0u) {
            break;
        }
        res = i2c_segment_write(addr7, 0, 0u, 1);
        break;

    case SMBUS_SEND_BYTE:
        if (reqlen != 1u) {
            break;
        }
        res = smbus_write_with_pec(addr7, req, 1u, pec);
        break;

    case SMBUS_RECEIVE_BYTE: {
        uint8_t n = (uint8_t)(pec ? 2u : 1u);
        if (reqlen != 0u) {
            break;
        }
        res = i2c_segment_read(addr7, buf, n, 1);
        if ((res == I2C_RES_OK) && pec) {
            res = check_pec(crc_addr(addr7, 1), buf, 1u, buf[1]);
        }
        if (res == I2C_RES_OK) {
            resp[0] = buf[0];
            rlen = 1u;
        }
        break;
    }

    case SMBUS_WRITE_BYTE:
        if (reqlen != 2u) {
            break;
        }
        res = smbus_write_with_pec(addr7, req, reqlen, pec);
        break;

    case SMBUS_READ_BYTE: {
        uint8_t data[2];
        if (reqlen != 1u) {
            break;
        }
        res = smbus_read_after_cmd(addr7, req[0], data, 1u, pec);
        if (res == I2C_RES_OK) {
            resp[0] = data[0];
            rlen = 1u;
        }
        break;
    }

    case SMBUS_WRITE_WORD:
        if (reqlen != 3u) {
            break;
        }
        res = smbus_write_with_pec(addr7, req, reqlen, pec);
        break;

    case SMBUS_READ_WORD: {
        uint8_t data[3];
        if (reqlen != 1u) {
            break;
        }
        res = smbus_read_after_cmd(addr7, req[0], data, 2u, pec);
        if (res == I2C_RES_OK) {
            resp[0] = data[0];
            resp[1] = data[1];
            rlen = 2u;
        }
        break;
    }

    case SMBUS_BLOCK_WRITE: {
        uint8_t count;
        if ((reqlen < 2u) || (reqlen > (SMBUS_BLOCK_MAX + 2u))) {
            break;
        }
        count = req[1];
        if ((uint16_t)count + 2u != reqlen) {
            break;
        }
        res = smbus_write_with_pec(addr7, req, reqlen, pec);
        break;
    }

    case SMBUS_BLOCK_READ: {
        uint8_t count;
        uint16_t total;
        if (reqlen != 1u) {
            break;
        }
        res = i2c_segment_write(addr7, &req[0], 1u, 0);
        if (res != I2C_RES_OK) {
            break;
        }
        res = i2c_read_after_write(addr7, &count, 1u, 0, 1);
        if (res != I2C_RES_OK) {
            break;
        }
        if (count > SMBUS_BLOCK_MAX) {
            i2c_bus_release();
            res = I2C_RES_PARAM;
            break;
        }
        total = (uint16_t)count + (pec ? 1u : 0u);
        res = i2c_read_continue(buf, total, 1, 0);
        if ((res == I2C_RES_OK) && pec) {
            crc = i2c_crc8_update(crc_addr(addr7, 0), &req[0], 1u);
            crc = crc_read_hdr(crc, addr7);
            crc = i2c_crc8_update(crc, &count, 1u);
            res = check_pec(crc, buf, count, buf[count]);
        }
        if (res == I2C_RES_OK) {
            memcpy(resp, buf, count);
            rlen = count;
        }
        break;
    }

    case SMBUS_PROCESS_CALL: {
        uint8_t data[3];
        if (reqlen != 3u) {
            break;
        }
        res = i2c_segment_write(addr7, req, reqlen, 0);
        if (res != I2C_RES_OK) {
            break;
        }
        res = i2c_read_after_write(addr7, data, (uint16_t)(2u + (pec ? 1u : 0u)), 1, 0);
        if ((res == I2C_RES_OK) && pec) {
            crc = i2c_crc8_update(crc_addr(addr7, 0), req, reqlen);
            crc = crc_read_hdr(crc, addr7);
            res = check_pec(crc, data, 2u, data[2]);
        }
        if (res == I2C_RES_OK) {
            resp[0] = data[0];
            resp[1] = data[1];
            rlen = 2u;
        }
        break;
    }

    case SMBUS_BLOCK_PROCESS_CALL: {
        uint8_t wcount;
        uint8_t rcount;
        uint8_t data[SMBUS_BLOCK_MAX + 1u];
        if ((reqlen < 2u) || (reqlen > (SMBUS_BLOCK_MAX + 2u))) {
            break;
        }
        wcount = req[1];
        if ((uint16_t)wcount + 2u != reqlen) {
            break;
        }
        res = i2c_segment_write(addr7, req, reqlen, 0);
        if (res != I2C_RES_OK) {
            break;
        }
        res = i2c_read_after_write(addr7, &rcount, 1u, 0, 1);
        if (res != I2C_RES_OK) {
            break;
        }
        if (rcount > SMBUS_BLOCK_MAX) {
            i2c_bus_release();
            res = I2C_RES_PARAM;
            break;
        }
        res = i2c_read_continue(data, (uint16_t)(rcount + (pec ? 1u : 0u)), 1, 0);
        if ((res == I2C_RES_OK) && pec) {
            crc = i2c_crc8_update(crc_addr(addr7, 0), req, reqlen);
            crc = crc_read_hdr(crc, addr7);
            crc = i2c_crc8_update(crc, &rcount, 1u);
            res = check_pec(crc, data, rcount, data[rcount]);
        }
        if (res == I2C_RES_OK) {
            memcpy(resp, data, rcount);
            rlen = rcount;
        }
        break;
    }

    default:
        break;
    }

    if (res == I2C_RES_OK) {
        *resplen = rlen;
    }
    return res;
}