#ifndef VETRONICS_CAN_HAL_HPP
#define VETRONICS_CAN_HAL_HPP

#include "vetronics/can_types.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vetronics {

struct CanBusStats {
    uint64_t tx_frames{0};
    uint64_t rx_frames{0};
    uint64_t dropped_frames{0};
    uint64_t arbitration_rounds{0};
    uint64_t total_bits{0};
    double bus_load_pct{0.0};
};

class ICanInterface {
public:
    virtual ~ICanInterface() = default;
    virtual bool send(const vet_can_frame_t &frame) = 0;
    virtual bool receive(vet_can_frame_t &frame_out) = 0;
    virtual std::string name() const = 0;
    virtual CanBusStats stats() const = 0;
};

class VirtualCanBus;

class VirtualCanNode final : public ICanInterface {
public:
    VirtualCanNode(VirtualCanBus &bus, std::string node_name, size_t max_rx_queue = 512U);

    bool send(const vet_can_frame_t &frame) override;
    bool receive(vet_can_frame_t &frame_out) override;
    std::string name() const override { return name_; }
    CanBusStats stats() const override { return stats_; }

    void deliver_from_bus(const vet_can_frame_t &frame);
    size_t pending_rx() const { return rx_queue_.size(); }

private:
    VirtualCanBus &bus_;
    std::string name_;
    size_t max_rx_queue_;
    std::deque<vet_can_frame_t> rx_queue_;
    CanBusStats stats_{};
};

class VirtualCanBus {
public:
    using ObserverFn = std::function<void(const vet_can_frame_t &, const std::string &sender)>;

    explicit VirtualCanBus(uint32_t bitrate_bps = 500000U);

    std::shared_ptr<VirtualCanNode> create_node(const std::string &node_name);
    void add_observer(ObserverFn observer);

    void enqueue_tx(const vet_can_frame_t &frame, const VirtualCanNode *sender);

    /* Runs strict CAN 2.0B lowest-ID arbitration over queued frames and delivers to all other nodes. */
    size_t flush_arbitration(uint64_t sim_elapsed_us);

    const CanBusStats &bus_stats() const { return stats_; }
    uint32_t bitrate_bps() const { return bitrate_bps_; }

    static uint32_t estimate_frame_bits(const vet_can_frame_t &frame);

private:
    struct PendingTx {
        vet_can_frame_t frame;
        const VirtualCanNode *sender;
        uint64_t seq;
    };

    uint32_t bitrate_bps_;
    uint64_t seq_counter_{0};
    std::vector<std::shared_ptr<VirtualCanNode>> nodes_;
    std::vector<PendingTx> tx_pool_;
    std::vector<ObserverFn> observers_;
    CanBusStats stats_{};
};

/* Embedded Linux SocketCAN (AF_CAN / vcan0 / can0) interface with cross-platform fallback */
class SocketCanInterface final : public ICanInterface {
public:
    explicit SocketCanInterface(std::string iface_name);
    ~SocketCanInterface() override;

    SocketCanInterface(const SocketCanInterface &) = delete;
    SocketCanInterface &operator=(const SocketCanInterface &) = delete;

    bool open();
    void close();
    bool is_open() const;
    const std::string &last_error() const { return last_error_; }

    bool send(const vet_can_frame_t &frame) override;
    bool receive(vet_can_frame_t &frame_out) override;
    std::string name() const override { return iface_name_; }
    CanBusStats stats() const override { return stats_; }

    static bool is_platform_supported();

private:
    std::string iface_name_;
    int sock_fd_{-1};
    std::string last_error_;
    CanBusStats stats_{};
};

} /* namespace vetronics */

#endif /* VETRONICS_CAN_HAL_HPP */
