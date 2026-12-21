#include "vetronics/vetronics_gateway.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace vetronics {

namespace {

constexpr uint32_t kChassisSafetyId = 0x18FF1021U;

} /* namespace */

VetronicsGateway::VetronicsGateway(std::shared_ptr<ICanInterface> can_if) : can_(std::move(can_if)) {
    vet_dbc_init(&dbc_);
    vet_j1939_bam_rx_init(&bam_rx_);
    vet_isotp_init(&isotp_, kUdsRespCanId, kUdsReqCanId, true, 8U, 0U);
    vet_uds_init(&uds_, 0ULL);
}

bool VetronicsGateway::load_dbc_file(const std::string &dbc_path) {
    std::ifstream ifs(dbc_path);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string content = oss.str();
    if (content.empty()) {
        return false;
    }
    dbc_loaded_ = (vet_dbc_parse_buffer(&dbc_, content.c_str(), content.size()) == VET_OK);
    return dbc_loaded_;
}

void VetronicsGateway::init(uint64_t now_us) {
    vet_j1939_bam_rx_init(&bam_rx_);
    vet_isotp_init(&isotp_, kUdsRespCanId, kUdsReqCanId, true, 8U, 0U);
    vet_uds_init(&uds_, now_us);
    tcu_seen_once_ = false;
    tcu_last_seen_us_ = now_us;
    estop_latched_ = false;
    external_fire_alarm_ = false;
    dm1_fire_alarm_ = false;
    last_chassis_tx_us_ = 0ULL;
    alarms_.clear();
}

void VetronicsGateway::set_hull_attitude(double pitch_deg, double roll_deg) {
    telemetry_.hull_pitch_deg = pitch_deg;
    telemetry_.hull_roll_deg = roll_deg;
}

void VetronicsGateway::set_nbc_overpressure(double kpa) {
    telemetry_.nbc_overpressure_kpa = kpa;
}

void VetronicsGateway::set_fire_alarm(bool active) {
    external_fire_alarm_ = active;
}

void VetronicsGateway::reset_safety_latch() {
    if (!external_fire_alarm_) {
        dm1_fire_alarm_ = false;
        estop_latched_ = false;
    }
}

