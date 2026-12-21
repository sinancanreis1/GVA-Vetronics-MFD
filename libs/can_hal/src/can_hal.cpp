#include "vetronics/can_hal.hpp"

#include <algorithm>
#include <cstring>

#ifdef __linux__
#include <cerrno>
#include <fcntl.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace vetronics {

VirtualCanNode::VirtualCanNode(VirtualCanBus &bus, std::string node_name, size_t max_rx_queue)
    : bus_(bus), name_(std::move(node_name)), max_rx_queue_(max_rx_queue) {}

bool VirtualCanNode::send(const vet_can_frame_t &frame) {
    if (frame.dlc > VET_CAN_MAX_DLC) {
        stats_.dropped_frames++;
        return false;
    }
    stats_.tx_frames++;
    bus_.enqueue_tx(frame, this);
    return true;
}

bool VirtualCanNode::receive(vet_can_frame_t &frame_out) {
    if (rx_queue_.empty()) {
        return false;
    }
    frame_out = rx_queue_.front();
    rx_queue_.pop_front();
    return true;
}

void VirtualCanNode::deliver_from_bus(const vet_can_frame_t &frame) {
    if (rx_queue_.size() >= max_rx_queue_) {
        stats_.dropped_frames++;
        return;
    }
    rx_queue_.push_back(frame);
    stats_.rx_frames++;
}

VirtualCanBus::VirtualCanBus(uint32_t bitrate_bps) : bitrate_bps_(bitrate_bps) {}

std::shared_ptr<VirtualCanNode> VirtualCanBus::create_node(const std::string &node_name) {
    auto node = std::make_shared<VirtualCanNode>(*this, node_name);
    nodes_.push_back(node);
    return node;
}

void VirtualCanBus::add_observer(ObserverFn observer) {
    observers_.push_back(std::move(observer));
}

void VirtualCanBus::enqueue_tx(const vet_can_frame_t &frame, const VirtualCanNode *sender) {
    tx_pool_.push_back(PendingTx{frame, sender, seq_counter_++});
}

uint32_t VirtualCanBus::estimate_frame_bits(const vet_can_frame_t &frame) {
    /* CAN 2.0B frame overhead + payload + ~15% bit stuffing approximation */
    uint32_t base_bits = frame.is_extended ? 67U : 47U;
    uint32_t payload_bits = static_cast<uint32_t>(frame.dlc) * 8U;
    uint32_t total = base_bits + payload_bits;
    return total + ((total * 15U) / 100U);
}

size_t VirtualCanBus::flush_arbitration(uint64_t sim_elapsed_us) {
    if (tx_pool_.empty()) {
        return 0U;
    }

    /* CAN 2.0B non-destructive bitwise arbitration: lowest numerical ID wins first */
    std::stable_sort(tx_pool_.begin(), tx_pool_.end(), [](const PendingTx &a, const PendingTx &b) {
        /* Standard 11-bit frames (IDE=0) win over extended 29-bit frames (IDE=1) on equal base ID */
        uint32_t a_base = a.frame.is_extended ? ((a.frame.id >> 18U) & 0x7FFU) : (a.frame.id & 0x7FFU);
        uint32_t b_base = b.frame.is_extended ? ((b.frame.id >> 18U) & 0x7FFU) : (b.frame.id & 0x7FFU);
        if (a_base != b_base) {
            return a_base < b_base;
        }
        if (a.frame.is_extended != b.frame.is_extended) {
            return !a.frame.is_extended;
        }
        if (a.frame.id != b.frame.id) {
            return a.frame.id < b.frame.id;
        }
        return a.seq < b.seq;
    });

    size_t delivered = tx_pool_.size();
    stats_.arbitration_rounds++;

    for (const auto &item : tx_pool_) {
        stats_.tx_frames++;
        stats_.total_bits += estimate_frame_bits(item.frame);
        std::string sender_name = (item.sender != nullptr) ? item.sender->name() : "BUS";

        for (auto &node : nodes_) {
            if (node.get() != item.sender) {
                node->deliver_from_bus(item.frame);
                stats_.rx_frames++;
            }
        }
        for (auto &obs : observers_) {
            obs(item.frame, sender_name);
        }
    }

    tx_pool_.clear();

    if ((sim_elapsed_us > 0ULL) && (bitrate_bps_ > 0U)) {
        double capacity_bits = (static_cast<double>(bitrate_bps_) * static_cast<double>(sim_elapsed_us)) / 1e6;
        if (capacity_bits > 0.0) {
            stats_.bus_load_pct = (static_cast<double>(stats_.total_bits) / capacity_bits) * 100.0;
        }
    }

    return delivered;
}

