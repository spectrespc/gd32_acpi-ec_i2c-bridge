#ifndef BRIDGE_SMBUS_H
#define BRIDGE_SMBUS_H

#include <stdint.h>

#include "i2c_engine.h"

#define SMBUS_BLOCK_MAX 32u

/* Типы транзакций SMBus (значение поля type в CMD_SMBUS). */
typedef enum {
    SMBUS_QUICK = 0,
    SMBUS_SEND_BYTE,
    SMBUS_RECEIVE_BYTE,
    SMBUS_WRITE_BYTE,
    SMBUS_READ_BYTE,
    SMBUS_WRITE_WORD,
    SMBUS_READ_WORD,
    SMBUS_BLOCK_WRITE,
    SMBUS_BLOCK_READ,
    SMBUS_PROCESS_CALL,
    SMBUS_BLOCK_PROCESS_CALL,
    SMBUS_TYPE_MAX
} smbus_type_t;

/* Выполняет одну SMBus-транзакцию.
 * req — payload после type (для write-команд: cmd[, count, data...]);
 * resp — буфер результата (до 32 байт), resplen — длина.
 * pec != 0 — SMBus PEC (CRC-8 0x07) с непрерывным расчётом по фазам. */
i2c_result_t smbus_xfer(uint8_t addr7, uint8_t type,
                        const uint8_t *req, uint16_t reqlen,
                        uint8_t *resp, uint16_t *resplen, int pec);

#endif /* BRIDGE_SMBUS_H */