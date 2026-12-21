#ifndef VETRONICS_NGVA_BUS_HPP
#define VETRONICS_NGVA_BUS_HPP

#include "vetronics/can_types.h"
#include "vetronics/vetronics_gateway.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vetronics {

/* NATO NGVA (STANAG 4754) / GVA Domain Topic IDs */
enum class NgvaTopic : uint16_t {
    POWERPACK_STATE = 0x0101U,
    MOBILITY_CHASSIS = 0x0102U,
    HEALTH_BIT = 0x0103U,
    ALARMS_ACTIVE = 0x0104U,
    CAN_SNIFFER = 0x0105U,
    UDS_RESPONSE = 0x0106U,
    EO_TRACKS = 0x0201U,
    NAV_MGRS = 0x0202U,
    CREW_COMMAND = 0x0301U,
    TELEMETRY_BUNDLE = 0x01FFU
};

struct NgvaPacket {
    static constexpr uint32_t kMagic = 0x4E475641U; /* "NGVA" */
    static constexpr uint16_t kVersion = 1U;

    NgvaTopic topic{NgvaTopic::TELEMETRY_BUNDLE};
    uint32_t seq{0};
    uint64_t timestamp_us{0};
    std::string json_payload;
};

struct NgvaWireStats {
    uint64_t tx_packets{0};
    uint64_t rx_packets{0};
    uint64_t crc_errors{0};
    uint64_t seq_gaps{0};
};

/* Binary framed header + UTF-8 JSON payload + trailing IEEE 802.3 CRC-32 */
class NgvaCodec {
public:
    static std::vector<uint8_t> encode(const NgvaPacket &pkt);
    static bool decode(const uint8_t *data, size_t len, NgvaPacket &pkt_out, bool *crc_ok_out = nullptr);

    static std::string serialize_telemetry_bundle(const VehicleTelemetrySnapshot &tel,
                                                  const std::vector<MilitaryAlarm> &alarms,
                                                  const vet_uds_server_t &uds,
                                                  double can_bus_load_pct,
                                                  const std::vector<vet_can_frame_t> &recent_can,
                                                  const std::string &last_uds_hex,
                                                  uint64_t sim_time_us);
};

/* Cross-platform non-blocking UDP Pub/Sub endpoint (Winsock2 on Windows, POSIX on Linux) */
class NgvaUdpEndpoint {
public:
    NgvaUdpEndpoint();
    ~NgvaUdpEndpoint();

    NgvaUdpEndpoint(const NgvaUdpEndpoint &) = delete;
    NgvaUdpEndpoint &operator=(const NgvaUdpEndpoint &) = delete;

    bool bind_rx(uint16_t listen_port, const std::string &bind_ip = "127.0.0.1");
    bool open_tx();
    void close();
    bool is_open() const;

    bool publish(const NgvaPacket &pkt, const std::string &dest_ip, uint16_t dest_port);
    bool poll_receive(NgvaPacket &pkt_out);

    const NgvaWireStats &stats() const { return stats_; }
    const std::string &last_error() const { return last_error_; }

private:
    intptr_t sock_fd_{-1};
    bool has_last_seq_{false};
    uint32_t last_rx_seq_{0};
    NgvaWireStats stats_{};
    std::string last_error_;
};

} /* namespace vetronics */

#endif /* VETRONICS_NGVA_BUS_HPP */
