#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#ifndef ALIGN_UP
#define ALIGN_UP(n, align) (((n) + (align) - 1) & ~((align) - 1))
#endif

// QEMU mmio-user Wire Protocol (matches tools/sim/qemu/mmio_user.c)
#define MMIO_USER_READ (1U)
#define MMIO_USER_WRITE (2U)

enum {
    MEM_TYPE_NONE = 0,
    MEM_TYPE_DDR4 = 1,
    MEM_TYPE_LPDDR5 = 2,
};

typedef struct __attribute__((packed)) {
    uint32_t op;
    uint32_t size;
    uint64_t addr;
    uint64_t data;
} MmioUserMsg;

/**
 * @note DDR_NUM_DDR4_CHANNELS and DDR_NUM_LPDDR5_CHANNELS must be defined as
 *       plain decimal digits (e.g., 0, 2, 4) without parentheses or type
 *       suffixes (do NOT use (2U) or 2U). They are pasted directly into
 *       macro identifiers for DDR config table generation.
 */
#ifndef DDR_NUM_DDR4_CHANNELS
#define DDR_NUM_DDR4_CHANNELS 2
#endif
#ifndef DDR_NUM_LPDDR5_CHANNELS
#define DDR_NUM_LPDDR5_CHANNELS 2
#endif
#define DDR_NUM_CHANNELS (DDR_NUM_DDR4_CHANNELS + DDR_NUM_LPDDR5_CHANNELS)

#define DDR_ALL_CHANNELS_MASK ((1U << DDR_NUM_CHANNELS) - 1U)
#define DDR_DDR4_CHANNELS_MASK ((1U << DDR_NUM_DDR4_CHANNELS) - 1U)
#define DDR_LPDDR5_CHANNELS_MASK (((1U << DDR_NUM_LPDDR5_CHANNELS) - 1U) << DDR_NUM_DDR4_CHANNELS)

typedef struct {
    int8_t  ch;
    uint8_t mem_type;
} ddr_cfg_t;

static_assert(sizeof(ddr_cfg_t) == 2U, "DDR config struct size mismatch");

// DDR Sysctrl
#define DDR_SYSCTRL_SIZE (4U)
#define DDR_SYSCTRL_BYTE_SIZE (DDR_SYSCTRL_SIZE * sizeof(uint32_t))
#define DDR_SYSCTRL_APERTURE_SIZE DDR_SYSCTRL_BYTE_SIZE

typedef enum {
    DDR_INTERLEAVE_NONE = 0,
    DDR_INTERLEAVE_XOR_HASH = 1,     // Channel selected by addr[6+k-1:6] ^ addr[12+k-1:12]
    DDR_INTERLEAVE_CONTIGUOUS = 2,   // Channel selected by top address bits (per-ch debug/isolation)
    DDR_INTERLEAVE_CACHELINE_64 = 3, // Channel selected by addr[6+k-1:6] (64B stripe)
} ddr_interleave_mode_t;

typedef struct {
    uint8_t  interleave_mode;   // RW: ddr_interleave_mode_t
    uint8_t  stripe_shift_log2; // RW: log2(stripe bytes) for CACHELINE/XOR (0 -> default 6 = 64B)
    uint8_t  contig_shift_log2; // RW: log2(bytes/ch) for CONTIGUOUS (0 -> default 25 = 32MB)
    uint8_t  reserved;
    uint32_t pad[3]; // Pad to DDR_SYSCTRL_SIZE size
} DdrSysctrl;

static_assert(sizeof(DdrSysctrl) == DDR_SYSCTRL_BYTE_SIZE, "DDR Sysctrl struct size mismatch");

// DDR Mailbox
#define DDR_MBOX_SIZE (32U)
#define DDR_MBOX_BYTE_SIZE (DDR_MBOX_SIZE * sizeof(uint32_t))
#define DDR_MBOX_HDR_SIZE (4U)
#define DDR_DATA_SIZE (DDR_MBOX_SIZE - DDR_MBOX_HDR_SIZE) // 28 payload words
#define DDR_MBOX_APERTURE_SIZE (DDR_NUM_CHANNELS * DDR_MBOX_BYTE_SIZE)

