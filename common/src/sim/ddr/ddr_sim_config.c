#include <stdint.h>

#include "ddr_sim.h"

static_assert((DDR_NUM_CHANNELS) > 0 && (DDR_NUM_CHANNELS <= 8), "Total DDR channels must be 1 - 8");

#define DDR_CFG_ITEM(idx, type) \
    {.ch = (int8_t)(idx), .mem_type = (uint8_t)(type)},

#define DDR_REP_0(base, type)
#define DDR_REP_1(base, type) DDR_CFG_ITEM((base) + 0, type)
#define DDR_REP_2(base, type) DDR_REP_1(base, type) DDR_CFG_ITEM((base) + 1, type)
#define DDR_REP_3(base, type) DDR_REP_2(base, type) DDR_CFG_ITEM((base) + 2, type)
#define DDR_REP_4(base, type) DDR_REP_3(base, type) DDR_CFG_ITEM((base) + 3, type)
#define DDR_REP_5(base, type) DDR_REP_4(base, type) DDR_CFG_ITEM((base) + 4, type)
#define DDR_REP_6(base, type) DDR_REP_5(base, type) DDR_CFG_ITEM((base) + 5, type)
#define DDR_REP_7(base, type) DDR_REP_6(base, type) DDR_CFG_ITEM((base) + 6, type)
#define DDR_REP_8(base, type) DDR_REP_7(base, type) DDR_CFG_ITEM((base) + 7, type)

#define DDR_EXPAND_REP(n, base, type) DDR_REP_##n(base, type)
#define DDR_GEN_ENTRIES(n, base, type) DDR_EXPAND_REP(n, base, type)

const ddr_cfg_t ddr_cfg[] = {
    DDR_GEN_ENTRIES(DDR_NUM_DDR4_CHANNELS, 0, MEM_TYPE_DDR4)
        DDR_GEN_ENTRIES(DDR_NUM_LPDDR5_CHANNELS, DDR_NUM_DDR4_CHANNELS, MEM_TYPE_LPDDR5)
};

static_assert(sizeof(ddr_cfg) / sizeof(ddr_cfg[0]) == DDR_NUM_CHANNELS, "DDR Config struct size mismatch");

const char *get_mem_name(int ch)
{
    static const char *const mem_names[] = {
        [MEM_TYPE_NONE] = "NONE",
        [MEM_TYPE_DDR4] = "DDR4",
        [MEM_TYPE_LPDDR5] = "LPDDR5",
    };

    return mem_names[ddr_cfg[ch].mem_type];
}

const char *corner_name(int corner, bool cap)
{
    switch (corner) {
    case DDR_PROCESS_CORNER_TT:
        return cap ? "TT" : "tt";
    case DDR_PROCESS_CORNER_FF:
        return cap ? "FF" : "ff";
    case DDR_PROCESS_CORNER_SS:
        return cap ? "SS" : "ss";
    case DDR_PROCESS_CORNER_SF:
        return cap ? "SF" : "sf";
    case DDR_PROCESS_CORNER_FS:
        return cap ? "FS" : "fs";
    default:
        return "";
    }
}
