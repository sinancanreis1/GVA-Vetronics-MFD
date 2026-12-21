#include "vetronics/dbc_codec.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void skip_spaces(const char **p) {
    while ((**p == ' ') || (**p == '\t')) {
        (*p)++;
    }
}

static bool copy_token(const char **p, char *dst, size_t dst_size, char stop_char) {
    skip_spaces(p);
    size_t len = 0U;
    while ((**p != '\0') && (**p != ' ') && (**p != '\t') && (**p != '\r') && (**p != '\n') && (**p != stop_char)) {
        if ((len + 1U) < dst_size) {
            dst[len] = **p;
            len++;
        }
        (*p)++;
    }
    dst[len] = '\0';
    return len > 0U;
}

static bool parse_u64(const char **p, uint64_t *out) {
    skip_spaces(p);
    if (!isdigit((unsigned char)**p)) {
        return false;
    }
    char *endptr = NULL;
    unsigned long long val = strtoull(*p, &endptr, 10);
    if (endptr == *p) {
        return false;
    }
    *out = (uint64_t)val;
    *p = endptr;
    return true;
}

static bool parse_double(const char **p, double *out) {
    skip_spaces(p);
    char *endptr = NULL;
    double val = strtod(*p, &endptr);
    if (endptr == *p) {
        return false;
    }
    *out = val;
    *p = endptr;
    return true;
}

void vet_dbc_init(vet_dbc_db_t *db) {
    if (db == NULL) {
        return;
    }
    memset(db, 0, sizeof(*db));
}

static vet_status_t parse_bo_line(vet_dbc_db_t *db, const char *line) {
    if (db->message_count >= VET_DBC_MAX_MESSAGES) {
        return VET_ERR_FULL;
    }

    const char *p = line + 3; /* after "BO_" */
    uint64_t raw_id = 0U;
    uint64_t dlc = 0U;
    vet_dbc_message_t msg;
    memset(&msg, 0, sizeof(msg));

    if (!parse_u64(&p, &raw_id)) {
        return VET_ERR_PARSE;
    }
    if (!copy_token(&p, msg.name, sizeof(msg.name), ':')) {
        return VET_ERR_PARSE;
    }
    skip_spaces(&p);
    if (*p != ':') {
        return VET_ERR_PARSE;
    }
    p++;
    if (!parse_u64(&p, &dlc) || (dlc > VET_CAN_MAX_DLC)) {
        return VET_ERR_PARSE;
    }
    (void)copy_token(&p, msg.transmitter, sizeof(msg.transmitter), '\0');

    if ((raw_id & (uint64_t)VET_DBC_EXT_FLAG_BIT) != 0U) {
        msg.is_extended = true;
        msg.id = (uint32_t)(raw_id & (uint64_t)VET_CAN_EXT_ID_MASK);
    } else {
        msg.is_extended = false;
        msg.id = (uint32_t)(raw_id & (uint64_t)VET_CAN_STD_ID_MASK);
    }
    msg.dlc = (uint8_t)dlc;

    db->messages[db->message_count] = msg;
    db->message_count++;
    return VET_OK;
}

static vet_status_t parse_sg_line(vet_dbc_message_t *msg, const char *line) {
    if (msg->signal_count >= VET_DBC_MAX_SIGNALS_PER_MSG) {
        return VET_ERR_FULL;
    }

    const char *p = line + 3; /* after "SG_" */
    vet_dbc_signal_t sig;
    memset(&sig, 0, sizeof(sig));

    if (!copy_token(&p, sig.name, sizeof(sig.name), ':')) {
        return VET_ERR_PARSE;
    }
    skip_spaces(&p);
    if (*p != ':') {
        return VET_ERR_PARSE;
    }
    p++;

    uint64_t start_bit = 0U;
    uint64_t length = 0U;
    if (!parse_u64(&p, &start_bit) || (*p != '|')) {
        return VET_ERR_PARSE;
    }
    p++;
    if (!parse_u64(&p, &length) || (*p != '@')) {
        return VET_ERR_PARSE;
    }
    p++;

    if ((*p != '0') && (*p != '1')) {
        return VET_ERR_PARSE;
    }
    sig.is_little_endian = (*p == '1');
    p++;

    if ((*p != '+') && (*p != '-')) {
        return VET_ERR_PARSE;
    }
    sig.is_signed = (*p == '-');
    p++;

    if ((start_bit >= 64U) || (length == 0U) || (length > 64U)) {
        return VET_ERR_PARSE;
    }
    sig.start_bit = (uint8_t)start_bit;
    sig.length = (uint8_t)length;

    skip_spaces(&p);
    if (*p != '(') {
        return VET_ERR_PARSE;
    }
    p++;
    if (!parse_double(&p, &sig.scale)) {
        return VET_ERR_PARSE;
    }
    skip_spaces(&p);
    if (*p != ',') {
        return VET_ERR_PARSE;
    }
    p++;
    if (!parse_double(&p, &sig.offset)) {
        return VET_ERR_PARSE;
    }
    skip_spaces(&p);
    if (*p != ')') {
        return VET_ERR_PARSE;
    }
    p++;

    skip_spaces(&p);
    if (*p != '[') {
        return VET_ERR_PARSE;
    }
    p++;
    if (!parse_double(&p, &sig.min_val)) {
        return VET_ERR_PARSE;
    }
    skip_spaces(&p);
    if (*p != '|') {
        return VET_ERR_PARSE;
    }
    p++;
    if (!parse_double(&p, &sig.max_val)) {
        return VET_ERR_PARSE;
    }
    skip_spaces(&p);
    if (*p != ']') {
        return VET_ERR_PARSE;
    }
    p++;

    skip_spaces(&p);
    if (*p == '"') {
        p++;
        size_t ulen = 0U;
        while ((*p != '\0') && (*p != '"') && (*p != '\n') && (*p != '\r')) {
            if ((ulen + 1U) < sizeof(sig.unit)) {
                sig.unit[ulen] = *p;
                ulen++;
            }
            p++;
        }
        sig.unit[ulen] = '\0';
    }

    msg->signals[msg->signal_count] = sig;
    msg->signal_count++;
    return VET_OK;
}

