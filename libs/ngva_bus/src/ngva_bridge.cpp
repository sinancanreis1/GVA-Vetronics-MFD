#include "vetronics/ngva_bridge.hpp"

#include "vetronics/crc32.h"
#include "vetronics/uds.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace vetronics {

namespace {

bool extract_json_number(const std::string &json, const std::string &key, double &val_out) {
    std::string needle = "\"" + key + "\":";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos += needle.size();
    while ((pos < json.size()) && ((json[pos] == ' ') || (json[pos] == '\t'))) {
        pos++;
    }
    char *endptr = nullptr;
    double v = std::strtod(json.c_str() + pos, &endptr);
    if (endptr == (json.c_str() + pos)) {
        return false;
    }
    val_out = v;
    return true;
}

bool extract_json_bool(const std::string &json, const std::string &key, bool &val_out) {
    std::string needle = "\"" + key + "\":";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos += needle.size();
    while ((pos < json.size()) && ((json[pos] == ' ') || (json[pos] == '\t'))) {
        pos++;
    }
    if (json.compare(pos, 4U, "true") == 0) {
        val_out = true;
        return true;
    }
    if (json.compare(pos, 5U, "false") == 0) {
        val_out = false;
        return true;
    }
    if ((pos < json.size()) && ((json[pos] == '1') || (json[pos] == '0'))) {
        val_out = (json[pos] == '1');
        return true;
    }
    return false;
}

bool extract_json_string(const std::string &json, const std::string &key, std::string &val_out) {
    std::string needle = "\"" + key + "\":";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) {
        return false;
    }
    pos += needle.size();
    while ((pos < json.size()) && ((json[pos] == ' ') || (json[pos] == '\t'))) {
        pos++;
    }
    if ((pos >= json.size()) || (json[pos] != '"')) {
        return false;
    }
    pos++;
    size_t end = json.find('"', pos);
    if (end == std::string::npos) {
        return false;
    }
    val_out = json.substr(pos, end - pos);
    return true;
}

std::string bytes_to_hex(const std::vector<uint8_t> &bytes) {
    std::string out;
    for (size_t i = 0U; i < bytes.size(); ++i) {
        char buf[4];
        std::snprintf(buf, sizeof(buf), "%s%02X", (i > 0U) ? " " : "", static_cast<unsigned>(bytes[i]));
        out += buf;
    }
    return out;
}

std::vector<uint8_t> hex_to_bytes(const std::string &hex) {
    std::vector<uint8_t> out;
    std::istringstream iss(hex);
    std::string tok;
    while (iss >> tok) {
        char *endptr = nullptr;
        unsigned long v = std::strtoul(tok.c_str(), &endptr, 16);
        if ((endptr != tok.c_str()) && (v <= 0xFFUL)) {
            out.push_back(static_cast<uint8_t>(v));
        }
    }
    return out;
}

} /* namespace */

NgvaGatewayBridge::NgvaGatewayBridge(std::string dbc_path,
                                     uint16_t telemetry_dest_port,
                                     uint16_t command_listen_port)
    : dbc_path_(std::move(dbc_path)),
      telem_port_(telemetry_dest_port),
      cmd_port_(command_listen_port),
      pp_node_(bus_.create_node("PowerpackECU")),
      tcu_node_(bus_.create_node("TransmissionTCU")),
      bms_node_(bus_.create_node("TacticalBMS")),
      gw_node_(bus_.create_node("VetronicsGW")),
      tester_node_(bus_.create_node("DiagTester")),
      powerpack_(pp_node_),
      tcu_(tcu_node_),
      bms_(bms_node_),
      gw_(gw_node_) {}

bool NgvaGatewayBridge::init() {
    (void)gw_.load_dbc_file(dbc_path_);
    gw_.init(0ULL);
    gw_.set_hull_attitude(2.4, -0.8);
    gw_.set_nbc_overpressure(0.45);
    powerpack_.set_throttle_pct(35.0);

    vet_isotp_init(&tester_isotp_, VetronicsGateway::kUdsReqCanId,
                   VetronicsGateway::kUdsRespCanId, true, 8U, 0U);

    bus_.add_observer([this](const vet_can_frame_t &f, const std::string &) {
        if (recent_can_.size() >= 32U) {
            recent_can_.pop_front();
        }
        recent_can_.push_back(f);
    });

    return udp_.bind_rx(cmd_port_, "127.0.0.1");
}

