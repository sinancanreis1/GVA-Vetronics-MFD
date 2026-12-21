#include "vetronics/crc32.h"

#define VET_CRC32_POLY_REFLECTED 0xEDB88320U

uint32_t vet_crc32_init(void) {
    return 0xFFFFFFFFU;
}

uint32_t vet_crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
    if ((data == NULL) && (len > 0U)) {
        return crc;
    }

    for (size_t i = 0U; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            if ((crc & 1U) != 0U) {
                crc = (crc >> 1U) ^ VET_CRC32_POLY_REFLECTED;
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

uint32_t vet_crc32_finalize(uint32_t crc) {
    return crc ^ 0xFFFFFFFFU;
}

uint32_t vet_crc32_compute(const uint8_t *data, size_t len) {
    uint32_t crc = vet_crc32_init();
    crc = vet_crc32_update(crc, data, len);
    return vet_crc32_finalize(crc);
}
