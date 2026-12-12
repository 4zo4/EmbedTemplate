
#include <stdint.h>

#include "ddr_sim.h"
#include "log.h"
#include "log_marker.h"

int ddr4_training(int ch, uint32_t corner_profile, int16_t ambient_c);
int lpddr5_training(int ch, uint32_t corner_profile, int16_t ambient_c);

int init_ddr_and_test(int ch, uint8_t mem_type, uint32_t corner_profile, int16_t ambient_c)
{
    int rc = 0;

    switch (mem_type) {
    case MEM_TYPE_DDR4:
        rc = ddr4_training(ch, corner_profile, ambient_c);
        if (rc != 0) {
            LOG_DDR_ERROR("DDR4 Control Test failed for corner profile=%u with rc=%d", corner_profile, rc);
            return rc;
        }
        break;
    case MEM_TYPE_LPDDR5:
        rc = lpddr5_training(ch, corner_profile, ambient_c);
        if (rc != 0) {
            LOG_DDR_ERROR("LPDDR5 Control Test failed for corner profile=%u with rc=%d", corner_profile, rc);
            return rc;
        }
        break;
    default:
        LOG_DDR_ERROR("Unsupported memory type: %u", mem_type);
        return -3;
    }
    // Smoke-test real AXI4 read/write transactions
    volatile uint32_t *dram = (volatile uint32_t *)DDR_DRAM_BASE;
    const uint32_t     patterns[] = {0xDEADBEEFU, 0xCAFEBABEU, 0x55AA55AAU, 0x12345678U};

    for (uint32_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
        dram[i] = patterns[i];
    }
    for (uint32_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
        uint32_t readback = dram[i];
        if (readback != patterns[i]) {
            rc = -4;
            LOG_DDR_ERROR("DRAM mismatch at word %lu (wrote 0x%08lx, read 0x%08lx)", (unsigned long)i, (unsigned long)patterns[i], (unsigned long)readback);
        }
    }

    LOG_DDR_INFO("DRAM AXI4 read/write verification %s", rc == 0 ? "PASS" : "FAIL");
    return rc;
}