std::vector<uint8_t> NgvaGatewayBridge::isotp_roundtrip(const std::vector<uint8_t> &req) {
    if (req.empty() || (req.size() > VET_ISOTP_MAX_PAYLOAD)) {
        return {};
    }

    vet_can_frame_t drain{};
    while (tester_node_->receive(drain)) {}

    if (vet_isotp_tx_start(&tester_isotp_, req.data(), static_cast<uint16_t>(req.size()), sim_time_us_) != VET_OK) {
        return {};
    }

    uint8_t resp_buf[VET_ISOTP_MAX_PAYLOAD] = {0};
    uint16_t resp_len = 0U;

    for (int iter = 0; iter < 120; ++iter) {
        sim_time_us_ += 2000ULL; /* 2 ms diagnostic sub-tick */

        vet_can_frame_t tx_f{};
        bool has_tx = false;
        if ((vet_isotp_tx_poll(&tester_isotp_, sim_time_us_, &tx_f, &has_tx) == VET_OK) && has_tx) {
            tx_f.timestamp_us = sim_time_us_;
            (void)tester_node_->send(tx_f);
        }

        (void)bus_.flush_arbitration(sim_time_us_);
        gw_.step(sim_time_us_);
        (void)bus_.flush_arbitration(sim_time_us_);

        vet_can_frame_t rx_f{};
        while (tester_node_->receive(rx_f)) {
            vet_can_frame_t fc{};
            bool send_fc = false;
            bool rx_done = false;
            if (vet_isotp_rx_feed(&tester_isotp_, &rx_f, sim_time_us_, &fc, &send_fc, &rx_done) == VET_OK) {
                if (send_fc) {
                    (void)tester_node_->send(fc);
                }
                if (rx_done) {
                    if (vet_isotp_rx_consume(&tester_isotp_, resp_buf, sizeof(resp_buf), &resp_len) == VET_OK) {
                        return std::vector<uint8_t>(resp_buf, resp_buf + resp_len);
                    }
                }
            }
        }
    }
    return {};
}

std::string NgvaGatewayBridge::execute_uds_hex(const std::string &hex_str) {
    auto req = hex_to_bytes(hex_str);
    if (req.empty()) {
        last_uds_hex_ = "ERR: INVALID HEX";
        return last_uds_hex_;
    }

    /* Convenience auto-unlock shortcut for "UNLOCK" or raw 0x27 flow */
    auto resp = isotp_roundtrip(req);
    if (resp.empty()) {
        last_uds_hex_ = "TIMEOUT / NO RESPONSE";
    } else {
        last_uds_hex_ = "TX[" + bytes_to_hex(req) + "] -> RX[" + bytes_to_hex(resp) + "]";
    }
    return last_uds_hex_;
}

