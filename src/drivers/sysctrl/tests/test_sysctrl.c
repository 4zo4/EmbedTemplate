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

int test_ddr(uint32_t ch_mask, ddr_interleave_mode_t mode);

static int test_sysctrl_ddr_interleaving(volatile DdrSysctrl *sysctrl, volatile uint32_t *dram);
static int test_sysctrl_ddr_cross_stripe_split(volatile DdrSysctrl *sysctrl, uint8_t mode, const char *mode_name);
static int test_sysctrl_ddr_lpddr5_mode_register(void);
static int test_sysctrl_ddr_channel_impairments(int ch, uint8_t mem_type);

int test_sysctrl_ddr(char *args)
{
    int rc = 0;
    (void)args;
    log_set_level(DOMAIN_SYS, ENTITY_DDR, LOG_LEVEL_INFO);
    log_set_level(DOMAIN_TEST, ENTITY_SYSCTRL, LOG_LEVEL_INFO);

    const uint8_t profile[] = {DDR_PROCESS_CORNER_TT, DDR_PROCESS_CORNER_FF, DDR_PROCESS_CORNER_SS};
    const int     num_profiles = true ? sizeof(profile) / sizeof(profile[0]) : 1;

    for (int n = 0; n < DDR_NUM_CHANNELS; n++) {
        for (int p = 0; p < num_profiles; p++) {
            // clang-format off
            LOG_SYSCTRL_TEST_INFO("Configuring %s channel %d profile %s(%u) and kicking training...",
                get_mem_name(ddr_cfg[n].ch), ddr_cfg[n].ch, corner_name(profile[p], true), profile[p]);
            // clang-format on
            uint32_t config = DDR_CFG_PROCESS_CORNER(profile[p]) | DDR_CFG_TEMP(20);
            int      ret = init_ddr(ddr_cfg[n].ch, ddr_cfg[n].mem_type, config); // Init each corner profile at 20°C
            if (ret != 0) {
                rc = ret;
                // clang-format off
                LOG_SYSCTRL_TEST_ERROR("DRAM initialization failed for %s(%u) profile=%s(%u) with rc=%d",
                    get_mem_name(ddr_cfg[n].ch), ddr_cfg[n].mem_type, ddr_cfg[n].ch, corner_name(profile[p], true), profile[p], ret);
                // clang-format on
            }
        }
        rc += test_sysctrl_ddr_channel_impairments(ddr_cfg[n].ch, ddr_cfg[n].mem_type);
    }

    if (rc == 0) {
        volatile DdrSysctrl *sysctrl = (volatile DdrSysctrl *)(MMIO_USER_BASE + DDR_SYSCTRL_OFFSET);
        volatile uint32_t   *dram = (volatile uint32_t *)DDR_DRAM_BASE;

        rc += test_sysctrl_ddr_lpddr5_mode_register();
        rc += test_ddr(DDR_ALL_CHANNELS_MASK, DDR_INTERLEAVE_CONTIGUOUS);
        rc += test_sysctrl_ddr_interleaving(sysctrl, dram);
        rc += test_sysctrl_ddr_cross_stripe_split(sysctrl, DDR_INTERLEAVE_CACHELINE_64, "CACHELINE_64");
        rc += test_sysctrl_ddr_cross_stripe_split(sysctrl, DDR_INTERLEAVE_XOR_HASH, "XOR_HASH");
    }
    return rc;
}

