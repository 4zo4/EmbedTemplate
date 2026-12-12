#include <stdint.h>

#include "ddr_sim.h"

static_assert((DDR_NUM_CHANNELS) > 0 && (DDR_NUM_CHANNELS <= 8), "Total DDR channels must be 1 - 8");

#define DDR_CFG_ITEM(idx, type, name) \
    {.ch = (uint32_t)(idx), .mem_type = (type), .mem_name = (name)},

#define DDR_REP_0(base, type, name)
#define DDR_REP_1(base, type, name) DDR_CFG_ITEM((base) + 0, type, name)
#define DDR_REP_2(base, type, name) DDR_REP_1(base, type, name) DDR_CFG_ITEM((base) + 1, type, name)
#define DDR_REP_3(base, type, name) DDR_REP_2(base, type, name) DDR_CFG_ITEM((base) + 2, type, name)
#define DDR_REP_4(base, type, name) DDR_REP_3(base, type, name) DDR_CFG_ITEM((base) + 3, type, name)
#define DDR_REP_5(base, type, name) DDR_REP_4(base, type, name) DDR_CFG_ITEM((base) + 4, type, name)
#define DDR_REP_6(base, type, name) DDR_REP_5(base, type, name) DDR_CFG_ITEM((base) + 5, type, name)
#define DDR_REP_7(base, type, name) DDR_REP_6(base, type, name) DDR_CFG_ITEM((base) + 6, type, name)
#define DDR_REP_8(base, type, name) DDR_REP_7(base, type, name) DDR_CFG_ITEM((base) + 7, type, name)

#define DDR_EXPAND_REP(n, base, type, name) DDR_REP_##n(base, type, name)
#define DDR_GEN_ENTRIES(n, base, type, name) DDR_EXPAND_REP(n, base, type, name)

[[maybe_unused]] static const char ddr4_name[] = "DDR4";
[[maybe_unused]] static const char lpddr5_name[] = "LPDDR5";

const ddr_cfg_t ddr_cfg[] = {
    DDR_GEN_ENTRIES(DDR_NUM_DDR4_CHANNELS, 0, MEM_TYPE_DDR4, ddr4_name)
        DDR_GEN_ENTRIES(DDR_NUM_LPDDR5_CHANNELS, DDR_NUM_DDR4_CHANNELS, MEM_TYPE_LPDDR5, lpddr5_name)
};

static_assert(sizeof(ddr_cfg) / sizeof(ddr_cfg[0]) == DDR_NUM_CHANNELS, "DDR Config struct size mismatch");
