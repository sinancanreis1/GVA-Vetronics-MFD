#ifndef VETRONICS_GATEWAY_HPP
#define VETRONICS_GATEWAY_HPP

#include "vetronics/can_hal.hpp"
#include "vetronics/dbc_codec.h"
#include "vetronics/ecu_cluster.hpp"
#include "vetronics/isotp.h"
#include "vetronics/j1939.h"
#include "vetronics/uds.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vetronics {

/* Built-In Test (PBIT/CBIT/IBIT) Fault Bitmask */
constexpr uint32_t kBitFaultTcuTimeout     = (1U << 0U);
constexpr uint32_t kBitFaultCoolantHigh    = (1U << 1U);
constexpr uint32_t kBitFaultOilPressureLow = (1U << 2U);
constexpr uint32_t kBitFaultBatteryLow     = (1U << 3U);
constexpr uint32_t kBitFaultEngineFire     = (1U << 4U);
constexpr uint32_t kBitFaultMultiDtcActive = (1U << 5U);

enum class AlarmSeverity : uint8_t {
    ADVISORY = 0U,
    CAUTION = 1U,
    WARNING = 2U
};

struct MilitaryAlarm {
    uint32_t id{0};
    AlarmSeverity severity{AlarmSeverity::ADVISORY};
    std::string code;
    std::string message;
    bool active{true};
    bool acknowledged{false};
    uint64_t raised_us{0};
};

struct VehicleTelemetrySnapshot {
    double engine_rpm{0.0};
    double actual_torque_pct{0.0};
    double driver_demand_pct{0.0};
    double wheel_speed_kmh{0.0};
    int8_t current_gear{0};
    double gear_ratio{0.0};
    double coolant_temp_c{82.0};
    double oil_temp_c{90.0};
    double oil_pressure_kpa{400.0};
    double fuel_pressure_kpa{450.0};
    double coolant_level_pct{98.0};
    double battery_voltage_v{27.8};
    double alternator_voltage_v{28.4};
    int16_t net_battery_current_a{0};
    double hull_pitch_deg{0.0};
    double hull_roll_deg{0.0};
    double nbc_overpressure_kpa{0.4};
    bool fire_alarm_active{false};
    bool tcu_heartbeat_ok{true};
    SafetyMode safety_mode{SafetyMode::NORMAL};
    uint32_t bit_fault_mask{0U};
    size_t active_j1939_dtc_count{0U};
    uint64_t frames_decoded{0U};
};

class VetronicsGateway {
public:
    static constexpr uint32_t kUdsReqCanId = 0x18DA21F1U;
    static constexpr uint32_t kUdsRespCanId = 0x18DAF121U;
    static constexpr uint64_t kTcuWatchdogUs = 350000ULL; /* 350 ms ISO 26262 heartbeat */

    explicit VetronicsGateway(std::shared_ptr<ICanInterface> can_if);

    bool load_dbc_file(const std::string &dbc_path);
    void init(uint64_t now_us);

    /* External chassis sensors / crew switches */
    void set_hull_attitude(double pitch_deg, double roll_deg);
    void set_nbc_overpressure(double kpa);
    void set_fire_alarm(bool active);
    void reset_safety_latch();

    /* Direct frame ingestion (used by both live CAN RX and .asc log replay) */
    void ingest_frame(const vet_can_frame_t &frame, uint64_t now_us);

    /* Main periodic step: drains CAN RX, evaluates ISO 26262 safety, sends CHASSIS_SAFETY & ISO-TP TX */
    void step(uint64_t now_us);

    const VehicleTelemetrySnapshot &telemetry() const { return telemetry_; }
    const std::vector<MilitaryAlarm> &alarms() const { return alarms_; }
    const vet_j1939_dm1_t &last_dm1() const { return last_dm1_; }
    const vet_uds_server_t &uds_server() const { return uds_; }
    vet_uds_server_t &uds_server_mut() { return uds_; }

    void acknowledge_alarm(uint32_t alarm_id);
    void acknowledge_all_alarms();

private:
    void evaluate_safety_and_alarms(uint64_t now_us);
    void upsert_alarm(uint32_t alarm_id, AlarmSeverity sev, const std::string &code,
                      const std::string &msg, bool condition_active, uint64_t now_us);
    void publish_chassis_safety(uint64_t now_us);
    void sync_uds_telemetry();

    std::shared_ptr<ICanInterface> can_;
    vet_dbc_db_t dbc_{};
    bool dbc_loaded_{false};

    vet_j1939_bam_rx_t bam_rx_{};
    vet_j1939_dm1_t last_dm1_{};
    vet_isotp_link_t isotp_{};
    vet_uds_server_t uds_{};

    VehicleTelemetrySnapshot telemetry_{};
    std::vector<MilitaryAlarm> alarms_;

    bool tcu_seen_once_{false};
    uint64_t tcu_last_seen_us_{0};
    bool estop_latched_{false};
    bool external_fire_alarm_{false};
    bool dm1_fire_alarm_{false};
    uint64_t last_chassis_tx_us_{0};
};

} /* namespace vetronics */

#endif /* VETRONICS_GATEWAY_HPP */