typedef struct {
    uint32_t ctrl;                // Doorbell Register (DDR_CTRL_REG @ +0x00)
    uint32_t status;              // Status Register (DDR_STATUS_REG @ +0x04)
    uint32_t config;              // Configuration Register (DDR_CONFIG_REG @ +0x08)
    uint32_t dirty_bm;            // Dirty words/fields bitmap (DDR_DIRTY_REG @ +0x0C)
    uint32_t data[DDR_DATA_SIZE]; // Generic payload buffer (@ +0x10..+0x3FC)
} DdrMbox;

static_assert(sizeof(DdrMbox) == DDR_MBOX_BYTE_SIZE, "DDR Mbox struct size mismatch");

// Mailbox Register Offsets (relative to DDR_MBOX_OFFSET)
#define DDR_CTRL_REG (0x00U)
#define DDR_STATUS_REG (0x04U)
#define DDR_CONFIG_REG (0x08U)
#define DDR_DIRTY_REG (0x0CU)
#define DDR_DATA(n) (DDR_DIRTY_REG + (1 + (n)) * sizeof(uint32_t))

// LPDDR5 Mode Registers
#define DDR_MR_SIZE (16U)
#define DDR_MR_BYTE_SIZE (DDR_MR_SIZE * sizeof(uint32_t))
#define DDR_MR_APERTURE_SIZE (DDR_NUM_LPDDR5_CHANNELS * DDR_MR_BYTE_SIZE)

// LPDDR5 Mode Registers Map
typedef struct {
    uint8_t mr[DDR_MR_BYTE_SIZE];
} MR;

static_assert(sizeof(MR) == DDR_MR_BYTE_SIZE, "DDR MR struct size mismatch");

// Address Map Offsets (relative to MMIO_USER_BASE)
#ifndef MMIO_USER_BASE
#define MMIO_USER_BASE (0x88000000UL)
#endif

// Note: The total MMIO aperture (DDR_MEM_OFFSET + DDR_MEM_APERTURE_SIZE) must fit within
//       the QEMU mmio-user device window (e.g., -device mmio-user,...,base=0x88000000,size=0x40000000).
#define DDR_SYSCTRL_OFFSET (0UL)
#define DDR_MBOX_OFFSET (DDR_SYSCTRL_APERTURE_SIZE)
#define DDR_MR_OFFSET (DDR_MBOX_OFFSET + DDR_MBOX_APERTURE_SIZE)
#define DDR_MEM_OFFSET ALIGN_UP((DDR_MR_OFFSET + DDR_MR_APERTURE_SIZE), 16UL)
#define DDR_MEM_APERTURE_SIZE (0x10000000UL) // 256 MB DRAM

// DDR Mailbox Control Commands (DDR_CTRL_REG @ +0x00)
// Command bits are memory type specific except DDR_CTRL_NOP and DDR_CTRL_START_TRAIN
#define DDR_CTRL_NOP (0x00U)           /* Idle / No operation */
#define DDR_CTRL_START_TRAIN (1U << 0) /* 0x01: Full boot calibration + JEDEC init */

// DDR Mailbox Status Flags (DDR_STATUS_REG @ +0x04, Read-Only)
// Common status bits for all memory types (DDR4, LPDDR5, etc.)
#define DDR_STATUS_BUSY (1U << 0)       /* 0x01: Command execution in progress */
#define DDR_STATUS_TRAIN_DONE (1U << 1) /* 0x02: PHY trained & AXI data plane active */
#define DDR_STATUS_TRAIN_ERR (1U << 2)  /* 0x04: Training or JEDEC init failed */

