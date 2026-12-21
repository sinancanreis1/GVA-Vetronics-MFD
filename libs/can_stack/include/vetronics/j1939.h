#ifndef VETRONICS_J1939_H
#define VETRONICS_J1939_H

#include "vetronics/can_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Standard SAE J1939 PGNs */
#define VET_J1939_PGN_TP_DT      60160U /* 0xEB00 */
#define VET_J1939_PGN_TP_CM      60416U /* 0xEC00 */
#define VET_J1939_PGN_EEC1       61444U /* 0xF004 */
#define VET_J1939_PGN_ETC2       61445U /* 0xF005 */
#define VET_J1939_PGN_DM1        65226U /* 0xFECA */
#define VET_J1939_PGN_ET1        65262U /* 0xFEEE */
#define VET_J1939_PGN_EFL_P1     65263U /* 0xFEEF */
#define VET_J1939_PGN_CCVS       65265U /* 0xFEF1 */
#define VET_J1939_PGN_VEP1       65271U /* 0xFEF7 */

/* Standard Source Addresses (Armored Vehicle Powerpack / Vetronics) */
#define VET_J1939_SA_ENGINE      0x00U
#define VET_J1939_SA_TCU         0x03U
#define VET_J1939_SA_GATEWAY     0x21U
#define VET_J1939_SA_BMS         0x27U
#define VET_J1939_DA_GLOBAL      0xFFU

/* J1939-21 TP.CM Control Bytes */
#define VET_J1939_TPCM_BAM       32U
#define VET_J1939_BAM_MAX_BYTES  255U
#define VET_J1939_BAM_T1_US      750000ULL /* 750 ms inter-frame timeout */
#define VET_J1939_DM1_MAX_DTCS   16U

typedef struct {
    uint8_t priority;
    uint8_t data_page;
    uint8_t pf;
    uint8_t ps;
    uint8_t sa;
    uint32_t pgn;
} vet_j1939_id_t;

typedef struct {
    uint8_t torque_mode;
    int16_t driver_demand_pct; /* -125..125 */
    int16_t actual_torque_pct; /* -125..125 */
    double engine_rpm;         /* 0..8031.875 */
} vet_j1939_eec1_t;

typedef struct {
    int8_t selected_gear;      /* -125..125 */
    double actual_gear_ratio;  /* 0..64.255 */
    int8_t current_gear;       /* -125..125 */
} vet_j1939_etc2_t;

typedef struct {
    int16_t coolant_temp_c;    /* -40..210 */
    int16_t fuel_temp_c;       /* -40..210 */
    double oil_temp_c;         /* -273..1735 */
} vet_j1939_et1_t;

typedef struct {
    uint16_t fuel_pressure_kpa; /* 0..1000 */
    uint16_t oil_pressure_kpa;  /* 0..1000 */
    double coolant_level_pct;   /* 0..100 */
} vet_j1939_eflp1_t;

typedef struct {
    double wheel_speed_kmh;    /* 0..250.996 */
    uint8_t parking_brake;     /* 0..3 */
    uint8_t brake_switch;      /* 0..3 */
} vet_j1939_ccvs_t;

typedef struct {
    int16_t net_battery_current_a; /* -125..125 */
    double alternator_voltage_v;   /* 0..3212.75 */
    double battery_voltage_v;      /* 0..3212.75 */
} vet_j1939_vep1_t;

typedef struct {
    uint32_t spn;              /* 19-bit Suspect Parameter Number */
    uint8_t fmi;               /* 5-bit Failure Mode Identifier */
    uint8_t oc;                /* 7-bit Occurrence Count */
} vet_j1939_dtc_t;

typedef struct {
    uint8_t mil_lamp;          /* 0..3 */
    uint8_t red_stop_lamp;     /* 0..3 */
    uint8_t amber_warn_lamp;   /* 0..3 */
    uint8_t protect_lamp;      /* 0..3 */
    size_t dtc_count;
    vet_j1939_dtc_t dtcs[VET_J1939_DM1_MAX_DTCS];
} vet_j1939_dm1_t;

