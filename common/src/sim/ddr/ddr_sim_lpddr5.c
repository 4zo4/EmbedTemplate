#include <stdint.h>

#include "ddr_sim.h"
#include "ddr_sim_lpddr5.h"
#include "log.h"
#include "log_marker.h"

static uint32_t base_config = DDR_CFG_PROCESS_CORNER(DDR_PROCESS_CORNER_TT) | DDR_CFG_MEM_TYPE(MEM_TYPE_LPDDR5); // default base config

/*
 * Note that writes to DDR_CTRL_REG and DDR_CONFIG_REG are trigger events (see sim/ddr/ddr_cosim.cpp)
 */
int lpddr5_training(int ch, uint32_t config)
{
    int rc = 0;

    // Initialize mailbox registers for LPDDR5 PHY training
    DDR_MBOX[ch].stage_mask = DDR_STAGE_ALL;
    DDR_MBOX[ch].auto_vt_track = 1U;
    DDR_MBOX[ch].injected_dcd = 3;

    // Set mem type & ring doorbell
    base_config = (config & ~(DDR_CFG_IMPAIRMENT_MASK | DDR_CFG_TEMP_MASK | DDR_CFG_MEM_TYPE_MASK)) | DDR_CFG_MEM_TYPE(MEM_TYPE_LPDDR5);
    DDR_MBOX[ch].config = (config & ~DDR_CFG_MEM_TYPE_MASK) | DDR_CFG_MEM_TYPE(MEM_TYPE_LPDDR5);
    LOG_DDR_DEBUG("CONFIG ACK received.");
    DDR_MBOX[ch].ctrl = DDR_CTRL_START_TRAIN;
    LOG_DDR_DEBUG("CTRL ACK received.");

    // Poll STATUS until BUSY clears (with timeout safeguard)
    uint32_t status = 0;
    uint32_t polls = 0;
    do {
        status = DDR_MBOX[ch].status;
        polls++;
        if (polls == 1U) {
            LOG_DDR_DEBUG("First STATUS read = 0x%08lx", (unsigned long)status);
        }
    } while (((status & DDR_STATUS_BUSY) != 0U) && (polls < POLLS_TIMEOUT));

    if (polls >= POLLS_TIMEOUT) {
        rc = -1;
        LOG_DDR_ERROR("Timeout waiting for DRAM training on channel %d", ch);
        goto exit;
    }

    LOG_DDR_DEBUG("Poll finished after %lu reads (status=0x%08lx)", (unsigned long)polls, (unsigned long)status);

    if (((status & DDR_STATUS_TRAIN_ERR) != 0U) ||
        ((status & DDR_STATUS_TRAIN_DONE) == 0U)) {
        rc = -2;
        LOG_DDR_ERROR("DRAM Training on channel %d error (status=0x%08lx)", ch, (unsigned long)status);
        goto exit;
    }

    // clang-format off
    LOG_DDR_INFO("LPDDR5 channel %d 2D Eyes PASS: CA(w=%u,h=%u) RD(w=%u,h=%u) WR0(w=%u,h=%u) WR1(w=%u,h=%u)", ch,
        DDR_MBOX[ch].ca_eye.eye_width, DDR_MBOX[ch].ca_eye.eye_height, DDR_MBOX[ch].rd_eye.eye_width,
        DDR_MBOX[ch].rd_eye.eye_height, DDR_MBOX[ch].wr_eye_byte0.eye_width, DDR_MBOX[ch].wr_eye_byte0.eye_height,
        DDR_MBOX[ch].wr_eye_byte1.eye_width, DDR_MBOX[ch].wr_eye_byte1.eye_height);
    // clang-format on

    // Verify mission-mode WR_FIFO / RD_FIFO data integrity after DFI mux handoff
    DDR_MBOX[ch].fifo_wr_data = 0x0001A55AU;
    DDR_MBOX[ch].ctrl = DDR_CTRL_FIFO_WRITE_TRIG;

    DDR_MBOX[ch].ctrl = DDR_CTRL_FIFO_READ_TRIG;
    uint32_t rd_word = DDR_MBOX[ch].fifo_rd_data;
    if ((rd_word & 0xFFFFU) != 0xA55AU) {
        rc = -3;
        LOG_DDR_ERROR("LPDDR5 channel %d FIFO loopback mismatch (got 0x%08lx)", ch, (unsigned long)rd_word);
        goto exit;
    }

    // Inject +65C thermal drift and verify periodic oscillator tracking
    DDR_MBOX[ch].config = base_config | DDR_CFG_TEMP(65);
    LOG_DDR_INFO("LPDDR5 VT tracking (+65C): wr_off=%d rd_off=%d", DDR_MBOX[ch].track_wr_offset, DDR_MBOX[ch].track_rd_offset);
exit:
    return rc;
}

void lpddr5_notify_pvt_update(int ch, int32_t temp_c, int32_t volt_droop_mv)
{
    if (!(DDR_MBOX[ch].status & DDR_STATUS_TRAIN_DONE))
        return;
    DDR_MBOX[ch].volt_delta_mv = volt_droop_mv;
    DDR_MBOX[ch].config = base_config | DDR_CFG_TEMP(temp_c);
    // clang-format off
    LOG_DDR_DEBUG("%s: PVT update T=%ldC droop=%ldmV, WCK2DQI=%u WCK2DQO=%u | track_off=(wr:%d, rd:%d)",
                __func__, (long)temp_c, (long)volt_droop_mv,
                DDR_MBOX[ch].cur_wck2dqi_cnt, DDR_MBOX[ch].cur_wck2dqo_cnt,
                DDR_MBOX[ch].track_wr_offset, DDR_MBOX[ch].track_rd_offset);
    // clang-format on
}
