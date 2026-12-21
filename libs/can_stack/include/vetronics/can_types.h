#ifndef VETRONICS_CAN_TYPES_H
#define VETRONICS_CAN_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VET_CAN_MAX_DLC            8U
#define VET_CAN_EXT_ID_MASK        0x1FFFFFFFU
#define VET_CAN_STD_ID_MASK        0x000007FFU
#define VET_DBC_EXT_FLAG_BIT       0x80000000U

typedef enum {
    VET_OK = 0,
    VET_ERR_INVALID_ARG = -1,
    VET_ERR_BUFFER_TOO_SMALL = -2,
    VET_ERR_PARSE = -3,
    VET_ERR_NOT_FOUND = -4,
    VET_ERR_FULL = -5,
    VET_ERR_BUSY = -6,
    VET_ERR_TIMEOUT = -7,
    VET_ERR_SEQUENCE = -8,
    VET_ERR_CRC = -9,
    VET_ERR_SECURITY_LOCKED = -10,
    VET_ERR_STATE = -11
} vet_status_t;

typedef struct {
    uint32_t id;
    uint8_t dlc;
    bool is_extended;
    bool is_rtr;
    uint8_t data[VET_CAN_MAX_DLC];
    uint64_t timestamp_us;
} vet_can_frame_t;

#ifdef __cplusplus
}
#endif

#endif /* VETRONICS_CAN_TYPES_H */
