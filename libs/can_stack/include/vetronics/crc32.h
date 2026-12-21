#ifndef VETRONICS_CRC32_H
#define VETRONICS_CRC32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* IEEE 802.3 CRC-32 (polynomial 0xEDB88320 reflected). Zero-heap, MISRA-clean. */
uint32_t vet_crc32_init(void);
uint32_t vet_crc32_update(uint32_t crc, const uint8_t *data, size_t len);
uint32_t vet_crc32_finalize(uint32_t crc);
uint32_t vet_crc32_compute(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* VETRONICS_CRC32_H */
