#ifndef VETRONICS_ISOTP_H
#define VETRONICS_ISOTP_H

#include "vetronics/can_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VET_ISOTP_MAX_PAYLOAD      1024U
#define VET_ISOTP_PADDING_BYTE     0xCCU
#define VET_ISOTP_N_BS_TIMEOUT_US  1000000ULL /* 1000 ms FC wait timeout */
#define VET_ISOTP_N_CR_TIMEOUT_US  1000000ULL /* 1000 ms CF inter-frame timeout */

/* ISO 15765-2 PCI Types */
#define VET_ISOTP_PCI_SF           0x0U
#define VET_ISOTP_PCI_FF           0x1U
#define VET_ISOTP_PCI_CF           0x2U
#define VET_ISOTP_PCI_FC           0x3U

/* Flow Control Status */
#define VET_ISOTP_FC_CTS           0x0U
#define VET_ISOTP_FC_WAIT          0x1U
#define VET_ISOTP_FC_OVFLW         0x2U

typedef enum {
    VET_ISOTP_TX_IDLE = 0,
    VET_ISOTP_TX_SEND_SF,
    VET_ISOTP_TX_SEND_FF,
    VET_ISOTP_TX_WAIT_FC,
    VET_ISOTP_TX_SEND_CF,
    VET_ISOTP_TX_ERROR
} vet_isotp_tx_state_t;

typedef enum {
    VET_ISOTP_RX_IDLE = 0,
    VET_ISOTP_RX_IN_PROGRESS,
    VET_ISOTP_RX_COMPLETE
} vet_isotp_rx_state_t;

typedef struct {
    uint32_t tx_id;
    uint32_t rx_id;
    bool is_extended;
    uint8_t rx_block_size;   /* 0 = unlimited */
    uint8_t rx_stmin_ms;     /* requested STmin in ms */

    /* TX State */
    vet_isotp_tx_state_t tx_state;
    uint8_t tx_buf[VET_ISOTP_MAX_PAYLOAD];
    uint16_t tx_len;
    uint16_t tx_offset;
    uint8_t tx_sn;
    uint8_t tx_bs;
    uint8_t tx_bs_counter;
    uint64_t tx_stmin_us;
    uint64_t tx_last_us;

    /* RX State */
    vet_isotp_rx_state_t rx_state;
    uint8_t rx_buf[VET_ISOTP_MAX_PAYLOAD];
    uint16_t rx_expected_len;
    uint16_t rx_offset;
    uint8_t rx_expected_sn;
    uint8_t rx_block_counter;
    uint64_t rx_last_us;
} vet_isotp_link_t;

void vet_isotp_init(vet_isotp_link_t *link,
                    uint32_t tx_id,
                    uint32_t rx_id,
                    bool is_extended,
                    uint8_t rx_block_size,
                    uint8_t rx_stmin_ms);

vet_status_t vet_isotp_tx_start(vet_isotp_link_t *link,
                                const uint8_t *payload,
                                uint16_t payload_len,
                                uint64_t now_us);

vet_status_t vet_isotp_tx_poll(vet_isotp_link_t *link,
                               uint64_t now_us,
                               vet_can_frame_t *frame_out,
                               bool *has_frame_out);

vet_status_t vet_isotp_rx_feed(vet_isotp_link_t *link,
                               const vet_can_frame_t *frame,
                               uint64_t now_us,
                               vet_can_frame_t *fc_frame_out,
                               bool *send_fc_out,
                               bool *rx_complete_out);

vet_status_t vet_isotp_rx_consume(vet_isotp_link_t *link,
                                  uint8_t *out_buf,
                                  uint16_t out_cap,
                                  uint16_t *out_len);

#ifdef __cplusplus
}
#endif

#endif /* VETRONICS_ISOTP_H */
