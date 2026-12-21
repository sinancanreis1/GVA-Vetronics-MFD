#include "vetronics/can_types.h"
#include "vetronics/crc32.h"
#include "vetronics/dbc_codec.h"
#include "vetronics/isotp.h"
#include "vetronics/j1939.h"
#include "vetronics/uds.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect_true(bool cond, const char *expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] Line " << line << ": " << expr << "\n";
        g_failures++;
    }
}

void expect_near(double actual, double expected, double tol, const char *expr, int line) {
    if (std::fabs(actual - expected) > tol) {
        std::cerr << "[FAIL] Line " << line << ": " << expr
                  << " (actual=" << actual << ", expected=" << expected << ")\n";
        g_failures++;
    }
}

#define EXPECT_TRUE(x) expect_true((x), #x, __LINE__)
#define EXPECT_NEAR(a, e, t) expect_near((a), (e), (t), #a " ~= " #e, __LINE__)

std::string load_dbc_file() {
    const std::vector<std::string> candidates = {
        "config/armored_vehicle.dbc",
        "../config/armored_vehicle.dbc",
        std::string(GVA_CONFIG_DIR) + "/armored_vehicle.dbc"
    };
    for (const auto &path : candidates) {
        std::ifstream ifs(path);
        if (ifs.is_open()) {
            std::ostringstream oss;
            oss << ifs.rdbuf();
            std::string s = oss.str();
            if (!s.empty()) {
                return s;
            }
        }
    }
    return "";
}

void test_dbc_codec() {
    std::string content = load_dbc_file();
    EXPECT_TRUE(!content.empty());

    vet_dbc_db_t db;
    EXPECT_TRUE(vet_dbc_parse_buffer(&db, content.c_str(), content.size()) == VET_OK);
    EXPECT_TRUE(db.message_count == 7U);

    const vet_dbc_message_t *eec1 = vet_dbc_find_message(&db, 0x0CF00400U, true);
    EXPECT_TRUE(eec1 != nullptr);
    if (eec1 != nullptr) {
        EXPECT_TRUE(std::strcmp(eec1->name, "EEC1") == 0);
        const vet_dbc_signal_t *rpm_sig = vet_dbc_find_signal(eec1, "EngineSpeedRpm");
        const vet_dbc_signal_t *trq_sig = vet_dbc_find_signal(eec1, "ActualEngTorquePct");
        EXPECT_TRUE(rpm_sig != nullptr && trq_sig != nullptr);

        /* Cross-check J1939 encoder output decoded through DBC parser */
        vet_j1939_eec1_t jmsg{};
        jmsg.torque_mode = 2U;
        jmsg.driver_demand_pct = 85;
        jmsg.actual_torque_pct = -35;
        jmsg.engine_rpm = 2150.5;

        vet_can_frame_t frame{};
        EXPECT_TRUE(vet_j1939_encode_eec1(&frame, VET_J1939_SA_ENGINE, &jmsg) == VET_OK);
        EXPECT_TRUE(frame.id == eec1->id);

        double decoded_rpm = 0.0;
        double decoded_trq = 0.0;
        EXPECT_TRUE(vet_dbc_decode_physical(frame.data, rpm_sig, &decoded_rpm) == VET_OK);
        EXPECT_TRUE(vet_dbc_decode_physical(frame.data, trq_sig, &decoded_trq) == VET_OK);
        EXPECT_NEAR(decoded_rpm, 2150.5, 0.01);
        EXPECT_NEAR(decoded_trq, -35.0, 0.01);
    }

    /* Motorola (@0) signed big-endian round-trip test (CHASSIS_SAFETY) */
    const vet_dbc_message_t *chassis = vet_dbc_find_message_by_name(&db, "CHASSIS_SAFETY");
    EXPECT_TRUE(chassis != nullptr);
    if (chassis != nullptr) {
        const vet_dbc_signal_t *fire = vet_dbc_find_signal(chassis, "FireAlarmActive");
        const vet_dbc_signal_t *nbc = vet_dbc_find_signal(chassis, "NbcOverpressureKpa");
        const vet_dbc_signal_t *pitch = vet_dbc_find_signal(chassis, "HullPitchDeg_BE");
        const vet_dbc_signal_t *roll = vet_dbc_find_signal(chassis, "HullRollDeg_BE");
        EXPECT_TRUE(fire != nullptr && nbc != nullptr && pitch != nullptr && roll != nullptr);

        uint8_t payload[8] = {0};
        EXPECT_TRUE(vet_dbc_encode_physical(payload, fire, 1.0) == VET_OK);
        EXPECT_TRUE(vet_dbc_encode_physical(payload, nbc, 4.8) == VET_OK);
        EXPECT_TRUE(vet_dbc_encode_physical(payload, pitch, -14.7) == VET_OK);
        EXPECT_TRUE(vet_dbc_encode_physical(payload, roll, 22.3) == VET_OK);

        double out_fire = 0.0, out_nbc = 0.0, out_pitch = 0.0, out_roll = 0.0;
        EXPECT_TRUE(vet_dbc_decode_physical(payload, fire, &out_fire) == VET_OK);
        EXPECT_TRUE(vet_dbc_decode_physical(payload, nbc, &out_nbc) == VET_OK);
        EXPECT_TRUE(vet_dbc_decode_physical(payload, pitch, &out_pitch) == VET_OK);
        EXPECT_TRUE(vet_dbc_decode_physical(payload, roll, &out_roll) == VET_OK);

        EXPECT_NEAR(out_fire, 1.0, 1e-6);
        EXPECT_NEAR(out_nbc, 4.8, 0.05);
        EXPECT_NEAR(out_pitch, -14.7, 0.05);
        EXPECT_NEAR(out_roll, 22.3, 0.05);
    }
}