SocketCanInterface::SocketCanInterface(std::string iface_name) : iface_name_(std::move(iface_name)) {}

SocketCanInterface::~SocketCanInterface() {
    close();
}

bool SocketCanInterface::is_platform_supported() {
#ifdef __linux__
    return true;
#else
    return false;
#endif
}

bool SocketCanInterface::is_open() const {
    return sock_fd_ >= 0;
}

bool SocketCanInterface::open() {
#ifdef __linux__
    close();
    int fd = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) {
        last_error_ = std::string("socket(PF_CAN) failed: ") + std::strerror(errno);
        return false;
    }

    struct ifreq ifr;
    std::memset(&ifr, 0, sizeof(ifr));
    std::strncpy(ifr.ifr_name, iface_name_.c_str(), IFNAMSIZ - 1U);
    if (::ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
        last_error_ = std::string("ioctl(SIOCGIFINDEX) failed for ") + iface_name_ + ": " + std::strerror(errno);
        ::close(fd);
        return false;
    }

    struct sockaddr_can addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;

    if (::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) < 0) {
        last_error_ = std::string("bind(AF_CAN) failed: ") + std::strerror(errno);
        ::close(fd);
        return false;
    }

    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }

    sock_fd_ = fd;
    last_error_.clear();
    return true;
#else
    last_error_ = "SocketCAN (AF_CAN) is only supported on Linux kernels; use VirtualCanBus on Windows.";
    return false;
#endif
}

void SocketCanInterface::close() {
#ifdef __linux__
    if (sock_fd_ >= 0) {
        ::close(sock_fd_);
        sock_fd_ = -1;
    }
#else
    sock_fd_ = -1;
#endif
}

bool SocketCanInterface::send(const vet_can_frame_t &frame) {
#ifdef __linux__
    if ((sock_fd_ < 0) || (frame.dlc > VET_CAN_MAX_DLC)) {
        stats_.dropped_frames++;
        return false;
    }
    struct can_frame cf;
    std::memset(&cf, 0, sizeof(cf));
    cf.can_id = frame.is_extended ? ((frame.id & CAN_EFF_MASK) | CAN_EFF_FLAG) : (frame.id & CAN_SFF_MASK);
    if (frame.is_rtr) {
        cf.can_id |= CAN_RTR_FLAG;
    }
    cf.can_dlc = frame.dlc;
    std::memcpy(cf.data, frame.data, frame.dlc);

    ssize_t n = ::write(sock_fd_, &cf, sizeof(cf));
    if (n != static_cast<ssize_t>(sizeof(cf))) {
        stats_.dropped_frames++;
        return false;
    }
    stats_.tx_frames++;
    stats_.total_bits += VirtualCanBus::estimate_frame_bits(frame);
    return true;
#else
    (void)frame;
    stats_.dropped_frames++;
    return false;
#endif
}

bool SocketCanInterface::receive(vet_can_frame_t &frame_out) {
#ifdef __linux__
    if (sock_fd_ < 0) {
        return false;
    }
    struct can_frame cf;
    ssize_t n = ::read(sock_fd_, &cf, sizeof(cf));
    if (n != static_cast<ssize_t>(sizeof(cf))) {
        return false;
    }
    std::memset(&frame_out, 0, sizeof(frame_out));
    frame_out.is_extended = ((cf.can_id & CAN_EFF_FLAG) != 0U);
    frame_out.is_rtr = ((cf.can_id & CAN_RTR_FLAG) != 0U);
    frame_out.id = frame_out.is_extended ? (cf.can_id & CAN_EFF_MASK) : (cf.can_id & CAN_SFF_MASK);
    frame_out.dlc = (cf.can_dlc > VET_CAN_MAX_DLC) ? VET_CAN_MAX_DLC : cf.can_dlc;
    std::memcpy(frame_out.data, cf.data, frame_out.dlc);
    stats_.rx_frames++;
    return true;
#else
    (void)frame_out;
    return false;
#endif
}

} /* namespace vetronics */
