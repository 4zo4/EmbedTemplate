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

int init_ddr_and_test(uint8_t mem_type, uint32_t corner_profile, int16_t ambient_c);
int test_sysctrl_ddr(char *args)
{
    int rc = 0;
    (void)args;
    log_set_level(DOMAIN_SYS, ENTITY_DDR, LOG_LEVEL_INFO);
    log_set_level(DOMAIN_TEST, ENTITY_SYSCTRL, LOG_LEVEL_INFO);
    const uint8_t mem_types[] = {MEM_TYPE_DDR4, MEM_TYPE_LPDDR5};
    const char   *mem_names[] = {"DDR4", "LPDDR5"};
    const uint8_t profile[] = {DDR_PROCESS_CORNER_TT, DDR_PROCESS_CORNER_FF, DDR_PROCESS_CORNER_SS};
    const char   *profile_names[] = {"TT", "FF", "SS"};
    for (uint32_t i = 0; i < sizeof(mem_types) / sizeof(mem_types[0]); i++) {
        for (uint32_t j = 0; j < sizeof(profile) / sizeof(profile[0]); j++) {
            LOG_SYSCTRL_TEST_INFO("[DDR] Configuring %s(%u) profile %s(%u) and kicking training...", mem_names[i], mem_types[i], profile_names[j], profile[j]);
            int ret = init_ddr_and_test(mem_types[i], profile[j], 20); // Test each corner profile at 20°C
            if (ret != 0) {
                rc = ret;
                LOG_SYSCTRL_TEST_ERROR("[DDR] DRAM initialization and test failed for %s(%u) profile=%s(%u) with rc=%d", mem_names[i], mem_types[i], profile_names[j], profile[j], ret);
            }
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
