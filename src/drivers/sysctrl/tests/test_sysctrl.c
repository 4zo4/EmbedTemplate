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

#define POLLS_TIMEOUT 1000000U

static int run_qemu_ddr_control_test(uint32_t corner_profile)
{
    int rc = 0;

    // Select process corner profile (0=TT, 1=FF, 2=SS) & ring doorbell
    DDR_MBOX_CONFIG = corner_profile;
    LOG_SYSCTRL_TEST_DEBUG("[DDR] CONFIG ACK received.");
    DDR_MBOX_CTRL = DDR_CTRL_START_TRAIN;
    LOG_SYSCTRL_TEST_DEBUG("[DDR] CTRL ACK received.");

    // Poll STATUS until BUSY clears (with timeout safeguard)
    uint32_t status = 0;
    uint32_t polls = 0;
    do {
        status = DDR_MBOX_STATUS;
        polls++;
        if (polls == 1U) {
            LOG_SYSCTRL_TEST_DEBUG("[DDR] First STATUS read = 0x%08lx", (unsigned long)status);
        }
    } while (((status & DDR_STATUS_BUSY) != 0U) && (polls < POLLS_TIMEOUT));

    LOG_SYSCTRL_TEST_DEBUG("[DDR] Poll finished after %lu reads (status=0x%08lx)", (unsigned long)polls, (unsigned long)status);

    if (polls >= POLLS_TIMEOUT) {
        rc = -1;
        LOG_SYSCTRL_TEST_ERROR("[DDR] Timeout waiting for DRAM training");
        goto exit;
    }

    if (((status & DDR_STATUS_TRAIN_ERR) != 0U) ||
        ((status & DDR_STATUS_TRAIN_DONE) == 0U)) {
        rc = -2;
        LOG_SYSCTRL_TEST_ERROR("[DDR] DRAM Training error (status=0x%08lx)", (unsigned long)status);
        goto exit;
    }

    // Read calibrated telemetry
    uint32_t mdl_taps = DDR_MBOX_TELEM_MDL;
    uint32_t vref_dqs = DDR_MBOX_TELEM_VREF_DQS;
    uint32_t zq_codes = DDR_MBOX_TELEM_ZQ;
    uint32_t eye_info = DDR_MBOX_TELEM_EYE;

    LOG_SYSCTRL_TEST_INFO("[DDR] DRAM Training Done: MDL=%lu taps, Vref=%lu, DQS_tap=%lu, "
                          "ZQ_PU=%lu, ZQ_PD=%lu, Eye=%lux%lu",
                          (unsigned long)mdl_taps, (unsigned long)((vref_dqs >> 8) & 0xFFU), (unsigned long)(vref_dqs & 0xFFU), (unsigned long)((zq_codes >> 8) & 0xFFU), (unsigned long)(zq_codes & 0xFFU), (unsigned long)((eye_info >> 16) & 0xFFFFU), (unsigned long)(eye_info & 0xFFFFU));

    // Smoke-test real AXI4 read/write transactions through LiteDRAM RTL
    volatile uint32_t *dram = (volatile uint32_t *)DDR_DRAM_BASE;
    const uint32_t     patterns[] = {0xDEADBEEFU, 0xCAFEBABEU, 0x55AA55AAU, 0x12345678U};

    for (uint32_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
        dram[i] = patterns[i];
    }
    for (uint32_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++) {
        uint32_t readback = dram[i];
        if (readback != patterns[i]) {
            rc = -3;
            LOG_SYSCTRL_TEST_ERROR("[DDR] DRAM mismatch at word %lu (wrote 0x%08lx, read 0x%08lx)", (unsigned long)i, (unsigned long)patterns[i], (unsigned long)readback);
            goto exit;
        }
    }
exit:
    LOG_SYSCTRL_TEST_INFO("[DDR] DRAM AXI4 read/write verification %s", rc == 0 ? "PASS" : "FAIL");
    return rc;
}

int test_sysctrl_ddr(char *args)
{
    int rc = 0;
    (void)args;
    log_set_level(DOMAIN_TEST, ENTITY_SYSCTRL, LOG_LEVEL_INFO);
    const uint8_t profile[] = {DDR_CFG_CORNER_TT, DDR_CFG_CORNER_FF, DDR_CFG_CORNER_SS};
    const char   *profile_names[] = {"TT", "FF", "SS"};
    for (uint32_t i = 0; i < sizeof(profile) / sizeof(profile[0]); i++) {
        LOG_SYSCTRL_TEST_INFO("[DDR] Configuring profile %s(%u) and kicking training...", profile_names[i], profile[i]);
        int ret = run_qemu_ddr_control_test(profile[i]); // Test each corner profile
        if (ret != 0) {
            rc = ret;
            LOG_SYSCTRL_TEST_ERROR("[DDR] DRAM Test failed for profile=%s(%u) with rc=%d", profile_names[i], profile[i], ret);
        }
    }
    return rc;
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