void test_j1939_pgns() {
    uint32_t tp_id = vet_j1939_pack_id(7U, VET_J1939_PGN_TP_CM, VET_J1939_DA_GLOBAL, VET_J1939_SA_ENGINE);
    vet_j1939_id_t tp_unpacked = vet_j1939_unpack_id(tp_id);
    EXPECT_TRUE(tp_unpacked.priority == 7U);
    EXPECT_TRUE(tp_unpacked.pgn == VET_J1939_PGN_TP_CM);
    EXPECT_TRUE(tp_unpacked.ps == VET_J1939_DA_GLOBAL);
    EXPECT_TRUE(tp_unpacked.sa == VET_J1939_SA_ENGINE);

    vet_can_frame_t frame{};

    vet_j1939_etc2_t etc_in{4, 1.425, 3}, etc_out{};
    EXPECT_TRUE(vet_j1939_encode_etc2(&frame, VET_J1939_SA_TCU, &etc_in) == VET_OK);
    EXPECT_TRUE(vet_j1939_decode_etc2(&frame, &etc_out) == VET_OK);
    EXPECT_TRUE(etc_out.selected_gear == 4 && etc_out.current_gear == 3);
    EXPECT_NEAR(etc_out.actual_gear_ratio, 1.425, 0.002);

    vet_j1939_et1_t et_in{94, 48, 108.5}, et_out{};
    EXPECT_TRUE(vet_j1939_encode_et1(&frame, VET_J1939_SA_ENGINE, &et_in) == VET_OK);
    EXPECT_TRUE(vet_j1939_decode_et1(&frame, &et_out) == VET_OK);
    EXPECT_TRUE(et_out.coolant_temp_c == 94 && et_out.fuel_temp_c == 48);
    EXPECT_NEAR(et_out.oil_temp_c, 108.5, 0.05);

    vet_j1939_eflp1_t efl_in{420, 380, 96.4}, efl_out{};
    EXPECT_TRUE(vet_j1939_encode_eflp1(&frame, VET_J1939_SA_ENGINE, &efl_in) == VET_OK);
    EXPECT_TRUE(vet_j1939_decode_eflp1(&frame, &efl_out) == VET_OK);
    EXPECT_TRUE(efl_out.fuel_pressure_kpa == 420 && efl_out.oil_pressure_kpa == 380);
    EXPECT_NEAR(efl_out.coolant_level_pct, 96.4, 0.4);

    vet_j1939_ccvs_t ccvs_in{62.75, 0U, 1U}, ccvs_out{};
    EXPECT_TRUE(vet_j1939_encode_ccvs(&frame, VET_J1939_SA_ENGINE, &ccvs_in) == VET_OK);
    EXPECT_TRUE(vet_j1939_decode_ccvs(&frame, &ccvs_out) == VET_OK);
    EXPECT_NEAR(ccvs_out.wheel_speed_kmh, 62.75, 0.01);
    EXPECT_TRUE(ccvs_out.parking_brake == 0U && ccvs_out.brake_switch == 1U);

    vet_j1939_vep1_t vep_in{42, 28.4, 27.95}, vep_out{};
    EXPECT_TRUE(vet_j1939_encode_vep1(&frame, VET_J1939_SA_BMS, &vep_in) == VET_OK);
    EXPECT_TRUE(vet_j1939_decode_vep1(&frame, &vep_out) == VET_OK);
    EXPECT_TRUE(vep_out.net_battery_current_a == 42);
    EXPECT_NEAR(vep_out.alternator_voltage_v, 28.4, 0.06);
    EXPECT_NEAR(vep_out.battery_voltage_v, 27.95, 0.06);
}