static int test_sysctrl_ddr_cross_stripe_split(volatile DdrSysctrl *sysctrl, uint8_t mode, const char *mode_name)
{
    volatile uint8_t *dram_u8 = (volatile uint8_t *)DDR_DRAM_BASE;

    sysctrl->stripe_shift_log2 = 6U; /* 64B stripe boundary at 0x40 */
    sysctrl->interleave_mode = mode;

    /* 1. 64-bit write/read at offset 0x3C (4 bytes in stripe 0 [0x3C..0x3F], 4 bytes in stripe 1 [0x40..0x43]) */
    const uint64_t pat64 = 0x11223344AABBCCDDU;
    *(volatile uint64_t *)(dram_u8 + 0x3CU) = pat64;
    uint64_t got64 = *(volatile uint64_t *)(dram_u8 + 0x3CU);
    if (got64 != pat64) {
        // clang-format off
        LOG_SYSCTRL_TEST_ERROR("%s 64-bit cross-stripe mismatch exp=0x%016llx got=0x%016llx",
            mode_name, (unsigned long long)pat64, (unsigned long long)got64);
        // clang-format on
        return -1;
    }

    /* 2. Byte-level check across the 0x40 seam to verify little-endian byte ordering across channels */
    for (uint32_t b = 0; b < 8U; b++) {
        uint8_t exp_b = (uint8_t)((pat64 >> (b * 8U)) & 0xFFU);
        uint8_t got_b = dram_u8[0x3CU + b];
        if (got_b != exp_b) {
            LOG_SYSCTRL_TEST_ERROR("%s seam byte[%u] mismatch exp=0x%02x got=0x%02x", mode_name, b, exp_b, got_b);
            return -1;
        }
    }

    /* 3. 32-bit write/read at odd offset 0x3D (3 bytes in stripe 0 [0x3D..0x3F], 1 byte in stripe 1 [0x40]) */
    const uint32_t pat32 = 0xDEADBEEFU;
    *(volatile uint32_t *)(dram_u8 + 0x3DU) = pat32;
    uint32_t got32 = *(volatile uint32_t *)(dram_u8 + 0x3DU);
    if (got32 != pat32) {
        LOG_SYSCTRL_TEST_ERROR("%s 32-bit odd cross-stripe mismatch exp=0x%08x got=0x%08x", mode_name, pat32, got32);
        return -1;
    }

    /* 4. 16-bit write/read at offset 0x3F (1 byte in stripe 0 [0x3F], 1 byte in stripe 1 [0x40]) */
    const uint16_t pat16 = 0xCAFEU;
    *(volatile uint16_t *)(dram_u8 + 0x3FU) = pat16;
    uint16_t got16 = *(volatile uint16_t *)(dram_u8 + 0x3FU);
    if (got16 != pat16) {
        LOG_SYSCTRL_TEST_ERROR("%s 16-bit cross-stripe mismatch exp=0x%04x got=0x%04x", mode_name, pat16, got16);
        return -1;
    }

    LOG_SYSCTRL_TEST_INFO("%s cross-stripe split PASS (16/32/64-bit across 0x40 seam)", mode_name);
    return 0;
}

static int test_sysctrl_ddr_interleaving(volatile DdrSysctrl *sysctrl, volatile uint32_t *dram)
{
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
                LOG_SYSCTRL_TEST_ERROR("CONTIGUOUS mismatch ch=%u w=%u exp=0x%08x got=0x%08x", ch, w, exp, got);
                return -1;
            }
        }
    }
    LOG_SYSCTRL_TEST_INFO("Interleave CONTIGUOUS mode PASS (%u channels)", num_ch);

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
            LOG_SYSCTRL_TEST_ERROR("CACHELINE_64 readback mismatch stripe=%u exp=0x%08x got=0x%08x", s, exp, got);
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
            LOG_SYSCTRL_TEST_ERROR("CACHELINE_64 physical placement mismatch stripe=%u ch=%u exp=0x%08x got=0x%08x", s, exp_ch, exp, got);
            return -1;
        }
    }
    LOG_SYSCTRL_TEST_INFO("Interleave CACHELINE_64 mode PASS (physical stripe placement verified)");

    /* 3. XOR_HASH MODE: Verify XOR channel selection across 4KB page boundary (bit 12) */
    sysctrl->interleave_mode = DDR_INTERLEAVE_XOR_HASH;

    /* Offset 0x0000 -> ch = (0 ^ 0) & mask = 0; Offset 0x1000 -> ch = (0 ^ 1) & mask = 1 */
    const uint32_t off0_word = 0x0000U / sizeof(uint32_t);
    const uint32_t off1_word = 0x1000U / sizeof(uint32_t);
    dram[off0_word] = 0xA5A50000U;
    dram[off1_word] = 0xA5A51111U;

    if (dram[off0_word] != 0xA5A50000U || dram[off1_word] != 0xA5A51111U) {
        LOG_SYSCTRL_TEST_ERROR("XOR_HASH readback failed");
        return -1;
    }

    /* Verify in CONTIGUOUS mode that 0x1000 landed on ch=(1 & mask) at local offset (0x1000 >> k) */
    sysctrl->interleave_mode = DDR_INTERLEAVE_CONTIGUOUS;
    const uint32_t xor_exp_ch = 1U & ch_mask;
    const uint32_t xor_phys_word = (xor_exp_ch * contig_words) + ((0x1000U >> k) / sizeof(uint32_t));
    if (dram[xor_phys_word] != 0xA5A51111U) {
        LOG_SYSCTRL_TEST_ERROR("XOR_HASH physical placement mismatch ch=%u exp=0xA5A51111 got=0x%08x", xor_exp_ch, dram[xor_phys_word]);
        return -1;
    }
    LOG_SYSCTRL_TEST_INFO("Interleave XOR_HASH mode PASS");

    /* Restore default CACHELINE_64 mode for normal system operation */
    sysctrl->interleave_mode = DDR_INTERLEAVE_CACHELINE_64;
    return 0;
}

