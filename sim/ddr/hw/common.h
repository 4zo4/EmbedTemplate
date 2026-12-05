#ifndef SIM_DDR_HW_COMMON_H
#define SIM_DDR_HW_COMMON_H

#include <stdint.h>
#include "system.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline uint8_t csr_readb(unsigned long a)
{
    return (uint8_t)csr_read_simple(a);
}
static inline uint16_t csr_readw(unsigned long a)
{
    return (uint16_t)csr_read_simple(a);
}
static inline uint32_t csr_readl(unsigned long a)
{
    return csr_read_simple(a);
}
static inline uint64_t csr_readq(unsigned long a)
{
    return ((uint64_t)csr_read_simple(a) << 32) | csr_read_simple(a + 4);
}
static inline void csr_writeb(uint8_t v, unsigned long a)
{
    csr_write_simple(v, a);
}
static inline void csr_writew(uint16_t v, unsigned long a)
{
    csr_write_simple(v, a);
}
static inline void csr_writel(uint32_t v, unsigned long a)
{
    csr_write_simple(v, a);
}
static inline void csr_writeq(uint64_t v, unsigned long a)
{
    csr_write_simple((uint32_t)(v >> 32), a);
    csr_write_simple((uint32_t)(v & 0xFFFFFFFFU), a + 4);
}

#ifdef __cplusplus
}
#endif

#endif /* SIM_DDR_HW_COMMON_H */