std::string NgvaGatewayBridge::run_live_bootloader_flash(const std::string &new_version_tag) {
    std::string tag = "FW:" + new_version_tag + ";";
    std::vector<uint8_t> image(600U, 0x5AU);
    size_t copy_n = std::min(tag.size(), image.size());
    std::memcpy(image.data(), tag.data(), copy_n);
    for (size_t i = copy_n; i < image.size(); ++i) {
        image[i] = static_cast<uint8_t>((i * 29U + 11U) & 0xFFU);
    }
    uint32_t crc = vet_crc32_compute(image.data(), image.size());

    auto r1 = isotp_roundtrip({0x10U, 0x02U});
    if (r1.empty() || r1[0] != 0x50U) {
        last_uds_hex_ = "FLASH ERR: SESSION 0x10 02 FAILED";
        return last_uds_hex_;
    }

    auto sr = isotp_roundtrip({0x27U, 0x01U});
    if (sr.size() < 6U || sr[0] != 0x67U) {
        last_uds_hex_ = "FLASH ERR: SEED 0x27 01 FAILED";
        return last_uds_hex_;
    }
    uint32_t seed = (static_cast<uint32_t>(sr[2]) << 24U) | (static_cast<uint32_t>(sr[3]) << 16U) |
                    (static_cast<uint32_t>(sr[4]) << 8U) | static_cast<uint32_t>(sr[5]);
    if (seed != 0U) {
        uint32_t key = vet_uds_compute_security_key(seed);
        auto kr = isotp_roundtrip({0x27U, 0x02U,
                                   static_cast<uint8_t>(key >> 24U), static_cast<uint8_t>(key >> 16U),
                                   static_cast<uint8_t>(key >> 8U), static_cast<uint8_t>(key)});
        if (kr.empty() || kr[0] != 0x67U) {
            last_uds_hex_ = "FLASH ERR: KEY 0x27 02 REJECTED";
            return last_uds_hex_;
        }
    }

    auto er = isotp_roundtrip({0x31U, 0x01U, 0xFFU, 0x00U});
    if (er.empty() || er[0] != 0x71U) {
        last_uds_hex_ = "FLASH ERR: ERASE 0x31 FF00 FAILED";
        return last_uds_hex_;
    }

    uint32_t sz = static_cast<uint32_t>(image.size());
    auto dl = isotp_roundtrip({0x34U, 0x00U, 0x44U,
                               0x08U, 0x04U, 0x00U, 0x00U,
                               static_cast<uint8_t>(sz >> 24U), static_cast<uint8_t>(sz >> 16U),
                               static_cast<uint8_t>(sz >> 8U), static_cast<uint8_t>(sz)});
    if (dl.size() < 4U || dl[0] != 0x74U) {
        last_uds_hex_ = "FLASH ERR: REQUEST_DOWNLOAD 0x34 FAILED";
        return last_uds_hex_;
    }

    uint8_t bsc = 1U;
    size_t off = 0U;
    while (off < image.size()) {
        size_t chunk = std::min(static_cast<size_t>(VET_UDS_MAX_TRANSFER_BLOCK), image.size() - off);
        std::vector<uint8_t> td;
        td.reserve(2U + chunk);
        td.push_back(0x36U);
        td.push_back(bsc);
        td.insert(td.end(), image.begin() + static_cast<std::ptrdiff_t>(off),
                  image.begin() + static_cast<std::ptrdiff_t>(off + chunk));
        auto tdr = isotp_roundtrip(td);
        if (tdr.size() < 2U || tdr[0] != 0x76U) {
            last_uds_hex_ = "FLASH ERR: TRANSFER_DATA 0x36 FAILED";
            return last_uds_hex_;
        }
        off += chunk;
        bsc++;
    }

    auto ex = isotp_roundtrip({0x37U});
    if (ex.empty() || ex[0] != 0x77U) {
        last_uds_hex_ = "FLASH ERR: TRANSFER_EXIT 0x37 FAILED";
        return last_uds_hex_;
    }

    auto vr = isotp_roundtrip({0x31U, 0x01U, 0xFFU, 0x01U,
                               static_cast<uint8_t>(crc >> 24U), static_cast<uint8_t>(crc >> 16U),
                               static_cast<uint8_t>(crc >> 8U), static_cast<uint8_t>(crc)});
    if (vr.size() < 6U || vr[0] != 0x71U) {
        last_uds_hex_ = "FLASH ERR: CRC32 VERIFY FAILED (ROLLBACK)";
        return last_uds_hex_;
    }

    char summary[128];
    std::snprintf(summary, sizeof(summary), "FLASH OK -> BANK %u | SW=%s | CRC32=%08X",
                  static_cast<unsigned>(vr[5]), new_version_tag.c_str(), crc);
    last_uds_hex_ = summary;
    return last_uds_hex_;
}

