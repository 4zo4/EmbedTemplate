#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// QEMU mmio-user Wire Protocol (matches tools/sim/qemu/mmio_user.c)
#define MMIO_USER_READ (1U)
#define MMIO_USER_WRITE (2U)

typedef struct __attribute__((packed)) {
    uint32_t op;
    uint32_t size;
    uint64_t addr;
    uint64_t data;
} MmioUserMsg;

// Shared Address Map Offsets (relative to MMIO_USER_BASE)
#ifndef MMIO_USER_BASE
#define MMIO_USER_BASE (0x88000000UL)
#endif
#define DDR_MBOX_OFFSET (0x00000000UL) /* +0x0000_0000 .. +0x0000_0FFF */
#define DDR_MBOX_SIZE (0x00001000UL)   /* 4 KB mailbox aperture */

#define DDR_MEM_OFFSET (0x01000000UL) /* +0x0100_0000 .. +0x07FF_FFFF */
#define DDR_MEM_SIZE (0x07000000UL)   /* 112 MB DRAM data aperture */

// Mailbox Register Offsets (relative to DDR_MBOX_OFFSET)
#define DDR_CTRL_REG (0x00U)
#define DDR_STATUS_REG (0x04U)
#define DDR_CONFIG_REG (0x08U)
#define DDR_TELEM_BASE_REG (0x10U)
#define DDR_TELEM_MDL_REG (0x10U)
#define DDR_TELEM_VREF_DQS_REG (0x14U)
#define DDR_TELEM_ZQ_REG (0x18U)
#define DDR_TELEM_EYE_REG (0x1CU)
#define DDR_TELEM_END_REG (0x30U)
#define DDR_TELEM_SIZE ((DDR_TELEM_END_REG - DDR_TELEM_BASE_REG) >> 2) // size in 32-bit words

// DDR Mailbox Control Commands (DDR_CTRL_REG @ +0x00)
#define DDR_CTRL_NOP (0x00U)               /* Idle / No operation */
#define DDR_CTRL_START_TRAIN (1U << 0)     /* 0x01: Full boot calibration + JEDEC init */
#define DDR_CTRL_SELF_REFRESH_EN (1U << 1) /* 0x02: Enter low-power Self-Refresh (SRE, CKE=0) */
#define DDR_CTRL_SELF_REFRESH_EX (0x03U)   /* 0x03: Exit Self-Refresh (SRX, CKE=1 + tXSR) */
#define DDR_CTRL_VT_TRACK_TICK (1U << 2)   /* 0x04: Run runtime Voltage/Temperature drift update */
#define DDR_CTRL_ZQ_SHORT (0x05U)          /* 0x05: Issue JEDEC ZQCS (ZQ Calibration Short) */
#define DDR_CTRL_ZQ_LONG (0x06U)           /* 0x06: Issue JEDEC ZQCL (ZQ Calibration Long) */
#define DDR_CTRL_REFRESH_BURST (0x07U)     /* 0x07: Trigger manual All-Bank Auto-Refresh (REFab) */
#define DDR_CTRL_SOFT_RESET (1U << 3)      /* 0x08: Reset PHY state & take DRAM offline */

// DDR Mailbox Status Flags (DDR_STATUS_REG @ +0x04, Read-Only)
#define DDR_STATUS_BUSY (1U << 0)         /* 0x01: Command execution in progress */
#define DDR_STATUS_TRAIN_DONE (1U << 1)   /* 0x02: PHY trained & AXI data plane active */
#define DDR_STATUS_TRAIN_ERR (1U << 2)    /* 0x04: Training or JEDEC init failed */
#define DDR_STATUS_SELF_REFRESH (1U << 3) /* 0x08: DRAM currently in Self-Refresh (CKE=0) */
#define DDR_STATUS_VT_UPDATED (1U << 4)   /* 0x10: Last VT tick adjusted SDL delay taps */
/*
 * DDR Mailbox Configuration Fields (DDR_CONFIG_REG @ +0x08)
 *   Bits [1:0]  : Process corner profile (0=TT, 1=FF, 2=SS)
 *   Bits [15:8] : Signed temperature delta in deg C for VT tracking (-128..+127)
 */
#define DDR_CFG_CORNER_TT (0x00U)
#define DDR_CFG_CORNER_FF (0x01U)
#define DDR_CFG_CORNER_SS (0x02U)
#define DDR_CFG_CORNER_MASK (0x03U)

#define DDR_CFG_TEMP_DELTA_SHIFT (8U)
#define DDR_CFG_TEMP_DELTA_MASK (0xFF00U)
#define DDR_CFG_SET_TEMP_DELTA(c) (((uint32_t)((int8_t)(c))) << DDR_CFG_TEMP_DELTA_SHIFT)
#define DDR_CFG_GET_TEMP_DELTA(reg) ((int8_t)(((reg) & DDR_CFG_TEMP_DELTA_MASK) >> DDR_CFG_TEMP_DELTA_SHIFT))

// DDR Simulation Host Mailbox State Model
typedef struct {
    uint32_t ctrl;                  // Doorbell Register (DDR_CTRL_REG @ +0x00)
    uint32_t status;                // Status Register (DDR_STATUS_REG @ +0x04)
    uint32_t config;                // Configuration Register (DDR_CONFIG_REG @ +0x08)
    uint32_t telem[DDR_TELEM_SIZE]; // 32-bit telemetry words (MDL/VREF_DQS/ZQ/EYE)
} DdrMbox;

// QEMU Guest Firmware MMIO Accessors
#ifndef DDR_SIM_HOST
#define DDR_MBOX_BASE (MMIO_USER_BASE + DDR_MBOX_OFFSET)
#define DDR_DRAM_BASE (MMIO_USER_BASE + DDR_MEM_OFFSET)

#define DDR_MBOX_CTRL (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_CTRL_REG))
#define DDR_MBOX_STATUS (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_STATUS_REG))
#define DDR_MBOX_CONFIG (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_CONFIG_REG))
#define DDR_MBOX_TELEM_MDL (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_TELEM_MDL_REG))
#define DDR_MBOX_TELEM_VREF_DQS (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_TELEM_VREF_DQS_REG))
#define DDR_MBOX_TELEM_ZQ (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_TELEM_ZQ_REG))
#define DDR_MBOX_TELEM_EYE (*(volatile uint32_t *)(DDR_MBOX_BASE + DDR_TELEM_EYE_REG))
#endif // !DDR_SIM_HOST

#ifdef __cplusplus
}
#endif
