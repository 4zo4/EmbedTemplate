
#include <stdint.h>

#include "ddr_sim.h"
#include "log.h"
#include "log_marker.h"

int ddr4_training(int ch, uint32_t corner_profile, int16_t ambient_c);
int lpddr5_training(int ch, uint32_t corner_profile, int16_t ambient_c);

int init_ddr(int ch, uint8_t mem_type, uint32_t corner_profile, int16_t ambient_c)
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
    return 0;
}

#define DRAM_SLICE(n) (volatile uint32_t *)(DDR_DRAM_BASE + (n))

int test_ddr(uint32_t ch_mask, ddr_interleave_mode_t mode)
{
    int            rc = 0;
    const uint32_t patterns[] = {0xDEADBEEFU, 0xCAFEBABEU, 0x55AA55AAU, 0x12345678U};
    const uint32_t num_patterns = sizeof(patterns) / sizeof(patterns[0]);
    const uint32_t all_ch_mask = (1U << DDR_NUM_CHANNELS) - 1U;

    if ((ch_mask == 0U) || ((ch_mask & ~all_ch_mask) != 0U)) {
        LOG_DDR_ERROR("Invalid DDR channel mask: 0x%08lx", (unsigned long)ch_mask);
        return -1;
    }

    volatile DdrSysctrl *sysctrl = (volatile DdrSysctrl *)DDR_SYSCTRL_BASE;
    const uint8_t        contig_sh = (uint8_t)(__builtin_ctz(DDR_MEM_APERTURE_SIZE) - __builtin_ctz(DDR_NUM_CHANNELS));
    const uint8_t        stripe_sh = 6U; // 64B stripe

    sysctrl->interleave_mode = (uint8_t)mode;
    sysctrl->stripe_shift_log2 = stripe_sh;
    sysctrl->contig_shift_log2 = contig_sh;

    if ((mode == DDR_INTERLEAVE_CONTIGUOUS) || (mode == DDR_INTERLEAVE_NONE)) {
        for (uint32_t ch = 0U; ch < DDR_NUM_CHANNELS; ch++) {
            if ((ch_mask & (1U << ch)) == 0U) {
                continue;
            }
            if ((mode == DDR_INTERLEAVE_NONE) && (ch != 0U)) {
                LOG_DDR_WARNING("DDR_INTERLEAVE_NONE routes all traffic to ch 0; skipping ch %lu", (unsigned long)ch);
                continue;
            }

            const uintptr_t    slice = (mode == DDR_INTERLEAVE_CONTIGUOUS) ? ((uintptr_t)ch << contig_sh) : 0U;
            const uint32_t     ch_salt = (ch << 24U);
            volatile uint32_t *dram = DRAM_SLICE(slice);

            for (uint32_t i = 0U; i < num_patterns; i++) {
                dram[i] = patterns[i] ^ ch_salt;
            }
            for (uint32_t i = 0U; i < num_patterns; i++) {
                const uint32_t expected = patterns[i] ^ ch_salt;
                const uint32_t readback = dram[i];
                if (readback != expected) {
                    rc = -1;
                    // clang-format off
                    LOG_DDR_ERROR("DRAM channel %lu mismatch at offset %lu (wrote 0x%08lx, read 0x%08lx)",
                        (unsigned long)ch, (unsigned long)i, (unsigned long)expected, (unsigned long)readback);
                    // clang-format on
                }
            }
        }
    } else {
        if (ch_mask != all_ch_mask) {
            // clang-format off
            LOG_DDR_ERROR("Interleaved mode %u requires all channels trained (mask=0x%08lx, expected=0x%08lx)",
                (unsigned)mode, (unsigned long)ch_mask, (unsigned long)all_ch_mask);
            // clang-format on
            return -1;
        }

        const uint32_t     stripe_count = (1U << stripe_sh) / sizeof(uint32_t);
        volatile uint32_t *dram = DRAM_SLICE(0);

        for (uint32_t s = 0U; s < DDR_NUM_CHANNELS; s++) {
            const uint32_t base_stripe = s * stripe_count;
            const uint32_t stripe_salt = (s << 24U);
            for (uint32_t i = 0U; i < num_patterns; i++) {
                dram[base_stripe + i] = patterns[i] ^ stripe_salt;
            }
        }
        for (uint32_t s = 0U; s < DDR_NUM_CHANNELS; s++) {
            const uint32_t base_stripe = s * stripe_count;
            const uint32_t stripe_salt = (s << 24U);
            for (uint32_t i = 0U; i < num_patterns; i++) {
                const uint32_t expected = patterns[i] ^ stripe_salt;
                const uint32_t readback = dram[base_stripe + i];
                if (readback != expected) {
                    rc = -1;
                    // clang-format off
                    LOG_DDR_ERROR("DRAM stripe %lu mismatch at offset %lu (wrote 0x%08lx, read 0x%08lx)",
                        (unsigned long)s, (unsigned long)i, (unsigned long)expected, (unsigned long)readback);
                    // clang-format on
                }
            }
        }
    }
    // clang-format off
    LOG_DDR_INFO("DRAM AXI4 read/write verification (mask=0x%02lx, mode=%u) %s",
        (unsigned long)ch_mask, (unsigned)mode, rc == 0 ? "PASS" : "FAIL");
    // clang-format on
    return rc;
}
