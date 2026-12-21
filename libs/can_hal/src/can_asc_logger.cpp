#include "vetronics/can_asc_logger.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace vetronics {

CanAscLogger::~CanAscLogger() {
    close();
}

bool CanAscLogger::open(const std::string &file_path, uint64_t start_timestamp_us) {
    close();
    ofs_.open(file_path, std::ios::out | std::ios::trunc);
    if (!ofs_.is_open()) {
        return false;
    }
    start_us_ = start_timestamp_us;
    count_ = 0U;
    ofs_ << "date Mon Dec 21 09:00:00.000 am 2026\n";
    ofs_ << "base hex  timestamps absolute\n";
    ofs_ << "internal events logged\n";
    ofs_ << "// GVA-Vetronics-MFD CAN 2.0B Bus Trace (500 kbps)\n";
    return true;
}

void CanAscLogger::close() {
    if (ofs_.is_open()) {
        ofs_ << "End TriggerBlock\n";
        ofs_.close();
    }
}

void CanAscLogger::record(const vet_can_frame_t &frame, bool is_tx, uint8_t channel) {
    if (!ofs_.is_open()) {
        return;
    }
    uint64_t rel_us = (frame.timestamp_us >= start_us_) ? (frame.timestamp_us - start_us_) : 0ULL;
    double sec = static_cast<double>(rel_us) / 1e6;

    char line[160];
    int pos = std::snprintf(line, sizeof(line), "%11.6f %u  %08X%s       %s   d %u",
                            sec,
                            static_cast<unsigned>(channel),
                            frame.id,
                            frame.is_extended ? "x" : " ",
                            is_tx ? "Tx" : "Rx",
                            static_cast<unsigned>(frame.dlc));
    if (pos < 0) {
        return;
    }
    size_t u_pos = static_cast<size_t>(pos);
    for (uint8_t i = 0U; (i < frame.dlc) && (i < VET_CAN_MAX_DLC) && ((u_pos + 4U) < sizeof(line)); ++i) {
        int added = std::snprintf(&line[u_pos], sizeof(line) - u_pos, " %02X", static_cast<unsigned>(frame.data[i]));
        if (added > 0) {
            u_pos += static_cast<size_t>(added);
        }
    }
    ofs_ << line << "\n";
    count_++;
}

bool CanAscReplayer::load(const std::string &file_path) {
    frames_.clear();
    cursor_ = 0U;

    std::ifstream ifs(file_path);
    if (!ifs.is_open()) {
        return false;
    }

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty()) {
            continue;
        }
        std::istringstream iss(line);
        double ts_sec = 0.0;
        unsigned ch = 0U;
        std::string id_tok;
        std::string dir_tok;
        std::string type_tok;
        unsigned dlc = 0U;

        if (!(iss >> ts_sec >> ch >> id_tok >> dir_tok >> type_tok >> dlc)) {
            continue;
        }
        if ((type_tok != "d") || (dlc > VET_CAN_MAX_DLC)) {
            continue;
        }

        vet_can_frame_t frame{};
        frame.timestamp_us = static_cast<uint64_t>(std::llround(ts_sec * 1e6));
        frame.dlc = static_cast<uint8_t>(dlc);

        if (!id_tok.empty() && ((id_tok.back() == 'x') || (id_tok.back() == 'X'))) {
            frame.is_extended = true;
            id_tok.pop_back();
        } else {
            frame.is_extended = false;
        }

        char *endptr = nullptr;
        unsigned long parsed_id = std::strtoul(id_tok.c_str(), &endptr, 16);
        if ((endptr == id_tok.c_str()) || (*endptr != '\0')) {
            continue;
        }
        frame.id = static_cast<uint32_t>(parsed_id);

        bool ok = true;
        for (unsigned i = 0U; i < dlc; ++i) {
            std::string byte_tok;
            if (!(iss >> byte_tok)) {
                ok = false;
                break;
            }
            unsigned long bval = std::strtoul(byte_tok.c_str(), &endptr, 16);
            if ((endptr == byte_tok.c_str()) || (*endptr != '\0') || (bval > 0xFFUL)) {
                ok = false;
                break;
            }
            frame.data[i] = static_cast<uint8_t>(bval);
        }

        if (ok) {
            frames_.push_back(frame);
        }
    }

    return true;
}

size_t CanAscReplayer::pop_until(uint64_t now_us, std::vector<vet_can_frame_t> &out_frames) {
    size_t popped = 0U;
    while ((cursor_ < frames_.size()) && (frames_[cursor_].timestamp_us <= now_us)) {
        out_frames.push_back(frames_[cursor_]);
        cursor_++;
        popped++;
    }
    return popped;
}

} /* namespace vetronics */
