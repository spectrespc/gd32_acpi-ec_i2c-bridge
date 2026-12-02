#ifndef BRIDGE_PROTOCOL_H
#define BRIDGE_PROTOCOL_H

#include <stdint.h>

#define PROTO_REQ_SYNC   0xA5u
#define PROTO_RESP_SYNC  0x5Au

#define PROTO_OK         0x00u
#define PROTO_NACK       0x01u
#define PROTO_TIMEOUT    0x02u
#define PROTO_ARB_LOST   0x03u
#define PROTO_PARAM      0x04u
#define PROTO_BUSY       0x05u

#define CMD_INFO         0x01u
#define CMD_SET_SPEED    0x02u
#define CMD_WRITE        0x03u
#define CMD_READ         0x04u
#define CMD_WRITE_READ   0x05u
#define CMD_REBOOT_DFU   0x06u
#define CMD_MODE         0x07u
#define CMD_HOLD_DFU     0x08u
#define CMD_SMBUS        0x09u

#define PROTO_MAX_FRAME  255u

typedef struct {
    uint8_t  mode;
    uint32_t speed_hz;

    /* Отложенные действия, выполняются в main после отправки ответа. */
    uint8_t  reset_pending;
    uint8_t  reboot_dfu;
    uint8_t  new_mode;
    uint8_t  mode_persist;
    uint8_t  hold_dfu;
    uint8_t  hold_changed;

    /* Парсер потока. */
    uint8_t  rx[PROTO_MAX_FRAME];
    uint16_t rx_len;
    uint16_t rx_need;
    uint8_t  state;
} protocol_t;

void protocol_init(protocol_t *p, uint8_t mode, uint32_t speed_hz);

/* Разбирает входной поток; дописывает кадры ответов в out.
 * Возвращает число байт в out. */
uint32_t protocol_feed(protocol_t *p, const uint8_t *in, uint32_t inlen,
                       uint8_t *out, uint32_t outcap);

#endif /* BRIDGE_PROTOCOL_H */