void VetronicsGateway::ingest_frame(const vet_can_frame_t &frame, uint64_t now_us) {
    telemetry_.frames_decoded++;

    /* 1. ISO-TP / UDS Diagnostics Handling */
    if (frame.is_extended && (frame.id == kUdsReqCanId)) {
        vet_can_frame_t fc_frame{};
        bool send_fc = false;
        bool rx_done = false;
        if (vet_isotp_rx_feed(&isotp_, &frame, now_us, &fc_frame, &send_fc, &rx_done) == VET_OK) {
            if (send_fc && can_) {
                (void)can_->send(fc_frame);
            }
            if (rx_done) {
                uint8_t req_buf[VET_ISOTP_MAX_PAYLOAD] = {0};
                uint16_t req_len = 0U;
                if (vet_isotp_rx_consume(&isotp_, req_buf, sizeof(req_buf), &req_len) == VET_OK) {
                    sync_uds_telemetry();
                    uint8_t resp_buf[VET_ISOTP_MAX_PAYLOAD] = {0};
                    size_t resp_len = 0U;
                    if ((vet_uds_process_request(&uds_, req_buf, req_len, resp_buf,
                                                 sizeof(resp_buf), &resp_len, now_us) == VET_OK) &&
                        (resp_len > 0U)) {
                        (void)vet_isotp_tx_start(&isotp_, resp_buf, static_cast<uint16_t>(resp_len), now_us);
                    }
                }
            }
        }
        return;
    }

    if (!frame.is_extended) {
        return;
    }

    vet_j1939_id_t jid = vet_j1939_unpack_id(frame.id);

    /* 2. J1939-21 BAM Multi-Frame Reassembly (e.g., multi-DTC DM1) */
    if ((jid.pgn == VET_J1939_PGN_TP_CM) || (jid.pgn == VET_J1939_PGN_TP_DT)) {
        bool bam_complete = false;
        if ((vet_j1939_bam_rx_feed(&bam_rx_, &frame, now_us, &bam_complete) == VET_OK) && bam_complete) {
            if (bam_rx_.target_pgn == VET_J1939_PGN_DM1) {
                if (vet_j1939_decode_dm1_payload(bam_rx_.payload, bam_rx_.total_len, &last_dm1_) == VET_OK) {
                    telemetry_.active_j1939_dtc_count = last_dm1_.dtc_count;
                    dm1_fire_alarm_ = false;
                    for (size_t i = 0U; i < last_dm1_.dtc_count; ++i) {
                        uint32_t dtc_code = (last_dm1_.dtcs[i].spn & 0x7FFFFU) |
                                            (static_cast<uint32_t>(last_dm1_.dtcs[i].fmi & 0x1FU) << 19U);
                        (void)vet_uds_add_dtc(&uds_, dtc_code, 0x09U);
                        if (last_dm1_.dtcs[i].spn == 520100U) {
                            dm1_fire_alarm_ = true;
                        }
                    }
                }
            }
        }
        return;
    }

    /* 3. Single-frame DM1 */
    if (jid.pgn == VET_J1939_PGN_DM1) {
        if (vet_j1939_decode_dm1_payload(frame.data, frame.dlc, &last_dm1_) == VET_OK) {
            telemetry_.active_j1939_dtc_count = last_dm1_.dtc_count;
            dm1_fire_alarm_ = false;
            for (size_t i = 0U; i < last_dm1_.dtc_count; ++i) {
                uint32_t dtc_code = (last_dm1_.dtcs[i].spn & 0x7FFFFU) |
                                    (static_cast<uint32_t>(last_dm1_.dtcs[i].fmi & 0x1FU) << 19U);
                (void)vet_uds_add_dtc(&uds_, dtc_code, 0x09U);
                if (last_dm1_.dtcs[i].spn == 520100U) {
                    dm1_fire_alarm_ = true;
                }
            }
        }
        return;
    }

    /* 4. DBC-driven decoding when DBC is loaded, with J1939 codec fallback */
    if (dbc_loaded_) {
        const vet_dbc_message_t *dmsg = vet_dbc_find_message(&dbc_, frame.id, frame.is_extended);
        if (dmsg != nullptr) {
            auto read_sig = [&](const char *sig_name, double &target) {
                const vet_dbc_signal_t *s = vet_dbc_find_signal(dmsg, sig_name);
                if (s != nullptr) {
                    double v = 0.0;
                    if (vet_dbc_decode_physical(frame.data, s, &v) == VET_OK) {
                        target = v;
                    }
                }
            };

            if (jid.pgn == VET_J1939_PGN_EEC1) {
                read_sig("EngineSpeedRpm", telemetry_.engine_rpm);
                read_sig("DriverDemandTorquePct", telemetry_.driver_demand_pct);
                read_sig("ActualEngTorquePct", telemetry_.actual_torque_pct);
                return;
            }
            if (jid.pgn == VET_J1939_PGN_ETC2) {
                double g = 0.0;
                read_sig("CurrentGear", g);
                telemetry_.current_gear = static_cast<int8_t>(std::llround(g));
                read_sig("ActualGearRatio", telemetry_.gear_ratio);
                tcu_seen_once_ = true;
                tcu_last_seen_us_ = now_us;
                return;
            }
            if (jid.pgn == VET_J1939_PGN_ET1) {
                read_sig("EngineCoolantTempC", telemetry_.coolant_temp_c);
                read_sig("EngineOilTempC", telemetry_.oil_temp_c);
                return;
            }
            if (jid.pgn == VET_J1939_PGN_EFL_P1) {
                read_sig("FuelDeliveryPressureKpa", telemetry_.fuel_pressure_kpa);
                read_sig("EngineOilPressureKpa", telemetry_.oil_pressure_kpa);
                read_sig("CoolantLevelPct", telemetry_.coolant_level_pct);
                return;
            }
            if (jid.pgn == VET_J1939_PGN_CCVS) {
                read_sig("WheelBasedVehicleSpeedKmh", telemetry_.wheel_speed_kmh);
                return;
            }
            if (jid.pgn == VET_J1939_PGN_VEP1) {
                double cur = 0.0;
                read_sig("NetBatteryCurrentA", cur);
                telemetry_.net_battery_current_a = static_cast<int16_t>(std::llround(cur));
                read_sig("AlternatorPotentialV", telemetry_.alternator_voltage_v);
                read_sig("ElectricalPotentialV", telemetry_.battery_voltage_v);
                return;
            }
        }
    }

    /* Direct C11 J1939 fallback if no DBC file loaded */
    if (jid.pgn == VET_J1939_PGN_EEC1) {
        vet_j1939_eec1_t m{};
        if (vet_j1939_decode_eec1(&frame, &m) == VET_OK) {
            telemetry_.engine_rpm = m.engine_rpm;
            telemetry_.driver_demand_pct = static_cast<double>(m.driver_demand_pct);
            telemetry_.actual_torque_pct = static_cast<double>(m.actual_torque_pct);
        }
    } else if (jid.pgn == VET_J1939_PGN_ETC2) {
        vet_j1939_etc2_t m{};
        if (vet_j1939_decode_etc2(&frame, &m) == VET_OK) {
            telemetry_.current_gear = m.current_gear;
            telemetry_.gear_ratio = m.actual_gear_ratio;
            tcu_seen_once_ = true;
            tcu_last_seen_us_ = now_us;
        }
    } else if (jid.pgn == VET_J1939_PGN_ET1) {
        vet_j1939_et1_t m{};
        if (vet_j1939_decode_et1(&frame, &m) == VET_OK) {
            telemetry_.coolant_temp_c = static_cast<double>(m.coolant_temp_c);
            telemetry_.oil_temp_c = m.oil_temp_c;
        }
    } else if (jid.pgn == VET_J1939_PGN_EFL_P1) {
        vet_j1939_eflp1_t m{};
        if (vet_j1939_decode_eflp1(&frame, &m) == VET_OK) {
            telemetry_.fuel_pressure_kpa = static_cast<double>(m.fuel_pressure_kpa);
            telemetry_.oil_pressure_kpa = static_cast<double>(m.oil_pressure_kpa);
            telemetry_.coolant_level_pct = m.coolant_level_pct;
        }
    } else if (jid.pgn == VET_J1939_PGN_CCVS) {
        vet_j1939_ccvs_t m{};
        if (vet_j1939_decode_ccvs(&frame, &m) == VET_OK) {
            telemetry_.wheel_speed_kmh = m.wheel_speed_kmh;
        }
    } else if (jid.pgn == VET_J1939_PGN_VEP1) {
        vet_j1939_vep1_t m{};
        if (vet_j1939_decode_vep1(&frame, &m) == VET_OK) {
            telemetry_.net_battery_current_a = m.net_battery_current_a;
            telemetry_.alternator_voltage_v = m.alternator_voltage_v;
            telemetry_.battery_voltage_v = m.battery_voltage_v;
        }
    }
}

