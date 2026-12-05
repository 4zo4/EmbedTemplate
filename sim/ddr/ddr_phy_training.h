#ifndef SIM_DDR_PHY_TRAINING_H
#define SIM_DDR_PHY_TRAINING_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Constants & Error Codes
#define DDR_NUM_DQ_BITS_PER_LANE (8U)

#define DDR_TRAIN_OK (0)
#define DDR_TRAIN_ERR_INVALID_ARG (-1)
#define DDR_TRAIN_ERR_MDL_LOCK (-2)
#define DDR_TRAIN_ERR_ZQ_CAL (-3)
#define DDR_TRAIN_ERR_PBD_EYE (-4)
#define DDR_TRAIN_ERR_2D_EYE (-5)

// Silicon Process Corner Profiles (Passed via Mailbox CONFIG 0x08)
typedef enum {
    DDR_CORNER_TT = 0, /* Typical-Typical */
    DDR_CORNER_FF = 1, /* Fast-Fast */
    DDR_CORNER_SS = 2  /* Slow-Slow */
} ddr_process_corner_t;

// Calibrated Telemetry Reported Back to QEMU Guest (Mailbox 0x10+)
typedef struct {
    uint32_t mdl_baseline_taps;                           /* 360-deg Master Delay Line tap count */
    uint32_t dqs_90deg_taps;                              /* Initial quarter-cycle DQS shift */
    uint8_t  zq_pu_code;                                  /* Calibrated PMOS 240-ohm pull-up code */
    uint8_t  zq_pd_code;                                  /* Calibrated NMOS 240-ohm pull-down code */
    uint8_t  optimal_vref_code;                           /* Centered Vref DAC code from 2D sweep */
    uint8_t  optimal_dqs_tap;                             /* Centered DQS tap from 2D sweep */
    uint16_t eye_width_taps;                              /* Passing horizontal timing margin (taps) */
    uint16_t eye_height_steps;                            /* Passing vertical voltage margin (Vref steps) */
    uint8_t  pbd_lane0_offsets[DDR_NUM_DQ_BITS_PER_LANE]; /* Per-Bit Deskew applied taps (DQ0..DQ7) */
} ddr_phy_telemetry_t;

// Public PHY Training & Runtime Tracking APIs

/**
 * @brief Initialize PHY training state and simulated PVT/skew channel profile.
 * @param corner Simulated silicon process corner (TT, FF, or SS).
 */
void init_ddr_phy_training(ddr_process_corner_t corner);

/**
 * @brief Execute full boot calibration pipeline:
 *        1. Master Delay Line (MDL) 360-deg tap sweep
 *        2. ZQ 240-ohm SAR pull-up/pull-down calibration
 *        3. Initial 90-deg (quarter-cycle) DQS shift
 *        4. Per-Bit Deskew (PBD) across DQ0..DQ7
 *        5. 2D Eye Training (Vref DAC x DQS delay tap shmoo)
 * @param out_telem Pointer to structure populated with calibrated results.
 * @return DDR_TRAIN_OK (0) on success, negative DDR_TRAIN_ERR_* code on failure.
 */
int32_t start_ddr_phy_training(ddr_phy_telemetry_t *out_telem);

/**
 * @brief Periodic runtime Voltage/Temperature (VT) drift tracking tick.
 * @param temp_delta_c Temperature change in degrees Celsius relative to boot.
 * @return 1 if SDL taps were updated, 0 if within deadband, negative on error.
 */
int32_t run_ddr_phy_vt_tracking_tick(int32_t temp_delta_c);

#ifdef __cplusplus
}
#endif

#endif /* SIM_DDR_PHY_TRAINING_H */
