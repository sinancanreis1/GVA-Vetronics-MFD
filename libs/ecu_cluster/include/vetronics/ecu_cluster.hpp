#ifndef VETRONICS_ECU_CLUSTER_HPP
#define VETRONICS_ECU_CLUSTER_HPP

#include "vetronics/can_hal.hpp"
#include "vetronics/j1939.h"

#include <cstdint>
#include <memory>

namespace vetronics {

enum class SafetyMode : uint8_t {
    NORMAL = 0U,
    LIMP_HOME = 1U,
    EMERGENCY_STOP = 2U
};

struct PowerpackFaults {
    bool overheat{false};
    bool low_oil_pressure{false};
    bool engine_fire{false};
};

class ArmoredPowerpackEcu {
public:
    explicit ArmoredPowerpackEcu(std::shared_ptr<ICanInterface> can_if);

    void set_throttle_pct(double pct);
    void set_brake(bool active);
    void set_faults(const PowerpackFaults &faults) { faults_ = faults; }
    PowerpackFaults faults() const { return faults_; }

    void step(uint64_t now_us, uint64_t dt_us);

    double rpm() const { return rpm_; }
    double speed_kmh() const { return speed_kmh_; }
    double coolant_temp_c() const { return coolant_temp_c_; }
    double oil_pressure_kpa() const { return oil_pressure_kpa_; }
    SafetyMode applied_safety_mode() const { return safety_mode_; }

private:
    void process_rx();
    void transmit_dm1(uint64_t now_us);

    std::shared_ptr<ICanInterface> can_;
    double throttle_pct_{0.0};
    bool brake_active_{false};
    PowerpackFaults faults_{};

    SafetyMode safety_mode_{SafetyMode::NORMAL};
    double rpm_{680.0};
    double torque_pct_{12.0};
    double speed_kmh_{0.0};
    double coolant_temp_c_{84.0};
    double fuel_temp_c_{42.0};
    double oil_temp_c_{92.0};
    double oil_pressure_kpa_{410.0};
    double fuel_pressure_kpa_{450.0};
    double coolant_level_pct_{98.0};

    uint64_t last_eec1_us_{0};
    uint64_t last_ccvs_us_{0};
    uint64_t last_eflp1_us_{0};
    uint64_t last_et1_us_{0};
    uint64_t last_dm1_us_{0};
    uint64_t last_bam_frame_us_{0};
    vet_j1939_bam_tx_t bam_tx_{};
};

class TransmissionTcu {
public:
    explicit TransmissionTcu(std::shared_ptr<ICanInterface> can_if);

    void inject_bus_dropout(bool dropped) { bus_dropout_ = dropped; }
    bool is_bus_dropped() const { return bus_dropout_; }

    void step(uint64_t now_us);

    int8_t current_gear() const { return current_gear_; }
    double gear_ratio() const { return gear_ratio_; }

private:
    void process_rx();

    std::shared_ptr<ICanInterface> can_;
    bool bus_dropout_{false};
    SafetyMode safety_mode_{SafetyMode::NORMAL};
    double vehicle_speed_kmh_{0.0};
    int8_t selected_gear_{1};
    int8_t current_gear_{1};
    double gear_ratio_{3.85};
    uint64_t last_etc2_us_{0};
};

class TacticalBmsEcu {
public:
    explicit TacticalBmsEcu(std::shared_ptr<ICanInterface> can_if);

    void inject_low_voltage(bool low_v) { low_voltage_fault_ = low_v; }
    bool is_low_voltage_injected() const { return low_voltage_fault_; }

    void step(uint64_t now_us);

    double battery_voltage_v() const { return battery_voltage_v_; }
    double alternator_voltage_v() const { return alternator_voltage_v_; }

private:
    void process_rx();

    std::shared_ptr<ICanInterface> can_;
    bool low_voltage_fault_{false};
    double engine_rpm_{680.0};
    double alternator_voltage_v_{28.4};
    double battery_voltage_v_{27.9};
    int16_t net_current_a_{28};
    uint64_t last_vep1_us_{0};
};

} /* namespace vetronics */

#endif /* VETRONICS_ECU_CLUSTER_HPP */
