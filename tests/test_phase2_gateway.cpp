#include "vetronics/can_asc_logger.hpp"
#include "vetronics/can_hal.hpp"
#include "vetronics/ecu_cluster.hpp"
#include "vetronics/isotp.h"
#include "vetronics/j1939.h"
#include "vetronics/uds.h"
#include "vetronics/vetronics_gateway.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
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

#define EXPECT_TRUE(x) expect_true((x), #x, __LINE__)

std::string find_dbc_path() {
    const std::vector<std::string> candidates = {
        "config/armored_vehicle.dbc",
        "../config/armored_vehicle.dbc"
    };
    for (const auto &p : candidates) {
        std::ifstream ifs(p);
        if (ifs.is_open()) {
            return p;
        }
    }
    return "config/armored_vehicle.dbc";
}

void test_can_arbitration_and_socketcan() {
    vetronics::VirtualCanBus bus(500000U);
    auto n1 = bus.create_node("NodeA");
    auto n2 = bus.create_node("NodeB");
    auto rx = bus.create_node("Listener");

    vet_can_frame_t low_prio{};
    low_prio.id = 0x18FEF100U;
    low_prio.is_extended = true;
    low_prio.dlc = 8U;

    vet_can_frame_t high_prio{};
    high_prio.id = 0x0CF00400U;
    high_prio.is_extended = true;
    high_prio.dlc = 8U;

    vet_can_frame_t std_high{};
    std_high.id = 0x100U;
    std_high.is_extended = false;
    std_high.dlc = 8U;

    EXPECT_TRUE(n1->send(low_prio));
    EXPECT_TRUE(n2->send(high_prio));
    EXPECT_TRUE(n1->send(std_high));

    EXPECT_TRUE(bus.flush_arbitration(10000ULL) == 3U);

    vet_can_frame_t f1{}, f2{}, f3{};
    EXPECT_TRUE(rx->receive(f1));
    EXPECT_TRUE(rx->receive(f2));
    EXPECT_TRUE(rx->receive(f3));

    /* Expected CAN 2.0B bitwise arbitration order: 0x100 (std, base 0x100) < 0x0CF00400 (base 0x33C) < 0x18FEF100 (base 0x63F) */
    EXPECT_TRUE(!f1.is_extended && f1.id == 0x100U);
    EXPECT_TRUE(f2.is_extended && f2.id == 0x0CF00400U);
    EXPECT_TRUE(f3.is_extended && f3.id == 0x18FEF100U);
    EXPECT_TRUE(bus.bus_stats().bus_load_pct > 0.0);

    vetronics::SocketCanInterface sc("vcan0");
#ifdef __linux__
    EXPECT_TRUE(vetronics::SocketCanInterface::is_platform_supported());
#else
    EXPECT_TRUE(!vetronics::SocketCanInterface::is_platform_supported());
    EXPECT_TRUE(!sc.open());
    EXPECT_TRUE(!sc.last_error().empty());
#endif
}

void test_3ecu_normal_operation() {
    vetronics::VirtualCanBus bus(500000U);
    auto pp_n = bus.create_node("Powerpack");
    auto tcu_n = bus.create_node("TCU");
    auto bms_n = bus.create_node("BMS");
    auto gw_n = bus.create_node("Gateway");

    vetronics::ArmoredPowerpackEcu pp(pp_n);
    vetronics::TransmissionTcu tcu(tcu_n);
    vetronics::TacticalBmsEcu bms(bms_n);
    vetronics::VetronicsGateway gw(gw_n);

    EXPECT_TRUE(gw.load_dbc_file(find_dbc_path()));
    gw.init(0ULL);
    pp.set_throttle_pct(75.0);

    constexpr uint64_t kDt = 20000ULL;
    for (uint64_t now = kDt; now <= 4000000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
    }

    const auto &t = gw.telemetry();
    EXPECT_TRUE(t.safety_mode == vetronics::SafetyMode::NORMAL);
    EXPECT_TRUE(t.engine_rpm > 1800.0);
    EXPECT_TRUE(t.wheel_speed_kmh > 45.0);
    EXPECT_TRUE(t.current_gear >= 4);
    EXPECT_TRUE(t.oil_pressure_kpa > 350.0);
    EXPECT_TRUE(t.battery_voltage_v > 27.0);
    EXPECT_TRUE(t.bit_fault_mask == 0U);
    EXPECT_TRUE(bus.bus_stats().bus_load_pct > 1.0 && bus.bus_stats().bus_load_pct < 20.0);
}

