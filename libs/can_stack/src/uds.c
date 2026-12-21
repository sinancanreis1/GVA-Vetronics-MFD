#include "vetronics/uds.h"

#include "vetronics/crc32.h"

#include <string.h>

static void write_be16(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)((v >> 8U) & 0xFFU);
    dst[1] = (uint8_t)(v & 0xFFU);
}

static void write_be32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)((v >> 24U) & 0xFFU);
    dst[1] = (uint8_t)((v >> 16U) & 0xFFU);
    dst[2] = (uint8_t)((v >> 8U) & 0xFFU);
    dst[3] = (uint8_t)(v & 0xFFU);
}

static uint16_t read_be16(const uint8_t *src) {
    return (uint16_t)(((uint16_t)src[0] << 8U) | (uint16_t)src[1]);
}

static uint32_t read_be32(const uint8_t *src) {
    return ((uint32_t)src[0] << 24U) |
           ((uint32_t)src[1] << 16U) |
           ((uint32_t)src[2] << 8U) |
           (uint32_t)src[3];
}

static vet_status_t make_nrc(uint8_t sid, uint8_t nrc, uint8_t *resp, size_t resp_cap, size_t *resp_len_out) {
    if (resp_cap < 3U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = VET_UDS_SID_NEGATIVE_RESPONSE;
    resp[1] = sid;
    resp[2] = nrc;
    *resp_len_out = 3U;
    return VET_OK;
}

static void reset_session_volatile_state(vet_uds_server_t *srv) {
    srv->session = VET_UDS_SESSION_DEFAULT;
    srv->security_unlocked = false;
    srv->seed_active = false;
    srv->download_active = false;
    srv->transfer_complete = false;
}

void vet_uds_init(vet_uds_server_t *srv, uint64_t now_us) {
    if (srv == NULL) {
        return;
    }
    memset(srv, 0, sizeof(*srv));
    srv->session = VET_UDS_SESSION_DEFAULT;
    srv->last_activity_us = now_us;
    srv->seed_counter = 0x13572468U;

    memcpy(srv->vin, "TRBMCALTAY2026001", 18U);
    memcpy(srv->sw_version, "GVA-GW-1.0.0", 13U);
    memcpy(srv->ecu_serial, "ECU-ARIFIYE-0001", 17U);
    srv->speed_limiter_kmh = 70U;

    srv->active_bank = 0U;
    srv->active_crc32 = vet_crc32_compute((const uint8_t *)srv->sw_version, strlen(srv->sw_version));
    srv->active_fw_size = 512U;
    memset(srv->staging_buf, 0xFF, sizeof(srv->staging_buf));
}

uint32_t vet_uds_compute_security_key(uint32_t seed) {
    /* Deterministic non-trivial 32-bit key derivation (rotate + XOR + mix) */
    uint32_t x = seed ^ 0xA5C35A3CU;
    x = ((x << 7U) | (x >> 25U)) + 0x20260475U;
    x ^= (x >> 13U);
    return x * 0x45D9F3BU;
}

vet_status_t vet_uds_add_dtc(vet_uds_server_t *srv, uint32_t dtc_code, uint8_t status_mask) {
    if (srv == NULL) {
        return VET_ERR_INVALID_ARG;
    }
    uint32_t code24 = dtc_code & 0x00FFFFFFU;
    for (size_t i = 0U; i < srv->dtc_count; ++i) {
        if (srv->dtcs[i].code == code24) {
            srv->dtcs[i].status |= status_mask;
            return VET_OK;
        }
    }
    if (srv->dtc_count >= VET_UDS_MAX_DTCS) {
        return VET_ERR_FULL;
    }
    srv->dtcs[srv->dtc_count].code = code24;
    srv->dtcs[srv->dtc_count].status = status_mask;
    srv->dtc_count++;
    return VET_OK;
}

void vet_uds_tick(vet_uds_server_t *srv, uint64_t now_us) {
    if (srv == NULL) {
        return;
    }
    if ((srv->session != VET_UDS_SESSION_DEFAULT) &&
        (now_us >= srv->last_activity_us) &&
        ((now_us - srv->last_activity_us) > VET_UDS_S3_TIMEOUT_US)) {
        reset_session_volatile_state(srv);
    }
}

static vet_status_t handle_diag_session(vet_uds_server_t *srv,
                                        const uint8_t *req,
                                        size_t req_len,
                                        uint8_t *resp,
                                        size_t resp_cap,
                                        size_t *resp_len_out) {
    if (req_len != 2U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    uint8_t sub = (uint8_t)(req[1] & 0x7FU);
    bool suppress = ((req[1] & 0x80U) != 0U);
    if ((sub != VET_UDS_SESSION_DEFAULT) &&
        (sub != VET_UDS_SESSION_PROGRAMMING) &&
        (sub != VET_UDS_SESSION_EXTENDED)) {
        return make_nrc(req[0], VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
    }

    if (sub == VET_UDS_SESSION_DEFAULT) {
        reset_session_volatile_state(srv);
    } else {
        if (srv->session != sub) {
            srv->security_unlocked = false;
            srv->seed_active = false;
            srv->download_active = false;
        }
        srv->session = sub;
    }

    if (suppress) {
        *resp_len_out = 0U;
        return VET_OK;
    }
    if (resp_cap < 6U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    resp[1] = sub;
    resp[2] = 0x00U;
    resp[3] = 0x32U; /* P2 = 50 ms */
    resp[4] = 0x01U;
    resp[5] = 0xF4U; /* P2* = 5000 ms (10 ms resolution) */
    *resp_len_out = 6U;
    return VET_OK;
}

static vet_status_t handle_ecu_reset(vet_uds_server_t *srv,
                                     const uint8_t *req,
                                     size_t req_len,
                                     uint8_t *resp,
                                     size_t resp_cap,
                                     size_t *resp_len_out) {
    if (req_len != 2U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    uint8_t sub = (uint8_t)(req[1] & 0x7FU);
    if ((sub != 0x01U) && (sub != 0x03U)) {
        return make_nrc(req[0], VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
    }
    reset_session_volatile_state(srv);
    srv->failed_attempts = 0U;
    srv->reset_count++;

    if (resp_cap < 2U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    resp[1] = sub;
    *resp_len_out = 2U;
    return VET_OK;
}

static vet_status_t handle_security_access(vet_uds_server_t *srv,
                                           const uint8_t *req,
                                           size_t req_len,
                                           uint8_t *resp,
                                           size_t resp_cap,
                                           size_t *resp_len_out) {
    if (req_len < 2U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    if (srv->session == VET_UDS_SESSION_DEFAULT) {
        return make_nrc(req[0], VET_UDS_NRC_SERVICE_NOT_SUPPORTED_SESSION, resp, resp_cap, resp_len_out);
    }
    uint8_t sub = req[1];
    if (sub == 0x01U) {
        if (req_len != 2U) {
            return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
        }
        if (srv->failed_attempts >= VET_UDS_MAX_SEC_ATTEMPTS) {
            return make_nrc(req[0], VET_UDS_NRC_EXCEEDED_ATTEMPTS, resp, resp_cap, resp_len_out);
        }
        if (resp_cap < 6U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = 0x01U;
        if (srv->security_unlocked) {
            write_be32(&resp[2], 0U); /* Already unlocked per ISO 14229-1 */
        } else {
            srv->seed_counter = (srv->seed_counter * 1664525U) + 1013904223U;
            srv->active_seed = srv->seed_counter | 1U;
            srv->seed_active = true;
            write_be32(&resp[2], srv->active_seed);
        }
        *resp_len_out = 6U;
        return VET_OK;
    }

    if (sub == 0x02U) {
        if (req_len != 6U) {
            return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
        }
        if (!srv->seed_active) {
            return make_nrc(req[0], VET_UDS_NRC_REQUEST_SEQUENCE_ERROR, resp, resp_cap, resp_len_out);
        }
        if (srv->failed_attempts >= VET_UDS_MAX_SEC_ATTEMPTS) {
            return make_nrc(req[0], VET_UDS_NRC_EXCEEDED_ATTEMPTS, resp, resp_cap, resp_len_out);
        }
        uint32_t sent_key = read_be32(&req[2]);
        uint32_t expected_key = vet_uds_compute_security_key(srv->active_seed);
        srv->seed_active = false;

        if (sent_key != expected_key) {
            srv->failed_attempts++;
            uint8_t nrc = (srv->failed_attempts >= VET_UDS_MAX_SEC_ATTEMPTS)
                              ? VET_UDS_NRC_EXCEEDED_ATTEMPTS
                              : VET_UDS_NRC_INVALID_KEY;
            return make_nrc(req[0], nrc, resp, resp_cap, resp_len_out);
        }

        srv->security_unlocked = true;
        srv->failed_attempts = 0U;
        if (resp_cap < 2U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = 0x02U;
        *resp_len_out = 2U;
        return VET_OK;
    }

    return make_nrc(req[0], VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
}

static vet_status_t handle_read_did(const vet_uds_server_t *srv,
                                    const uint8_t *req,
                                    size_t req_len,
                                    uint8_t *resp,
                                    size_t resp_cap,
                                    size_t *resp_len_out) {
    if (req_len != 3U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    uint16_t did = read_be16(&req[1]);
    if (resp_cap < 4U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    write_be16(&resp[1], did);

    if (did == VET_UDS_DID_VIN) {
        size_t n = 17U;
        if (resp_cap < (3U + n)) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        memcpy(&resp[3], srv->vin, n);
        *resp_len_out = 3U + n;
        return VET_OK;
    }
    if (did == VET_UDS_DID_SW_VERSION) {
        size_t n = strlen(srv->sw_version);
        if (resp_cap < (3U + n)) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        memcpy(&resp[3], srv->sw_version, n);
        *resp_len_out = 3U + n;
        return VET_OK;
    }
    if (did == VET_UDS_DID_ECU_SERIAL) {
        size_t n = strlen(srv->ecu_serial);
        if (resp_cap < (3U + n)) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        memcpy(&resp[3], srv->ecu_serial, n);
        *resp_len_out = 3U + n;
        return VET_OK;
    }
    if (did == VET_UDS_DID_SPEED_LIMITER) {
        resp[3] = srv->speed_limiter_kmh;
        *resp_len_out = 4U;
        return VET_OK;
    }
    if (did == VET_UDS_DID_LIVE_TELEMETRY) {
        if (resp_cap < 13U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        write_be16(&resp[3], srv->telemetry.engine_rpm);
        write_be16(&resp[5], (uint16_t)srv->telemetry.coolant_temp_c);
        write_be16(&resp[7], srv->telemetry.oil_pressure_kpa);
        write_be16(&resp[9], srv->telemetry.battery_mv);
        write_be16(&resp[11], srv->telemetry.speed_kmh_x10);
        *resp_len_out = 13U;
        return VET_OK;
    }
    if (did == VET_UDS_DID_SAFETY_STATE) {
        if (resp_cap < 6U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[3] = srv->telemetry.safety_mode;
        resp[4] = (uint8_t)srv->dtc_count;
        resp[5] = srv->active_bank;
        *resp_len_out = 6U;
        return VET_OK;
    }
    if (did == VET_UDS_DID_BOOTLOADER_INFO) {
        if (resp_cap < 10U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[3] = srv->active_bank;
        write_be32(&resp[4], srv->active_crc32);
        write_be16(&resp[8], srv->active_fw_size);
        *resp_len_out = 10U;
        return VET_OK;
    }

    return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
}

static vet_status_t handle_write_did(vet_uds_server_t *srv,
                                     const uint8_t *req,
                                     size_t req_len,
                                     uint8_t *resp,
                                     size_t resp_cap,
                                     size_t *resp_len_out) {
    if (req_len < 4U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    if (srv->session == VET_UDS_SESSION_DEFAULT) {
        return make_nrc(req[0], VET_UDS_NRC_SERVICE_NOT_SUPPORTED_SESSION, resp, resp_cap, resp_len_out);
    }
    if (!srv->security_unlocked) {
        return make_nrc(req[0], VET_UDS_NRC_SECURITY_ACCESS_DENIED, resp, resp_cap, resp_len_out);
    }

    uint16_t did = read_be16(&req[1]);
    if (did == VET_UDS_DID_SPEED_LIMITER) {
        if (req_len != 4U) {
            return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
        }
        if ((req[3] < 10U) || (req[3] > 90U)) {
            return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
        }
        srv->speed_limiter_kmh = req[3];
    } else if (did == VET_UDS_DID_VIN) {
        if (req_len != 20U) {
            return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
        }
        memcpy(srv->vin, &req[3], 17U);
        srv->vin[17] = '\0';
    } else {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
    }

    if (resp_cap < 3U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    write_be16(&resp[1], did);
    *resp_len_out = 3U;
    return VET_OK;
}

static vet_status_t handle_read_dtc(const vet_uds_server_t *srv,
                                    const uint8_t *req,
                                    size_t req_len,
                                    uint8_t *resp,
                                    size_t resp_cap,
                                    size_t *resp_len_out) {
    if (req_len != 3U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    uint8_t sub = req[1];
    uint8_t mask = req[2];

    if (sub == 0x01U) {
        uint16_t count = 0U;
        for (size_t i = 0U; i < srv->dtc_count; ++i) {
            if ((srv->dtcs[i].status & mask) != 0U) {
                count++;
            }
        }
        if (resp_cap < 6U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = 0x01U;
        resp[2] = 0xFFU; /* availability mask */
        resp[3] = 0x01U; /* ISO14229-1 format */
        write_be16(&resp[4], count);
        *resp_len_out = 6U;
        return VET_OK;
    }

    if (sub == 0x02U) {
        if (resp_cap < 3U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = 0x02U;
        resp[2] = 0xFFU;
        size_t pos = 3U;
        for (size_t i = 0U; i < srv->dtc_count; ++i) {
            if ((srv->dtcs[i].status & mask) != 0U) {
                if ((pos + 4U) > resp_cap) {
                    return VET_ERR_BUFFER_TOO_SMALL;
                }
                resp[pos + 0U] = (uint8_t)((srv->dtcs[i].code >> 16U) & 0xFFU);
                resp[pos + 1U] = (uint8_t)((srv->dtcs[i].code >> 8U) & 0xFFU);
                resp[pos + 2U] = (uint8_t)(srv->dtcs[i].code & 0xFFU);
                resp[pos + 3U] = srv->dtcs[i].status;
                pos += 4U;
            }
        }
        *resp_len_out = pos;
        return VET_OK;
    }

    return make_nrc(req[0], VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
}

static vet_status_t handle_clear_dtc(vet_uds_server_t *srv,
                                     const uint8_t *req,
                                     size_t req_len,
                                     uint8_t *resp,
                                     size_t resp_cap,
                                     size_t *resp_len_out) {
    if (req_len != 4U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    if (!srv->security_unlocked) {
        return make_nrc(req[0], VET_UDS_NRC_SECURITY_ACCESS_DENIED, resp, resp_cap, resp_len_out);
    }
    uint32_t group = ((uint32_t)req[1] << 16U) | ((uint32_t)req[2] << 8U) | (uint32_t)req[3];
    if (group != 0xFFFFFFU) {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
    }
    srv->dtc_count = 0U;
    if (resp_cap < 1U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    *resp_len_out = 1U;
    return VET_OK;
}

static vet_status_t handle_routine_control(vet_uds_server_t *srv,
                                           const uint8_t *req,
                                           size_t req_len,
                                           uint8_t *resp,
                                           size_t resp_cap,
                                           size_t *resp_len_out) {
    if (req_len < 4U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    uint8_t sub = req[1];
    uint16_t rid = read_be16(&req[2]);
    if (sub != 0x01U) { /* StartRoutine */
        return make_nrc(req[0], VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
    }

    if (rid == VET_UDS_RID_IBIT_SELF_TEST) {
        if (resp_cap < 8U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = sub;
        write_be16(&resp[2], rid);
        write_be32(&resp[4], srv->telemetry.ibit_fault_mask);
        *resp_len_out = 8U;
        return VET_OK;
    }

    if (rid == VET_UDS_RID_ERASE_STAGING_BANK) {
        if (srv->session != VET_UDS_SESSION_PROGRAMMING) {
            return make_nrc(req[0], VET_UDS_NRC_CONDITIONS_NOT_CORRECT, resp, resp_cap, resp_len_out);
        }
        if (!srv->security_unlocked) {
            return make_nrc(req[0], VET_UDS_NRC_SECURITY_ACCESS_DENIED, resp, resp_cap, resp_len_out);
        }
        memset(srv->staging_buf, 0xFF, sizeof(srv->staging_buf));
        srv->staging_erased = true;
        srv->download_active = false;
        srv->transfer_complete = false;
        srv->download_received_size = 0U;

        if (resp_cap < 5U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = sub;
        write_be16(&resp[2], rid);
        resp[4] = 0x00U; /* Erase OK */
        *resp_len_out = 5U;
        return VET_OK;
    }

    if (rid == VET_UDS_RID_VERIFY_AND_COMMIT) {
        if (srv->session != VET_UDS_SESSION_PROGRAMMING) {
            return make_nrc(req[0], VET_UDS_NRC_CONDITIONS_NOT_CORRECT, resp, resp_cap, resp_len_out);
        }
        if (!srv->security_unlocked) {
            return make_nrc(req[0], VET_UDS_NRC_SECURITY_ACCESS_DENIED, resp, resp_cap, resp_len_out);
        }
        if (!srv->transfer_complete || (srv->download_received_size == 0U)) {
            return make_nrc(req[0], VET_UDS_NRC_REQUEST_SEQUENCE_ERROR, resp, resp_cap, resp_len_out);
        }
        if (req_len != 8U) { /* 4 header + 4-byte expected CRC32 */
            return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
        }

        uint32_t expected_crc = read_be32(&req[4]);
        uint32_t actual_crc = vet_crc32_compute(srv->staging_buf, srv->download_received_size);
        if (actual_crc != expected_crc) {
            /* Dual-bank rollback protection: do NOT switch active_bank */
            srv->transfer_complete = false;
            return make_nrc(req[0], VET_UDS_NRC_GENERAL_PROGRAMMING_FAILURE, resp, resp_cap, resp_len_out);
        }

        /* Commit dual-bank swap */
        srv->active_bank = (srv->active_bank == 0U) ? 1U : 0U;
        srv->active_crc32 = actual_crc;
        srv->active_fw_size = srv->download_received_size;
        srv->staging_erased = false;
        srv->transfer_complete = false;

        /* Extract embedded firmware version tag if image starts with "FW:" */
        if ((srv->active_fw_size >= 4U) && (memcmp(srv->staging_buf, "FW:", 3U) == 0)) {
            size_t len = 0U;
            while (((3U + len) < srv->active_fw_size) &&
                   ((len + 1U) < sizeof(srv->sw_version)) &&
                   (srv->staging_buf[3U + len] >= 0x20U) &&
                   (srv->staging_buf[3U + len] <= 0x7EU) &&
                   (srv->staging_buf[3U + len] != ';')) {
                srv->sw_version[len] = (char)srv->staging_buf[3U + len];
                len++;
            }
            if (len > 0U) {
                srv->sw_version[len] = '\0';
            }
        }

        if (resp_cap < 6U) {
            return VET_ERR_BUFFER_TOO_SMALL;
        }
        resp[0] = (uint8_t)(req[0] + 0x40U);
        resp[1] = sub;
        write_be16(&resp[2], rid);
        resp[4] = 0x00U; /* Verify & Commit OK */
        resp[5] = srv->active_bank;
        *resp_len_out = 6U;
        return VET_OK;
    }

    return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
}

static vet_status_t handle_request_download(vet_uds_server_t *srv,
                                            const uint8_t *req,
                                            size_t req_len,
                                            uint8_t *resp,
                                            size_t resp_cap,
                                            size_t *resp_len_out) {
    /* Expects: 0x34, DFI(0x00), ALFID(0x44), 4-byte addr, 4-byte size => 11 bytes */
    if (req_len != 11U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    if (srv->session != VET_UDS_SESSION_PROGRAMMING) {
        return make_nrc(req[0], VET_UDS_NRC_SERVICE_NOT_SUPPORTED_SESSION, resp, resp_cap, resp_len_out);
    }
    if (!srv->security_unlocked) {
        return make_nrc(req[0], VET_UDS_NRC_SECURITY_ACCESS_DENIED, resp, resp_cap, resp_len_out);
    }
    if (!srv->staging_erased) {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_SEQUENCE_ERROR, resp, resp_cap, resp_len_out);
    }
    if ((req[1] != 0x00U) || (req[2] != 0x44U)) {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
    }

    uint32_t addr = read_be32(&req[3]);
    uint32_t size = read_be32(&req[7]);
    if ((size == 0U) || (size > VET_UDS_FLASH_STAGING_MAX)) {
        return make_nrc(req[0], VET_UDS_NRC_UPLOAD_DOWNLOAD_NOT_ACCEPTED, resp, resp_cap, resp_len_out);
    }

    srv->download_active = true;
    srv->transfer_complete = false;
    srv->download_addr = addr;
    srv->download_expected_size = (uint16_t)size;
    srv->download_received_size = 0U;
    srv->expected_block_seq = 1U;

    if (resp_cap < 4U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    resp[1] = 0x20U; /* lengthFormatIdentifier: 2 bytes follow */
    write_be16(&resp[2], VET_UDS_MAX_TRANSFER_BLOCK);
    *resp_len_out = 4U;
    return VET_OK;
}

static vet_status_t handle_transfer_data(vet_uds_server_t *srv,
                                         const uint8_t *req,
                                         size_t req_len,
                                         uint8_t *resp,
                                         size_t resp_cap,
                                         size_t *resp_len_out) {
    if (req_len < 3U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    if (!srv->download_active) {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_SEQUENCE_ERROR, resp, resp_cap, resp_len_out);
    }

    uint8_t bsc = req[1];
    if (bsc != srv->expected_block_seq) {
        return make_nrc(req[0], VET_UDS_NRC_WRONG_BLOCK_SEQUENCE_COUNTER, resp, resp_cap, resp_len_out);
    }

    size_t chunk_len = req_len - 2U;
    if ((chunk_len > VET_UDS_MAX_TRANSFER_BLOCK) ||
        (((size_t)srv->download_received_size + chunk_len) > (size_t)srv->download_expected_size)) {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_OUT_OF_RANGE, resp, resp_cap, resp_len_out);
    }

    memcpy(&srv->staging_buf[srv->download_received_size], &req[2], chunk_len);
    srv->download_received_size = (uint16_t)(srv->download_received_size + (uint16_t)chunk_len);
    srv->expected_block_seq = (uint8_t)(srv->expected_block_seq + 1U);

    if (resp_cap < 2U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    resp[1] = bsc;
    *resp_len_out = 2U;
    return VET_OK;
}

static vet_status_t handle_transfer_exit(vet_uds_server_t *srv,
                                         const uint8_t *req,
                                         size_t req_len,
                                         uint8_t *resp,
                                         size_t resp_cap,
                                         size_t *resp_len_out) {
    if (req_len != 1U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    if (!srv->download_active || (srv->download_received_size != srv->download_expected_size)) {
        return make_nrc(req[0], VET_UDS_NRC_REQUEST_SEQUENCE_ERROR, resp, resp_cap, resp_len_out);
    }
    srv->download_active = false;
    srv->transfer_complete = true;

    if (resp_cap < 1U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    *resp_len_out = 1U;
    return VET_OK;
}

static vet_status_t handle_tester_present(const uint8_t *req,
                                          size_t req_len,
                                          uint8_t *resp,
                                          size_t resp_cap,
                                          size_t *resp_len_out) {
    if (req_len != 2U) {
        return make_nrc(req[0], VET_UDS_NRC_INCORRECT_MSG_LENGTH, resp, resp_cap, resp_len_out);
    }
    uint8_t sub = (uint8_t)(req[1] & 0x7FU);
    bool suppress = ((req[1] & 0x80U) != 0U);
    if (sub != 0x00U) {
        return make_nrc(req[0], VET_UDS_NRC_SUBFUNC_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
    }
    if (suppress) {
        *resp_len_out = 0U;
        return VET_OK;
    }
    if (resp_cap < 2U) {
        return VET_ERR_BUFFER_TOO_SMALL;
    }
    resp[0] = (uint8_t)(req[0] + 0x40U);
    resp[1] = 0x00U;
    *resp_len_out = 2U;
    return VET_OK;
}

vet_status_t vet_uds_process_request(vet_uds_server_t *srv,
                                     const uint8_t *req,
                                     size_t req_len,
                                     uint8_t *resp,
                                     size_t resp_cap,
                                     size_t *resp_len_out,
                                     uint64_t now_us) {
    if ((srv == NULL) || (req == NULL) || (req_len == 0U) || (resp == NULL) || (resp_len_out == NULL)) {
        return VET_ERR_INVALID_ARG;
    }

    vet_uds_tick(srv, now_us);
    srv->last_activity_us = now_us;

    uint8_t sid = req[0];
    switch (sid) {
        case VET_UDS_SID_DIAG_SESSION_CTRL:
            return handle_diag_session(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_ECU_RESET:
            return handle_ecu_reset(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_SECURITY_ACCESS:
            return handle_security_access(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_READ_DID:
            return handle_read_did(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_WRITE_DID:
            return handle_write_did(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_READ_DTC:
            return handle_read_dtc(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_CLEAR_DTC:
            return handle_clear_dtc(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_ROUTINE_CTRL:
            return handle_routine_control(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_REQUEST_DOWNLOAD:
            return handle_request_download(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_TRANSFER_DATA:
            return handle_transfer_data(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_REQUEST_TX_EXIT:
            return handle_transfer_exit(srv, req, req_len, resp, resp_cap, resp_len_out);
        case VET_UDS_SID_TESTER_PRESENT:
            return handle_tester_present(req, req_len, resp, resp_cap, resp_len_out);
        default:
            return make_nrc(sid, VET_UDS_NRC_SERVICE_NOT_SUPPORTED, resp, resp_cap, resp_len_out);
    }
}
