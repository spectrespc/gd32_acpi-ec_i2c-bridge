#include "protocol.h"

#include <string.h>

#include "i2c_engine.h"
#include "magic.h"
#include "smbus.h"
#include "virtual_i2c.h"
#include "version.h"

enum {
    ST_SYNC = 0,
    ST_LEN,
    ST_BODY
};

/* Буферы для PEC: данные кадра + байт PEC. */
static uint8_t g_txbuf[PROTO_MAX_FRAME];
static uint8_t g_rxbuf[PROTO_MAX_FRAME];

static uint8_t status_from_i2c(i2c_result_t r)
{
    switch (r) {
    case I2C_RES_OK:
        return PROTO_OK;
    case I2C_RES_NAK:
        return PROTO_NACK;
    case I2C_RES_TIMEOUT:
        return PROTO_TIMEOUT;
    case I2C_RES_ARB_LOST:
        return PROTO_ARB_LOST;
    default:
        return PROTO_PARAM;
    }
}

static uint32_t build_response(uint8_t *out, uint32_t outcap,
                               uint8_t status, const uint8_t *payload,
                               uint32_t plen)
{
    if ((outcap < (3u + plen)) || (plen > 254u)) {
        return 0u;
    }
    out[0] = PROTO_RESP_SYNC;
    out[1] = (uint8_t)(plen + 1u);
    out[2] = status;
    if (plen > 0u) {
        memcpy(&out[3], payload, plen);
    }
    return 3u + plen;
}