void test_j1939_bam_multiframe() {
    vet_j1939_dm1_t dm1_in{};
    dm1_in.mil_lamp = 1U;
    dm1_in.red_stop_lamp = 1U;
    dm1_in.amber_warn_lamp = 1U;
    dm1_in.protect_lamp = 0U;
    dm1_in.dtc_count = 5U;
    dm1_in.dtcs[0] = {110U, 0U, 3U};    /* Coolant Temp High */
    dm1_in.dtcs[1] = {100U, 1U, 2U};    /* Oil Pressure Low */
    dm1_in.dtcs[2] = {168U, 4U, 1U};    /* 24V Bus Voltage Low */
    dm1_in.dtcs[3] = {520192U, 31U, 7U}; /* Proprietary 19-bit SPN */
    dm1_in.dtcs[4] = {190U, 16U, 4U};   /* Engine Overspeed */

    uint8_t raw_dm1[128] = {0};
    size_t raw_len = 0U;
    EXPECT_TRUE(vet_j1939_encode_dm1_payload(&dm1_in, raw_dm1, sizeof(raw_dm1), &raw_len) == VET_OK);
    EXPECT_TRUE(raw_len == 22U);

    vet_j1939_bam_tx_t tx{};
    vet_j1939_bam_rx_t rx{};
    vet_j1939_bam_tx_init(&tx);
    vet_j1939_bam_rx_init(&rx);

    EXPECT_TRUE(vet_j1939_bam_tx_start(&tx, VET_J1939_SA_ENGINE, VET_J1939_PGN_DM1, raw_dm1, static_cast<uint16_t>(raw_len)) == VET_OK);

    int frame_count = 0;
    bool rx_done = false;
    uint64_t now_us = 100000ULL;
    while (true) {
        vet_can_frame_t f{};
        bool has_f = false;
        EXPECT_TRUE(vet_j1939_bam_tx_next_frame(&tx, &f, &has_f) == VET_OK);
        if (!has_f) {
            break;
        }
        frame_count++;
        now_us += 50000ULL; /* 50 ms BAM spacing */
        EXPECT_TRUE(vet_j1939_bam_rx_feed(&rx, &f, now_us, &rx_done) == VET_OK);
    }

    EXPECT_TRUE(frame_count == 5); /* 1 TP.CM_BAM + 4 TP.DT */
    EXPECT_TRUE(rx_done);
    EXPECT_TRUE(rx.target_pgn == VET_J1939_PGN_DM1);
    EXPECT_TRUE(rx.total_len == 22U);

    vet_j1939_dm1_t dm1_out{};
    EXPECT_TRUE(vet_j1939_decode_dm1_payload(rx.payload, rx.total_len, &dm1_out) == VET_OK);
    EXPECT_TRUE(dm1_out.dtc_count == 5U);
    EXPECT_TRUE(dm1_out.red_stop_lamp == 1U);
    for (size_t i = 0U; i < 5U; ++i) {
        EXPECT_TRUE(dm1_out.dtcs[i].spn == dm1_in.dtcs[i].spn);
        EXPECT_TRUE(dm1_out.dtcs[i].fmi == dm1_in.dtcs[i].fmi);
        EXPECT_TRUE(dm1_out.dtcs[i].oc == dm1_in.dtcs[i].oc);
    }

    /* Negative test: out-of-order TP.DT sequence rejection */
    EXPECT_TRUE(vet_j1939_bam_tx_start(&tx, VET_J1939_SA_ENGINE, VET_J1939_PGN_DM1, raw_dm1, static_cast<uint16_t>(raw_len)) == VET_OK);
    vet_can_frame_t cm{}, dt1{}, dt2{};
    bool hf = false;
    EXPECT_TRUE(vet_j1939_bam_tx_next_frame(&tx, &cm, &hf) == VET_OK);
    EXPECT_TRUE(vet_j1939_bam_tx_next_frame(&tx, &dt1, &hf) == VET_OK);
    EXPECT_TRUE(vet_j1939_bam_tx_next_frame(&tx, &dt2, &hf) == VET_OK);
    EXPECT_TRUE(vet_j1939_bam_rx_feed(&rx, &cm, 1000000ULL, &rx_done) == VET_OK);
    EXPECT_TRUE(vet_j1939_bam_rx_feed(&rx, &dt2, 1050000ULL, &rx_done) == VET_ERR_SEQUENCE);

    /* Negative test: J1939-21 T1 timeout (>750 ms) */
    EXPECT_TRUE(vet_j1939_bam_rx_feed(&rx, &cm, 2000000ULL, &rx_done) == VET_OK);
    EXPECT_TRUE(vet_j1939_bam_rx_feed(&rx, &dt1, 2900000ULL, &rx_done) == VET_ERR_TIMEOUT);
}

