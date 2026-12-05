#ifndef SIM_DDR_SYSTEM_H
#define SIM_DDR_SYSTEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CSR access hooks implemented in ddr_cosim.cpp (Wishbone master0 bridge) */
uint32_t csr_read_simple(unsigned long addr);
void     csr_write_simple(uint32_t val, unsigned long addr);

/* Cycle delay hook required by generated/sdram_phy.h */
void cdelay(int i);

/* No-op cache/barrier stubs in case any generated LiteDRAM header calls them */
static inline void flush_cpu_icache(void)
{
}
static inline void flush_cpu_dcache(void)
{
}
static inline void flush_l2_cache(void)
{
}

#ifdef __cplusplus
}
#endif

#endif /* SIM_DDR_SYSTEM_H */
