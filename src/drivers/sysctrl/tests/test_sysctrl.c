#include <stdint.h>

#include "ddr_sim.h"
#include "log.h"
#include "log_marker.h"
#include "test_common.h"
#include "test_sysctrl.h"
#include "utils.h"

#ifdef ENABLE_SYSCTRL

int test_sysctrl_init(char *args)
{
    // Initialization code for SYSCTRL tests
    (void)args;
    return 0; // Return 0 on success
}

int test_sysctrl_functionality(char *args)
{
    // Code to test SYSCTRL functionality
    (void)args;
    return 0; // Return 0 on success
}

int test_sysctrl_mmio(char *args)
{
    (void)args;
    volatile uint32_t *mmio = (volatile uint32_t *)MMIO_USER_BASE;
    mmio[0] = 0x12345678;
    mmio[1] = 0xCAFEBABE;
    uint32_t r0 = mmio[0];
    uint32_t r1 = mmio[1];
    LOG_SYSCTRL_TEST_INFO("MMIO readback: 0x%08x, 0x%08x", r0, r1);
    return (r0 == 0x12345678U && r1 == 0xCAFEBABEU) ? 0 : -1;
}

static int test_sysctrl_ddr_interleaving(void);

int test_sysctrl_ddr(char *args)
{
    int rc = 0;
    (void)args;
    log_set_level(DOMAIN_SYS, ENTITY_DDR, LOG_LEVEL_INFO);
    log_set_level(DOMAIN_TEST, ENTITY_SYSCTRL, LOG_LEVEL_INFO);

    const uint8_t profile[] = {DDR_PROCESS_CORNER_TT, DDR_PROCESS_CORNER_FF, DDR_PROCESS_CORNER_SS};
    const char   *profile_names[] = {"TT", "FF", "SS"};

    for (uint32_t n = 0; n < DDR_NUM_CHANNELS; n++) {
        for (uint32_t j = 0; j < sizeof(profile) / sizeof(profile[0]); j++) {
            LOG_SYSCTRL_TEST_INFO("[DDR] Configuring %s(%u) channel %d profile %s(%u) and kicking training...", ddr_cfg[n].mem_name, ddr_cfg[n].mem_type, ddr_cfg[n].ch, profile_names[j], profile[j]);
            int ret = init_ddr_and_test(ddr_cfg[n].ch, ddr_cfg[n].mem_type, profile[j], 20); // Test each corner profile at 20°C
            if (ret != 0) {
                rc = ret;
                LOG_SYSCTRL_TEST_ERROR("[DDR] DRAM initialization and test failed for %s(%u) profile=%s(%u) with rc=%d", ddr_cfg[n].mem_name, ddr_cfg[n].mem_type, ddr_cfg[n].ch, profile[j], ret);
            }
        }
    }

    if (rc == 0) {
        rc = test_sysctrl_ddr_interleaving();
    }
    return rc;
}