bool isotp_transfer(vet_isotp_link_t *sender,
                    vet_isotp_link_t *receiver,
                    const std::vector<uint8_t> &payload,
                    std::vector<uint8_t> &received_out,
                    uint64_t &now_us,
                    int &can_frames_sent) {
    if (vet_isotp_tx_start(sender, payload.data(), static_cast<uint16_t>(payload.size()), now_us) != VET_OK) {
        return false;
    }

    bool done = false;
    for (int guard = 0; guard < 1000 && !done; ++guard) {
        now_us += 1500ULL; /* 1.5 ms step (> 1 ms STmin) */
        vet_can_frame_t tx_f{};
        bool has_f = false;
        if (vet_isotp_tx_poll(sender, now_us, &tx_f, &has_f) != VET_OK) {
            return false;
        }
        if (has_f) {
            can_frames_sent++;
            vet_can_frame_t fc{};
            bool send_fc = false;
            if (vet_isotp_rx_feed(receiver, &tx_f, now_us, &fc, &send_fc, &done) != VET_OK) {
                return false;
            }
            if (send_fc) {
                can_frames_sent++;
                vet_can_frame_t dummy_fc{};
                bool dummy_s = false, dummy_d = false;
                if (vet_isotp_rx_feed(sender, &fc, now_us, &dummy_fc, &dummy_s, &dummy_d) != VET_OK) {
                    return false;
                }
            }
        }
    }

    if (!done) {
        return false;
    }

    uint8_t buf[VET_ISOTP_MAX_PAYLOAD] = {0};
    uint16_t out_len = 0U;
    if (vet_isotp_rx_consume(receiver, buf, sizeof(buf), &out_len) != VET_OK) {
        return false;
    }
    received_out.assign(buf, buf + out_len);
    return true;
}

void test_isotp_segmentation() {
    vet_isotp_link_t tester{}, ecu{};
    vet_isotp_init(&tester, 0x7E0U, 0x7E8U, false, 4U, 1U);
    vet_isotp_init(&ecu, 0x7E8U, 0x7E0U, false, 4U, 1U);

    uint64_t now_us = 10000ULL;
    int frames = 0;

    /* Single Frame (5 bytes) */
    std::vector<uint8_t> sf_in = {0x22U, 0xF1U, 0x90U, 0xAAU, 0x55U};
    std::vector<uint8_t> sf_out;
    EXPECT_TRUE(isotp_transfer(&tester, &ecu, sf_in, sf_out, now_us, frames));
    EXPECT_TRUE(sf_out == sf_in);
    EXPECT_TRUE(frames == 1);

    /* Multi-Frame (317 bytes -> exercises BS=4 flow control and SN wrap 15->0->1) */
    std::vector<uint8_t> mf_in(317U);
    for (size_t i = 0U; i < mf_in.size(); ++i) {
        mf_in[i] = static_cast<uint8_t>((i * 37U + 13U) & 0xFFU);
    }
    std::vector<uint8_t> mf_out;
    frames = 0;
    EXPECT_TRUE(isotp_transfer(&tester, &ecu, mf_in, mf_out, now_us, frames));
    EXPECT_TRUE(mf_out == mf_in);
    EXPECT_TRUE(frames > 45);

    /* Negative test: oversized FF (>1024 B) triggers FC OVFLW */
    vet_can_frame_t bad_ff{};
    bad_ff.id = 0x7E0U;
    bad_ff.dlc = 8U;
    bad_ff.data[0] = 0x1FU; /* length = 0xFFF = 4095 > 1024 */
    bad_ff.data[1] = 0xFFU;
    vet_can_frame_t fc_out{};
    bool send_fc = false, rx_done = false;
    EXPECT_TRUE(vet_isotp_rx_feed(&ecu, &bad_ff, now_us, &fc_out, &send_fc, &rx_done) == VET_ERR_BUFFER_TOO_SMALL);
    EXPECT_TRUE(send_fc);
    EXPECT_TRUE((fc_out.data[0] & 0x0FU) == VET_ISOTP_FC_OVFLW);
}

std::vector<uint8_t> uds_call(vet_uds_server_t *srv, const std::vector<uint8_t> &req, uint64_t now_us) {
    uint8_t resp[512] = {0};
    size_t resp_len = 0U;
    EXPECT_TRUE(vet_uds_process_request(srv, req.data(), req.size(), resp, sizeof(resp), &resp_len, now_us) == VET_OK);
    return std::vector<uint8_t>(resp, resp + resp_len);
}

