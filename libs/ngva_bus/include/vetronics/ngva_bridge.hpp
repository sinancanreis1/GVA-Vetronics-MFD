#ifndef VETRONICS_NGVA_BRIDGE_HPP
#define VETRONICS_NGVA_BRIDGE_HPP

#include "vetronics/can_hal.hpp"
#include "vetronics/ecu_cluster.hpp"
#include "vetronics/isotp.h"
#include "vetronics/ngva_bus.hpp"
#include "vetronics/vetronics_gateway.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace vetronics {

/* Live CAN 2.0B <-> NATO NGVA (STANAG 4754) Bridge with Interactive HIL Crew Commands */
class NgvaGatewayBridge {
public:
    static constexpr uint16_t kDefaultTelemetryPort = 47540U; /* STANAG 4754 */
    static constexpr uint16_t kDefaultCommandPort = 47541U;

    NgvaGatewayBridge(std::string dbc_path,
                      uint16_t telemetry_dest_port = kDefaultTelemetryPort,
                      uint16_t command_listen_port = kDefaultCommandPort);

    bool init();
    void step(uint64_t dt_us);

    /* Directly apply a crew command JSON string (also invoked on incoming UDP CREW_COMMAND) */
    void apply_crew_command(const std::string &cmd_json);

    /* Execute a raw hex UDS request over live 29-bit ISO-TP CAN frames */
    std::string execute_uds_hex(const std::string &hex_str);

    /* Run an end-to-end Dual-Bank ECU Bootloader firmware update over live 29-bit ISO-TP CAN */
    std::string run_live_bootloader_flash(const std::string &new_version_tag);

    const VetronicsGateway &gateway() const { return gw_; }
    const NgvaUdpEndpoint &udp() const { return udp_; }
    const std::string &last_uds_hex() const { return last_uds_hex_; }
    uint64_t sim_time_us() const { return sim_time_us_; }

private:
    std::vector<uint8_t> isotp_roundtrip(const std::vector<uint8_t> &req);

    std::string dbc_path_;
    uint16_t telem_port_;
    uint16_t cmd_port_;

    VirtualCanBus bus_{500000U};
    std::shared_ptr<VirtualCanNode> pp_node_;
    std::shared_ptr<VirtualCanNode> tcu_node_;
    std::shared_ptr<VirtualCanNode> bms_node_;
    std::shared_ptr<VirtualCanNode> gw_node_;
    std::shared_ptr<VirtualCanNode> tester_node_;

    ArmoredPowerpackEcu powerpack_;
    TransmissionTcu tcu_;
    TacticalBmsEcu bms_;
    VetronicsGateway gw_;

    vet_isotp_link_t tester_isotp_{};
    NgvaUdpEndpoint udp_{};

    std::deque<vet_can_frame_t> recent_can_;
    std::string last_uds_hex_{"READY"};
    uint64_t sim_time_us_{0};
    uint64_t last_pub_us_{0};
    uint32_t tx_seq_{0};
};

} /* namespace vetronics */

#endif /* VETRONICS_NGVA_BRIDGE_HPP */