void VetronicsGateway::upsert_alarm(uint32_t alarm_id,
                                    AlarmSeverity sev,
                                    const std::string &code,
                                    const std::string &msg,
                                    bool condition_active,
                                    uint64_t now_us) {
    for (auto &a : alarms_) {
        if (a.id == alarm_id) {
            if (condition_active && !a.active) {
                a.active = true;
                a.acknowledged = false;
                a.raised_us = now_us;
            } else if (!condition_active) {
                a.active = false;
            }
            return;
        }
    }
    if (condition_active) {
        alarms_.push_back(MilitaryAlarm{alarm_id, sev, code, msg, true, false, now_us});
        std::sort(alarms_.begin(), alarms_.end(), [](const MilitaryAlarm &x, const MilitaryAlarm &y) {
            if (static_cast<uint8_t>(x.severity) != static_cast<uint8_t>(y.severity)) {
                return static_cast<uint8_t>(x.severity) > static_cast<uint8_t>(y.severity);
            }
            return x.id < y.id;
        });
    }
}

void VetronicsGateway::acknowledge_alarm(uint32_t alarm_id) {
    for (auto &a : alarms_) {
        if (a.id == alarm_id) {
            a.acknowledged = true;
        }
    }
}

void VetronicsGateway::acknowledge_all_alarms() {
    for (auto &a : alarms_) {
        a.acknowledged = true;
    }
}