void test_uds_security_and_did() {
    vet_uds_server_t srv{};
    uint64_t now_us = 100000ULL;
    vet_uds_init(&srv, now_us);

    /* Read VIN */
    auto r = uds_call(&srv, {0x22U, 0xF1U, 0x90U}, now_us);
    EXPECT_TRUE(r.size() == 20U && r[0] == 0x62U);
    std::string vin(reinterpret_cast<const char *>(&r[3]), 17U);
    EXPECT_TRUE(vin == "TRBMCALTAY2026001");

    /* Write Speed Limiter in Default Session -> NRC 0x7F */
    r = uds_call(&srv, {0x2EU, 0x02U, 0x00U, 50U}, now_us);
    EXPECT_TRUE(r.size() == 3U && r[0] == 0x7FU && r[2] == VET_UDS_NRC_SERVICE_NOT_SUPPORTED_SESSION);

    /* Enter Extended Session */
    r = uds_call(&srv, {0x10U, 0x03U}, now_us);
    EXPECT_TRUE(r.size() == 6U && r[0] == 0x50U && r[1] == 0x03U);

    /* Write while locked -> NRC 0x33 */
    r = uds_call(&srv, {0x2EU, 0x02U, 0x00U, 50U}, now_us);
    EXPECT_TRUE(r.size() == 3U && r[0] == 0x7FU && r[2] == VET_UDS_NRC_SECURITY_ACCESS_DENIED);

    /* 3 wrong SecurityAccess keys -> lockout (0x36) */
    for (int attempt = 0; attempt < 3; ++attempt) {
        auto seed_r = uds_call(&srv, {0x27U, 0x01U}, now_us);
        EXPECT_TRUE(seed_r.size() == 6U && seed_r[0] == 0x67U);
        auto key_r = uds_call(&srv, {0x27U, 0x02U, 0xDEU, 0xADU, 0xBEU, 0xEFU}, now_us);
        uint8_t expected_nrc = (attempt < 2) ? VET_UDS_NRC_INVALID_KEY : VET_UDS_NRC_EXCEEDED_ATTEMPTS;
        EXPECT_TRUE(key_r.size() == 3U && key_r[0] == 0x7FU && key_r[2] == expected_nrc);
    }

    /* Reset ECU to clear lockout, enter Extended, unlock with valid key */
    r = uds_call(&srv, {0x11U, 0x01U}, now_us);
    EXPECT_TRUE(r.size() == 2U && r[0] == 0x51U);
    r = uds_call(&srv, {0x10U, 0x03U}, now_us);
    EXPECT_TRUE(r[0] == 0x50U);

    auto seed_r = uds_call(&srv, {0x27U, 0x01U}, now_us);
    uint32_t seed = (static_cast<uint32_t>(seed_r[2]) << 24U) |
                    (static_cast<uint32_t>(seed_r[3]) << 16U) |
                    (static_cast<uint32_t>(seed_r[4]) << 8U) |
                    static_cast<uint32_t>(seed_r[5]);
    uint32_t key = vet_uds_compute_security_key(seed);
    r = uds_call(&srv, {0x27U, 0x02U,
                        static_cast<uint8_t>((key >> 24U) & 0xFFU),
                        static_cast<uint8_t>((key >> 16U) & 0xFFU),
                        static_cast<uint8_t>((key >> 8U) & 0xFFU),
                        static_cast<uint8_t>(key & 0xFFU)}, now_us);
    EXPECT_TRUE(r.size() == 2U && r[0] == 0x67U && r[1] == 0x02U);

    /* Write Speed Limiter = 55 km/h & readback */
    r = uds_call(&srv, {0x2EU, 0x02U, 0x00U, 55U}, now_us);
    EXPECT_TRUE(r.size() == 3U && r[0] == 0x6EU);
    r = uds_call(&srv, {0x22U, 0x02U, 0x00U}, now_us);
    EXPECT_TRUE(r.size() == 4U && r[3] == 55U);

    /* TesterPresent with suppressPosRspMsgIndicationBit (0x80) */
    now_us += 3000000ULL;
    r = uds_call(&srv, {0x3EU, 0x80U}, now_us);
    EXPECT_TRUE(r.empty());
    EXPECT_TRUE(srv.session == VET_UDS_SESSION_EXTENDED);

    /* S3 timeout (> 5 s) drops back to Default session & locks security */
    now_us += 6000000ULL;
    vet_uds_tick(&srv, now_us);
    EXPECT_TRUE(srv.session == VET_UDS_SESSION_DEFAULT);
    EXPECT_TRUE(!srv.security_unlocked);
}

