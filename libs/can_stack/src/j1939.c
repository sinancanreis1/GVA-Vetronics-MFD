#include "vetronics/j1939.h"

#include <math.h>
#include <string.h>

static uint8_t clamp_u8(int32_t v) {
    if (v < 0) {
        return 0U;
    }
    if (v > 255) {
        return 255U;
    }
    return (uint8_t)v;
}

static uint16_t clamp_u16(int64_t v) {
    if (v < 0) {
        return 0U;
    }
    if (v > 65535) {
        return 65535U;
    }
    return (uint16_t)v;
}

static void init_j1939_frame(vet_can_frame_t *frame, uint8_t priority, uint32_t pgn, uint8_t da, uint8_t sa) {
    memset(frame, 0, sizeof(*frame));
    frame->id = vet_j1939_pack_id(priority, pgn, da, sa);
    frame->dlc = VET_CAN_MAX_DLC;
    frame->is_extended = true;
    frame->is_rtr = false;
    memset(frame->data, 0xFF, sizeof(frame->data));
}

uint32_t vet_j1939_pack_id(uint8_t priority, uint32_t pgn, uint8_t da, uint8_t sa) {
    uint32_t prio = ((uint32_t)(priority & 0x07U)) << 26U;
    uint32_t dp = ((pgn >> 16U) & 0x01U) << 24U;
    uint32_t pf = (pgn >> 8U) & 0xFFU;
    uint32_t ps = (pf < 240U) ? (uint32_t)da : (pgn & 0xFFU);
    return prio | dp | (pf << 16U) | (ps << 8U) | (uint32_t)sa;
}

vet_j1939_id_t vet_j1939_unpack_id(uint32_t can_id) {
    vet_j1939_id_t info;
    info.priority = (uint8_t)((can_id >> 26U) & 0x07U);
    info.data_page = (uint8_t)((can_id >> 24U) & 0x01U);
    info.pf = (uint8_t)((can_id >> 16U) & 0xFFU);
    info.ps = (uint8_t)((can_id >> 8U) & 0xFFU);
    info.sa = (uint8_t)(can_id & 0xFFU);
    if (info.pf < 240U) {
        info.pgn = ((uint32_t)info.data_page << 16U) | ((uint32_t)info.pf << 8U);
    } else {
        info.pgn = ((uint32_t)info.data_page << 16U) | ((uint32_t)info.pf << 8U) | (uint32_t)info.ps;
    }
    return info;
}

