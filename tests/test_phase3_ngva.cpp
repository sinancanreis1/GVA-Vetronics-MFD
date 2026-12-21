#include "vetronics/ngva_bridge.hpp"
#include "vetronics/ngva_bus.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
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
        std::ifstream f(p);
        if (f.is_open()) {
            return p;
        }
    }
    return "config/armored_vehicle.dbc";
}

void test_ngva_wire_codec() {
    vetronics::NgvaPacket in{};
    in.topic = vetronics::NgvaTopic::TELEMETRY_BUNDLE;
    in.seq = 42U;
    in.timestamp_us = 123456789ULL;
    in.json_payload = "{\"safety_mode\":\"NORMAL\",\"rpm\":1850.5}";

    auto wire = vetronics::NgvaCodec::encode(in);
    EXPECT_TRUE(wire.size() == (22U + in.json_payload.size() + 4U));

    vetronics::NgvaPacket out{};
    bool crc_ok = false;
    EXPECT_TRUE(vetronics::NgvaCodec::decode(wire.data(), wire.size(), out, &crc_ok));
    EXPECT_TRUE(crc_ok);
    EXPECT_TRUE(out.topic == in.topic);
    EXPECT_TRUE(out.seq == in.seq);
    EXPECT_TRUE(out.timestamp_us == in.timestamp_us);
    EXPECT_TRUE(out.json_payload == in.json_payload);

    /* Bit-flip corruption must fail CRC-32 verification */
    wire[25] ^= 0x01U;
    EXPECT_TRUE(!vetronics::NgvaCodec::decode(wire.data(), wire.size(), out, &crc_ok));
    EXPECT_TRUE(!crc_ok);
}