void test_uds_dtc_and_ibit() {
    vet_uds_server_t srv{};
    uint64_t now_us = 1000ULL;
    vet_uds_init(&srv, now_us);
    srv.telemetry.ibit_fault_mask = 0x00000004U; /* Simulated TCU sensor bit */

    EXPECT_TRUE(vet_uds_add_dtc(&srv, 0x000110U, 0x09U) == VET_OK);
    EXPECT_TRUE(vet_uds_add_dtc(&srv, 0x000100U, 0x09U) == VET_OK);
    EXPECT_TRUE(vet_uds_add_dtc(&srv, 0xC10100U, 0x08U) == VET_OK);

    /* Read DTC count */
    auto r = uds_call(&srv, {0x19U, 0x01U, 0x08U}, now_us);
    EXPECT_TRUE(r.size() == 6U && r[0] == 0x59U && r[4] == 0x00U && r[5] == 0x03U);

    /* Read DTC list */
    r = uds_call(&srv, {0x19U, 0x02U, 0x08U}, now_us);
    EXPECT_TRUE(r.size() == 3U + (3U * 4U));

    /* IBIT Self-Test Routine */
    r = uds_call(&srv, {0x31U, 0x01U, 0x02U, 0x01U}, now_us);
    EXPECT_TRUE(r.size() == 8U && r[0] == 0x71U && r[7] == 0x04U);

    /* Clear DTC locked -> NRC 0x33 */
    r = uds_call(&srv, {0x14U, 0xFFU, 0xFFU, 0xFFU}, now_us);
    EXPECT_TRUE(r.size() == 3U && r[2] == VET_UDS_NRC_SECURITY_ACCESS_DENIED);

    /* Unlock and Clear DTC */
    (void)uds_call(&srv, {0x10U, 0x03U}, now_us);
    auto sr = uds_call(&srv, {0x27U, 0x01U}, now_us);
    uint32_t seed = (static_cast<uint32_t>(sr[2]) << 24U) | (static_cast<uint32_t>(sr[3]) << 16U) |
                    (static_cast<uint32_t>(sr[4]) << 8U) | static_cast<uint32_t>(sr[5]);
    uint32_t key = vet_uds_compute_security_key(seed);
    (void)uds_call(&srv, {0x27U, 0x02U,
                          static_cast<uint8_t>(key >> 24U), static_cast<uint8_t>(key >> 16U),
                          static_cast<uint8_t>(key >> 8U), static_cast<uint8_t>(key)}, now_us);

    r = uds_call(&srv, {0x14U, 0xFFU, 0xFFU, 0xFFU}, now_us);
    EXPECT_TRUE(r.size() == 1U && r[0] == 0x54U);
    EXPECT_TRUE(srv.dtc_count == 0U);
}

std::vector<uint8_t> isotp_uds_exchange(vet_isotp_link_t *tester,
                                        vet_isotp_link_t *ecu,
                                        vet_uds_server_t *srv,
                                        const std::vector<uint8_t> &req,
                                        uint64_t &now_us,
                                        int &total_can_frames) {
    std::vector<uint8_t> ecu_req;
    EXPECT_TRUE(isotp_transfer(tester, ecu, req, ecu_req, now_us, total_can_frames));
    uint8_t resp_buf[512] = {0};
    size_t resp_len = 0U;
    EXPECT_TRUE(vet_uds_process_request(srv, ecu_req.data(), ecu_req.size(), resp_buf, sizeof(resp_buf), &resp_len, now_us) == VET_OK);
    std::vector<uint8_t> resp_vec(resp_buf, resp_buf + resp_len);
    std::vector<uint8_t> tester_resp;
    EXPECT_TRUE(isotp_transfer(ecu, tester, resp_vec, tester_resp, now_us, total_can_frames));
    return tester_resp;
}

