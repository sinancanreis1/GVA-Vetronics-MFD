#ifndef VETRONICS_CAN_ASC_LOGGER_HPP
#define VETRONICS_CAN_ASC_LOGGER_HPP

#include "vetronics/can_types.h"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace vetronics {

/* Vector CANoe ASCII (.asc) log writer for deterministic HIL/SIL post-mission replay */
class CanAscLogger {
public:
    CanAscLogger() = default;
    ~CanAscLogger();

    bool open(const std::string &file_path, uint64_t start_timestamp_us = 0ULL);
    void close();
    bool is_open() const { return ofs_.is_open(); }

    void record(const vet_can_frame_t &frame, bool is_tx = false, uint8_t channel = 1U);
    uint64_t recorded_count() const { return count_; }

private:
    std::ofstream ofs_;
    uint64_t start_us_{0};
    uint64_t count_{0};
};

/* Vector CANoe ASCII (.asc) log parser and timestamped replayer */
class CanAscReplayer {
public:
    bool load(const std::string &file_path);
    void reset() { cursor_ = 0U; }

    size_t total_frames() const { return frames_.size(); }
    size_t remaining_frames() const { return frames_.size() - cursor_; }
    bool eof() const { return cursor_ >= frames_.size(); }

    /* Pops all frames whose timestamp_us <= now_us into out_frames */
    size_t pop_until(uint64_t now_us, std::vector<vet_can_frame_t> &out_frames);
    const std::vector<vet_can_frame_t> &all_frames() const { return frames_; }

private:
    std::vector<vet_can_frame_t> frames_;
    size_t cursor_{0};
};

} /* namespace vetronics */

#endif /* VETRONICS_CAN_ASC_LOGGER_HPP */