void NgvaGatewayBridge::apply_crew_command(const std::string &cmd_json) {
    double dval = 0.0;
    bool bval = false;
    std::string sval;

    if (extract_json_number(cmd_json, "throttle", dval)) {
        powerpack_.set_throttle_pct(dval);
    }
    if (extract_json_bool(cmd_json, "brake", bval)) {
        powerpack_.set_brake(bval);
    }
    if (extract_json_number(cmd_json, "pitch", dval)) {
        gw_.set_hull_attitude(dval, gw_.telemetry().hull_roll_deg);
    }
    if (extract_json_number(cmd_json, "roll", dval)) {
        gw_.set_hull_attitude(gw_.telemetry().hull_pitch_deg, dval);
    }

    PowerpackFaults f = powerpack_.faults();
    bool fault_changed = false;
    if (extract_json_bool(cmd_json, "fault_overheat", bval)) {
        f.overheat = bval;
        fault_changed = true;
    }
    if (extract_json_bool(cmd_json, "fault_oil", bval)) {
        f.low_oil_pressure = bval;
        fault_changed = true;
    }
    if (extract_json_bool(cmd_json, "fault_fire", bval)) {
        f.engine_fire = bval;
        gw_.set_fire_alarm(bval);
        fault_changed = true;
    }
    if (fault_changed) {
        powerpack_.set_faults(f);
    }

    if (extract_json_bool(cmd_json, "fault_tcu_drop", bval)) {
        tcu_.inject_bus_dropout(bval);
    }
    if (extract_json_bool(cmd_json, "fault_low_volt", bval)) {
        bms_.inject_low_voltage(bval);
    }
    if (extract_json_bool(cmd_json, "reset_latch", bval) && bval) {
        PowerpackFaults clear_f{};
        powerpack_.set_faults(clear_f);
        tcu_.inject_bus_dropout(false);
        bms_.inject_low_voltage(false);
        gw_.set_fire_alarm(false);
        gw_.reset_safety_latch();
    }
    if (extract_json_bool(cmd_json, "ack_alarms", bval) && bval) {
        gw_.acknowledge_all_alarms();
    }
    if (extract_json_bool(cmd_json, "uds_unlock", bval) && bval) {
        (void)isotp_roundtrip({0x10U, 0x03U});
        auto sr = isotp_roundtrip({0x27U, 0x01U});
        if (sr.size() >= 6U && sr[0] == 0x67U) {
            uint32_t seed = (static_cast<uint32_t>(sr[2]) << 24U) | (static_cast<uint32_t>(sr[3]) << 16U) |
                            (static_cast<uint32_t>(sr[4]) << 8U) | static_cast<uint32_t>(sr[5]);
            if (seed == 0U) {
                last_uds_hex_ = "UDS 0x27 ALREADY UNLOCKED";
            } else {
                uint32_t key = vet_uds_compute_security_key(seed);
                auto kr = isotp_roundtrip({0x27U, 0x02U,
                                           static_cast<uint8_t>(key >> 24U), static_cast<uint8_t>(key >> 16U),
                                           static_cast<uint8_t>(key >> 8U), static_cast<uint8_t>(key)});
                last_uds_hex_ = (!kr.empty() && kr[0] == 0x67U)
                                    ? "UDS 0x27 SECURITY UNLOCKED (EXTENDED)"
                                    : "UDS 0x27 UNLOCK FAILED";
            }
        }
    }
    if (extract_json_string(cmd_json, "uds_hex", sval) && !sval.empty()) {
        (void)execute_uds_hex(sval);
    }
    if (extract_json_bool(cmd_json, "uds_flash_demo", bval) && bval) {
        std::string ver = (gw_.uds_server().active_bank == 0U) ? "GVA-GW-2.1.0-ARIFIYE" : "GVA-GW-2.2.0-ARIFIYE";
        (void)run_live_bootloader_flash(ver);
    }
}

void NgvaGatewayBridge::step(uint64_t dt_us) {
    /* 1. Poll incoming NGVA Crew Commands over UDP */
    NgvaPacket cmd_pkt{};
    while (udp_.poll_receive(cmd_pkt)) {
        if (cmd_pkt.topic == NgvaTopic::CREW_COMMAND) {
            apply_crew_command(cmd_pkt.json_payload);
        }
    }

    /* 2. Advance 500 kbps CAN 2.0B Multi-ECU + Gateway cycle */
    sim_time_us_ += dt_us;
    powerpack_.step(sim_time_us_, dt_us);
    tcu_.step(sim_time_us_);
    bms_.step(sim_time_us_);
    (void)bus_.flush_arbitration(sim_time_us_);
    gw_.step(sim_time_us_);
    (void)bus_.flush_arbitration(sim_time_us_);

    /* 3. Publish NGVA Telemetry Bundle at 20 Hz (50 ms) */
    if ((last_pub_us_ == 0ULL) || ((sim_time_us_ - last_pub_us_) >= 50000ULL)) {
        last_pub_us_ = sim_time_us_;
        std::vector<vet_can_frame_t> snap(recent_can_.begin(), recent_can_.end());
        NgvaPacket out{};
        out.topic = NgvaTopic::TELEMETRY_BUNDLE;
        out.seq = ++tx_seq_;
        out.timestamp_us = sim_time_us_;
        out.json_payload = NgvaCodec::serialize_telemetry_bundle(
            gw_.telemetry(),
            gw_.alarms(),
            gw_.uds_server(),
            bus_.bus_stats().bus_load_pct,
            snap,
            last_uds_hex_,
            sim_time_us_);
        (void)udp_.publish(out, "127.0.0.1", telem_port_);
    }
}

} /* namespace vetronics */