vet_status_t vet_j1939_encode_eec1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_eec1_t *msg) {
    if ((frame == NULL) || (msg == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 3U, VET_J1939_PGN_EEC1, 0U, sa);
    uint16_t raw_rpm = clamp_u16(llround(msg->engine_rpm * 8.0));
    frame->data[0] = (uint8_t)(0xF0U | (msg->torque_mode & 0x0FU));
    frame->data[1] = clamp_u8((int32_t)msg->driver_demand_pct + 125);
    frame->data[2] = clamp_u8((int32_t)msg->actual_torque_pct + 125);
    frame->data[3] = (uint8_t)(raw_rpm & 0xFFU);
    frame->data[4] = (uint8_t)((raw_rpm >> 8U) & 0xFFU);
    return VET_OK;
}

vet_status_t vet_j1939_decode_eec1(const vet_can_frame_t *frame, vet_j1939_eec1_t *msg) {
    if ((frame == NULL) || (msg == NULL) || (frame->dlc < 5U)) {
        return VET_ERR_INVALID_ARG;
    }
    uint16_t raw_rpm = (uint16_t)((uint16_t)frame->data[3] | ((uint16_t)frame->data[4] << 8U));
    msg->torque_mode = (uint8_t)(frame->data[0] & 0x0FU);
    msg->driver_demand_pct = (int16_t)((int32_t)frame->data[1] - 125);
    msg->actual_torque_pct = (int16_t)((int32_t)frame->data[2] - 125);
    msg->engine_rpm = (double)raw_rpm * 0.125;
    return VET_OK;
}

vet_status_t vet_j1939_encode_etc2(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_etc2_t *msg) {
    if ((frame == NULL) || (msg == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 6U, VET_J1939_PGN_ETC2, 0U, sa);
    uint16_t raw_ratio = clamp_u16(llround(msg->actual_gear_ratio * 1000.0));
    frame->data[0] = clamp_u8((int32_t)msg->selected_gear + 125);
    frame->data[1] = (uint8_t)(raw_ratio & 0xFFU);
    frame->data[2] = (uint8_t)((raw_ratio >> 8U) & 0xFFU);
    frame->data[3] = clamp_u8((int32_t)msg->current_gear + 125);
    return VET_OK;
}

vet_status_t vet_j1939_decode_etc2(const vet_can_frame_t *frame, vet_j1939_etc2_t *msg) {
    if ((frame == NULL) || (msg == NULL) || (frame->dlc < 4U)) {
        return VET_ERR_INVALID_ARG;
    }
    uint16_t raw_ratio = (uint16_t)((uint16_t)frame->data[1] | ((uint16_t)frame->data[2] << 8U));
    msg->selected_gear = (int8_t)((int32_t)frame->data[0] - 125);
    msg->actual_gear_ratio = (double)raw_ratio * 0.001;
    msg->current_gear = (int8_t)((int32_t)frame->data[3] - 125);
    return VET_OK;
}

vet_status_t vet_j1939_encode_et1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_et1_t *msg) {
    if ((frame == NULL) || (msg == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 6U, VET_J1939_PGN_ET1, 0U, sa);
    uint16_t raw_oil = clamp_u16(llround((msg->oil_temp_c + 273.0) * 32.0));
    frame->data[0] = clamp_u8((int32_t)msg->coolant_temp_c + 40);
    frame->data[1] = clamp_u8((int32_t)msg->fuel_temp_c + 40);
    frame->data[2] = (uint8_t)(raw_oil & 0xFFU);
    frame->data[3] = (uint8_t)((raw_oil >> 8U) & 0xFFU);
    return VET_OK;
}

vet_status_t vet_j1939_decode_et1(const vet_can_frame_t *frame, vet_j1939_et1_t *msg) {
    if ((frame == NULL) || (msg == NULL) || (frame->dlc < 4U)) {
        return VET_ERR_INVALID_ARG;
    }
    uint16_t raw_oil = (uint16_t)((uint16_t)frame->data[2] | ((uint16_t)frame->data[3] << 8U));
    msg->coolant_temp_c = (int16_t)((int32_t)frame->data[0] - 40);
    msg->fuel_temp_c = (int16_t)((int32_t)frame->data[1] - 40);
    msg->oil_temp_c = ((double)raw_oil * 0.03125) - 273.0;
    return VET_OK;
}

vet_status_t vet_j1939_encode_eflp1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_eflp1_t *msg) {
    if ((frame == NULL) || (msg == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 6U, VET_J1939_PGN_EFL_P1, 0U, sa);
    frame->data[0] = clamp_u8((int32_t)(msg->fuel_pressure_kpa / 4U));
    frame->data[3] = clamp_u8((int32_t)(msg->oil_pressure_kpa / 4U));
    frame->data[7] = clamp_u8((int32_t)llround(msg->coolant_level_pct / 0.4));
    return VET_OK;
}

vet_status_t vet_j1939_decode_eflp1(const vet_can_frame_t *frame, vet_j1939_eflp1_t *msg) {
    if ((frame == NULL) || (msg == NULL) || (frame->dlc < 8U)) {
        return VET_ERR_INVALID_ARG;
    }
    msg->fuel_pressure_kpa = (uint16_t)((uint16_t)frame->data[0] * 4U);
    msg->oil_pressure_kpa = (uint16_t)((uint16_t)frame->data[3] * 4U);
    msg->coolant_level_pct = (double)frame->data[7] * 0.4;
    return VET_OK;
}

vet_status_t vet_j1939_encode_ccvs(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_ccvs_t *msg) {
    if ((frame == NULL) || (msg == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 6U, VET_J1939_PGN_CCVS, 0U, sa);
    uint16_t raw_speed = clamp_u16(llround(msg->wheel_speed_kmh * 256.0));
    frame->data[1] = (uint8_t)(raw_speed & 0xFFU);
    frame->data[2] = (uint8_t)((raw_speed >> 8U) & 0xFFU);
    frame->data[3] = (uint8_t)(0xC3U |
                               (uint8_t)((msg->parking_brake & 0x03U) << 2U) |
                               (uint8_t)((msg->brake_switch & 0x03U) << 4U));
    return VET_OK;
}

vet_status_t vet_j1939_decode_ccvs(const vet_can_frame_t *frame, vet_j1939_ccvs_t *msg) {
    if ((frame == NULL) || (msg == NULL) || (frame->dlc < 4U)) {
        return VET_ERR_INVALID_ARG;
    }
    uint16_t raw_speed = (uint16_t)((uint16_t)frame->data[1] | ((uint16_t)frame->data[2] << 8U));
    msg->wheel_speed_kmh = (double)raw_speed / 256.0;
    msg->parking_brake = (uint8_t)((frame->data[3] >> 2U) & 0x03U);
    msg->brake_switch = (uint8_t)((frame->data[3] >> 4U) & 0x03U);
    return VET_OK;
}

vet_status_t vet_j1939_encode_vep1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_vep1_t *msg) {
    if ((frame == NULL) || (msg == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 6U, VET_J1939_PGN_VEP1, 0U, sa);
    uint16_t raw_alt = clamp_u16(llround(msg->alternator_voltage_v / 0.05));
    uint16_t raw_bat = clamp_u16(llround(msg->battery_voltage_v / 0.05));
    frame->data[0] = clamp_u8((int32_t)msg->net_battery_current_a + 125);
    frame->data[2] = (uint8_t)(raw_alt & 0xFFU);
    frame->data[3] = (uint8_t)((raw_alt >> 8U) & 0xFFU);
    frame->data[4] = (uint8_t)(raw_bat & 0xFFU);
    frame->data[5] = (uint8_t)((raw_bat >> 8U) & 0xFFU);
    return VET_OK;
}

vet_status_t vet_j1939_decode_vep1(const vet_can_frame_t *frame, vet_j1939_vep1_t *msg) {
    if ((frame == NULL) || (msg == NULL) || (frame->dlc < 6U)) {
        return VET_ERR_INVALID_ARG;
    }
    uint16_t raw_alt = (uint16_t)((uint16_t)frame->data[2] | ((uint16_t)frame->data[3] << 8U));
    uint16_t raw_bat = (uint16_t)((uint16_t)frame->data[4] | ((uint16_t)frame->data[5] << 8U));
    msg->net_battery_current_a = (int16_t)((int32_t)frame->data[0] - 125);
    msg->alternator_voltage_v = (double)raw_alt * 0.05;
    msg->battery_voltage_v = (double)raw_bat * 0.05;
    return VET_OK;
}

vet_status_t vet_j1939_encode_dm1_payload(const vet_j1939_dm1_t *dm1, uint8_t *buf, size_t buf_cap, size_t *out_len) {
    if ((dm1 == NULL) || (buf == NULL) || (out_len == NULL) || (dm1->dtc_count > VET_J1939_DM1_MAX_DTCS)) {
        return VET_ERR_INVALID_ARG;
    }

    size_t needed = (dm1->dtc_count == 0U) ? 8U : (2U + (4U * dm1->dtc_count));
    if (dm1->dtc_count == 1U) {
        needed = 8U; /* Single DTC DM1 pads bytes 6..7 with 0xFF */
    }
    if (buf_cap < needed) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }

    buf[0] = (uint8_t)(((dm1->mil_lamp & 0x03U) << 6U) |
                       ((dm1->red_stop_lamp & 0x03U) << 4U) |
                       ((dm1->amber_warn_lamp & 0x03U) << 2U) |
                       (dm1->protect_lamp & 0x03U));
    buf[1] = 0xFFU; /* Flash lamp status: not flashing / unavailable */

    if (dm1->dtc_count == 0U) {
        buf[2] = 0x00U;
        buf[3] = 0x00U;
        buf[4] = 0x00U;
        buf[5] = 0x00U;
        buf[6] = 0xFFU;
        buf[7] = 0xFFU;
    } else {
        for (size_t i = 0U; i < dm1->dtc_count; ++i) {
            size_t base = 2U + (4U * i);
            uint32_t spn = dm1->dtcs[i].spn & 0x7FFFFU;
            buf[base + 0U] = (uint8_t)(spn & 0xFFU);
            buf[base + 1U] = (uint8_t)((spn >> 8U) & 0xFFU);
            buf[base + 2U] = (uint8_t)((((spn >> 16U) & 0x07U) << 5U) | (dm1->dtcs[i].fmi & 0x1FU));
            buf[base + 3U] = (uint8_t)(dm1->dtcs[i].oc & 0x7FU); /* CM=0 (version 4) */
        }
        if (dm1->dtc_count == 1U) {
            buf[6] = 0xFFU;
            buf[7] = 0xFFU;
        }
    }

    *out_len = needed;
    return VET_OK;
}

vet_status_t vet_j1939_decode_dm1_payload(const uint8_t *buf, size_t len, vet_j1939_dm1_t *dm1) {
    if ((buf == NULL) || (dm1 == NULL) || (len < 6U)) {
        return VET_ERR_INVALID_ARG;
    }

    memset(dm1, 0, sizeof(*dm1));
    dm1->mil_lamp = (uint8_t)((buf[0] >> 6U) & 0x03U);
    dm1->red_stop_lamp = (uint8_t)((buf[0] >> 4U) & 0x03U);
    dm1->amber_warn_lamp = (uint8_t)((buf[0] >> 2U) & 0x03U);
    dm1->protect_lamp = (uint8_t)(buf[0] & 0x03U);

    size_t possible = (len - 2U) / 4U;
    if (possible > VET_J1939_DM1_MAX_DTCS) {
        possible = VET_J1939_DM1_MAX_DTCS;
    }

    for (size_t i = 0U; i < possible; ++i) {
        size_t base = 2U + (4U * i);
        uint32_t spn = (uint32_t)buf[base + 0U] |
                       ((uint32_t)buf[base + 1U] << 8U) |
                       (((uint32_t)(buf[base + 2U] >> 5U) & 0x07U) << 16U);
        uint8_t fmi = (uint8_t)(buf[base + 2U] & 0x1FU);
        uint8_t oc = (uint8_t)(buf[base + 3U] & 0x7FU);

        /* Skip empty / padding slots */
        if ((spn == 0U) && (fmi == 0U) && (oc == 0U)) {
            continue;
        }
        if ((buf[base + 0U] == 0xFFU) && (buf[base + 1U] == 0xFFU) &&
            (buf[base + 2U] == 0xFFU) && (buf[base + 3U] == 0xFFU)) {
            continue;
        }

        dm1->dtcs[dm1->dtc_count].spn = spn;
        dm1->dtcs[dm1->dtc_count].fmi = fmi;
        dm1->dtcs[dm1->dtc_count].oc = oc;
        dm1->dtc_count++;
    }

    return VET_OK;
}

vet_status_t vet_j1939_encode_dm1_single(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_dm1_t *dm1) {
    if ((frame == NULL) || (dm1 == NULL) || (dm1->dtc_count > 1U)) {
        return VET_ERR_INVALID_ARG;
    }
    init_j1939_frame(frame, 6U, VET_J1939_PGN_DM1, 0U, sa);
    size_t out_len = 0U;
    return vet_j1939_encode_dm1_payload(dm1, frame->data, sizeof(frame->data), &out_len);
}

void vet_j1939_bam_tx_init(vet_j1939_bam_tx_t *tx) {
    if (tx == NULL) {
        return;
    }
    memset(tx, 0, sizeof(*tx));
}

vet_status_t vet_j1939_bam_tx_start(vet_j1939_bam_tx_t *tx,
                                    uint8_t sa,
                                    uint32_t target_pgn,
                                    const uint8_t *payload,
                                    uint16_t payload_len) {
    if ((tx == NULL) || (payload == NULL) || (payload_len < 9U) || (payload_len > VET_J1939_BAM_MAX_BYTES)) {
        return VET_ERR_INVALID_ARG;
    }
    vet_j1939_bam_tx_init(tx);
    tx->active = true;
    tx->cm_sent = false;
    tx->sa = sa;
    tx->priority = 7U;
    tx->target_pgn = target_pgn;
    tx->total_len = payload_len;
    tx->total_packets = (uint8_t)((payload_len + 6U) / 7U);
    tx->next_seq = 1U;
    memcpy(tx->payload, payload, payload_len);
    return VET_OK;
}

vet_status_t vet_j1939_bam_tx_next_frame(vet_j1939_bam_tx_t *tx,
                                         vet_can_frame_t *frame_out,
                                         bool *has_frame_out) {
    if ((tx == NULL) || (frame_out == NULL) || (has_frame_out == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    if (!tx->active) {
        *has_frame_out = false;
        return VET_OK;
    }

    if (!tx->cm_sent) {
        init_j1939_frame(frame_out, tx->priority, VET_J1939_PGN_TP_CM, VET_J1939_DA_GLOBAL, tx->sa);
        frame_out->data[0] = VET_J1939_TPCM_BAM;
        frame_out->data[1] = (uint8_t)(tx->total_len & 0xFFU);
        frame_out->data[2] = (uint8_t)((tx->total_len >> 8U) & 0xFFU);
        frame_out->data[3] = tx->total_packets;
        frame_out->data[4] = 0xFFU;
        frame_out->data[5] = (uint8_t)(tx->target_pgn & 0xFFU);
        frame_out->data[6] = (uint8_t)((tx->target_pgn >> 8U) & 0xFFU);
        frame_out->data[7] = (uint8_t)((tx->target_pgn >> 16U) & 0xFFU);
        tx->cm_sent = true;
        *has_frame_out = true;
        return VET_OK;
    }

    init_j1939_frame(frame_out, tx->priority, VET_J1939_PGN_TP_DT, VET_J1939_DA_GLOBAL, tx->sa);
    frame_out->data[0] = tx->next_seq;
    size_t offset = (size_t)(tx->next_seq - 1U) * 7U;
    for (size_t i = 0U; i < 7U; ++i) {
        if ((offset + i) < tx->total_len) {
            frame_out->data[1U + i] = tx->payload[offset + i];
        } else {
            frame_out->data[1U + i] = 0xFFU;
        }
    }

    if (tx->next_seq >= tx->total_packets) {
        tx->active = false;
    } else {
        tx->next_seq++;
    }
    *has_frame_out = true;
    return VET_OK;
}

void vet_j1939_bam_rx_init(vet_j1939_bam_rx_t *rx) {
    if (rx == NULL) {
        return;
    }
    memset(rx, 0, sizeof(*rx));
}

vet_status_t vet_j1939_bam_rx_feed(vet_j1939_bam_rx_t *rx,
                                   const vet_can_frame_t *frame,
                                   uint64_t now_us,
                                   bool *complete_out) {
    if ((rx == NULL) || (frame == NULL) || (complete_out == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    *complete_out = false;

    if (!frame->is_extended || (frame->dlc < 8U)) {
        return VET_ERR_INVALID_ARG;
    }

    vet_j1939_id_t id = vet_j1939_unpack_id(frame->id);

    if (id.pgn == VET_J1939_PGN_TP_CM) {
        if ((frame->data[0] != VET_J1939_TPCM_BAM) || (id.ps != VET_J1939_DA_GLOBAL)) {
            return VET_OK;
        }
        uint16_t total_len = (uint16_t)((uint16_t)frame->data[1] | ((uint16_t)frame->data[2] << 8U));
        uint8_t total_packets = frame->data[3];
        if ((total_len < 9U) || (total_len > VET_J1939_BAM_MAX_BYTES) ||
            (total_packets == 0U) || (total_packets != (uint8_t)((total_len + 6U) / 7U))) {
            vet_j1939_bam_rx_init(rx);
            return VET_ERR_PARSE;
        }

        vet_j1939_bam_rx_init(rx);
        rx->active = true;
        rx->sa = id.sa;
        rx->total_len = total_len;
        rx->total_packets = total_packets;
        rx->next_seq = 1U;
        rx->last_rx_us = now_us;
        rx->target_pgn = (uint32_t)frame->data[5] |
                         ((uint32_t)frame->data[6] << 8U) |
                         ((uint32_t)frame->data[7] << 16U);
        return VET_OK;
    }

    if (id.pgn == VET_J1939_PGN_TP_DT) {
        if (!rx->active || (id.sa != rx->sa) || (id.ps != VET_J1939_DA_GLOBAL)) {
            return VET_OK;
        }
        if ((now_us >= rx->last_rx_us) && ((now_us - rx->last_rx_us) > VET_J1939_BAM_T1_US)) {
            vet_j1939_bam_rx_init(rx);
            return VET_ERR_TIMEOUT;
        }
        uint8_t seq = frame->data[0];
        if (seq != rx->next_seq) {
            vet_j1939_bam_rx_init(rx);
            return VET_ERR_SEQUENCE;
        }

        size_t offset = (size_t)(seq - 1U) * 7U;
        for (size_t i = 0U; i < 7U; ++i) {
            if ((offset + i) < rx->total_len) {
                rx->payload[offset + i] = frame->data[1U + i];
            }
        }
        rx->last_rx_us = now_us;

        if (seq >= rx->total_packets) {
            rx->active = false;
            *complete_out = true;
        } else {
            rx->next_seq++;
        }
        return VET_OK;
    }

    return VET_OK;
}