void VetronicsGateway::evaluate_safety_and_alarms(uint64_t now_us) {
    bool tcu_timeout = tcu_seen_once_ && (now_us >= tcu_last_seen_us_) &&
                       ((now_us - tcu_last_seen_us_) > kTcuWatchdogUs);
    bool coolant_high = (telemetry_.coolant_temp_c >= 108.0);
    bool oil_low = (telemetry_.engine_rpm > 500.0) && (telemetry_.oil_pressure_kpa <= 115.0);
    bool battery_low = (telemetry_.battery_voltage_v > 0.1) && (telemetry_.battery_voltage_v < 21.5);
    bool fire = external_fire_alarm_ || dm1_fire_alarm_;

    if (fire) {
        estop_latched_ = true;
    }

    telemetry_.tcu_heartbeat_ok = !tcu_timeout;
    telemetry_.fire_alarm_active = fire || estop_latched_;

    uint32_t mask = 0U;
    if (tcu_timeout) mask |= kBitFaultTcuTimeout;
    if (coolant_high) mask |= kBitFaultCoolantHigh;
    if (oil_low) mask |= kBitFaultOilPressureLow;
    if (battery_low) mask |= kBitFaultBatteryLow;
    if (telemetry_.fire_alarm_active) mask |= kBitFaultEngineFire;
    if (telemetry_.active_j1939_dtc_count >= 2U) mask |= kBitFaultMultiDtcActive;
    telemetry_.bit_fault_mask = mask;

    if (telemetry_.fire_alarm_active) {
        telemetry_.safety_mode = SafetyMode::EMERGENCY_STOP;
        (void)vet_uds_add_dtc(&uds_, 0xF00100U, 0x09U);
    } else if (tcu_timeout || coolant_high || oil_low || battery_low) {
        telemetry_.safety_mode = SafetyMode::LIMP_HOME;
        if (tcu_timeout) (void)vet_uds_add_dtc(&uds_, 0xC10100U, 0x09U);
        if (coolant_high) (void)vet_uds_add_dtc(&uds_, 0x000110U, 0x09U);
        if (oil_low) (void)vet_uds_add_dtc(&uds_, 0x000100U, 0x09U);
        if (battery_low) (void)vet_uds_add_dtc(&uds_, 0x000168U, 0x09U);
    } else {
        telemetry_.safety_mode = SafetyMode::NORMAL;
    }

    upsert_alarm(1U, AlarmSeverity::WARNING, "WARN-FIRE", "ENGINE BAY FIRE — EMERGENCY STOP",
                 telemetry_.fire_alarm_active, now_us);
    upsert_alarm(2U, AlarmSeverity::CAUTION, "CAUT-TCU-WD", "TCU CAN HEARTBEAT LOST (>350ms) — LIMP HOME",
                 tcu_timeout, now_us);
    upsert_alarm(3U, AlarmSeverity::CAUTION, "CAUT-COOLANT", "POWERPACK COOLANT OVERHEAT (>=108C) — LIMP HOME",
                 coolant_high, now_us);
    upsert_alarm(4U, AlarmSeverity::CAUTION, "CAUT-OIL-P", "POWERPACK LOW OIL PRESSURE (<=115kPa) — LIMP HOME",
                 oil_low, now_us);
    upsert_alarm(5U, AlarmSeverity::CAUTION, "CAUT-24V-BUS", "24V TACTICAL BUS UNDERVOLTAGE (<21.5V)",
                 battery_low, now_us);
    upsert_alarm(6U, AlarmSeverity::ADVISORY, "ADV-BAM-DM1", "MULTI-DTC J1939 BAM DIAGNOSTIC ACTIVE",
                 telemetry_.active_j1939_dtc_count >= 2U, now_us);
}

