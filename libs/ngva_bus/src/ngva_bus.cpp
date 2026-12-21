#include "vetronics/ngva_bus.hpp"

#include "vetronics/crc32.h"

#include <cstdio>
#include <cstring>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace vetronics {

namespace {

constexpr size_t kNgvaHeaderBytes = 22U; /* magic(4)+ver(2)+topic(2)+seq(4)+ts(8)+len(2) */
constexpr size_t kNgvaCrcBytes = 4U;

void put_be16(std::vector<uint8_t> &b, uint16_t v) {
    b.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
}

void put_be32(std::vector<uint8_t> &b, uint32_t v) {
    b.push_back(static_cast<uint8_t>((v >> 24U) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 16U) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
}

void put_be64(std::vector<uint8_t> &b, uint64_t v) {
    for (int shift = 56; shift >= 0; shift -= 8) {
        b.push_back(static_cast<uint8_t>((v >> static_cast<unsigned>(shift)) & 0xFFU));
    }
}

uint16_t get_be16(const uint8_t *p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8U) | static_cast<uint16_t>(p[1]));
}

uint32_t get_be32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24U) |
           (static_cast<uint32_t>(p[1]) << 16U) |
           (static_cast<uint32_t>(p[2]) << 8U) |
           static_cast<uint32_t>(p[3]);
}

uint64_t get_be64(const uint8_t *p) {
    uint64_t v = 0ULL;
    for (int i = 0; i < 8; ++i) {
        v = (v << 8U) | static_cast<uint64_t>(p[i]);
    }
    return v;
}

std::string json_escape(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 8U);
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else out.push_back(c);
    }
    return out;
}

const char *safety_str(SafetyMode m) {
    switch (m) {
        case SafetyMode::NORMAL: return "NORMAL";
        case SafetyMode::LIMP_HOME: return "LIMP_HOME";
        case SafetyMode::EMERGENCY_STOP: return "EMERGENCY_STOP";
    }
    return "UNKNOWN";
}

const char *severity_str(AlarmSeverity s) {
    switch (s) {
        case AlarmSeverity::WARNING: return "WARNING";
        case AlarmSeverity::CAUTION: return "CAUTION";
        case AlarmSeverity::ADVISORY: return "ADVISORY";
    }
    return "ADVISORY";
}

#ifdef _WIN32
void ensure_winsock_init() {
    static bool initialized = false;
    if (!initialized) {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
            initialized = true;
        }
    }
}
#endif

} /* namespace */

std::vector<uint8_t> NgvaCodec::encode(const NgvaPacket &pkt) {
    uint16_t payload_len = static_cast<uint16_t>(
        (pkt.json_payload.size() > 60000U) ? 60000U : pkt.json_payload.size());

    std::vector<uint8_t> buf;
    buf.reserve(kNgvaHeaderBytes + payload_len + kNgvaCrcBytes);

    put_be32(buf, NgvaPacket::kMagic);
    put_be16(buf, NgvaPacket::kVersion);
    put_be16(buf, static_cast<uint16_t>(pkt.topic));
    put_be32(buf, pkt.seq);
    put_be64(buf, pkt.timestamp_us);
    put_be16(buf, payload_len);

    buf.insert(buf.end(),
               reinterpret_cast<const uint8_t *>(pkt.json_payload.data()),
               reinterpret_cast<const uint8_t *>(pkt.json_payload.data()) + payload_len);

    uint32_t crc = vet_crc32_compute(buf.data(), buf.size());
    put_be32(buf, crc);
    return buf;
}

