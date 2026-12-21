#include "vetronics/can_asc_logger.hpp"
#include "vetronics/can_hal.hpp"
#include "vetronics/ecu_cluster.hpp"
#include "vetronics/ngva_bridge.hpp"
#include "vetronics/vetronics_gateway.hpp"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

volatile std::sig_atomic_t g_keep_running = 1;

void on_signal(int) {
    g_keep_running = 0;
}

const char *safety_name(vetronics::SafetyMode m) {
    switch (m) {
        case vetronics::SafetyMode::NORMAL: return "NORMAL";
        case vetronics::SafetyMode::LIMP_HOME: return "LIMP_HOME";
        case vetronics::SafetyMode::EMERGENCY_STOP: return "EMERGENCY_STOP";
    }
    return "UNKNOWN";
}

std::string find_dbc_path() {
    const std::vector<std::string> paths = {
        "config/armored_vehicle.dbc",
        "../config/armored_vehicle.dbc"
    };
    for (const auto &p : paths) {
        std::ifstream f(p);
        if (f.is_open()) {
            return p;
        }
    }
    return "config/armored_vehicle.dbc";
}

int run_demo(const std::string &asc_out_path) {
    vetronics::VirtualCanBus bus(500000U);
    vetronics::CanAscLogger logger;
    if (!asc_out_path.empty()) {
        if (logger.open(asc_out_path, 0ULL)) {
            bus.add_observer([&](const vet_can_frame_t &f, const std::string &sender) {
                logger.record(f, sender == "VetronicsGW", 1U);
            });
        }
    }

    auto powerpack_node = bus.create_node("PowerpackECU");
    auto tcu_node = bus.create_node("TransmissionTCU");
    auto bms_node = bus.create_node("TacticalBMS");
    auto gw_node = bus.create_node("VetronicsGW");

    vetronics::ArmoredPowerpackEcu powerpack(powerpack_node);
    vetronics::TransmissionTcu tcu(tcu_node);
    vetronics::TacticalBmsEcu bms(bms_node);
    vetronics::VetronicsGateway gw(gw_node);

    (void)gw.load_dbc_file(find_dbc_path());
    gw.init(0ULL);
    gw.set_hull_attitude(3.5, -1.2);
    gw.set_nbc_overpressure(0.45);

    constexpr uint64_t kDtUs = 20000ULL;
    constexpr uint64_t kTotalUs = 8000000ULL;

    std::cout << "=== GVA-Vetronics-MFD | 500 kbps Multi-ECU & Safety Demo ===\n";
    for (uint64_t now_us = kDtUs; now_us <= kTotalUs; now_us += kDtUs) {
        if (now_us <= 3000000ULL) {
            powerpack.set_throttle_pct(75.0);
        } else if (now_us <= 5500000ULL) {
            tcu.inject_bus_dropout(true);
            powerpack.set_throttle_pct(85.0);
        } else if (now_us <= 6800000ULL) {
            tcu.inject_bus_dropout(false);
            powerpack.set_faults({true, true, false});
        } else {
            powerpack.set_faults({true, true, true});
        }

        powerpack.step(now_us, kDtUs);
        tcu.step(now_us);
        bms.step(now_us);
        (void)bus.flush_arbitration(now_us);
        gw.step(now_us);
        (void)bus.flush_arbitration(now_us);

        if ((now_us % 1000000ULL) == 0ULL) {
            const auto &t = gw.telemetry();
            std::printf("[t=%4.1fs] Mode=%-14s RPM=%6.1f Spd=%5.1f km/h Gear=G%d Cool=%5.1fC Oil=%5.1fkPa Bus=%4.1fV DTCs=%zu BusLoad=%.2f%%\n",
                        static_cast<double>(now_us) / 1e6,
                        safety_name(t.safety_mode),
                        t.engine_rpm,
                        t.wheel_speed_kmh,
                        static_cast<int>(t.current_gear),
                        t.coolant_temp_c,
                        t.oil_pressure_kpa,
                        t.battery_voltage_v,
                        t.active_j1939_dtc_count,
                        bus.bus_stats().bus_load_pct);
        }
    }

    if (logger.is_open()) {
        logger.close();
        std::cout << "[ASC] Recorded " << logger.recorded_count() << " CAN frames to " << asc_out_path << "\n";
    }
    return 0;
}