void test_tcu_watchdog_limp_home() {
    vetronics::VirtualCanBus bus(500000U);
    auto pp_n = bus.create_node("Powerpack");
    auto tcu_n = bus.create_node("TCU");
    auto bms_n = bus.create_node("BMS");
    auto gw_n = bus.create_node("Gateway");

    vetronics::ArmoredPowerpackEcu pp(pp_n);
    vetronics::TransmissionTcu tcu(tcu_n);
    vetronics::TacticalBmsEcu bms(bms_n);
    vetronics::VetronicsGateway gw(gw_n);

    EXPECT_TRUE(gw.load_dbc_file(find_dbc_path()));
    gw.init(0ULL);
    pp.set_throttle_pct(85.0);

    constexpr uint64_t kDt = 20000ULL;
    /* Run normal for 2s */
    for (uint64_t now = kDt; now <= 2000000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
    }
    EXPECT_TRUE(gw.telemetry().safety_mode == vetronics::SafetyMode::NORMAL);

    /* Drop TCU CAN bus -> Watchdog (350 ms) must trip LIMP_HOME */
    tcu.inject_bus_dropout(true);
    for (uint64_t now = 2020000ULL; now <= 5000000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
    }

    EXPECT_TRUE(gw.telemetry().safety_mode == vetronics::SafetyMode::LIMP_HOME);
    EXPECT_TRUE(!gw.telemetry().tcu_heartbeat_ok);
    EXPECT_TRUE((gw.telemetry().bit_fault_mask & vetronics::kBitFaultTcuTimeout) != 0U);
    EXPECT_TRUE(pp.applied_safety_mode() == vetronics::SafetyMode::LIMP_HOME);
    EXPECT_TRUE(gw.telemetry().wheel_speed_kmh <= 25.0);
    EXPECT_TRUE(gw.telemetry().actual_torque_pct <= 43.0);

    /* Restore TCU -> must recover cleanly to NORMAL */
    tcu.inject_bus_dropout(false);
    for (uint64_t now = 5020000ULL; now <= 5600000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
    }
    EXPECT_TRUE(gw.telemetry().safety_mode == vetronics::SafetyMode::NORMAL);
    EXPECT_TRUE(gw.telemetry().tcu_heartbeat_ok);
}

void test_bam_multifault_and_fire_estop() {
    vetronics::VirtualCanBus bus(500000U);
    auto pp_n = bus.create_node("Powerpack");
    auto tcu_n = bus.create_node("TCU");
    auto bms_n = bus.create_node("BMS");
    auto gw_n = bus.create_node("Gateway");

    vetronics::ArmoredPowerpackEcu pp(pp_n);
    vetronics::TransmissionTcu tcu(tcu_n);
    vetronics::TacticalBmsEcu bms(bms_n);
    vetronics::VetronicsGateway gw(gw_n);

    EXPECT_TRUE(gw.load_dbc_file(find_dbc_path()));
    gw.init(0ULL);
    pp.set_throttle_pct(70.0);
    pp.set_faults({true, true, false}); /* Overheat + Low Oil Pressure -> 2 DTCs -> BAM */

    constexpr uint64_t kDt = 20000ULL;
    for (uint64_t now = kDt; now <= 2500000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
    }

    EXPECT_TRUE(gw.telemetry().safety_mode == vetronics::SafetyMode::LIMP_HOME);
    EXPECT_TRUE(gw.telemetry().active_j1939_dtc_count == 2U);
    EXPECT_TRUE((gw.telemetry().bit_fault_mask & vetronics::kBitFaultMultiDtcActive) != 0U);
    EXPECT_TRUE((gw.telemetry().bit_fault_mask & vetronics::kBitFaultCoolantHigh) != 0U);
    EXPECT_TRUE((gw.telemetry().bit_fault_mask & vetronics::kBitFaultOilPressureLow) != 0U);

    /* Inject Engine Bay Fire -> latched EMERGENCY_STOP -> 0 RPM */
    pp.set_faults({true, true, true});
    for (uint64_t now = 2520000ULL; now <= 5500000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
    }

    EXPECT_TRUE(gw.telemetry().safety_mode == vetronics::SafetyMode::EMERGENCY_STOP);
    EXPECT_TRUE(gw.telemetry().fire_alarm_active);
    EXPECT_TRUE(gw.telemetry().engine_rpm < 10.0);
    EXPECT_TRUE(!gw.alarms().empty() && gw.alarms()[0].severity == vetronics::AlarmSeverity::WARNING);
}