static uint32_t handle_frame(protocol_t *p, const uint8_t *frame, uint16_t len,
                             uint8_t *out, uint32_t outcap)
{
    uint8_t cmd;
    const uint8_t *pl;
    uint16_t plen;
    uint8_t status = PROTO_OK;
    uint8_t resp[256];
    uint32_t rlen = 0u;

    if (len < 1u) {
        return build_response(out, outcap, PROTO_PARAM, 0, 0u);
    }
    cmd = frame[0];
    pl = &frame[1];
    plen = (uint16_t)(len - 1u);

    switch (cmd) {
    case CMD_INFO: {
        if (plen != 0u) {
            status = PROTO_PARAM;
            break;
        }
        resp[0] = (uint8_t)FW_VERSION_MAJOR;
        resp[1] = (uint8_t)FW_VERSION_MINOR;
        resp[2] = (uint8_t)FW_VERSION_PATCH;
        resp[3] = (uint8_t)BL_VERSION_MAJOR;
        resp[4] = (uint8_t)BL_VERSION_MINOR;
        resp[5] = (uint8_t)BL_VERSION_PATCH;
        resp[6] = p->mode;
        resp[7] = (uint8_t)((p->speed_hz / 1000u) & 0xFFu);
        resp[8] = (uint8_t)((p->speed_hz / 1000u) >> 8);
        rlen = 9u;
        break;
    }

    case CMD_SET_SPEED: {
        uint32_t hz;
        if (plen != 1u) {
            status = PROTO_PARAM;
            break;
        }
        if (pl[0] == 0u) {
            hz = 100000u;
        } else if (pl[0] == 1u) {
            hz = 400000u;
        } else {
            status = PROTO_PARAM;
            break;
        }
        i2c_engine_init(hz);
        p->speed_hz = hz;
        break;
    }

    case CMD_WRITE: {
        uint8_t addr;
        uint8_t dlen;
        uint8_t flags;
        int stop;
        i2c_result_t r;

        if (plen < 3u) {
            status = PROTO_PARAM;
            break;
        }
        addr = pl[0];
        dlen = pl[1];
        if ((addr >= 0x80u) || ((uint32_t)plen != (uint32_t)dlen + 3u) ||
            (dlen > (uint8_t)(PROTO_MAX_FRAME - 4u))) {
            status = PROTO_PARAM;
            break;
        }
        flags = pl[2u + dlen];
        stop = ((flags & 0x02u) == 0u);

        if (virt_i2c_claimed(addr)) {
            if ((flags & 0x01u) != 0u) {
                status = PROTO_PARAM; /* PEC для виртуальных не поддержан */
            } else {
                status = status_from_i2c(virt_i2c_write(addr, &pl[2], dlen));
            }
            break;
        }

        if ((flags & 0x01u) != 0u) {
            /* SMBus PEC считается по (addr<<1) + данные. */
            g_txbuf[0] = (uint8_t)(addr << 1);
            memcpy(&g_txbuf[1], &pl[2], dlen);
            g_txbuf[dlen + 1u] = i2c_crc8(g_txbuf, (uint32_t)dlen + 1u);
            r = i2c_segment_write(addr, &g_txbuf[1],
                                  (uint16_t)(dlen + 2u), stop);
        } else {
            r = i2c_segment_write(addr, &pl[2], dlen, stop);
        }
        status = status_from_i2c(r);
        break;
    }

    case CMD_READ: {
        uint8_t addr;
        uint8_t dlen;
        uint8_t flags;
        i2c_result_t r;

        if (plen != 3u) {
            status = PROTO_PARAM;
            break;
        }
        addr = pl[0];
        dlen = pl[1];
        flags = pl[2];
        if ((addr >= 0x80u) || (dlen > (uint8_t)(PROTO_MAX_FRAME - 4u))) {
            status = PROTO_PARAM;
            break;
        }

        if (virt_i2c_claimed(addr)) {
            if ((flags & 0x01u) != 0u) {
                status = PROTO_PARAM;
                break;
            }
            r = virt_i2c_read(addr, g_rxbuf, dlen);
            status = status_from_i2c(r);
            if (status == PROTO_OK) {
                memcpy(resp, g_rxbuf, dlen);
                rlen = dlen;
            }
            break;
        }

        if ((flags & 0x01u) != 0u) {
            r = i2c_segment_read(addr, g_rxbuf, (uint16_t)(dlen + 1u), 1);
            if (r == I2C_RES_OK) {
                g_txbuf[0] = (uint8_t)((addr << 1) | 1u);
                memcpy(&g_txbuf[1], g_rxbuf, dlen);
                if (i2c_crc8(g_txbuf, (uint32_t)dlen + 1u) != g_rxbuf[dlen]) {
                    r = I2C_RES_NAK;
                }
            }
        } else {
            r = i2c_segment_read(addr, g_rxbuf, dlen, 1);
        }
        status = status_from_i2c(r);
        if (status == PROTO_OK) {
            memcpy(resp, g_rxbuf, dlen);
            rlen = dlen;
        }
        break;
    }

    case CMD_WRITE_READ: {
        uint8_t addr;
        uint8_t wlen;
        uint8_t rdlen;
        uint8_t flags;
        const uint8_t *wdata;
        i2c_result_t r;

        if (plen < 4u) {
            status = PROTO_PARAM;
            break;
        }
        addr = pl[0];
        wlen = pl[1];
        if ((addr >= 0x80u) || ((uint32_t)plen < (uint32_t)wlen + 4u)) {
            status = PROTO_PARAM;
            break;
        }
        wdata = &pl[2];
        rdlen = pl[2u + wlen];
        flags = pl[3u + wlen];
        if ((uint32_t)plen != (uint32_t)wlen + 4u) {
            status = PROTO_PARAM;
            break;
        }
        if ((rdlen > (uint8_t)(PROTO_MAX_FRAME - 4u)) ||
            (wlen > (uint8_t)(PROTO_MAX_FRAME - 5u))) {
            status = PROTO_PARAM;
            break;
        }

        if (virt_i2c_claimed(addr)) {
            if ((flags & 0x01u) != 0u) {
                status = PROTO_PARAM;
                break;
            }
            r = virt_i2c_write_read(addr, wdata, wlen, g_rxbuf, rdlen);
            status = status_from_i2c(r);
            if (status == PROTO_OK) {
                memcpy(resp, g_rxbuf, rdlen);
                rlen = rdlen;
            }
            break;
        }

        if ((flags & 0x01u) != 0u) {
            g_txbuf[0] = (uint8_t)(addr << 1);
            memcpy(&g_txbuf[1], wdata, wlen);
            g_txbuf[wlen + 1u] = i2c_crc8(g_txbuf, (uint32_t)wlen + 1u);
            r = i2c_write_read(addr, &g_txbuf[1], (uint16_t)(wlen + 2u),
                               g_rxbuf, (uint16_t)(rdlen + 1u));
            if (r == I2C_RES_OK) {
                g_txbuf[0] = (uint8_t)((addr << 1) | 1u);
                memcpy(&g_txbuf[1], g_rxbuf, rdlen);
                if (i2c_crc8(g_txbuf, (uint32_t)rdlen + 1u) != g_rxbuf[rdlen]) {
                    r = I2C_RES_NAK;
                }
            }
        } else {
            r = i2c_write_read(addr, wdata, wlen, g_rxbuf, rdlen);
        }
        status = status_from_i2c(r);
        if (status == PROTO_OK) {
            memcpy(resp, g_rxbuf, rdlen);
            rlen = rdlen;
        }
        break;
    }

    case CMD_REBOOT_DFU: {
        uint32_t m;
        if (plen != 4u) {
            status = PROTO_PARAM;
            break;
        }
        m = (uint32_t)pl[0] | ((uint32_t)pl[1] << 8)
          | ((uint32_t)pl[2] << 16) | ((uint32_t)pl[3] << 24);
        if (m != BOOT_MAGIC) {
            status = PROTO_PARAM;
            break;
        }
        p->reboot_dfu = 1u;
        p->reset_pending = 1u;
        break;
    }

    case CMD_MODE: {
        if ((plen != 2u) || (pl[0] > BRIDGE_MODE_CP2112) || (pl[1] > 1u)) {
            status = PROTO_PARAM;
            break;
        }
        p->new_mode = pl[0];
        p->mode_persist = pl[1];
        p->reset_pending = 1u;
        break;
    }

    case CMD_HOLD_DFU: {
        if ((plen != 1u) || (pl[0] > 1u)) {
            status = PROTO_PARAM;
            break;
        }
        p->hold_dfu = pl[0];
        p->hold_changed = 1u;
        break;
    }

    case CMD_SMBUS: {
        uint16_t smb_len = 0u;
        i2c_result_t r;

        if ((plen < 3u) || (pl[0] >= 0x80u) || ((pl[2] & ~0x01u) != 0u) ||
            (pl[1] >= (uint8_t)SMBUS_TYPE_MAX)) {
            status = PROTO_PARAM;
            break;
        }
        r = smbus_xfer(pl[0], pl[1], &pl[3], (uint16_t)(plen - 3u),
                       resp, &smb_len, (pl[2] & 0x01u) != 0u);
        status = status_from_i2c(r);
        if ((status == PROTO_OK) && (smb_len <= sizeof(resp))) {
            rlen = smb_len;
        }
        break;
    }

    default:
        status = PROTO_PARAM;
        break;
    }

    return build_response(out, outcap, status, resp, rlen);
}