#define DDR_PROCESS_CORNER_TT (0x01U)
#define DDR_PROCESS_CORNER_FF (0x02U)
#define DDR_PROCESS_CORNER_SS (0x03U)
#define DDR_PROCESS_CORNER_SF (0x04U)
#define DDR_PROCESS_CORNER_FS (0x05U)
// Silicon Process Corner Profiles (Passed via Mailbox CONFIG 0x08)
typedef enum {
    DDR_CORNER_TT = DDR_PROCESS_CORNER_TT, // Typical-Typical
    DDR_CORNER_FF = DDR_PROCESS_CORNER_FF, // Fast-Fast
    DDR_CORNER_SS = DDR_PROCESS_CORNER_SS, // Slow-Slow
    DDR_CORNER_SF = DDR_PROCESS_CORNER_SF, // Slow-Fast
    DDR_CORNER_FS = DDR_PROCESS_CORNER_FS, // Fast-Slow
} ddr_process_corner_t;

// Helper bitfield macros
#define DDR_FIELD_MASK(msb, lsb) (((0xFFFFFFFFU >> (31U - ((msb) - (lsb))))) << (lsb))
#define DDR_FIELD_CLEAR(msb, lsb, reg) ((uint32_t)(reg) & ~DDR_FIELD_MASK(msb, lsb))
#define DDR_FIELD_GET(msb, lsb, reg) (((uint32_t)(reg) & DDR_FIELD_MASK(msb, lsb)) >> (lsb))
#define DDR_FIELD_SET(msb, lsb, val) (((uint32_t)(val) << (lsb)) & DDR_FIELD_MASK(msb, lsb))
#define DDR_FIELD_GET_SIGNED(msb, lsb, reg) ((int32_t)(DDR_FIELD_GET(msb, lsb, reg) ^ (1U << ((msb) - (lsb)))) - (int32_t)(1U << ((msb) - (lsb))))
#define DDR_CLEAR_MASK(mask, reg) ((uint32_t)(reg) & ~(uint32_t)(mask))
/*
 * DDR Mailbox Configuration Fields (DDR_CONFIG_REG @ +0x08)
 *   Bits [2:0]   : Process corner profile (1=TT, 2=FF, 3=SS, 4=SF, 5=FS)
 *   Bit  [3]     : Reserved
 *   Bits [7:4]   : DDR memory type (0..15: 1=DDR4, 2=LPDDR5, ...)
 *   Bits [17:8]  : Signed temperature in deg C (10-bit: -512..+511 °C)
 *   Bits [31:18] : Reserved
 */

// DDR Mailbox Configuration Field Ranges (MSB, LSB)
#define DDR_CFG_CORNER_MSB (2U)
#define DDR_CFG_CORNER_LSB (0U)
#define DDR_CFG_MEM_TYPE_MSB (7U)
#define DDR_CFG_MEM_TYPE_LSB (4U)
#define DDR_CFG_TEMP_MSB (17U)
#define DDR_CFG_TEMP_LSB (8U)

#define DDR_CFG_PROCESS_CORNER_MASK DDR_FIELD_MASK(DDR_CFG_CORNER_MSB, DDR_CFG_CORNER_LSB)
#define DDR_CFG_PROCESS_CORNER(corner) DDR_FIELD_SET(DDR_CFG_CORNER_MSB, DDR_CFG_CORNER_LSB, (corner))
#define DDR_GET_PROCESS_CORNER(cfg) DDR_FIELD_GET(DDR_CFG_CORNER_MSB, DDR_CFG_CORNER_LSB, (cfg))

#define DDR_CFG_MEM_TYPE_MASK DDR_FIELD_MASK(DDR_CFG_MEM_TYPE_MSB, DDR_CFG_MEM_TYPE_LSB)
#define DDR_CFG_MEM_TYPE(mem_type) DDR_FIELD_SET(DDR_CFG_MEM_TYPE_MSB, DDR_CFG_MEM_TYPE_LSB, (mem_type))
#define DDR_GET_MEM_TYPE(cfg) DDR_FIELD_GET(DDR_CFG_MEM_TYPE_MSB, DDR_CFG_MEM_TYPE_LSB, (cfg))