void test_asc_record_and_replay() {
    const std::string asc_file = "build/vv_p2_trace.asc";
    vetronics::VirtualCanBus bus(500000U);
    vetronics::CanAscLogger logger;
    EXPECT_TRUE(logger.open(asc_file, 0ULL));

    bus.add_observer([&](const vet_can_frame_t &f, const std::string &sender) {
        logger.record(f, sender == "Gateway", 1U);
    });

    auto pp_n = bus.create_node("Powerpack");
    auto tcu_n = bus.create_node("TCU");
    auto bms_n = bus.create_node("BMS");
    auto gw_n = bus.create_node("Gateway");

    vetronics::ArmoredPowerpackEcu pp(pp_n);
    vetronics::TransmissionTcu tcu(tcu_n);
    vetronics::TacticalBmsEcu bms(bms_n);
    vetronics::VetronicsGateway gw_live(gw_n);
    EXPECT_TRUE(gw_live.load_dbc_file(find_dbc_path()));
    gw_live.init(0ULL);
    pp.set_throttle_pct(65.0);

    constexpr uint64_t kDt = 20000ULL;
    for (uint64_t now = kDt; now <= 2000000ULL; now += kDt) {
        if (now > 1000000ULL) {
            bms.inject_low_voltage(true);
        }
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw_live.step(now);
        (void)bus.flush_arbitration(now);
    }
    logger.close();
    EXPECT_TRUE(logger.recorded_count() > 150U);

    /* Replay recorded .asc into a brand new Gateway */
    vetronics::CanAscReplayer replayer;
    EXPECT_TRUE(replayer.load(asc_file));
    EXPECT_TRUE(replayer.total_frames() == logger.recorded_count());

    vetronics::VetronicsGateway gw_replay(nullptr);
    EXPECT_TRUE(gw_replay.load_dbc_file(find_dbc_path()));
    gw_replay.init(0ULL);

    for (uint64_t now = kDt; now <= 2000000ULL; now += kDt) {
        std::vector<vet_can_frame_t> batch;
        (void)replayer.pop_until(now, batch);
        for (const auto &f : batch) {
            gw_replay.ingest_frame(f, f.timestamp_us);
        }
        gw_replay.step(now);
    }

    EXPECT_TRUE(gw_replay.telemetry().safety_mode == vetronics::SafetyMode::LIMP_HOME);
    EXPECT_TRUE(std::fabs(gw_replay.telemetry().battery_voltage_v - 19.8) < 0.2);
    EXPECT_TRUE((gw_replay.telemetry().bit_fault_mask & vetronics::kBitFaultBatteryLow) != 0U);
    (void)std::remove(asc_file.c_str());
}