void test_bootloader_over_isotp() {
    vet_isotp_link_t tester{}, ecu{};
    vet_isotp_init(&tester, 0x18DA21F1U, 0x18DAF121U, true, 8U, 0U);
    vet_isotp_init(&ecu, 0x18DAF121U, 0x18DA21F1U, true, 8U, 0U);

    vet_uds_server_t srv{};
    uint64_t now_us = 10000ULL;
    vet_uds_init(&srv, now_us);

    /* Build 600-byte firmware image with embedded version tag */
    std::vector<uint8_t> fw_image(600U, 0xA5U);
    const std::string tag = "FW:GVA-GW-2.1.0-ARIFIYE;";
    std::memcpy(fw_image.data(), tag.data(), tag.size());
    for (size_t i = tag.size(); i < fw_image.size(); ++i) {
        fw_image[i] = static_cast<uint8_t>((i * 19U + 7U) & 0xFFU);
    }
    uint32_t valid_crc = vet_crc32_compute(fw_image.data(), fw_image.size());

    int total_frames = 0;

    /* 1. Enter Programming Session (0x10 02) */
    auto r = isotp_uds_exchange(&tester, &ecu, &srv, {0x10U, 0x02U}, now_us, total_frames);
    EXPECT_TRUE(r.size() == 6U && r[0] == 0x50U && r[1] == 0x02U);

    /* 2. SecurityAccess Unlock (0x27) */
    auto sr = isotp_uds_exchange(&tester, &ecu, &srv, {0x27U, 0x01U}, now_us, total_frames);
    uint32_t seed = (static_cast<uint32_t>(sr[2]) << 24U) | (static_cast<uint32_t>(sr[3]) << 16U) |
                    (static_cast<uint32_t>(sr[4]) << 8U) | static_cast<uint32_t>(sr[5]);
    uint32_t key = vet_uds_compute_security_key(seed);
    r = isotp_uds_exchange(&tester, &ecu, &srv,
                           {0x27U, 0x02U,
                            static_cast<uint8_t>(key >> 24U), static_cast<uint8_t>(key >> 16U),
                            static_cast<uint8_t>(key >> 8U), static_cast<uint8_t>(key)},
                           now_us, total_frames);
    EXPECT_TRUE(r.size() == 2U && r[0] == 0x67U);

    /* Helper lambda to upload firmware image via 0x31 FF00 -> 0x34 -> 0x36 -> 0x37 */
    auto upload_image = [&]() {
        auto er = isotp_uds_exchange(&tester, &ecu, &srv, {0x31U, 0x01U, 0xFFU, 0x00U}, now_us, total_frames);
        EXPECT_TRUE(er.size() == 5U && er[0] == 0x71U && er[4] == 0x00U);

        uint32_t sz = static_cast<uint32_t>(fw_image.size());
        auto dl = isotp_uds_exchange(&tester, &ecu, &srv,
                                     {0x34U, 0x00U, 0x44U,
                                      0x08U, 0x04U, 0x00U, 0x00U,
                                      static_cast<uint8_t>(sz >> 24U), static_cast<uint8_t>(sz >> 16U),
                                      static_cast<uint8_t>(sz >> 8U), static_cast<uint8_t>(sz)},
                                     now_us, total_frames);
        EXPECT_TRUE(dl.size() == 4U && dl[0] == 0x74U);
        uint16_t max_blk = static_cast<uint16_t>((static_cast<uint16_t>(dl[2]) << 8U) | dl[3]);
        EXPECT_TRUE(max_blk == VET_UDS_MAX_TRANSFER_BLOCK);

        uint8_t bsc = 1U;
        size_t off = 0U;
        while (off < fw_image.size()) {
            size_t chunk = std::min(static_cast<size_t>(max_blk), fw_image.size() - off);
            std::vector<uint8_t> td;
            td.reserve(2U + chunk);
            td.push_back(0x36U);
            td.push_back(bsc);
            td.insert(td.end(), fw_image.begin() + static_cast<std::ptrdiff_t>(off),
                      fw_image.begin() + static_cast<std::ptrdiff_t>(off + chunk));
            auto tdr = isotp_uds_exchange(&tester, &ecu, &srv, td, now_us, total_frames);
            EXPECT_TRUE(tdr.size() == 2U && tdr[0] == 0x76U && tdr[1] == bsc);
            off += chunk;
            bsc++;
        }

        auto ex = isotp_uds_exchange(&tester, &ecu, &srv, {0x37U}, now_us, total_frames);
        EXPECT_TRUE(ex.size() == 1U && ex[0] == 0x77U);
    };

    /* 3. Negative Test: Corrupted CRC-32 must reject commit & keep Bank 0 intact */
    upload_image();
    uint32_t bad_crc = valid_crc ^ 0x000000FFU;
    r = isotp_uds_exchange(&tester, &ecu, &srv,
                           {0x31U, 0x01U, 0xFFU, 0x01U,
                            static_cast<uint8_t>(bad_crc >> 24U), static_cast<uint8_t>(bad_crc >> 16U),
                            static_cast<uint8_t>(bad_crc >> 8U), static_cast<uint8_t>(bad_crc)},
                           now_us, total_frames);
    EXPECT_TRUE(r.size() == 3U && r[0] == 0x7FU && r[2] == VET_UDS_NRC_GENERAL_PROGRAMMING_FAILURE);
    EXPECT_TRUE(srv.active_bank == 0U);
    EXPECT_TRUE(std::string(srv.sw_version) == "GVA-GW-1.0.0");

    /* 4. Valid CRC-32 Verify & Dual-Bank Commit */
    upload_image();
    r = isotp_uds_exchange(&tester, &ecu, &srv,
                           {0x31U, 0x01U, 0xFFU, 0x01U,
                            static_cast<uint8_t>(valid_crc >> 24U), static_cast<uint8_t>(valid_crc >> 16U),
                            static_cast<uint8_t>(valid_crc >> 8U), static_cast<uint8_t>(valid_crc)},
                           now_us, total_frames);
    EXPECT_TRUE(r.size() == 6U && r[0] == 0x71U && r[4] == 0x00U && r[5] == 1U);

    /* 5. Verify updated SW version & Bootloader DID over ISO-TP */
    auto swr = isotp_uds_exchange(&tester, &ecu, &srv, {0x22U, 0xF1U, 0x95U}, now_us, total_frames);
    EXPECT_TRUE(swr.size() > 3U && swr[0] == 0x62U);
    std::string new_sw(reinterpret_cast<const char *>(&swr[3]), swr.size() - 3U);
    EXPECT_TRUE(new_sw == "GVA-GW-2.1.0-ARIFIYE");

    auto blr = isotp_uds_exchange(&tester, &ecu, &srv, {0x22U, 0x01U, 0x02U}, now_us, total_frames);
    EXPECT_TRUE(blr.size() == 10U && blr[3] == 1U);
    uint32_t reported_crc = (static_cast<uint32_t>(blr[4]) << 24U) | (static_cast<uint32_t>(blr[5]) << 16U) |
                            (static_cast<uint32_t>(blr[6]) << 8U) | static_cast<uint32_t>(blr[7]);
    EXPECT_TRUE(reported_crc == valid_crc);
    std::cout << "[INFO] Dual-Bank Bootloader over 29-bit ISO-TP exchanged " << total_frames << " CAN frames.\n";
}