vet_status_t vet_dbc_parse_buffer(vet_dbc_db_t *db, const char *text, size_t text_len) {
    if ((db == NULL) || (text == NULL)) {
        return VET_ERR_INVALID_ARG;
    }

    vet_dbc_init(db);

    char line_buf[256];
    size_t pos = 0U;
    vet_dbc_message_t *current_msg = NULL;

    while (pos < text_len) {
        size_t line_len = 0U;
        while ((pos < text_len) && (text[pos] != '\n')) {
            if ((text[pos] != '\r') && ((line_len + 1U) < sizeof(line_buf))) {
                line_buf[line_len] = text[pos];
                line_len++;
            }
            pos++;
        }
        if ((pos < text_len) && (text[pos] == '\n')) {
            pos++;
        }
        line_buf[line_len] = '\0';

        const char *trimmed = line_buf;
        skip_spaces(&trimmed);

        if ((strncmp(trimmed, "BO_ ", 4U) == 0)) {
            vet_status_t st = parse_bo_line(db, trimmed);
            if (st != VET_OK) {
                return st;
            }
            current_msg = &db->messages[db->message_count - 1U];
        } else if ((strncmp(trimmed, "SG_ ", 4U) == 0) && (current_msg != NULL)) {
            vet_status_t st = parse_sg_line(current_msg, trimmed);
            if (st != VET_OK) {
                return st;
            }
        }
    }

    return VET_OK;
}

const vet_dbc_message_t *vet_dbc_find_message(const vet_dbc_db_t *db, uint32_t can_id, bool is_extended) {
    if (db == NULL) {
        return NULL;
    }
    for (size_t i = 0U; i < db->message_count; ++i) {
        if ((db->messages[i].id == can_id) && (db->messages[i].is_extended == is_extended)) {
            return &db->messages[i];
        }
    }
    return NULL;
}

const vet_dbc_message_t *vet_dbc_find_message_by_name(const vet_dbc_db_t *db, const char *name) {
    if ((db == NULL) || (name == NULL)) {
        return NULL;
    }
    for (size_t i = 0U; i < db->message_count; ++i) {
        if (strcmp(db->messages[i].name, name) == 0) {
            return &db->messages[i];
        }
    }
    return NULL;
}

const vet_dbc_signal_t *vet_dbc_find_signal(const vet_dbc_message_t *msg, const char *signal_name) {
    if ((msg == NULL) || (signal_name == NULL)) {
        return NULL;
    }
    for (size_t i = 0U; i < msg->signal_count; ++i) {
        if (strcmp(msg->signals[i].name, signal_name) == 0) {
            return &msg->signals[i];
        }
    }
    return NULL;
}

