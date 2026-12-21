#ifndef VETRONICS_UDS_H
#define VETRONICS_UDS_H

#include "vetronics/can_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ISO 14229-1 Service IDs */
#define VET_UDS_SID_DIAG_SESSION_CTRL   0x10U
#define VET_UDS_SID_ECU_RESET           0x11U
#define VET_UDS_SID_CLEAR_DTC           0x14U
#define VET_UDS_SID_READ_DTC            0x19U
#define VET_UDS_SID_READ_DID            0x22U
#define VET_UDS_SID_SECURITY_ACCESS     0x27U
#define VET_UDS_SID_WRITE_DID           0x2EU
#define VET_UDS_SID_ROUTINE_CTRL        0x31U
#define VET_UDS_SID_REQUEST_DOWNLOAD    0x34U
#define VET_UDS_SID_TRANSFER_DATA       0x36U
#define VET_UDS_SID_REQUEST_TX_EXIT     0x37U
#define VET_UDS_SID_TESTER_PRESENT      0x3EU
#define VET_UDS_SID_NEGATIVE_RESPONSE   0x7FU

/* ISO 14229-1 Negative Response Codes (NRC) */
#define VET_UDS_NRC_SERVICE_NOT_SUPPORTED          0x11U
#define VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED          0x12U
#define VET_UDS_NRC_INCORRECT_MSG_LENGTH           0x13U
#define VET_UDS_NRC_CONDITIONS_NOT_CORRECT         0x22U
#define VET_UDS_NRC_REQUEST_SEQUENCE_ERROR         0x24U
#define VET_UDS_NRC_REQUEST_OUT_OF_RANGE           0x31U
#define VET_UDS_NRC_SECURITY_ACCESS_DENIED         0x33U
#define VET_UDS_NRC_INVALID_KEY                    0x35U
#define VET_UDS_NRC_EXCEEDED_ATTEMPTS              0x36U
#define VET_UDS_NRC_UPLOAD_DOWNLOAD_NOT_ACCEPTED   0x70U
#define VET_UDS_NRC_GENERAL_PROGRAMMING_FAILURE    0x72U
#define VET_UDS_NRC_WRONG_BLOCK_SEQUENCE_COUNTER   0x73U
#define VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED_SESSION  0x7EU
#define VET_UDS_NRC_SERVICE_NOT_SUPPORTED_SESSION  0x7FU

/* Diagnostic Sessions */
#define VET_UDS_SESSION_DEFAULT         0x01U
#define VET_UDS_SESSION_PROGRAMMING     0x02U
#define VET_UDS_SESSION_EXTENDED        0x03U

/* Data Identifiers (DIDs) */
#define VET_UDS_DID_LIVE_TELEMETRY      0x0100U
#define VET_UDS_DID_SAFETY_STATE        0x0101U
#define VET_UDS_DID_BOOTLOADER_INFO     0x0102U
#define VET_UDS_DID_SPEED_LIMITER       0x0200U
#define VET_UDS_DID_ECU_SERIAL          0xF18CU
#define VET_UDS_DID_VIN                 0xF190U
#define VET_UDS_DID_SW_VERSION          0xF195U

/* Routine Identifiers (RIDs) */
#define VET_UDS_RID_IBIT_SELF_TEST      0x0201U
#define VET_UDS_RID_ERASE_STAGING_BANK  0xFF00U
#define VET_UDS_RID_VERIFY_AND_COMMIT   0xFF01U

/* Limits */
#define VET_UDS_MAX_DTCS                16U
#define VET_UDS_FLASH_STAGING_MAX       4096U
#define VET_UDS_MAX_TRANSFER_BLOCK      256U
#define VET_UDS_MAX_SEC_ATTEMPTS        3U
#define VET_UDS_S3_TIMEOUT_US           5000000ULL /* 5 seconds */

typedef struct {
    uint32_t code;    /* 24-bit UDS DTC code */
    uint8_t status;   /* ISO 14229 status mask (bit0=testFailed, bit3=confirmed) */
} vet_uds_dtc_t;

typedef struct {
    uint16_t engine_rpm;
    int16_t coolant_temp_c;
    uint16_t oil_pressure_kpa;
    uint16_t battery_mv;
    uint16_t speed_kmh_x10;
    uint8_t safety_mode; /* 0=NORMAL, 1=LIMP_HOME, 2=EMERGENCY_STOP */
    uint32_t ibit_fault_mask;
} vet_uds_telemetry_t;

typedef struct {
    uint8_t session;
    uint64_t last_activity_us;

    /* Security Access (0x27) */
    bool security_unlocked;
    bool seed_active;
    uint32_t active_seed;
    uint8_t failed_attempts;
    uint32_t seed_counter;

    /* Identification & Calibration */
    char vin[18];         /* 17 chars + NUL */
    char sw_version[24];
    char ecu_serial[24];
    uint8_t speed_limiter_kmh;
    uint32_t reset_count;

    /* DTC Storage */
    size_t dtc_count;
    vet_uds_dtc_t dtcs[VET_UDS_MAX_DTCS];

    /* Dual-Bank Bootloader State (0x31 / 0x34 / 0x36 / 0x37) */
    uint8_t active_bank; /* 0 = Bank A, 1 = Bank B */
    uint32_t active_crc32;
    uint16_t active_fw_size;
    bool staging_erased;
    bool download_active;
    bool transfer_complete;
    uint32_t download_addr;
    uint16_t download_expected_size;
    uint16_t download_received_size;
    uint8_t expected_block_seq;
    uint8_t staging_buf[VET_UDS_FLASH_STAGING_MAX];

    /* Live Telemetry Snapshot */
    vet_uds_telemetry_t telemetry;
} vet_uds_server_t;

void vet_uds_init(vet_uds_server_t *srv, uint64_t now_us);
uint32_t vet_uds_compute_security_key(uint32_t seed);

vet_status_t vet_uds_add_dtc(vet_uds_server_t *srv, uint32_t dtc_code, uint8_t status_mask);
void vet_uds_tick(vet_uds_server_t *srv, uint64_t now_us);

/* Process a single ISO-TP reassembled UDS request and build the response payload. */
vet_status_t vet_uds_process_request(vet_uds_server_t *srv,
                                     const uint8_t *req,
                                     size_t req_len,
                                     uint8_t *resp,
                                     size_t resp_cap,
                                     size_t *resp_len_out,
                                     uint64_t now_us);

#ifdef __cplusplus
}
#endif

#endif /* VETRONICS_UDS_H */