void protocol_init(protocol_t *p, uint8_t mode, uint32_t speed_hz)
{
    memset(p, 0, sizeof(*p));
    p->mode = mode;
    p->speed_hz = speed_hz;
    p->state = ST_SYNC;
}

/* Извлекает один кадр из потока; возвращает 1, если кадр готов. */
static int parser_step(protocol_t *p, uint8_t byte)
{
    switch (p->state) {
    case ST_SYNC:
        if (byte == PROTO_REQ_SYNC) {
            p->state = ST_LEN;
        }
        return 0;

    case ST_LEN:
        if (byte == 0u) {
            p->state = ST_SYNC;
            return 0;
        }
        p->rx_need = byte;
        p->rx_len = 0u;
        p->state = ST_BODY;
        return 0;

    case ST_BODY:
    default:
        p->rx[p->rx_len++] = byte;
        if (p->rx_len >= p->rx_need) {
            p->state = ST_SYNC;
            return 1;
        }
        return 0;
    }
}

uint32_t protocol_feed(protocol_t *p, const uint8_t *in, uint32_t inlen,
                       uint8_t *out, uint32_t outcap)
{
    uint32_t used = 0u;
    uint32_t i;

    for (i = 0u; i < inlen; i++) {
        if (parser_step(p, in[i])) {
            uint32_t n = handle_frame(p, p->rx, p->rx_len,
                                      &out[used], outcap - used);
            used += n;
            if (used >= outcap) {
                break;
            }
        }
    }
    return used;
}