vet_status_t vet_dbc_encode_raw(uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, int64_t raw_val) {
    if ((data == NULL) || (sig == NULL) || (sig->length == 0U) || (sig->length > 64U)) {
        return VET_ERR_INVALID_ARG;
    }

    uint64_t uval = (uint64_t)raw_val;

    if (sig->is_little_endian) {
        if (((uint16_t)sig->start_bit + (uint16_t)sig->length) > 64U) {
            return VET_ERR_INVALID_ARG;
        }
        for (uint8_t i = 0U; i < sig->length; ++i) {
            uint8_t bit_pos = (uint8_t)(sig->start_bit + i);
            uint8_t byte_idx = (uint8_t)(bit_pos / 8U);
            uint8_t bit_idx = (uint8_t)(bit_pos % 8U);
            uint8_t bit_val = (uint8_t)((uval >> i) & 1U);
            if (bit_val != 0U) {
                data[byte_idx] = (uint8_t)(data[byte_idx] | (uint8_t)(1U << bit_idx));
            } else {
                data[byte_idx] = (uint8_t)(data[byte_idx] & (uint8_t)(~(1U << bit_idx)));
            }
        }
    } else {
        /* Motorola (@0) DBC sawtooth numbering: start_bit is MSB, walk down to LSB */
        uint8_t byte_idx = (uint8_t)(sig->start_bit / 8U);
        uint8_t bit_idx = (uint8_t)(sig->start_bit % 8U);
        for (uint8_t step = 0U; step < sig->length; ++step) {
            if (byte_idx >= VET_CAN_MAX_DLC) {
                return VET_ERR_INVALID_ARG;
            }
            uint8_t src_bit = (uint8_t)(sig->length - 1U - step);
            uint8_t bit_val = (uint8_t)((uval >> src_bit) & 1U);
            if (bit_val != 0U) {
                data[byte_idx] = (uint8_t)(data[byte_idx] | (uint8_t)(1U << bit_idx));
            } else {
                data[byte_idx] = (uint8_t)(data[byte_idx] & (uint8_t)(~(1U << bit_idx)));
            }
            if (bit_idx == 0U) {
                byte_idx++;
                bit_idx = 7U;
            } else {
                bit_idx--;
            }
        }
    }

    return VET_OK;
}

vet_status_t vet_dbc_decode_raw(const uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, int64_t *raw_out) {
    if ((data == NULL) || (sig == NULL) || (raw_out == NULL) || (sig->length == 0U) || (sig->length > 64U)) {
        return VET_ERR_INVALID_ARG;
    }

    uint64_t uval = 0U;

    if (sig->is_little_endian) {
        if (((uint16_t)sig->start_bit + (uint16_t)sig->length) > 64U) {
            return VET_ERR_INVALID_ARG;
        }
        for (uint8_t i = 0U; i < sig->length; ++i) {
            uint8_t bit_pos = (uint8_t)(sig->start_bit + i);
            uint8_t byte_idx = (uint8_t)(bit_pos / 8U);
            uint8_t bit_idx = (uint8_t)(bit_pos % 8U);
            uint64_t bit_val = (uint64_t)((data[byte_idx] >> bit_idx) & 1U);
            uval |= (bit_val << i);
        }
    } else {
        uint8_t byte_idx = (uint8_t)(sig->start_bit / 8U);
        uint8_t bit_idx = (uint8_t)(sig->start_bit % 8U);
        for (uint8_t step = 0U; step < sig->length; ++step) {
            if (byte_idx >= VET_CAN_MAX_DLC) {
                return VET_ERR_INVALID_ARG;
            }
            uint64_t bit_val = (uint64_t)((data[byte_idx] >> bit_idx) & 1U);
            uint8_t dst_bit = (uint8_t)(sig->length - 1U - step);
            uval |= (bit_val << dst_bit);
            if (bit_idx == 0U) {
                byte_idx++;
                bit_idx = 7U;
            } else {
                bit_idx--;
            }
        }
    }

    if (sig->is_signed && (sig->length < 64U)) {
        uint64_t sign_bit = (uint64_t)1U << (sig->length - 1U);
        if ((uval & sign_bit) != 0U) {
            uint64_t ext_mask = ~(((uint64_t)1U << sig->length) - 1U);
            uval |= ext_mask;
        }
    }

    *raw_out = (int64_t)uval;
    return VET_OK;
}

vet_status_t vet_dbc_encode_physical(uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, double phys_val) {
    if ((data == NULL) || (sig == NULL) || (sig->scale == 0.0)) {
        return VET_ERR_INVALID_ARG;
    }

    double clamped = phys_val;
    if (sig->max_val > sig->min_val) {
        if (clamped < sig->min_val) {
            clamped = sig->min_val;
        }
        if (clamped > sig->max_val) {
            clamped = sig->max_val;
        }
    }

    double scaled = (clamped - sig->offset) / sig->scale;
    int64_t raw = (int64_t)llround(scaled);
    return vet_dbc_encode_raw(data, sig, raw);
}

vet_status_t vet_dbc_decode_physical(const uint8_t data[VET_CAN_MAX_DLC], const vet_dbc_signal_t *sig, double *phys_out) {
    if ((data == NULL) || (sig == NULL) || (phys_out == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    int64_t raw = 0;
    vet_status_t st = vet_dbc_decode_raw(data, sig, &raw);
    if (st != VET_OK) {
        return st;
    }
    *phys_out = ((double)raw * sig->scale) + sig->offset;
    return VET_OK;
}