typedef union {
    struct __attribute__((__packed__)) {
        uint8_t refresh_multiplier : 5;
        uint8_t zquf : 1;
        uint8_t zq_initiator : 1;
        uint8_t tuf : 1;
    } f;
    uint8_t all;
} lpddr5_mr_map_R_MR4_t;

#define MR_REG(ch, idx) (*(volatile uint8_t *)(MMIO_USER_BASE + DDR_MR_OFFSET + ((ch) * DDR_MR_BYTE_SIZE) + (idx)))
#define MR4(ch) (*(volatile lpddr5_mr_map_R_MR4_t *)&MR_REG(ch, 4U))

static int test_sysctrl_ddr_lpddr5_mode_register(void)
{
    if (DDR_NUM_LPDDR5_CHANNELS == 0)
        return 0;

    int     ch = DDR_NUM_DDR4_CHANNELS + 0;
    int32_t temp_c = 85;
    int32_t droop_mv = (temp_c > 25) ? (-((temp_c - 25) * 4) / 10) : 0;
    lpddr5_notify_pvt_update(ch, temp_c, droop_mv); // system channel
    lpddr5_mr_map_R_MR4_t m4 = MR4(0);              // Read MR4 from LPDDR5 channel 0
    lpddr5_mr_map_R_MR4_t m4_2nd_read = MR4(0);     // 2nd read: TUF must auto-clear to 0 while refresh_multiplier remains 0x09
    // clang-format off
    LOG_SYSCTRL_TEST_INFO("LPDDR5 channel %d (temp=%d°C) MR4=0x%02x (rm=0x%02x, zquf=%u, zq_init=%u, tuf=%u)",
                          ch, temp_c, m4.all, m4.f.refresh_multiplier, m4.f.zquf, m4.f.zq_initiator, m4.f.tuf);
    // clang-format on
    /* At 85C, lpddr5_dram_model.sv sets refresh_multiplier = 5'b01001 (0x09 = 1x refresh) */
    if (m4.f.refresh_multiplier != 0x09U) {
        LOG_SYSCTRL_TEST_ERROR("MR4 refresh_multiplier mismatch at temp=%d°C exp=0x09 got=0x%02x", temp_c, m4.f.refresh_multiplier);
        return -1;
    }
    if (m4.f.tuf != 1U) {
        LOG_SYSCTRL_TEST_ERROR("MR4 TUF not set on refresh multiplier change at temp=%d°C (MR4=0x%02x)", temp_c, m4.all);
        return -1;
    }
    // clang-format off
    LOG_SYSCTRL_TEST_INFO("LPDDR5 channel %d (temp=%d°C) 2nd MR4=0x%02x read (rm=0x%02x, tuf=%u)",
                          ch, temp_c, m4_2nd_read.all, m4_2nd_read.f.refresh_multiplier, m4_2nd_read.f.tuf);
    // clang-format on
    if (m4_2nd_read.f.tuf != 0U || m4_2nd_read.f.refresh_multiplier != 0x09U) {
        LOG_SYSCTRL_TEST_ERROR("MR4 TUF did not auto-clear on 2nd read (exp=0x09 got=0x%02x)", m4_2nd_read.all);
        return -1;
    }
    return 0;
}