#define DDR_CFG_TEMP_MASK DDR_FIELD_MASK(DDR_CFG_TEMP_MSB, DDR_CFG_TEMP_LSB)
#define DDR_CFG_TEMP(temp_c) DDR_FIELD_SET(DDR_CFG_TEMP_MSB, DDR_CFG_TEMP_LSB, (int32_t)(temp_c))
#define DDR_GET_TEMP(cfg) DDR_FIELD_GET_SIGNED(DDR_CFG_TEMP_MSB, DDR_CFG_TEMP_LSB, (cfg))

/*
 * Signal Impairment Injection Fields (DDR_CONFIG_REG @ +0x08, Bits [31:18])
 * Bits [21:18] : Random/Sinusoidal Jitter in 0.5-tap units (0..15 -> 0.0..7.5 taps)
 * Bits [26:22] : Voltage Noise in 4 mV units (0..31 -> 0..124 mV)
 * Bits [31:27] : Extra Post-Cursor ISI Loss in 3% units (0..31 -> 0%..93%)
 */
#define DDR_CFG_JITTER_MSB (21U)
#define DDR_CFG_JITTER_LSB (18U)
#define DDR_CFG_NOISE_MSB (26U)
#define DDR_CFG_NOISE_LSB (22U)
#define DDR_CFG_ISI_MSB (31U)
#define DDR_CFG_ISI_LSB (27U)

#define DDR_CFG_IMPAIRMENT_MASK DDR_FIELD_MASK(DDR_CFG_ISI_MSB, DDR_CFG_ISI_LSB)
#define DDR_CFG_JITTER_HALF_TAPS(x) DDR_FIELD_SET(DDR_CFG_JITTER_MSB, DDR_CFG_JITTER_LSB, (x))
#define DDR_GET_JITTER_HALF_TAPS(c) DDR_FIELD_GET(DDR_CFG_JITTER_MSB, DDR_CFG_JITTER_LSB, (c))

#define DDR_CFG_NOISE_4MV(x) DDR_FIELD_SET(DDR_CFG_NOISE_MSB, DDR_CFG_NOISE_LSB, (x))
#define DDR_GET_NOISE_4MV(c) DDR_FIELD_GET(DDR_CFG_NOISE_MSB, DDR_CFG_NOISE_LSB, (c))

#define DDR_CFG_ISI_3PCT(x) DDR_FIELD_SET(DDR_CFG_ISI_MSB, DDR_CFG_ISI_LSB, (x))
#define DDR_GET_ISI_3PCT(c) DDR_FIELD_GET(DDR_CFG_ISI_MSB, DDR_CFG_ISI_LSB, (c))

#define POLLS_TIMEOUT 1000000U // Timeout for mailbox polling loops (1M polls)

#define LOG_DDR_CRITICAL(...) LOG_ENTITY_CRITICAL(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_ERROR(...) LOG_ENTITY_ERROR(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_WARNING(...) LOG_ENTITY_WARNING(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_INFO(...) LOG_ENTITY_INFO(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_DEBUG(...) LOG_ENTITY_DEBUG(ID_SYS(ENT_DDR), __VA_ARGS__)

#ifndef DDR_SIM_HOST

#define DDR_MR_BASE (MMIO_USER_BASE + DDR_MR_OFFSET)
#define DDR_DRAM_BASE (MMIO_USER_BASE + DDR_MEM_OFFSET)
#define DDR_MBOX_BASE (MMIO_USER_BASE + DDR_MBOX_OFFSET)
#define DDR_SYSCTRL_BASE (MMIO_USER_BASE + DDR_SYSCTRL_OFFSET)

int  init_ddr(int ch, uint8_t mem_type, uint32_t config);
void lpddr5_notify_pvt_update(int ch, int32_t temp_c, int32_t volt_droop_mv);

#endif // !DDR_SIM_HOST

const char *get_mem_name(int ch);
const char *corner_name(int corner, bool cap);

extern const ddr_cfg_t ddr_cfg[]; // DDR configuration table

#ifdef __cplusplus
}
#endif