int run_ngva_live(uint16_t telem_port, uint16_t cmd_port) {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    vetronics::NgvaGatewayBridge bridge(find_dbc_path(), telem_port, cmd_port);
    if (!bridge.init()) {
        std::cerr << "[ERR] NGVA UDP bind failed on port " << cmd_port << ": " << bridge.udp().last_error() << "\n";
        return 1;
    }

    std::cout << "[NGVA] GVA-Vetronics-MFD Live Gateway started (TX->" << telem_port
              << ", RX<-" << cmd_port << ", 50 Hz CAN / 20 Hz NGVA)\n" << std::flush;

    constexpr uint64_t kDtUs = 20000ULL;
    while (g_keep_running != 0) {
        auto tick_start = std::chrono::steady_clock::now();
        bridge.step(kDtUs);
        auto tick_end = std::chrono::steady_clock::now();
        auto spent = std::chrono::duration_cast<std::chrono::microseconds>(tick_end - tick_start);
        if (spent.count() < static_cast<long long>(kDtUs)) {
            std::this_thread::sleep_for(std::chrono::microseconds(static_cast<long long>(kDtUs) - spent.count()));
        }
    }
    std::cout << "[NGVA] Gateway shut down cleanly.\n";
    return 0;
}

int run_replay(const std::string &asc_path) {
    vetronics::CanAscReplayer replayer;
    if (!replayer.load(asc_path)) {
        std::cerr << "[ERR] Failed to open ASC log: " << asc_path << "\n";
        return 1;
    }

    vetronics::VetronicsGateway gw(nullptr);
    (void)gw.load_dbc_file(find_dbc_path());
    gw.init(0ULL);

    for (const auto &f : replayer.all_frames()) {
        gw.ingest_frame(f, f.timestamp_us);
        gw.step(f.timestamp_us);
    }

    const auto &t = gw.telemetry();
    std::printf("[REPLAY] %zu frames replayed | Final Mode=%s | RPM=%.1f | Spd=%.1f km/h | Alarms=%zu\n",
                replayer.total_frames(),
                safety_name(t.safety_mode),
                t.engine_rpm,
                t.wheel_speed_kmh,
                gw.alarms().size());
    return 0;
}

int run_socketcan(const std::string &iface) {
    auto sc = std::make_shared<vetronics::SocketCanInterface>(iface);
    if (!sc->open()) {
        std::cerr << "[ERR] SocketCAN open(" << iface << ") failed: " << sc->last_error() << "\n";
        return 1;
    }

    vetronics::VetronicsGateway gw(sc);
    (void)gw.load_dbc_file(find_dbc_path());
    auto t0 = std::chrono::steady_clock::now();
    gw.init(0ULL);

    std::cout << "[SocketCAN] Connected to " << iface << ". Listening for 5 seconds...\n";
    for (int i = 0; i < 250; ++i) {
        auto now = std::chrono::steady_clock::now();
        uint64_t elapsed_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(now - t0).count());
        gw.step(elapsed_us);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::cout << "[SocketCAN] Decoded " << gw.telemetry().frames_decoded << " frames.\n";
    return 0;
}

} /* namespace */

int main(int argc, char **argv) {
    std::string mode = "demo";
    std::string arg_val;
    uint16_t telem_port = vetronics::NgvaGatewayBridge::kDefaultTelemetryPort;
    uint16_t cmd_port = vetronics::NgvaGatewayBridge::kDefaultCommandPort;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--ngva-live") {
            mode = "ngva";
        } else if ((a == "--tx-port") && ((i + 1) < argc)) {
            telem_port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if ((a == "--rx-port") && ((i + 1) < argc)) {
            cmd_port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if ((a == "--replay") && ((i + 1) < argc)) {
            mode = "replay";
            arg_val = argv[++i];
        } else if ((a == "--socketcan") && ((i + 1) < argc)) {
            mode = "socketcan";
            arg_val = argv[++i];
        } else if ((a == "--asc-out") && ((i + 1) < argc)) {
            arg_val = argv[++i];
        }
    }

    if (mode == "ngva") {
        return run_ngva_live(telem_port, cmd_port);
    }
    if (mode == "replay") {
        return run_replay(arg_val);
    }
    if (mode == "socketcan") {
        return run_socketcan(arg_val);
    }
    return run_demo(arg_val);
}