static int test_sysctrl_ddr_interleaving(void)
{
    volatile DdrSysctrl *sysctrl = (volatile DdrSysctrl *)(MMIO_USER_BASE + DDR_SYSCTRL_OFFSET);
    volatile uint32_t   *dram = (volatile uint32_t *)(MMIO_USER_BASE + DDR_MEM_OFFSET);

    const uint32_t num_ch = DDR_NUM_CHANNELS;
    const uint32_t ch_mask = num_ch - 1U;
    const uint32_t k = (uint32_t)__builtin_ctz(num_ch);
    const uint32_t contig_sh = (uint32_t)__builtin_ctz(DDR_MEM_APERTURE_SIZE) - k;
    const uint32_t contig_words = (1U << contig_sh) / sizeof(uint32_t);
    const uint32_t stripe_bytes = 64U;
    const uint32_t stripe_words = stripe_bytes / sizeof(uint32_t);

    /* 1. CONTIGUOUS MODE: Write & verify unique pattern per channel slice */
    sysctrl->contig_shift_log2 = (uint8_t)contig_sh;
    sysctrl->stripe_shift_log2 = 6U;
    sysctrl->interleave_mode = DDR_INTERLEAVE_CONTIGUOUS;

    for (uint32_t ch = 0; ch < num_ch; ch++) {
        uint32_t base_idx = ch * contig_words;
        for (uint32_t w = 0; w < 16U; w++) {
            dram[base_idx + w] = 0xC0000000U | (ch << 16U) | w;
        }
    }

    for (uint32_t ch = 0; ch < num_ch; ch++) {
        uint32_t base_idx = ch * contig_words;
        for (uint32_t w = 0; w < 16U; w++) {
            uint32_t exp = 0xC0000000U | (ch << 16U) | w;
            uint32_t got = dram[base_idx + w];
            if (got != exp) {
                LOG_SYSCTRL_TEST_ERROR("[DDR] CONTIGUOUS mismatch ch=%u w=%u exp=0x%08x got=0x%08x", ch, w, exp, got);
                return -1;
            }
        }
    }
    LOG_SYSCTRL_TEST_INFO("[DDR] Interleave CONTIGUOUS mode PASS (%u channels)", num_ch);

    /* 2. CACHELINE_64 MODE: Write sequential 64B stripes, then inspect physical channels */
    sysctrl->interleave_mode = DDR_INTERLEAVE_CACHELINE_64;

    const uint32_t num_stripes = num_ch * 2U; /* 2 stripes per channel */
    for (uint32_t s = 0; s < num_stripes; s++) {
        uint32_t off_words = s * stripe_words;
        dram[off_words] = 0x64000000U | s;
    }

    /* Read back in CACHELINE_64 mode */
    for (uint32_t s = 0; s < num_stripes; s++) {
        uint32_t exp = 0x64000000U | s;
        uint32_t got = dram[s * stripe_words];
        if (got != exp) {
            LOG_SYSCTRL_TEST_ERROR("[DDR] CACHELINE_64 readback mismatch stripe=%u exp=0x%08x got=0x%08x", s, exp, got);
            return -1;
        }
    }

    /* Switch to CONTIGUOUS mode to verify stripe `s` physically landed on `ch = s % num_ch` */
    sysctrl->interleave_mode = DDR_INTERLEAVE_CONTIGUOUS;
    for (uint32_t s = 0; s < num_stripes; s++) {
        uint32_t exp_ch = s & ch_mask;
        uint32_t local_stripe = s >> k;
        uint32_t phys_word_idx = (exp_ch * contig_words) + (local_stripe * stripe_words);
        uint32_t exp = 0x64000000U | s;
        uint32_t got = dram[phys_word_idx];
        if (got != exp) {
            LOG_SYSCTRL_TEST_ERROR("[DDR] CACHELINE_64 physical placement mismatch stripe=%u ch=%u exp=0x%08x got=0x%08x", s, exp_ch, exp, got);
            return -1;
        }
    }
    LOG_SYSCTRL_TEST_INFO("[DDR] Interleave CACHELINE_64 mode PASS (physical stripe placement verified)");

    /* 3. XOR_HASH MODE: Verify XOR channel selection across 4KB page boundary (bit 12) */
    sysctrl->interleave_mode = DDR_INTERLEAVE_XOR_HASH;

    /* Offset 0x0000 -> ch = (0 ^ 0) & mask = 0; Offset 0x1000 -> ch = (0 ^ 1) & mask = 1 */
    const uint32_t off0_word = 0x0000U / sizeof(uint32_t);
    const uint32_t off1_word = 0x1000U / sizeof(uint32_t);
    dram[off0_word] = 0xA5A50000U;
    dram[off1_word] = 0xA5A51111U;

    if (dram[off0_word] != 0xA5A50000U || dram[off1_word] != 0xA5A51111U) {
        LOG_SYSCTRL_TEST_ERROR("[DDR] XOR_HASH readback failed");
        return -1;
    }

    /* Verify in CONTIGUOUS mode that 0x1000 landed on ch=1 at local offset (0x1000 >> k) */
    sysctrl->interleave_mode = DDR_INTERLEAVE_CONTIGUOUS;
    uint32_t xor_ch1_word = (1U * contig_words) + ((0x1000U >> k) / sizeof(uint32_t));
    if (dram[xor_ch1_word] != 0xA5A51111U) {
        LOG_SYSCTRL_TEST_ERROR("[DDR] XOR_HASH physical placement mismatch exp=0xA5A51111 got=0x%08x", dram[xor_ch1_word]);
        return -1;
    }
    LOG_SYSCTRL_TEST_INFO("[DDR] Interleave XOR_HASH mode PASS");

    /* Restore default CACHELINE_64 mode for normal system operation */
    sysctrl->interleave_mode = DDR_INTERLEAVE_CACHELINE_64;
    return 0;
}

const int   SYSCTRL_num_tests = SYSCTRL_TEST_NUM;
test_desc_t SYSCTRL_tests[] = {
    {"SYSCTRL_Init", test_sysctrl_init,          true },
    {"SYSCTRL_Func", test_sysctrl_functionality, false},
    {"SYSCTRL_MMIO", test_sysctrl_mmio,          true },
    {"SYSCTRL_DDR",  test_sysctrl_ddr,           true }
};

static_assert(sizeof(SYSCTRL_tests) / sizeof(SYSCTRL_tests[0]) == SYSCTRL_TEST_NUM, "SYSCTRL tests out of range");

#else // !ENABLE_SYSCTRL

const int   SYSCTRL_num_tests = 0;
test_desc_t SYSCTRL_tests[] = {{0}};

#endif // ENABLE_SYSCTRL