void test_ngva_udp_pubsub_latency() {
    vetronics::NgvaUdpEndpoint sub{};
    vetronics::NgvaUdpEndpoint pub{};
    constexpr uint16_t kTestPort = 47610U;

    EXPECT_TRUE(sub.bind_rx(kTestPort, "127.0.0.1"));
    EXPECT_TRUE(pub.open_tx());

    constexpr int kCount = 200;
    int received = 0;
    double max_us = 0.0;
    double sum_us = 0.0;

    for (int i = 1; i <= kCount; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        vetronics::NgvaPacket pkt{};
        pkt.topic = vetronics::NgvaTopic::POWERPACK_STATE;
        pkt.seq = static_cast<uint32_t>(i);
        pkt.timestamp_us = static_cast<uint64_t>(i) * 50000ULL;
        pkt.json_payload = "{\"seq\":" + std::to_string(i) + "}";

        EXPECT_TRUE(pub.publish(pkt, "127.0.0.1", kTestPort));

        vetronics::NgvaPacket rx{};
        bool got = false;
        for (int spin = 0; spin < 200; ++spin) {
            if (sub.poll_receive(rx)) {
                got = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
        auto t1 = std::chrono::steady_clock::now();
        double lat_us = std::chrono::duration<double, std::micro>(t1 - t0).count();
        if (got && rx.seq == static_cast<uint32_t>(i)) {
            received++;
            sum_us += lat_us;
            if (lat_us > max_us) max_us = lat_us;
        }
    }

    EXPECT_TRUE(received == kCount);
    EXPECT_TRUE(sub.stats().crc_errors == 0U);
    EXPECT_TRUE(sub.stats().seq_gaps == 0U);
    double avg_us = sum_us / static_cast<double>(kCount);
    EXPECT_TRUE(avg_us < 5000.0);
    std::cout << "[NGVA-UDP] 200 packets loopback avg=" << avg_us << " us, max=" << max_us << " us, drops=0\n";
}

void test_ngva_crew_command_control() {
    constexpr uint16_t kTelemPort = 47620U;
    constexpr uint16_t kCmdPort = 47621U;

    vetronics::NgvaUdpEndpoint mfd_rx{};
    vetronics::NgvaUdpEndpoint mfd_tx{};
    EXPECT_TRUE(mfd_rx.bind_rx(kTelemPort, "127.0.0.1"));
    EXPECT_TRUE(mfd_tx.open_tx());

    vetronics::NgvaGatewayBridge bridge(find_dbc_path(), kTelemPort, kCmdPort);
    EXPECT_TRUE(bridge.init());

    auto send_cmd = [&](const std::string &json, uint32_t seq) {
        vetronics::NgvaPacket p{};
        p.topic = vetronics::NgvaTopic::CREW_COMMAND;
        p.seq = seq;
        p.json_payload = json;
        EXPECT_TRUE(mfd_tx.publish(p, "127.0.0.1", kCmdPort));
    };

    /* 1. Drive normal */
    send_cmd("{\"throttle\":75}", 1U);
    for (int i = 0; i < 60; ++i) bridge.step(20000ULL);
    EXPECT_TRUE(bridge.gateway().telemetry().safety_mode == vetronics::SafetyMode::NORMAL);

    /* 2. Inject TCU dropout via UDP crew command -> LIMP_HOME */
    send_cmd("{\"fault_tcu_drop\":true}", 2U);
    for (int i = 0; i < 30; ++i) bridge.step(20000ULL);
    EXPECT_TRUE(bridge.gateway().telemetry().safety_mode == vetronics::SafetyMode::LIMP_HOME);

    /* 3. Inject Engine Bay Fire -> EMERGENCY_STOP */
    send_cmd("{\"fault_fire\":true}", 3U);
    for (int i = 0; i < 20; ++i) bridge.step(20000ULL);
    EXPECT_TRUE(bridge.gateway().telemetry().safety_mode == vetronics::SafetyMode::EMERGENCY_STOP);

    /* 4. Verify MFD received valid NGVA telemetry packets over UDP */
    vetronics::NgvaPacket latest{};
    int rx_count = 0;
    while (mfd_rx.poll_receive(latest)) {
        rx_count++;
    }
    EXPECT_TRUE(rx_count > 10);
    EXPECT_TRUE(latest.json_payload.find("\"safety_mode\":\"EMERGENCY_STOP\"") != std::string::npos);

    /* 5. Reset safety latch via UDP crew command -> NORMAL */
    send_cmd("{\"reset_latch\":true}", 4U);
    for (int i = 0; i < 20; ++i) bridge.step(20000ULL);
    EXPECT_TRUE(bridge.gateway().telemetry().safety_mode == vetronics::SafetyMode::NORMAL);
}

void test_ngva_uds_and_bootloader_bridge() {
    constexpr uint16_t kTelemPort = 47630U;
    constexpr uint16_t kCmdPort = 47631U;

    vetronics::NgvaUdpEndpoint mfd_rx{};
    vetronics::NgvaUdpEndpoint mfd_tx{};
    EXPECT_TRUE(mfd_rx.bind_rx(kTelemPort, "127.0.0.1"));
    EXPECT_TRUE(mfd_tx.open_tx());

    vetronics::NgvaGatewayBridge bridge(find_dbc_path(), kTelemPort, kCmdPort);
    EXPECT_TRUE(bridge.init());

    for (int i = 0; i < 10; ++i) bridge.step(20000ULL);

    /* Send UDS Read VIN over NGVA -> ISO-TP CAN -> Gateway -> NGVA */
    vetronics::NgvaPacket p1{};
    p1.topic = vetronics::NgvaTopic::CREW_COMMAND;
    p1.seq = 1U;
    p1.json_payload = "{\"uds_hex\":\"22 F1 90\"}";
    EXPECT_TRUE(mfd_tx.publish(p1, "127.0.0.1", kCmdPort));
    for (int i = 0; i < 5; ++i) bridge.step(20000ULL);
    EXPECT_TRUE(bridge.last_uds_hex().find("62 F1 90") != std::string::npos);

    /* Trigger full Dual-Bank Bootloader Firmware Flash over live CAN ISO-TP */
    vetronics::NgvaPacket p2{};
    p2.topic = vetronics::NgvaTopic::CREW_COMMAND;
    p2.seq = 2U;
    p2.json_payload = "{\"uds_flash_demo\":true}";
    EXPECT_TRUE(mfd_tx.publish(p2, "127.0.0.1", kCmdPort));
    for (int i = 0; i < 5; ++i) bridge.step(20000ULL);

    EXPECT_TRUE(bridge.gateway().uds_server().active_bank == 1U);
    EXPECT_TRUE(std::string(bridge.gateway().uds_server().sw_version) == "GVA-GW-2.1.0-ARIFIYE");

    vetronics::NgvaPacket latest{};
    while (mfd_rx.poll_receive(latest)) {}
    EXPECT_TRUE(latest.json_payload.find("\"sw_version\":\"GVA-GW-2.1.0-ARIFIYE\"") != std::string::npos);
    EXPECT_TRUE(latest.json_payload.find("\"active_bank\":1") != std::string::npos);
}

} /* namespace */

int main(int argc, char **argv) {
    std::string target = "all";
    for (int i = 1; i < argc; ++i) {
        if ((std::string(argv[i]) == "--case") && ((i + 1) < argc)) {
            target = argv[++i];
        }
    }

    if (target == "all" || target == "wire") test_ngva_wire_codec();
    if (target == "all" || target == "udp") test_ngva_udp_pubsub_latency();
    if (target == "all" || target == "cmd") test_ngva_crew_command_control();
    if (target == "all" || target == "uds_flash") test_ngva_uds_and_bootloader_bridge();

    if (g_failures == 0) {
        std::cout << "[PASS] Phase 3 case '" << target << "' completed with 0 failures.\n";
        return 0;
    }
    std::cerr << "[FAIL] Phase 3 case '" << target << "' had " << g_failures << " failure(s).\n";
    return 1;
}