void VetronicsGateway::publish_chassis_safety(uint64_t now_us) {
    if (!can_) {
        return;
    }
    vet_can_frame_t f{};
    f.id = kChassisSafetyId;
    f.dlc = VET_CAN_MAX_DLC;
    f.is_extended = true;
    f.timestamp_us = now_us;

    if (dbc_loaded_) {
        const vet_dbc_message_t *dmsg = vet_dbc_find_message(&dbc_, kChassisSafetyId, true);
        if (dmsg != nullptr) {
            auto put_sig = [&](const char *name, double val) {
                const vet_dbc_signal_t *s = vet_dbc_find_signal(dmsg, name);
                if (s != nullptr) {
                    (void)vet_dbc_encode_physical(f.data, s, val);
                }
            };
            put_sig("FireAlarmActive", telemetry_.fire_alarm_active ? 1.0 : 0.0);
            put_sig("NbcOverpressureKpa", telemetry_.nbc_overpressure_kpa);
            put_sig("SafetyOperatingMode", static_cast<double>(static_cast<uint8_t>(telemetry_.safety_mode)));
            put_sig("HullPitchDeg_BE", telemetry_.hull_pitch_deg);
            put_sig("HullRollDeg_BE", telemetry_.hull_roll_deg);
            (void)can_->send(f);
            return;
        }
    }

    f.data[0] = telemetry_.fire_alarm_active ? 1U : 0U;
    f.data[1] = static_cast<uint8_t>(std::llround(telemetry_.nbc_overpressure_kpa * 10.0));
    f.data[2] = static_cast<uint8_t>(telemetry_.safety_mode);
    (void)can_->send(f);
}

void VetronicsGateway::sync_uds_telemetry() {
    uds_.telemetry.engine_rpm = static_cast<uint16_t>(std::max<long long>(0LL, std::llround(telemetry_.engine_rpm)));
    uds_.telemetry.coolant_temp_c = static_cast<int16_t>(std::llround(telemetry_.coolant_temp_c));
    uds_.telemetry.oil_pressure_kpa = static_cast<uint16_t>(std::max<long long>(0LL, std::llround(telemetry_.oil_pressure_kpa)));
    uds_.telemetry.battery_mv = static_cast<uint16_t>(std::max<long long>(0LL, std::llround(telemetry_.battery_voltage_v * 1000.0)));
    uds_.telemetry.speed_kmh_x10 = static_cast<uint16_t>(std::max<long long>(0LL, std::llround(telemetry_.wheel_speed_kmh * 10.0)));
    uds_.telemetry.safety_mode = static_cast<uint8_t>(telemetry_.safety_mode);
    uds_.telemetry.ibit_fault_mask = telemetry_.bit_fault_mask;
}

void VetronicsGateway::step(uint64_t now_us) {
    vet_uds_tick(&uds_, now_us);

    if (can_) {
        vet_can_frame_t frame{};
        while (can_->receive(frame)) {
            ingest_frame(frame, now_us);
        }
    }

    evaluate_safety_and_alarms(now_us);
    sync_uds_telemetry();

    if ((last_chassis_tx_us_ == 0ULL) || ((now_us - last_chassis_tx_us_) >= 50000ULL)) {
        last_chassis_tx_us_ = now_us;
        publish_chassis_safety(now_us);
    }

    /* Poll ISO-TP TX queue for outgoing UDS responses */
    if (can_) {
        vet_can_frame_t tx_f{};
        bool has_tx = false;
        if ((vet_isotp_tx_poll(&isotp_, now_us, &tx_f, &has_tx) == VET_OK) && has_tx) {
            (void)can_->send(tx_f);
        }
    }
}

} /* namespace vetronics */
