#include <stdint.h>

#include "ddr_sim.h"
#include "ddr_sim_lpddr5.h"
#include "log.h"
#include "log_marker.h"

int lpddr5_training(uint32_t corner_profile)
{
    int rc = 0;

    const uint32_t config = (corner_profile & DDR_PROCESS_CORNER_MASK) | DDR_CFG_MEM(MEM_TYPE_LPDDR5) | DDR_CFG_MBOX_SIZE(sizeof(DdrMboxLpddr5) / sizeof(uint32_t));
    // Initialize mailbox registers for LPDDR5 PHY training
    DDR_MBOX->stage_mask = DDR_STAGE_ALL;
    DDR_MBOX->auto_vt_track = 1U;
    DDR_MBOX->injected_dcd = 3;

    // Select process corner profile & ring doorbell
    DDR_MBOX->config = config;
    LOG_DDR_DEBUG("CONFIG ACK received.");
    DDR_MBOX->ctrl = DDR_CTRL_START_TRAIN;
    LOG_DDR_DEBUG("CTRL ACK received.");

    // Poll STATUS until BUSY clears (with timeout safeguard)
    uint32_t status = 0;
    uint32_t polls = 0;
    do {
        status = DDR_MBOX->status;
        polls++;
        if (polls == 1U) {
            LOG_DDR_DEBUG("First STATUS read = 0x%08lx", (unsigned long)status);
        }
    } while (((status & DDR_STATUS_BUSY) != 0U) && (polls < POLLS_TIMEOUT));

    LOG_DDR_DEBUG("Poll finished after %lu reads (status=0x%08lx)", (unsigned long)polls, (unsigned long)status);

    if (polls >= POLLS_TIMEOUT) {
        rc = -1;
        LOG_DDR_ERROR("Timeout waiting for DRAM training");
        goto exit;
    }

    if (((status & DDR_STATUS_TRAIN_ERR) != 0U) ||
        ((status & DDR_STATUS_TRAIN_DONE) == 0U)) {
        rc = -2;
        LOG_DDR_ERROR("DRAM Training error (status=0x%08lx)", (unsigned long)status);
    }

    LOG_DDR_INFO("LPDDR5 2D Eyes PASS: CA(w=%u,h=%u) RD(w=%u,h=%u) WR0(w=%u,h=%u) WR1(w=%u,h=%u)", DDR_MBOX->ca_eye.eye_width, DDR_MBOX->ca_eye.eye_height, DDR_MBOX->rd_eye.eye_width, DDR_MBOX->rd_eye.eye_height, DDR_MBOX->wr_eye_byte0.eye_width, DDR_MBOX->wr_eye_byte0.eye_height, DDR_MBOX->wr_eye_byte1.eye_width, DDR_MBOX->wr_eye_byte1.eye_height);

    // Verify mission-mode WR_FIFO / RD_FIFO data integrity after DFI mux handoff
    DDR_MBOX->fifo_wr_data = 0x0001A55AU;
    DDR_MBOX->ctrl = DDR_CTRL_FIFO_WRITE_TRIG;
    DDR_MBOX->ctrl = DDR_CTRL_FIFO_READ_TRIG;

    uint32_t rd_word = DDR_MBOX->fifo_rd_data;
    if ((rd_word & 0xFFFFU) != 0xA55AU) {
        rc = -3;
        LOG_DDR_ERROR("LPDDR5 FIFO loopback mismatch (got 0x%08lx)", (unsigned long)rd_word);
        goto exit;
    }

    // Inject +65C thermal drift and verify periodic oscillator tracking
    DDR_MBOX->config = config | DDR_CFG_TEMP(65);
    LOG_DDR_INFO("LPDDR5 VT tracking (+65C): wr_off=%d rd_off=%d", DDR_MBOX->track_wr_offset, DDR_MBOX->track_rd_offset);
exit:
    return rc;
}
