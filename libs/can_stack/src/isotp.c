#include "vetronics/isotp.h"

#include <string.h>

static uint64_t decode_stmin_us(uint8_t stmin) {
    if (stmin <= 0x7FU) {
        return (uint64_t)stmin * 1000ULL;
    }
    if ((stmin >= 0xF1U) && (stmin <= 0xF9U)) {
        return (uint64_t)(stmin - 0xF0U) * 100ULL;
    }
    return 127000ULL;
}

static void init_isotp_frame(vet_can_frame_t *frame, uint32_t can_id, bool is_extended, uint64_t now_us) {
    memset(frame, 0, sizeof(*frame));
    frame->id = can_id;
    frame->dlc = VET_CAN_MAX_DLC;
    frame->is_extended = is_extended;
    frame->is_rtr = false;
    frame->timestamp_us = now_us;
    memset(frame->data, VET_ISOTP_PADDING_BYTE, sizeof(frame->data));
}

void vet_isotp_init(vet_isotp_link_t *link,
                    uint32_t tx_id,
                    uint32_t rx_id,
                    bool is_extended,
                    uint8_t rx_block_size,
                    uint8_t rx_stmin_ms) {
    if (link == NULL) {
        return;
    }
    memset(link, 0, sizeof(*link));
    link->tx_id = tx_id;
    link->rx_id = rx_id;
    link->is_extended = is_extended;
    link->rx_block_size = rx_block_size;
    link->rx_stmin_ms = rx_stmin_ms;
    link->tx_state = VET_ISOTP_TX_IDLE;
    link->rx_state = VET_ISOTP_RX_IDLE;
}

vet_status_t vet_isotp_tx_start(vet_isotp_link_t *link,
                                const uint8_t *payload,
                                uint16_t payload_len,
                                uint64_t now_us) {
    if ((link == NULL) || (payload == NULL) || (payload_len == 0U) || (payload_len > VET_ISOTP_MAX_PAYLOAD)) {
        return VET_ERR_INVALID_ARG;
    }
    if ((link->tx_state != VET_ISOTP_TX_IDLE) && (link->tx_state != VET_ISOTP_TX_ERROR)) {
        return VET_ERR_BUSY;
    }

    memcpy(link->tx_buf, payload, payload_len);
    link->tx_len = payload_len;
    link->tx_offset = 0U;
    link->tx_sn = 1U;
    link->tx_bs = 0U;
    link->tx_bs_counter = 0U;
    link->tx_stmin_us = 0ULL;
    link->tx_last_us = now_us;

    if (payload_len <= 7U) {
        link->tx_state = VET_ISOTP_TX_SEND_SF;
    } else {
        link->tx_state = VET_ISOTP_TX_SEND_FF;
    }
    return VET_OK;
}