bool NgvaCodec::decode(const uint8_t *data, size_t len, NgvaPacket &pkt_out, bool *crc_ok_out) {
    if (crc_ok_out != nullptr) {
        *crc_ok_out = false;
    }
    if ((data == nullptr) || (len < (kNgvaHeaderBytes + kNgvaCrcBytes))) {
        return false;
    }
    if (get_be32(&data[0]) != NgvaPacket::kMagic) {
        return false;
    }
    if (get_be16(&data[4]) != NgvaPacket::kVersion) {
        return false;
    }
    uint16_t payload_len = get_be16(&data[20]);
    if (len != (kNgvaHeaderBytes + static_cast<size_t>(payload_len) + kNgvaCrcBytes)) {
        return false;
    }

    uint32_t expected_crc = get_be32(&data[kNgvaHeaderBytes + payload_len]);
    uint32_t actual_crc = vet_crc32_compute(data, kNgvaHeaderBytes + payload_len);
    if (actual_crc != expected_crc) {
        return false;
    }
    if (crc_ok_out != nullptr) {
        *crc_ok_out = true;
    }

    pkt_out.topic = static_cast<NgvaTopic>(get_be16(&data[6]));
    pkt_out.seq = get_be32(&data[8]);
    pkt_out.timestamp_us = get_be64(&data[12]);
    pkt_out.json_payload.assign(reinterpret_cast<const char *>(&data[kNgvaHeaderBytes]), payload_len);
    return true;
}

std::string NgvaCodec::serialize_telemetry_bundle(const VehicleTelemetrySnapshot &tel,
                                                  const std::vector<MilitaryAlarm> &alarms,
                                                  const vet_uds_server_t &uds,
                                                  double can_bus_load_pct,
                                                  const std::vector<vet_can_frame_t> &recent_can,
                                                  const std::string &last_uds_hex,
                                                  uint64_t sim_time_us) {
    std::ostringstream oss;
    char num[64];

    oss << "{";
    oss << "\"sim_time_s\":" << (static_cast<double>(sim_time_us) / 1e6) << ",";
    oss << "\"safety_mode\":\"" << safety_str(tel.safety_mode) << "\",";
    oss << "\"rpm\":" << tel.engine_rpm << ",";
    oss << "\"torque_pct\":" << tel.actual_torque_pct << ",";
    oss << "\"throttle_pct\":" << tel.driver_demand_pct << ",";
    oss << "\"speed_kmh\":" << tel.wheel_speed_kmh << ",";
    oss << "\"gear\":" << static_cast<int>(tel.current_gear) << ",";
    oss << "\"gear_ratio\":" << tel.gear_ratio << ",";
    oss << "\"coolant_c\":" << tel.coolant_temp_c << ",";
    oss << "\"oil_temp_c\":" << tel.oil_temp_c << ",";
    oss << "\"oil_kpa\":" << tel.oil_pressure_kpa << ",";
    oss << "\"fuel_kpa\":" << tel.fuel_pressure_kpa << ",";
    oss << "\"coolant_lvl_pct\":" << tel.coolant_level_pct << ",";
    oss << "\"battery_v\":" << tel.battery_voltage_v << ",";
    oss << "\"alternator_v\":" << tel.alternator_voltage_v << ",";
    oss << "\"battery_a\":" << tel.net_battery_current_a << ",";
    oss << "\"pitch_deg\":" << tel.hull_pitch_deg << ",";
    oss << "\"roll_deg\":" << tel.hull_roll_deg << ",";
    oss << "\"nbc_kpa\":" << tel.nbc_overpressure_kpa << ",";
    oss << "\"fire_alarm\":" << (tel.fire_alarm_active ? "true" : "false") << ",";
    oss << "\"tcu_ok\":" << (tel.tcu_heartbeat_ok ? "true" : "false") << ",";
    oss << "\"bit_mask\":" << tel.bit_fault_mask << ",";
    oss << "\"j1939_dtc_count\":" << tel.active_j1939_dtc_count << ",";
    oss << "\"uds_dtc_count\":" << uds.dtc_count << ",";
    oss << "\"bus_load_pct\":" << can_bus_load_pct << ",";
    oss << "\"frames_decoded\":" << tel.frames_decoded << ",";
    oss << "\"vin\":\"" << json_escape(uds.vin) << "\",";
    oss << "\"sw_version\":\"" << json_escape(uds.sw_version) << "\",";
    oss << "\"active_bank\":" << static_cast<unsigned>(uds.active_bank) << ",";
    std::snprintf(num, sizeof(num), "%08X", uds.active_crc32);
    oss << "\"active_crc32\":\"" << num << "\",";
    oss << "\"uds_session\":" << static_cast<unsigned>(uds.session) << ",";
    oss << "\"uds_unlocked\":" << (uds.security_unlocked ? "true" : "false") << ",";
    oss << "\"speed_limiter\":" << static_cast<unsigned>(uds.speed_limiter_kmh) << ",";
    oss << "\"last_uds_hex\":\"" << json_escape(last_uds_hex) << "\",";

    /* Active & latched military alarms */
    oss << "\"alarms\":[";
    bool first = true;
    for (const auto &a : alarms) {
        if (!a.active) {
            continue;
        }
        if (!first) oss << ",";
        first = false;
        oss << "{\"id\":" << a.id
            << ",\"sev\":\"" << severity_str(a.severity)
            << "\",\"code\":\"" << json_escape(a.code)
            << "\",\"msg\":\"" << json_escape(a.message)
            << "\",\"ack\":" << (a.acknowledged ? "true" : "false") << "}";
    }
    oss << "],";

    /* Recent CAN frames for live hex sniffer (last 12 frames) */
    oss << "\"can_frames\":[";
    first = true;
    size_t start_idx = (recent_can.size() > 12U) ? (recent_can.size() - 12U) : 0U;
    for (size_t i = start_idx; i < recent_can.size(); ++i) {
        const auto &f = recent_can[i];
        if (!first) oss << ",";
        first = false;
        std::snprintf(num, sizeof(num), "%08X", f.id);
        std::string hex;
        for (uint8_t b = 0U; b < f.dlc && b < VET_CAN_MAX_DLC; ++b) {
            char bh[4];
            std::snprintf(bh, sizeof(bh), "%s%02X", (b > 0U) ? " " : "", static_cast<unsigned>(f.data[b]));
            hex += bh;
        }
        oss << "{\"id\":\"" << num << "\",\"dlc\":" << static_cast<unsigned>(f.dlc)
            << ",\"hex\":\"" << hex << "\"}";
    }
    oss << "]}";
    return oss.str();
}

