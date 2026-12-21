#include "vetronics/ecu_cluster.hpp"

#include <algorithm>
#include <cmath>

namespace vetronics {

namespace {

constexpr uint32_t kChassisSafetyCanId = 0x18FF1021U;

double clamp_d(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

} /* namespace */

ArmoredPowerpackEcu::ArmoredPowerpackEcu(std::shared_ptr<ICanInterface> can_if) : can_(std::move(can_if)) {
    vet_j1939_bam_tx_init(&bam_tx_);
}

void ArmoredPowerpackEcu::set_throttle_pct(double pct) {
    throttle_pct_ = clamp_d(pct, 0.0, 100.0);
}

void ArmoredPowerpackEcu::set_brake(bool active) {
    brake_active_ = active;
}

void ArmoredPowerpackEcu::process_rx() {
    vet_can_frame_t frame{};
    while (can_->receive(frame)) {
        if (frame.is_extended && (frame.id == kChassisSafetyCanId) && (frame.dlc >= 3U)) {
            uint8_t mode_raw = static_cast<uint8_t>(frame.data[2] & 0x0FU);
            if (mode_raw <= 2U) {
                safety_mode_ = static_cast<SafetyMode>(mode_raw);
            }
        }
    }
}

void ArmoredPowerpackEcu::transmit_dm1(uint64_t now_us) {
    vet_j1939_dm1_t dm1{};
    if (faults_.overheat) {
        dm1.amber_warn_lamp = 1U;
        dm1.dtcs[dm1.dtc_count++] = {110U, 0U, 1U}; /* SPN 110 FMI 0: Coolant Temp High */
    }
    if (faults_.low_oil_pressure) {
        dm1.amber_warn_lamp = 1U;
        dm1.dtcs[dm1.dtc_count++] = {100U, 1U, 1U}; /* SPN 100 FMI 1: Oil Pressure Low */
    }
    if (faults_.engine_fire) {
        dm1.red_stop_lamp = 1U;
        dm1.mil_lamp = 1U;
        dm1.dtcs[dm1.dtc_count++] = {520100U, 31U, 1U}; /* Proprietary SPN: Engine Bay Fire */
    }

    if (dm1.dtc_count <= 1U) {
        vet_can_frame_t f{};
        if (vet_j1939_encode_dm1_single(&f, VET_J1939_SA_ENGINE, &dm1) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    } else if (!bam_tx_.active) {
        uint8_t payload[96] = {0};
        size_t payload_len = 0U;
        if (vet_j1939_encode_dm1_payload(&dm1, payload, sizeof(payload), &payload_len) == VET_OK) {
            (void)vet_j1939_bam_tx_start(&bam_tx_,
                                         VET_J1939_SA_ENGINE,
                                         VET_J1939_PGN_DM1,
                                         payload,
                                         static_cast<uint16_t>(payload_len));
        }
    }
}

void ArmoredPowerpackEcu::step(uint64_t now_us, uint64_t dt_us) {
    process_rx();

    double dt = static_cast<double>(dt_us) / 1e6;
    if (dt <= 0.0) {
        dt = 0.02;
    }

    if (faults_.engine_fire) {
        safety_mode_ = SafetyMode::EMERGENCY_STOP;
    }

    double eff_throttle = throttle_pct_;
    double max_speed = 70.0;
    if (safety_mode_ == SafetyMode::LIMP_HOME) {
        eff_throttle = std::min(eff_throttle, 42.0);
        max_speed = 24.0;
    } else if (safety_mode_ == SafetyMode::EMERGENCY_STOP) {
        eff_throttle = 0.0;
        max_speed = 0.0;
    }

    double target_rpm = (safety_mode_ == SafetyMode::EMERGENCY_STOP) ? 0.0 : (680.0 + (eff_throttle * 17.2));
    rpm_ += (target_rpm - rpm_) * std::min(1.0, dt * 3.0);
    if (rpm_ < 5.0) {
        rpm_ = 0.0;
    }

    torque_pct_ = (safety_mode_ == SafetyMode::EMERGENCY_STOP) ? 0.0 : eff_throttle;

    double target_speed = brake_active_ ? 0.0 : clamp_d((eff_throttle / 100.0) * 70.0, 0.0, max_speed);
    double accel_rate = brake_active_ ? 4.5 : ((speed_kmh_ > target_speed) ? 2.2 : 1.2);
    speed_kmh_ += (target_speed - speed_kmh_) * std::min(1.0, dt * accel_rate);
    if (speed_kmh_ < 0.05) {
        speed_kmh_ = 0.0;
    }

    double target_coolant = faults_.overheat ? 114.0 : (82.0 + (torque_pct_ * 0.14));
    coolant_temp_c_ += (target_coolant - coolant_temp_c_) * std::min(1.0, dt * 1.8);
    oil_temp_c_ = coolant_temp_c_ + 8.5;

    if (safety_mode_ == SafetyMode::EMERGENCY_STOP) {
        oil_pressure_kpa_ += (0.0 - oil_pressure_kpa_) * std::min(1.0, dt * 4.0);
    } else {
        double target_oil = faults_.low_oil_pressure ? 88.0 : (240.0 + (rpm_ * 0.14));
        oil_pressure_kpa_ += (target_oil - oil_pressure_kpa_) * std::min(1.0, dt * 3.5);
    }

    /* Periodic J1939 Transmissions */
    if ((last_eec1_us_ == 0ULL) || ((now_us - last_eec1_us_) >= 20000ULL)) {
        last_eec1_us_ = now_us;
        vet_j1939_eec1_t m{1U, static_cast<int16_t>(std::llround(throttle_pct_)),
                           static_cast<int16_t>(std::llround(torque_pct_)), rpm_};
        vet_can_frame_t f{};
        if (vet_j1939_encode_eec1(&f, VET_J1939_SA_ENGINE, &m) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    }

    if ((last_ccvs_us_ == 0ULL) || ((now_us - last_ccvs_us_) >= 50000ULL)) {
        last_ccvs_us_ = now_us;
        vet_j1939_ccvs_t m{speed_kmh_,
                           static_cast<uint8_t>((speed_kmh_ < 0.1) ? 1U : 0U),
                           static_cast<uint8_t>(brake_active_ ? 1U : 0U)};
        vet_can_frame_t f{};
        if (vet_j1939_encode_ccvs(&f, VET_J1939_SA_ENGINE, &m) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    }

    if ((last_eflp1_us_ == 0ULL) || ((now_us - last_eflp1_us_) >= 100000ULL)) {
        last_eflp1_us_ = now_us;
        vet_j1939_eflp1_t m{static_cast<uint16_t>(std::llround(fuel_pressure_kpa_)),
                            static_cast<uint16_t>(std::llround(std::max(0.0, oil_pressure_kpa_))),
                            coolant_level_pct_};
        vet_can_frame_t f{};
        if (vet_j1939_encode_eflp1(&f, VET_J1939_SA_ENGINE, &m) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    }

    if ((last_et1_us_ == 0ULL) || ((now_us - last_et1_us_) >= 200000ULL)) {
        last_et1_us_ = now_us;
        vet_j1939_et1_t m{static_cast<int16_t>(std::llround(coolant_temp_c_)),
                          static_cast<int16_t>(std::llround(fuel_temp_c_)),
                          oil_temp_c_};
        vet_can_frame_t f{};
        if (vet_j1939_encode_et1(&f, VET_J1939_SA_ENGINE, &m) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    }

    if ((last_dm1_us_ == 0ULL) || ((now_us - last_dm1_us_) >= 500000ULL)) {
        last_dm1_us_ = now_us;
        transmit_dm1(now_us);
    }

    /* Pace J1939-21 BAM multi-frame packets every 50 ms */
    if (bam_tx_.active && ((last_bam_frame_us_ == 0ULL) || ((now_us - last_bam_frame_us_) >= 50000ULL))) {
        last_bam_frame_us_ = now_us;
        vet_can_frame_t bf{};
        bool has_bf = false;
        if ((vet_j1939_bam_tx_next_frame(&bam_tx_, &bf, &has_bf) == VET_OK) && has_bf) {
            bf.timestamp_us = now_us;
            (void)can_->send(bf);
        }
    }
}

TransmissionTcu::TransmissionTcu(std::shared_ptr<ICanInterface> can_if) : can_(std::move(can_if)) {}

void TransmissionTcu::process_rx() {
    vet_can_frame_t frame{};
    while (can_->receive(frame)) {
        if (!frame.is_extended) {
            continue;
        }
        if ((frame.id == kChassisSafetyCanId) && (frame.dlc >= 3U)) {
            uint8_t mode_raw = static_cast<uint8_t>(frame.data[2] & 0x0FU);
            if (mode_raw <= 2U) {
                safety_mode_ = static_cast<SafetyMode>(mode_raw);
            }
            continue;
        }
        vet_j1939_id_t jid = vet_j1939_unpack_id(frame.id);
        if (jid.pgn == VET_J1939_PGN_CCVS) {
            vet_j1939_ccvs_t ccvs{};
            if (vet_j1939_decode_ccvs(&frame, &ccvs) == VET_OK) {
                vehicle_speed_kmh_ = ccvs.wheel_speed_kmh;
            }
        }
    }
}

void TransmissionTcu::step(uint64_t now_us) {
    process_rx();

    static constexpr double kRatios[7] = {0.0, 3.85, 2.45, 1.68, 1.22, 0.94, 0.74};

    if (safety_mode_ == SafetyMode::EMERGENCY_STOP) {
        selected_gear_ = 0;
        current_gear_ = 0;
        gear_ratio_ = 0.0;
    } else {
        int8_t g = 1;
        if (vehicle_speed_kmh_ > 56.0) {
            g = 6;
        } else if (vehicle_speed_kmh_ > 44.0) {
            g = 5;
        } else if (vehicle_speed_kmh_ > 32.0) {
            g = 4;
        } else if (vehicle_speed_kmh_ > 20.0) {
            g = 3;
        } else if (vehicle_speed_kmh_ > 10.0) {
            g = 2;
        }
        if ((safety_mode_ == SafetyMode::LIMP_HOME) && (g > 2)) {
            g = 2;
        }
        selected_gear_ = g;
        current_gear_ = g;
        gear_ratio_ = kRatios[static_cast<size_t>(g)];
    }

    if (bus_dropout_) {
        return;
    }

    if ((last_etc2_us_ == 0ULL) || ((now_us - last_etc2_us_) >= 100000ULL)) {
        last_etc2_us_ = now_us;
        vet_j1939_etc2_t m{selected_gear_, gear_ratio_, current_gear_};
        vet_can_frame_t f{};
        if (vet_j1939_encode_etc2(&f, VET_J1939_SA_TCU, &m) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    }
}

TacticalBmsEcu::TacticalBmsEcu(std::shared_ptr<ICanInterface> can_if) : can_(std::move(can_if)) {}

void TacticalBmsEcu::process_rx() {
    vet_can_frame_t frame{};
    while (can_->receive(frame)) {
        if (!frame.is_extended) {
            continue;
        }
        vet_j1939_id_t jid = vet_j1939_unpack_id(frame.id);
        if (jid.pgn == VET_J1939_PGN_EEC1) {
            vet_j1939_eec1_t eec1{};
            if (vet_j1939_decode_eec1(&frame, &eec1) == VET_OK) {
                engine_rpm_ = eec1.engine_rpm;
            }
        }
    }
}

void TacticalBmsEcu::step(uint64_t now_us) {
    process_rx();

    if (low_voltage_fault_) {
        alternator_voltage_v_ = 19.6;
        battery_voltage_v_ = 19.8;
        net_current_a_ = -48;
    } else if (engine_rpm_ > 400.0) {
        alternator_voltage_v_ = 28.4;
        battery_voltage_v_ = 27.9;
        net_current_a_ = 28;
    } else {
        alternator_voltage_v_ = 0.0;
        battery_voltage_v_ = 24.2;
        net_current_a_ = -16;
    }

    if ((last_vep1_us_ == 0ULL) || ((now_us - last_vep1_us_) >= 200000ULL)) {
        last_vep1_us_ = now_us;
        vet_j1939_vep1_t m{net_current_a_, alternator_voltage_v_, battery_voltage_v_};
        vet_can_frame_t f{};
        if (vet_j1939_encode_vep1(&f, VET_J1939_SA_BMS, &m) == VET_OK) {
            f.timestamp_us = now_us;
            (void)can_->send(f);
        }
    }
}

} /* namespace vetronics */