vet_status_t vet_isotp_tx_poll(vet_isotp_link_t *link,
                               uint64_t now_us,
                               vet_can_frame_t *frame_out,
                               bool *has_frame_out) {
    if ((link == NULL) || (frame_out == NULL) || (has_frame_out == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    *has_frame_out = false;

    if (link->tx_state == VET_ISOTP_TX_IDLE) {
        return VET_OK;
    }

    if (link->tx_state == VET_ISOTP_TX_SEND_SF) {
        init_isotp_frame(frame_out, link->tx_id, link->is_extended, now_us);
        frame_out->data[0] = (uint8_t)((VET_ISOTP_PCI_SF << 4U) | (link->tx_len & 0x0FU));
        memcpy(&frame_out->data[1], link->tx_buf, link->tx_len);
        link->tx_offset = link->tx_len;
        link->tx_last_us = now_us;
        link->tx_state = VET_ISOTP_TX_IDLE;
        *has_frame_out = true;
        return VET_OK;
    }

    if (link->tx_state == VET_ISOTP_TX_SEND_FF) {
        init_isotp_frame(frame_out, link->tx_id, link->is_extended, now_us);
        frame_out->data[0] = (uint8_t)((VET_ISOTP_PCI_FF << 4U) | ((link->tx_len >> 8U) & 0x0FU));
        frame_out->data[1] = (uint8_t)(link->tx_len & 0xFFU);
        memcpy(&frame_out->data[2], link->tx_buf, 6U);
        link->tx_offset = 6U;
        link->tx_sn = 1U;
        link->tx_last_us = now_us;
        link->tx_state = VET_ISOTP_TX_WAIT_FC;
        *has_frame_out = true;
        return VET_OK;
    }

    if (link->tx_state == VET_ISOTP_TX_WAIT_FC) {
        if ((now_us >= link->tx_last_us) && ((now_us - link->tx_last_us) > VET_ISOTP_N_BS_TIMEOUT_US)) {
            link->tx_state = VET_ISOTP_TX_ERROR;
            return VET_ERR_TIMEOUT;
        }
        return VET_OK;
    }

    if (link->tx_state == VET_ISOTP_TX_SEND_CF) {
        if ((now_us >= link->tx_last_us) && ((now_us - link->tx_last_us) < link->tx_stmin_us)) {
            return VET_OK;
        }

        init_isotp_frame(frame_out, link->tx_id, link->is_extended, now_us);
        frame_out->data[0] = (uint8_t)((VET_ISOTP_PCI_CF << 4U) | (link->tx_sn & 0x0FU));

        uint16_t remaining = (uint16_t)(link->tx_len - link->tx_offset);
        uint16_t chunk = (remaining > 7U) ? 7U : remaining;
        memcpy(&frame_out->data[1], &link->tx_buf[link->tx_offset], chunk);

        link->tx_offset = (uint16_t)(link->tx_offset + chunk);
        link->tx_sn = (uint8_t)((link->tx_sn + 1U) & 0x0FU);
        link->tx_last_us = now_us;
        *has_frame_out = true;

        if (link->tx_offset >= link->tx_len) {
            link->tx_state = VET_ISOTP_TX_IDLE;
        } else if (link->tx_bs > 0U) {
            link->tx_bs_counter++;
            if (link->tx_bs_counter >= link->tx_bs) {
                link->tx_bs_counter = 0U;
                link->tx_state = VET_ISOTP_TX_WAIT_FC;
            }
        }
        return VET_OK;
    }

    return VET_ERR_STATE;
}

static void build_fc_frame(const vet_isotp_link_t *link,
                           uint8_t fs,
                           uint64_t now_us,
                           vet_can_frame_t *fc_frame_out) {
    init_isotp_frame(fc_frame_out, link->tx_id, link->is_extended, now_us);
    fc_frame_out->data[0] = (uint8_t)((VET_ISOTP_PCI_FC << 4U) | (fs & 0x0FU));
    fc_frame_out->data[1] = link->rx_block_size;
    fc_frame_out->data[2] = link->rx_stmin_ms;
}

vet_status_t vet_isotp_rx_feed(vet_isotp_link_t *link,
                               const vet_can_frame_t *frame,
                               uint64_t now_us,
                               vet_can_frame_t *fc_frame_out,
                               bool *send_fc_out,
                               bool *rx_complete_out) {
    if ((link == NULL) || (frame == NULL) || (fc_frame_out == NULL) ||
        (send_fc_out == NULL) || (rx_complete_out == NULL)) {
        return VET_ERR_INVALID_ARG;
    }

    *send_fc_out = false;
    *rx_complete_out = false;

    if ((frame->id != link->rx_id) || (frame->is_extended != link->is_extended) || (frame->dlc < 2U)) {
        return VET_OK;
    }

    uint8_t pci = (uint8_t)((frame->data[0] >> 4U) & 0x0FU);

    if (pci == VET_ISOTP_PCI_FC) {
        if ((link->tx_state != VET_ISOTP_TX_WAIT_FC) || (frame->dlc < 3U)) {
            return VET_OK;
        }
        uint8_t fs = (uint8_t)(frame->data[0] & 0x0FU);
        if (fs == VET_ISOTP_FC_CTS) {
            link->tx_bs = frame->data[1];
            link->tx_bs_counter = 0U;
            link->tx_stmin_us = decode_stmin_us(frame->data[2]);
            link->tx_last_us = now_us;
            link->tx_state = VET_ISOTP_TX_SEND_CF;
            return VET_OK;
        }
        if (fs == VET_ISOTP_FC_WAIT) {
            link->tx_last_us = now_us;
            return VET_OK;
        }
        link->tx_state = VET_ISOTP_TX_ERROR;
        return VET_ERR_BUFFER_TOO_SMALL;
    }

    if (pci == VET_ISOTP_PCI_SF) {
        uint8_t sf_len = (uint8_t)(frame->data[0] & 0x0FU);
        if ((sf_len == 0U) || (sf_len > 7U) || ((uint8_t)(sf_len + 1U) > frame->dlc)) {
            return VET_ERR_PARSE;
        }
        memcpy(link->rx_buf, &frame->data[1], sf_len);
        link->rx_expected_len = sf_len;
        link->rx_offset = sf_len;
        link->rx_last_us = now_us;
        link->rx_state = VET_ISOTP_RX_COMPLETE;
        *rx_complete_out = true;
        return VET_OK;
    }

    if (pci == VET_ISOTP_PCI_FF) {
        if (frame->dlc < 8U) {
            return VET_ERR_PARSE;
        }
        uint16_t total_len = (uint16_t)(((uint16_t)(frame->data[0] & 0x0FU) << 8U) | (uint16_t)frame->data[1]);
        if (total_len < 8U) {
            return VET_ERR_PARSE;
        }
        if (total_len > VET_ISOTP_MAX_PAYLOAD) {
            build_fc_frame(link, VET_ISOTP_FC_OVFLW, now_us, fc_frame_out);
            *send_fc_out = true;
            link->rx_state = VET_ISOTP_RX_IDLE;
            return VET_ERR_BUFFER_TOO_SMALL;
        }

        memcpy(link->rx_buf, &frame->data[2], 6U);
        link->rx_expected_len = total_len;
        link->rx_offset = 6U;
        link->rx_expected_sn = 1U;
        link->rx_block_counter = 0U;
        link->rx_last_us = now_us;
        link->rx_state = VET_ISOTP_RX_IN_PROGRESS;

        build_fc_frame(link, VET_ISOTP_FC_CTS, now_us, fc_frame_out);
        *send_fc_out = true;
        return VET_OK;
    }

    if (pci == VET_ISOTP_PCI_CF) {
        if (link->rx_state != VET_ISOTP_RX_IN_PROGRESS) {
            return VET_ERR_STATE;
        }
        if ((now_us >= link->rx_last_us) && ((now_us - link->rx_last_us) > VET_ISOTP_N_CR_TIMEOUT_US)) {
            link->rx_state = VET_ISOTP_RX_IDLE;
            return VET_ERR_TIMEOUT;
        }
        uint8_t sn = (uint8_t)(frame->data[0] & 0x0FU);
        if (sn != link->rx_expected_sn) {
            link->rx_state = VET_ISOTP_RX_IDLE;
            return VET_ERR_SEQUENCE;
        }

        uint16_t remaining = (uint16_t)(link->rx_expected_len - link->rx_offset);
        uint16_t chunk = (remaining > 7U) ? 7U : remaining;
        if ((uint16_t)(chunk + 1U) > (uint16_t)frame->dlc) {
            link->rx_state = VET_ISOTP_RX_IDLE;
            return VET_ERR_PARSE;
        }

        memcpy(&link->rx_buf[link->rx_offset], &frame->data[1], chunk);
        link->rx_offset = (uint16_t)(link->rx_offset + chunk);
        link->rx_expected_sn = (uint8_t)((link->rx_expected_sn + 1U) & 0x0FU);
        link->rx_last_us = now_us;

        if (link->rx_offset >= link->rx_expected_len) {
            link->rx_state = VET_ISOTP_RX_COMPLETE;
            *rx_complete_out = true;
        } else if (link->rx_block_size > 0U) {
            link->rx_block_counter++;
            if (link->rx_block_counter >= link->rx_block_size) {
                link->rx_block_counter = 0U;
                build_fc_frame(link, VET_ISOTP_FC_CTS, now_us, fc_frame_out);
                *send_fc_out = true;
            }
        }
        return VET_OK;
    }

    return VET_ERR_PARSE;
}

vet_status_t vet_isotp_rx_consume(vet_isotp_link_t *link,
                                  uint8_t *out_buf,
                                  uint16_t out_cap,
                                  uint16_t *out_len) {
    if ((link == NULL) || (out_buf == NULL) || (out_len == NULL)) {
        return VET_ERR_INVALID_ARG;
    }
    if (link->rx_state != VET_ISOTP_RX_COMPLETE) {
        return VET_ERR_STATE;
    }
    if (out_cap < link->rx_expected_len) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }

    memcpy(out_buf, link->rx_buf, link->rx_expected_len);
    *out_len = link->rx_expected_len;
    link->rx_state = VET_ISOTP_RX_IDLE;
    link->rx_offset = 0U;
    link->rx_expected_len = 0U;
    return VET_OK;
}
