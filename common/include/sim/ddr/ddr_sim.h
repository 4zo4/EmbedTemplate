#pragma once

#ifdef __cplusplus
extern "C" {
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

#define MAX_DDR_MBOX_SIZE (256U)
#define MAX_DDR_MBOX_BYTE_SIZE (MAX_DDR_MBOX_SIZE * sizeof(uint32_t))
#define DDR_MBOX_HDR_SIZE (4U)
#define DDR_MBOX_SIZE (MAX_DDR_MBOX_SIZE - DDR_MBOX_HDR_SIZE) // 252 payload words

typedef struct {
    uint32_t ctrl;                // Doorbell Register (DDR_CTRL_REG @ +0x00)
    uint32_t status;              // Status Register (DDR_STATUS_REG @ +0x04)
    uint32_t config;              // Configuration Register (DDR_CONFIG_REG @ +0x08)
    uint32_t dirty_bm;            // Dirty words/fields bitmap (DDR_DIRTY_REG @ +0x0C)
    uint32_t data[DDR_MBOX_SIZE]; // Generic payload buffer (@ +0x10..+0x3FC)
} DdrMbox;

// Mailbox Register Offsets (relative to DDR_MBOX_OFFSET)
#define DDR_CTRL_REG (0x00U)
#define DDR_STATUS_REG (0x04U)
#define DDR_CONFIG_REG (0x08U)
#define DDR_DIRTY_REG (0x0CU)
#define DDR_DATA(n) (DDR_DIRTY_REG + (1 + (n)) * sizeof(uint32_t))

// Address Map Offsets (relative to MMIO_USER_BASE)
#ifndef MMIO_USER_BASE
#define MMIO_USER_BASE (0x88000000UL)
#endif
#define DDR_MBOX_OFFSET (0x00000000UL) /* +0x0000_0000 .. +0x0000_0FFF */
#define MAX_MBOX_SIZE (0x00001000UL)   /* 4 KB mailbox aperture */

#define DDR_MEM_OFFSET (0x01000000UL) /* +0x0100_0000 .. +0x07FF_FFFF */
#define DDR_MEM_SIZE (0x07000000UL)   /* 112 MB DRAM data aperture */
#ifndef DDR_SIM_HOST
#define DDR_MBOX_BASE (MMIO_USER_BASE + DDR_MBOX_OFFSET)
#define DDR_DRAM_BASE (MMIO_USER_BASE + DDR_MEM_OFFSET)
#endif // !DDR_SIM_HOST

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
// Silicon Process Corner Profiles (Passed via Mailbox CONFIG 0x08)
typedef enum {
    DDR_CORNER_TT = DDR_PROCESS_CORNER_TT, /* Typical-Typical */
    DDR_CORNER_FF = DDR_PROCESS_CORNER_FF, /* Fast-Fast */
    DDR_CORNER_SS = DDR_PROCESS_CORNER_SS, /* Slow-Slow */
} ddr_process_corner_t;

// Helper bitfield macros
#define DDR_FIELD_MASK(msb, lsb) (((0xFFFFFFFFU >> (31U - ((msb) - (lsb))))) << (lsb))
#define DDR_FIELD_GET(msb, lsb, reg) (((uint32_t)(reg) & DDR_FIELD_MASK(msb, lsb)) >> (lsb))
#define DDR_FIELD_SET(msb, lsb, val) (((uint32_t)(val) << (lsb)) & DDR_FIELD_MASK(msb, lsb))
#define DDR_FIELD_GET_SIGNED(msb, lsb, reg) ((int32_t)(DDR_FIELD_GET(msb, lsb, reg) ^ (1U << ((msb) - (lsb)))) - (int32_t)(1U << ((msb) - (lsb))))
/*
 * DDR Mailbox Configuration Fields (DDR_CONFIG_REG @ +0x08)
 *   Bits [1:0]   : Process corner profile (1=TT, 2=FF, 3=SS)
 *   Bits [3:2]   : Reserved
 *   Bits [7:4]   : DDR memory type (0..15: 1=DDR4, 2=LPDDR5, ...)
 *   Bits [17:8]  : Signed temperature in deg C (10-bit: -512..+511 C)
 *   Bits [26:18] : Active mailbox size in 32-bit words (9-bit: 1..256, 0 = default MAX_MBOX_SIZE)
 *   Bits [31:27] : Reserved
 */

// DDR Mailbox Configuration Field Ranges (MSB, LSB)
#define DDR_CFG_CORNER_MSB (1U)
#define DDR_CFG_CORNER_LSB (0U)
#define DDR_CFG_MEM_TYPE_MSB (7U)
#define DDR_CFG_MEM_TYPE_LSB (4U)
#define DDR_CFG_TEMP_MSB (17U)
#define DDR_CFG_TEMP_LSB (8U)
#define DDR_CFG_MBOX_SIZE_MSB (26U)
#define DDR_CFG_MBOX_SIZE_LSB (18U)

#define DDR_PROCESS_CORNER_MASK DDR_FIELD_MASK(DDR_CFG_CORNER_MSB, DDR_CFG_CORNER_LSB)
#define DDR_MEM_TYPE_MASK DDR_FIELD_MASK(DDR_CFG_MEM_TYPE_MSB, DDR_CFG_MEM_TYPE_LSB)
#define DDR_TEMP_MASK DDR_FIELD_MASK(DDR_CFG_TEMP_MSB, DDR_CFG_TEMP_LSB)
#define DDR_MBOX_SIZE_MASK DDR_FIELD_MASK(DDR_CFG_MBOX_SIZE_MSB, DDR_CFG_MBOX_SIZE_LSB)

#define DDR_CFG_PROCESS_CORNER(corner) DDR_FIELD_SET(DDR_CFG_CORNER_MSB, DDR_CFG_CORNER_LSB, (corner))
#define DDR_GET_PROCESS_CORNER(cfg) DDR_FIELD_GET(DDR_CFG_CORNER_MSB, DDR_CFG_CORNER_LSB, (cfg))

#define DDR_CFG_MEM(mem_type) DDR_FIELD_SET(DDR_CFG_MEM_TYPE_MSB, DDR_CFG_MEM_TYPE_LSB, (mem_type))
#define DDR_GET_MEM_TYPE(cfg) DDR_FIELD_GET(DDR_CFG_MEM_TYPE_MSB, DDR_CFG_MEM_TYPE_LSB, (cfg))

#define DDR_CFG_TEMP(temp_c) DDR_FIELD_SET(DDR_CFG_TEMP_MSB, DDR_CFG_TEMP_LSB, (int32_t)(temp_c))
#define DDR_GET_TEMP(cfg) DDR_FIELD_GET_SIGNED(DDR_CFG_TEMP_MSB, DDR_CFG_TEMP_LSB, (cfg))

#define DDR_CFG_MBOX_SIZE(size_w) DDR_FIELD_SET(DDR_CFG_MBOX_SIZE_MSB, DDR_CFG_MBOX_SIZE_LSB, (size_w))
#define DDR_GET_MBOX_SIZE(cfg) DDR_FIELD_GET(DDR_CFG_MBOX_SIZE_MSB, DDR_CFG_MBOX_SIZE_LSB, (cfg))

#define POLLS_TIMEOUT 1000000U // Timeout for mailbox polling loops (1M polls)

#define LOG_DDR_CRITICAL(...) LOG_ENTITY_CRITICAL(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_ERROR(...) LOG_ENTITY_ERROR(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_WARNING(...) LOG_ENTITY_WARNING(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_INFO(...) LOG_ENTITY_INFO(ID_SYS(ENT_DDR), __VA_ARGS__)
#define LOG_DDR_DEBUG(...) LOG_ENTITY_DEBUG(ID_SYS(ENT_DDR), __VA_ARGS__)

#ifdef __cplusplus
}
#endif
