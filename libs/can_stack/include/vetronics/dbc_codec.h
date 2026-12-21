#ifndef VETRONICS_DBC_CODEC_H
#define VETRONICS_DBC_CODEC_H

#include "vetronics/can_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VET_DBC_MAX_MESSAGES       32U
#define VET_DBC_MAX_SIGNALS_PER_MSG 16U
#define VET_DBC_NAME_MAX_LEN       40U
#define VET_DBC_UNIT_MAX_LEN       16U

typedef struct {
    char name[VET_DBC_NAME_MAX_LEN];
    char unit[VET_DBC_UNIT_MAX_LEN];
    uint8_t start_bit;
    uint8_t length;
    bool is_little_endian; /* true: Intel (@1), false: Motorola (@0) */
    bool is_signed;        /* true: (-), false: (+) */
    double scale;
    double offset;
    double min_val;
    double max_val;
} vet_dbc_signal_t;

typedef struct {
    uint32_t id;
    bool is_extended;
    uint8_t dlc;
    char name[VET_DBC_NAME_MAX_LEN];
    char transmitter[VET_DBC_NAME_MAX_LEN];
    size_t signal_count;
    vet_dbc_signal_t signals[VET_DBC_MAX_SIGNALS_PER_MSG];
} vet_dbc_message_t;

typedef struct {
    size_t message_count;
    vet_dbc_message_t messages[VET_DBC_MAX_MESSAGES];
} vet_dbc_db_t;

void vet_dbc_init(vet_dbc_db_t *db);
vet_status_t vet_dbc_parse_buffer(vet_dbc_db_t *db, const char *text, size_t text_len);

const vet_dbc_message_t *vet_dbc_find_message(const vet_dbc_db_t *db, uint32_t can_id, bool is_extended);
const vet_dbc_message_t *vet_dbc_find_message_by_name(const vet_dbc_db_t *db, const char *name);
const vet_dbc_signal_t *vet_dbc_find_signal(const vet_dbc_message_t *msg, const char *signal_name);

vet_status_t vet_dbc_encode_raw(uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, int64_t raw_val);
vet_status_t vet_dbc_decode_raw(const uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, int64_t *raw_out);

vet_status_t vet_dbc_encode_physical(uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, double phys_val);
vet_status_t vet_dbc_decode_physical(const uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, double *phys_out);

#ifdef __cplusplus
}
#endif

#endif /* VETRONICS_DBC_CODEC_H */