void test_live_uds_over_virtual_can() {
    vetronics::VirtualCanBus bus(500000U);
    auto pp_n = bus.create_node("Powerpack");
    auto tcu_n = bus.create_node("TCU");
    auto bms_n = bus.create_node("BMS");
    auto gw_n = bus.create_node("Gateway");
    auto tester_n = bus.create_node("DiagTester");

    vetronics::ArmoredPowerpackEcu pp(pp_n);
    vetronics::TransmissionTcu tcu(tcu_n);
    vetronics::TacticalBmsEcu bms(bms_n);
    vetronics::VetronicsGateway gw(gw_n);
    EXPECT_TRUE(gw.load_dbc_file(find_dbc_path()));
    gw.init(0ULL);
    pp.set_throttle_pct(60.0);

    vet_isotp_link_t tester_tp{};
    vet_isotp_init(&tester_tp, vetronics::VetronicsGateway::kUdsReqCanId,
                   vetronics::VetronicsGateway::kUdsRespCanId, true, 8U, 0U);

    constexpr uint64_t kDt = 20000ULL;
    uint64_t now = kDt;
    for (; now <= 1000000ULL; now += kDt) {
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);
        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);
        vet_can_frame_t drain{};
        while (tester_n->receive(drain)) {}
    }

    /* Send UDS 0x22 0x0100 (Read Live Powerpack Telemetry) over busy 500 kbps CAN bus */
    const uint8_t req[3] = {0x22U, 0x01U, 0x00U};
    EXPECT_TRUE(vet_isotp_tx_start(&tester_tp, req, 3U, now) == VET_OK);

    bool got_resp = false;
    uint8_t resp[64] = {0};
    uint16_t resp_len = 0U;

    for (int step_i = 0; step_i < 40 && !got_resp; ++step_i) {
        now += kDt;
        pp.step(now, kDt);
        tcu.step(now);
        bms.step(now);

        vet_can_frame_t tx_f{};
        bool has_tx = false;
        if ((vet_isotp_tx_poll(&tester_tp, now, &tx_f, &has_tx) == VET_OK) && has_tx) {
            (void)tester_n->send(tx_f);
        }

        (void)bus.flush_arbitration(now);
        gw.step(now);
        (void)bus.flush_arbitration(now);

        vet_can_frame_t rx_f{};
        while (tester_n->receive(rx_f)) {
            vet_can_frame_t fc{};
            bool send_fc = false, rx_done = false;
            if (vet_isotp_rx_feed(&tester_tp, &rx_f, now, &fc, &send_fc, &rx_done) == VET_OK) {
                if (send_fc) {
                    (void)tester_n->send(fc);
                }
                if (rx_done) {
                    EXPECT_TRUE(vet_isotp_rx_consume(&tester_tp, resp, sizeof(resp), &resp_len) == VET_OK);
                    got_resp = true;
                }
            }
        }
    }

    EXPECT_TRUE(got_resp);
    EXPECT_TRUE(resp_len == 13U && resp[0] == 0x62U && resp[1] == 0x01U && resp[2] == 0x00U);
    uint16_t rpm = static_cast<uint16_t>((static_cast<uint16_t>(resp[3]) << 8U) | resp[4]);
    EXPECT_TRUE(rpm > 1200U);
}

} /* namespace */

int main(int argc, char **argv) {
    std::string target = "all";
    for (int i = 1; i < argc; ++i) {
        if ((std::string(argv[i]) == "--case") && ((i + 1) < argc)) {
            target = argv[++i];
        }
    }

    if (target == "all" || target == "arb") test_can_arbitration_and_socketcan();
    if (target == "all" || target == "normal") test_3ecu_normal_operation();
    if (target == "all" || target == "watchdog") test_tcu_watchdog_limp_home();
    if (target == "all" || target == "fire_bam") test_bam_multifault_and_fire_estop();
    if (target == "all" || target == "asc_replay") test_asc_record_and_replay();
    if (target == "all" || target == "live_uds") test_live_uds_over_virtual_can();

    if (g_failures == 0) {
        std::cout << "[PASS] Phase 2 case '" << target << "' completed with 0 failures.\n";
        return 0;
    }
    std::cerr << "[FAIL] Phase 2 case '" << target << "' had " << g_failures << " failure(s).\n";
    return 1;
}