void test_zero_heap_performance() {
    std::string content = load_dbc_file();
    vet_dbc_db_t db{};
    EXPECT_TRUE(vet_dbc_parse_buffer(&db, content.c_str(), content.size()) == VET_OK);
    const vet_dbc_message_t *eec1 = vet_dbc_find_message_by_name(&db, "EEC1");
    const vet_dbc_signal_t *rpm_sig = vet_dbc_find_signal(eec1, "EngineSpeedRpm");
    EXPECT_TRUE(eec1 != nullptr && rpm_sig != nullptr);

    constexpr int kIters = 100000;
    vet_j1939_eec1_t msg{1U, 75, 70, 1850.0};
    vet_can_frame_t frame{};
    double accum = 0.0;
    uint32_t crc_acc = 0U;

    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kIters; ++i) {
        msg.engine_rpm = 800.0 + static_cast<double>(i % 1600);
        (void)vet_j1939_encode_eec1(&frame, VET_J1939_SA_ENGINE, &msg);
        double rpm = 0.0;
        (void)vet_dbc_decode_physical(frame.data, rpm_sig, &rpm);
        accum += rpm;
        crc_acc ^= vet_crc32_compute(frame.data, frame.dlc);
    }
    auto t1 = std::chrono::steady_clock::now();
    double elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double ns_per_op = (elapsed_ms * 1e6) / static_cast<double>(kIters);

    EXPECT_TRUE(accum > 0.0);
    EXPECT_TRUE(ns_per_op < 20000.0); /* Must remain well below 20 us/frame */
    std::cout << "[BENCH] 100,000x (J1939 Encode + DBC Decode + CRC32): "
              << elapsed_ms << " ms (" << ns_per_op << " ns/frame, crc=0x"
              << std::hex << crc_acc << std::dec << ")\n";
}

} /* namespace */

int main(int argc, char **argv) {
    std::string target = "all";
    for (int i = 1; i < argc; ++i) {
        if ((std::string(argv[i]) == "--case") && ((i + 1) < argc)) {
            target = argv[i + 1];
            i++;
        }
    }

    if (target == "all" || target == "dbc") test_dbc_codec();
    if (target == "all" || target == "j1939") test_j1939_pgns();
    if (target == "all" || target == "bam") test_j1939_bam_multiframe();
    if (target == "all" || target == "isotp") test_isotp_segmentation();
    if (target == "all" || target == "uds_core") test_uds_security_and_did();
    if (target == "all" || target == "uds_dtc_ibit") test_uds_dtc_and_ibit();
    if (target == "all" || target == "bootloader") test_bootloader_over_isotp();
    if (target == "all" || target == "perf") test_zero_heap_performance();

    if (g_failures == 0) {
        std::cout << "[PASS] Case '" << target << "' completed with 0 failures.\n";
        return 0;
    }
    std::cerr << "[FAIL] Case '" << target << "' had " << g_failures << " failure(s).\n";
    return 1;
}