NgvaUdpEndpoint::NgvaUdpEndpoint() {
#ifdef _WIN32
    ensure_winsock_init();
#endif
}

NgvaUdpEndpoint::~NgvaUdpEndpoint() {
    close();
}

bool NgvaUdpEndpoint::is_open() const {
    return sock_fd_ != -1;
}

bool NgvaUdpEndpoint::open_tx() {
    close();
#ifdef _WIN32
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        last_error_ = "WSA socket() failed";
        return false;
    }
    u_long mode = 1UL;
    (void)ioctlsocket(s, static_cast<long>(FIONBIO), &mode);
    sock_fd_ = static_cast<intptr_t>(s);
#else
    int s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        last_error_ = std::string("socket() failed: ") + std::strerror(errno);
        return false;
    }
    int flags = ::fcntl(s, F_GETFL, 0);
    if (flags >= 0) {
        (void)::fcntl(s, F_SETFL, flags | O_NONBLOCK);
    }
    sock_fd_ = static_cast<intptr_t>(s);
#endif
    last_error_.clear();
    return true;
}

bool NgvaUdpEndpoint::bind_rx(uint16_t listen_port, const std::string &bind_ip) {
    if (!open_tx()) {
        return false;
    }
    int reuse = 1;
#ifdef _WIN32
    (void)::setsockopt(static_cast<SOCKET>(sock_fd_), SOL_SOCKET, SO_REUSEADDR,
                       reinterpret_cast<const char *>(&reuse), static_cast<int>(sizeof(reuse)));
#else
    (void)::setsockopt(static_cast<int>(sock_fd_), SOL_SOCKET, SO_REUSEADDR,
                       &reuse, sizeof(reuse));
#endif

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(listen_port);
    if (::inet_pton(AF_INET, bind_ip.c_str(), &addr.sin_addr) != 1) {
        last_error_ = "Invalid bind IP: " + bind_ip;
        close();
        return false;
    }

#ifdef _WIN32
    if (::bind(static_cast<SOCKET>(sock_fd_), reinterpret_cast<struct sockaddr *>(&addr),
               static_cast<int>(sizeof(addr))) == SOCKET_ERROR) {
        last_error_ = "WSA bind() failed on port " + std::to_string(listen_port);
        close();
        return false;
    }
#else
    if (::bind(static_cast<int>(sock_fd_), reinterpret_cast<struct sockaddr *>(&addr),
               sizeof(addr)) < 0) {
        last_error_ = std::string("bind() failed: ") + std::strerror(errno);
        close();
        return false;
    }
#endif
    return true;
}