#define DDR_MBOX ((volatile DdrMbox *)DDR_MBOX_BASE)
#define DDR_CH_APERTURE_SIZE (DDR_MEM_APERTURE_SIZE / DDR_NUM_CHANNELS)
static int test_sysctrl_ddr_channel_impairments(int ch, uint8_t mem_type)
{
    volatile uint64_t *dram = (volatile uint64_t *)(DDR_DRAM_BASE + ((uintptr_t)ch * DDR_CH_APERTURE_SIZE) + 0x100UL);
    const uint64_t     pattern = 0xDEADBEEFCAFEBABEULL;

    LOG_SYSCTRL_TEST_INFO("Initiating DDR channel %d impairments...", ch);

    // 1. Pre-training severe impairment -> must fail with DDR_STATUS_TRAIN_ERR
    uint32_t config = DDR_CFG_PROCESS_CORNER(DDR_PROCESS_CORNER_SS) |
        DDR_CFG_TEMP(85) |
        DDR_CFG_JITTER_HALF_TAPS(15) |
        DDR_CFG_NOISE_4MV(30) |
        DDR_CFG_ISI_3PCT(30);
    if (init_ddr(ch, mem_type, config) == 0) {
        // clang-format off
        LOG_SYSCTRL_TEST_ERROR("%s: %s channel %d expected TRAIN_ERR on closed eye (DDR mbox status=0x%08x)",
            __func__, get_mem_name(ch), ch, DDR_MBOX[ch].status);
        // clang-format on
        return -1;
    }

    // 2. Clean nominal boot training
    if (init_ddr(ch, mem_type, DDR_CFG_PROCESS_CORNER(DDR_PROCESS_CORNER_TT) | DDR_CFG_TEMP(25)) != 0) {
        LOG_SYSCTRL_TEST_ERROR("%s: Clean recovery init_ddr failed on %s channel %d", __func__, get_mem_name(ch), ch);
        return -1;
    }
    *dram = pattern;
    if (*dram != pattern) {
        LOG_SYSCTRL_TEST_ERROR("%s: Clean DRAM R/W mismatch on %s channel %d", __func__, get_mem_name(ch), ch);
        return -1;
    }

    // 3. Post-training runtime impairment injection (no retrain) -> expect bit flips
    DDR_MBOX[ch].config |= DDR_CFG_JITTER_HALF_TAPS(15) |
        DDR_CFG_NOISE_4MV(30) |
        DDR_CFG_ISI_3PCT(31);
    *dram = pattern;
    uint64_t impaired = *dram;
    if (impaired == pattern) {
        LOG_SYSCTRL_TEST_ERROR("%s: Expected post-training bit errors under closed eye on %s channel %d", __func__, get_mem_name(ch), ch);
        return -1;
    }

    // 4. Clear impairments and retrain to restore clean channel
    if (init_ddr(ch, mem_type, DDR_CFG_PROCESS_CORNER(DDR_PROCESS_CORNER_TT) | DDR_CFG_TEMP(25)) != 0) {
        LOG_SYSCTRL_TEST_ERROR("%s: Expected clean retrain on %s channel %d", __func__, get_mem_name(ch), ch);
        return -1;
    }
    *dram = pattern;
    uint64_t dram_rd = *dram;
    if (dram_rd != pattern) {
        // clang-format off
        LOG_SYSCTRL_TEST_ERROR("%s: Clean DRAM read mismatch on %s channel %d (wrote=0x%016llx read=0x%016llx) ",
            __func__, get_mem_name(ch), ch, pattern, dram_rd);
        // clang-format on
        return -1;
    }
    LOG_SYSCTRL_TEST_INFO("DDR %s channel %d impairments test PASS", get_mem_name(ch), ch);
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
