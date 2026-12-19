/**
 * @file  crc16.h
 * @brief Modbus CRC16 公共实现（Modbus 报文与参数区校验共用）
 */
#ifndef __CRC16_H
#define __CRC16_H

#include <stdint.h>

uint16_t crc16_modbus(const uint8_t *data, uint16_t len);

#endif /* __CRC16_H */