void NgvaUdpEndpoint::close() {
    if (sock_fd_ != -1) {
#ifdef _WIN32
        ::closesocket(static_cast<SOCKET>(sock_fd_));
#else
        ::close(static_cast<int>(sock_fd_));
#endif
        sock_fd_ = -1;
    }
}

bool NgvaUdpEndpoint::publish(const NgvaPacket &pkt, const std::string &dest_ip, uint16_t dest_port) {
    if (!is_open()) {
        return false;
    }
    auto wire = NgvaCodec::encode(pkt);

    struct sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(dest_port);
    if (::inet_pton(AF_INET, dest_ip.c_str(), &dst.sin_addr) != 1) {
        return false;
    }

#ifdef _WIN32
    int sent = ::sendto(static_cast<SOCKET>(sock_fd_),
                        reinterpret_cast<const char *>(wire.data()),
                        static_cast<int>(wire.size()),
                        0,
                        reinterpret_cast<const struct sockaddr *>(&dst),
                        static_cast<int>(sizeof(dst)));
    if (sent != static_cast<int>(wire.size())) {
        return false;
    }
#else
    ssize_t sent = ::sendto(static_cast<int>(sock_fd_),
                            wire.data(),
                            wire.size(),
                            0,
                            reinterpret_cast<const struct sockaddr *>(&dst),
                            sizeof(dst));
    if (sent != static_cast<ssize_t>(wire.size())) {
        return false;
    }
#endif
    stats_.tx_packets++;
    return true;
}

bool NgvaUdpEndpoint::poll_receive(NgvaPacket &pkt_out) {
    if (!is_open()) {
        return false;
    }

    uint8_t buf[65507];
#ifdef _WIN32
    int n = ::recvfrom(static_cast<SOCKET>(sock_fd_),
                       reinterpret_cast<char *>(buf),
                       static_cast<int>(sizeof(buf)),
                       0,
                       nullptr,
                       nullptr);
    if (n <= 0) {
        return false;
    }
    size_t u_len = static_cast<size_t>(n);
#else
    ssize_t n = ::recvfrom(static_cast<int>(sock_fd_),
                           buf,
                           sizeof(buf),
                           0,
                           nullptr,
                           nullptr);
    if (n <= 0) {
        return false;
    }
    size_t u_len = static_cast<size_t>(n);
#endif

    bool crc_ok = false;
    if (!NgvaCodec::decode(buf, u_len, pkt_out, &crc_ok)) {
        if (!crc_ok) {
            stats_.crc_errors++;
        }
        return false;
    }

    if (has_last_seq_ && (pkt_out.seq > (last_rx_seq_ + 1U))) {
        stats_.seq_gaps += static_cast<uint64_t>(pkt_out.seq - last_rx_seq_ - 1U);
    }
    has_last_seq_ = true;
    last_rx_seq_ = pkt_out.seq;
    stats_.rx_packets++;
    return true;
}

} /* namespace vetronics */