/* J1939-21 BAM Multi-Frame TX State */
typedef struct {
    bool active;
    bool cm_sent;
    uint8_t sa;
    uint8_t priority;
    uint32_t target_pgn;
    uint16_t total_len;
    uint8_t total_packets;
    uint8_t next_seq; /* 1..total_packets */
    uint8_t payload[VET_J1939_BAM_MAX_BYTES];
} vet_j1939_bam_tx_t;

/* J1939-21 BAM Multi-Frame RX State */
typedef struct {
    bool active;
    uint8_t sa;
    uint32_t target_pgn;
    uint16_t total_len;
    uint8_t total_packets;
    uint8_t next_seq;
    uint64_t last_rx_us;
    uint8_t payload[VET_J1939_BAM_MAX_BYTES];
} vet_j1939_bam_rx_t;

/* 29-bit J1939 CAN ID Helpers */
uint32_t vet_j1939_pack_id(uint8_t priority, uint32_t pgn, uint8_t da, uint8_t sa);
vet_j1939_id_t vet_j1939_unpack_id(uint32_t can_id);

/* Standard PGN Codecs */
vet_status_t vet_j1939_encode_eec1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_eec1_t *msg);
vet_status_t vet_j1939_decode_eec1(const vet_can_frame_t *frame, vet_j1939_eec1_t *msg);

vet_status_t vet_j1939_encode_etc2(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_etc2_t *msg);
vet_status_t vet_j1939_decode_etc2(const vet_can_frame_t *frame, vet_j1939_etc2_t *msg);

vet_status_t vet_j1939_encode_et1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_et1_t *msg);
vet_status_t vet_j1939_decode_et1(const vet_can_frame_t *frame, vet_j1939_et1_t *msg);

vet_status_t vet_j1939_encode_eflp1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_eflp1_t *msg);
vet_status_t vet_j1939_decode_eflp1(const vet_can_frame_t *frame, vet_j1939_eflp1_t *msg);

vet_status_t vet_j1939_encode_ccvs(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_ccvs_t *msg);
vet_status_t vet_j1939_decode_ccvs(const vet_can_frame_t *frame, vet_j1939_ccvs_t *msg);

vet_status_t vet_j1939_encode_vep1(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_vep1_t *msg);
vet_status_t vet_j1939_decode_vep1(const vet_can_frame_t *frame, vet_j1939_vep1_t *msg);

/* DM1 Single-Frame & Multi-DTC Payload Codecs */
vet_status_t vet_j1939_encode_dm1_payload(const vet_j1939_dm1_t *dm1, uint8_t *buf, size_t buf_cap, size_t *out_len);
vet_status_t vet_j1939_decode_dm1_payload(const uint8_t *buf, size_t len, vet_j1939_dm1_t *dm1);
vet_status_t vet_j1939_encode_dm1_single(vet_can_frame_t *frame, uint8_t sa, const vet_j1939_dm1_t *dm1);

/* J1939-21 BAM Multi-Frame TX/RX */
void vet_j1939_bam_tx_init(vet_j1939_bam_tx_t *tx);
vet_status_t vet_j1939_bam_tx_start(vet_j1939_bam_tx_t *tx,
                                    uint8_t sa,
                                    uint32_t target_pgn,
                                    const uint8_t *payload,
                                    uint16_t payload_len);
vet_status_t vet_j1939_bam_tx_next_frame(vet_j1939_bam_tx_t *tx,
                                         vet_can_frame_t *frame_out,
                                         bool *has_frame_out);

void vet_j1939_bam_rx_init(vet_j1939_bam_rx_t *rx);
vet_status_t vet_j1939_bam_rx_feed(vet_j1939_bam_rx_t *rx,
                                   const vet_can_frame_t *frame,
                                   uint64_t now_us,
                                   bool *complete_out);

#ifdef __cplusplus
}
#endif

#endif /* VETRONICS_J1939_H */
