// =============================================================================
// Behavioral LPDDR5 DRAM Model for PHY/Firmware Link Training Co-Simulation
// Compatible with Verilator and lpddr5_mr_file / lpddr5_mr_pkg
// =============================================================================
`include "lpddr5_mr_pkg.sv"
module lpddr5_dram_model
  import lpddr5_mr_pkg::*;
#(
  parameter int unsigned NUM_TAPS       = 64,
  parameter int unsigned VREF_STEPS     = 128,
  parameter int unsigned FIFO_DEPTH     = 5
) (
  input  logic        clk,
  input  logic        rst_n,

  // ---------------------------------------------------------------------------
  // Command / Control Interface (from DFI / PHY Training Mux)
  // ---------------------------------------------------------------------------
  input  logic        mrw_valid,
  input  logic [6:0]  mrw_addr,
  input  logic [7:0]  mrw_data,

  input  logic        mrr_valid,
  input  logic [6:0]  mrr_addr,
  output logic [7:0]  mrr_data,
  output logic        mrr_data_valid,

  input  logic        mpc_valid,
  input  logic [7:0]  mpc_op,

  input  logic        wr_fifo_valid,
  input  logic [15:0] wr_fifo_data,
  input  logic [1:0]  wr_fifo_dmi,

  input  logic        rd_fifo_valid,
  input  logic        cbt_ca_valid,
  input  logic [6:0]  cbt_ca_in,

  // ---------------------------------------------------------------------------
  // Data / Feedback Bus (to PHY Receiver)
  // ---------------------------------------------------------------------------
  output logic [15:0] dq_out,
  output logic [1:0]  dmi_out,
  output logic        dq_out_valid,
  output logic        rdqs_toggle,

  // ---------------------------------------------------------------------------
  // Channel / Timing / PVT Injection Knobs (driven by ddr_cosim.cpp)
  // ---------------------------------------------------------------------------
  input  logic [6:0]  ca_phase_tap,        // Current PHY CA delay tap
  input  logic [6:0]  wck_phase_tap,       // Current PHY WCK delay tap
  input  logic [6:0]  dq_tx_phase_tap,     // Current PHY Write DQ delay tap
  input  logic [15:0][3:0] bit_skew_taps,  // Per-bit static skew (0..15 taps)
  input  logic signed [15:0] temp_c,       // Junction temperature (-45..+215C)
  input  logic signed [7:0] volt_delta_mv, // Simulated voltage droop (-50..+50mV)
  input  logic signed [4:0] injected_dcd,  // Injected WCK duty-cycle distortion

  // ---------------------------------------------------------------------------
  // Telemetry Outputs (for Verilator Assertions & Shmoo Debug)
  // ---------------------------------------------------------------------------
  output logic        zq_calibrated,
  output logic [15:0] dbg_wck2dqi_cnt,
  output logic [15:0] dbg_wck2dqo_cnt
);

  // ===========================================================================
  // 1. Mode Register File Instantiation & Shadowing for WO Calibration Regs
  // ===========================================================================
  mr0_t  mr0;   mr1_t  mr1;   mr2_t  mr2;   mr3_t  mr3;   mr4_t  mr4;
  mr10_t mr10;  mr11_t mr11;  mr12_t mr12;  mr13_t mr13;  mr14_t mr14;
  mr15_t mr15;  mr16_t mr16;  mr17_t mr17;  mr18_t mr18;  mr19_t mr19;
  mr20_t mr20;  mr21_t mr21;  mr22_t mr22;  mr23_t mr23;  mr24_t mr24;
  mr25_t mr25;  mr26_t mr26;  mr28_t mr28;  mr30_t mr30;  mr41_t mr41;
  mr42_t mr42;  mr46_t mr46;  mr57_t mr57;

  // Shadow registers for WO/RW registers not directly struct-cast out of mr_file
  mr31_t mr31_shadow;
  mr32_t mr32_shadow;
  mr33_t mr33_shadow;
  mr34_t mr34_shadow;
  mr37_t mr37_shadow;
  mr40_t mr40_shadow;

  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      mr31_shadow <= 8'h00;
      mr32_shadow <= 8'h00;
      mr33_shadow <= 8'h55; // Default alternating pattern A
      mr34_shadow <= 8'hAA; // Default alternating pattern B
      mr37_shadow <= 8'h10; // Default WCK2DQI timer runtime
      mr40_shadow <= 8'h10; // Default WCK2DQO timer runtime
    end else if (mrw_valid) begin
      case ({1'b0, mrw_addr})
        MR_ADDR_MR31: mr31_shadow <= mr31_t'(mrw_data);
        MR_ADDR_MR32: mr32_shadow <= mr32_t'(mrw_data);
        MR_ADDR_MR33: mr33_shadow <= mr33_t'(mrw_data);
        MR_ADDR_MR34: mr34_shadow <= mr34_t'(mrw_data);
        MR_ADDR_MR37: mr37_shadow <= mr37_t'(mrw_data);
        MR_ADDR_MR40: mr40_shadow <= mr40_t'(mrw_data);
        default: ;
      endcase
    end
  end

  // Hardware status wires into lpddr5_mr_file
  logic        hw_tuf_set;
  logic        hw_zquf_set;
  logic [4:0]  hw_refresh_multiplier;
  logic        hw_rdqstfs;
  logic [1:0]  hw_dcmu;
  logic [1:0]  hw_dcml;
  logic        hw_rfm_req;
  logic [7:0]  hw_ppr_res_banks;
  logic [15:0] hw_wck2dqi_cnt;
  logic [15:0] hw_wck2dqo_cnt;

  lpddr5_mr_file u_mr_file (
    .clk                   (clk),
    .rst_n                 (rst_n),
    .mrw_valid             (mrw_valid),
    .mrw_addr              (mrw_addr),
    .mrw_data              (mrw_data),
    .mrr_valid             (mrr_valid),
    .mrr_addr              (mrr_addr),
    .mrr_data              (mrr_data),
    .mrr_data_valid        (mrr_data_valid),

    .hw_tuf_set            (hw_tuf_set),
    .hw_zquf_set           (hw_zquf_set),
    .hw_refresh_multiplier (hw_refresh_multiplier),
    .hw_rdqstfs            (hw_rdqstfs),
    .hw_dcmu               (hw_dcmu),
    .hw_dcml               (hw_dcml),
    .hw_rfm_req            (hw_rfm_req),
    .hw_ppr_res_banks      (hw_ppr_res_banks),
    .hw_wck2dqi_cnt        (hw_wck2dqi_cnt),
    .hw_wck2dqo_cnt        (hw_wck2dqo_cnt),
    .hw_ecc_dbe_set        (1'b0),
    .hw_ecc_sbec_rule      (1'b0),
    .hw_ecc_sbe_count      (6'd0),
    .hw_data_ecc_syn       (9'd0),
    .hw_err_byte_lane      (1'b0),
    .hw_dmi_ecc_syn        (6'd0),

    .mr0  (mr0),  .mr1  (mr1),  .mr2  (mr2),  .mr3  (mr3),  .mr4  (mr4),
    .mr10 (mr10), .mr11 (mr11), .mr12 (mr12), .mr13 (mr13), .mr14 (mr14),
    .mr15 (mr15), .mr16 (mr16), .mr17 (mr17), .mr18 (mr18), .mr19 (mr19),
    .mr20 (mr20), .mr21 (mr21), .mr22 (mr22), .mr23 (mr23), .mr24 (mr24),
    .mr25 (mr25), .mr26 (mr26), .mr28 (mr28), .mr30 (mr30), .mr41 (mr41),
    .mr42 (mr42), .mr46 (mr46), .mr57 (mr57)
  );

  assign hw_refresh_multiplier = rm_comb;
  assign hw_rdqstfs            = 1'b0;
  assign hw_rfm_req            = 1'b0;
  assign hw_ppr_res_banks      = 8'hFF;

  // ===========================================================================
  // 2. Multi-Purpose Command (MPC) Opcodes (JESD209-5C Table)
  // ===========================================================================
  localparam logic [7:0] MPC_NOP              = 8'h00;
  localparam logic [7:0] MPC_RD_DQ_CAL        = 8'h01;
  localparam logic [7:0] MPC_WCK2DQI_START    = 8'h04;
  localparam logic [7:0] MPC_WCK2DQI_STOP     = 8'h05;
  localparam logic [7:0] MPC_WCK2DQO_START    = 8'h06;
  localparam logic [7:0] MPC_WCK2DQO_STOP     = 8'h07;
  localparam logic [7:0] MPC_ZQCAL_START      = 8'h08;
  localparam logic [7:0] MPC_ZQCAL_LATCH      = 8'h09;

  // ===========================================================================
  // 3. ZQ Calibration & Interval Oscillators (WCK2DQI / WCK2DQO)
  // ===========================================================================
  logic zq_started;
  logic wck2dqi_running;
  logic wck2dqo_running;
  logic [15:0] zq_bg_cnt;
  wire  [15:0] zq_bg_period = 16'd64 << mr28.zq_interval;

  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n || mr28.zq_reset) begin
      zq_started      <= 1'b0;
      zq_calibrated   <= 1'b0;
      zq_bg_cnt       <= 16'd0;
      hw_zquf_set     <= 1'b0;
      wck2dqi_running <= 1'b0;
      wck2dqo_running <= 1'b0;
      hw_wck2dqi_cnt  <= 16'd1024;
      hw_wck2dqo_cnt  <= 16'd1024;
    end else begin
      hw_zquf_set <= 1'b0;

      if (!mr28.zq_mode && !mr28.zq_stop) begin
        if (zq_bg_cnt >= zq_bg_period) begin
          zq_bg_cnt     <= 16'd0;
          zq_calibrated <= 1'b1;
          hw_zquf_set   <= 1'b1; // Pulse MR4[5] ZQ Update Flag
        end else begin
          zq_bg_cnt <= zq_bg_cnt + 16'd1;
        end
      end else begin
        zq_bg_cnt <= 16'd0;
      end

      if (mpc_valid) begin
        case (mpc_op)
          MPC_ZQCAL_START: zq_started <= 1'b1;
          MPC_ZQCAL_LATCH: begin
            if (zq_started) begin
              zq_calibrated <= 1'b1;
              zq_started    <= 1'b0;
              hw_zquf_set   <= 1'b1;
            end
          end
          MPC_WCK2DQI_START: begin
            wck2dqi_running <= 1'b1;
            // Nominal count scaled by MR37 runtime minus PVT slowdown
            hw_wck2dqi_cnt <= (16'(mr37_shadow.wck2dqi_timer_rt) * 16'd64)
                              - 16'(signed'(temp_delta_c) * 2)
                              + 16'(signed'(volt_delta_mv));
          end
          MPC_WCK2DQI_STOP: wck2dqi_running <= 1'b0;
          MPC_WCK2DQO_START: begin
            wck2dqo_running <= 1'b1;
            hw_wck2dqo_cnt <= (16'(mr40_shadow.wck2dqo_timer_rt) * 16'd64)
                              - 16'(signed'(temp_delta_c) * 2)
                              + 16'(signed'(volt_delta_mv));
          end
          MPC_WCK2DQO_STOP: wck2dqo_running <= 1'b0;
          default: ;
        endcase
      end
    end
  end

  assign dbg_wck2dqi_cnt = hw_wck2dqi_cnt;
  assign dbg_wck2dqo_cnt = hw_wck2dqo_cnt;

  // ===========================================================================
  // 4. Duty Cycle Monitor (DCM - MR26) & Duty Cycle Adjuster (DCA - MR30)
  // ===========================================================================
  logic signed [5:0] net_dcd_l;
  logic signed [5:0] net_dcd_u;

  // MR30 DCA codes (0..15) apply signed offset centered at 8
  assign net_dcd_l = signed'({1'b0, injected_dcd}) + (signed'({2'b00, mr30.dca_lower}) - 6'sd8);
  assign net_dcd_u = signed'({1'b0, injected_dcd}) + (signed'({2'b00, mr30.dca_upper}) - 6'sd8);

  always_comb begin
    if (!mr26.dcm_start_stop) begin
      hw_dcml = 2'b00;
      hw_dcmu = 2'b00;
    end else begin
      // 2'b01 = too low, 2'b10 = too high, 2'b11 = balanced within +/- 1 step
      hw_dcml = (net_dcd_l < -6'sd1) ? 2'b01 :
                (net_dcd_l >  6'sd1) ? 2'b10 : 2'b11;
      hw_dcmu = (net_dcd_u < -6'sd1) ? 2'b01 :
                (net_dcd_u >  6'sd1) ? 2'b10 : 2'b11;
    end
  end

  // ===========================================================================
  // 5. Behavioral 2D Eye Evaluator (Timing Tap + VREF Window Check)
  // ===========================================================================
  function automatic logic check_eye_pass(
    input int signed tap_actual,
    input int signed tap_center,
    input int signed half_width,
    input int signed vref_actual,
    input int signed vref_center,
    input int signed half_height
  );
    int signed dt;
    int signed dv;
    dt = (tap_actual > tap_center) ? (tap_actual - tap_center) : (tap_center - tap_actual);
    dv = (vref_actual > vref_center) ? (vref_actual - vref_center) : (vref_center - vref_actual);
    // Diamond/elliptical eye approximation: |dt|/W + |dv|/H <= 1
    return ((dt * half_height + dv * half_width) <= (half_width * half_height));
  endfunction

  // ===========================================================================
  // 6. Write Data FIFO (WR_FIFO) with Per-Bit Skew, VREF(DQ), and DFE Modeling
  // ===========================================================================
  logic [15:0] fifo_dq_mem  [0:FIFO_DEPTH-1];
  logic [1:0]  fifo_dmi_mem [0:FIFO_DEPTH-1];
  logic [2:0]  wr_ptr;
  logic [2:0]  rd_ptr;

  // Target ideal centers (shifted slightly by temperature drift)
  int signed temp_delta_c;
  int signed ideal_wr_tap;
  int signed ideal_vref_l;
  int signed ideal_vref_u;
  int signed dfe_bonus_l;
  int signed dfe_bonus_u;

  assign temp_delta_c = int'(temp_c) - 32'sd25;
  assign ideal_wr_tap = 32 + (int'(temp_delta_c) / 16);
  assign ideal_vref_l = 64 + (int'(volt_delta_mv) / 4);
  assign ideal_vref_u = 62 + (int'(volt_delta_mv) / 4);
  assign dfe_bonus_l  = mr24.dfes ? int'(mr24.dfeql) * 2 : 0;
  assign dfe_bonus_u  = mr24.dfes ? int'(mr24.dfequ) * 2 : 0;

  logic [15:0] captured_wr_dq;
  always_comb begin
    for (int b = 0; b < 16; b++) begin
      int signed eff_tap;
      int signed vref_cur;
      int signed vref_tgt;
      int signed h_height;
      logic      bit_ok;

      // Apply per-bit skew to PHY's TX tap
      eff_tap  = int'(dq_tx_phase_tap) + int'(bit_skew_taps[b]) - 8;
      vref_cur = (b < 8) ? int'(mr14.vref_dq_l) : int'(mr15.vref_dq_u);
      vref_tgt = (b < 8) ? ideal_vref_l : ideal_vref_u;
      h_height = (b < 8) ? (24 + dfe_bonus_l) : (24 + dfe_bonus_u);

      bit_ok = check_eye_pass(eff_tap, ideal_wr_tap, 14, vref_cur, vref_tgt, h_height);
      // Corrupt bit if sampled outside the 2D eye
      captured_wr_dq[b] = bit_ok ? wr_fifo_data[b] : ~wr_fifo_data[b];
    end
  end

  // ===========================================================================
  // 7. Read Calibration Pattern Generator (MR31, MR32, MR33, MR34)
  // ===========================================================================
  logic [3:0]  rd_cal_beat;
  logic        rd_cal_active;
  logic [15:0] rd_cal_word;
  logic [1:0]  rd_cal_dmi;

  always_comb begin
    logic pat_bit;
    logic [7:0] byte_l;
    logic [7:0] byte_u;

    // Select Pattern A (MR33) on even beats, Pattern B (MR34) on odd beats
    pat_bit = rd_cal_beat[0] ? mr34_shadow.dq_cal_pat_b[rd_cal_beat[3:1]]
                             : mr33_shadow.dq_cal_pat_a[rd_cal_beat[3:1]];

    for (int i = 0; i < 8; i++) begin
      // MR31/MR32 bit=1 inverts the calibration bit on that DQ lane
      byte_l[i] = mr31_shadow.dq_cal_lower_ctrl[i] ? ~pat_bit : pat_bit;
      byte_u[i] = mr32_shadow.dq_cal_upper_ctrl[i] ? ~pat_bit : pat_bit;
    end

    rd_cal_word = {byte_u, byte_l};
    rd_cal_dmi  = {pat_bit, ~pat_bit};
  end

  // ===========================================================================
  // 8. Main Sequential Datapath: FIFO Read/Write, CBT, WCK2CK, & RD DQ CAL
  // ===========================================================================
  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      wr_ptr        <= 3'd0;
      rd_ptr        <= 3'd0;
      rd_cal_beat   <= 4'd0;
      rd_cal_active <= 1'b0;
      dq_out        <= 16'h0000;
      dmi_out       <= 2'b00;
      dq_out_valid  <= 1'b0;
      rdqs_toggle   <= 1'b0;
      for (int i = 0; i < FIFO_DEPTH; i++) begin
        fifo_dq_mem[i]  <= 16'h0000;
        fifo_dmi_mem[i] <= 2'b00;
      end
    end else begin
      dq_out_valid <= 1'b0;
      rdqs_toggle  <= 1'b0;

      // --- A. WR_FIFO Write ---
      if (wr_fifo_valid) begin
        fifo_dq_mem[wr_ptr]  <= captured_wr_dq;
        fifo_dmi_mem[wr_ptr] <= wr_fifo_dmi;
        wr_ptr <= (wr_ptr == 3'(FIFO_DEPTH - 1)) ? 3'd0 : (wr_ptr + 3'd1);
      end

      // --- B. Command Bus Training (CBT) Loopback on DQ ---
      if ((mr16.cbt != 2'b00 || mr13.cbt_mode) && cbt_ca_valid) begin
        logic ca_eye_ok;
        ca_eye_ok = check_eye_pass(
          int'(ca_phase_tap), 30, 14,
          int'(mr12.vref_ca), 60, 26
        );
        dq_out_valid <= 1'b1;
        dmi_out      <= 2'b00;
        // Loop CA[6:0] onto DQ[6:0] and DQ[14:8] when inside CA 2D eye
        dq_out       <= ca_eye_ok ? {1'b0, cbt_ca_in, 1'b0, cbt_ca_in}
                                  : {1'b1, ~cbt_ca_in, 1'b1, ~cbt_ca_in};
      end

      // --- C. WCK2CK Leveling Phase Feedback ---
      else if (mr18.wck2ck_leveling) begin
        dq_out_valid <= 1'b1;
        dmi_out      <= 2'b00;
        // 0 -> 1 transition occurs at target WCK tap = 28
        dq_out       <= (wck_phase_tap >= 7'd28) ? 16'hFFFF : 16'h0000;
      end

      // --- D. MPC RD_DQ_CAL Burst (16 beats) ---
      else if (mpc_valid && (mpc_op == MPC_RD_DQ_CAL)) begin
        rd_cal_active <= 1'b1;
        rd_cal_beat   <= 4'd0;
      end else if (rd_cal_active) begin
        dq_out_valid <= 1'b1;
        rdqs_toggle  <= ~rdqs_toggle;
        dq_out       <= rd_cal_word;
        dmi_out      <= rd_cal_dmi;
        if (rd_cal_beat == 4'd15) begin
          rd_cal_active <= 1'b0;
          rd_cal_beat   <= 4'd0;
        end else begin
          rd_cal_beat <= rd_cal_beat + 4'd1;
        end
      end

      // --- E. RD_FIFO Read ---
      else if (rd_fifo_valid) begin
        dq_out_valid <= 1'b1;
        rdqs_toggle  <= ~rdqs_toggle;
        dq_out       <= fifo_dq_mem[rd_ptr];
        dmi_out      <= fifo_dmi_mem[rd_ptr];
        rd_ptr       <= (rd_ptr == 3'(FIFO_DEPTH - 1)) ? 3'd0 : (rd_ptr + 3'd1);
      end
    end
  end

function automatic logic [4:0] temp_to_mr4_rm(input int signed temp_c);
  if      (temp_c <  -40) return 5'b00000; // Low temperature operating limit exceeded
  else if (temp_c <= -10) return 5'b00001; // 8x
  else if (temp_c <=  10) return 5'b00010; // 6x
  else if (temp_c <=  30) return 5'b00011; // 4x (nominal ~25°C)
  else if (temp_c <=  50) return 5'b00101; // 2.5x
  else if (temp_c <=  70) return 5'b00111; // 1.7x
  else if (temp_c <=  80) return 5'b01000; // 1.3x
  else if (temp_c <=  85) return 5'b01001; // 1x (85°C reference per MR4 definition Note 1)
  else if (temp_c <=  95) return 5'b01010; // 0.7x (>85°C)
  else if (temp_c <= 105) return 5'b01011; // 0.5x
  else if (temp_c <= 115) return 5'b01101; // 0.25x, with de-rating (MR4 definition Note 2)
  else if (temp_c <= 125) return 5'b01111; // 0.125x, with de-rating (MR4 definition Note 2)
  else                    return 5'b11111; // High temperature operating limit exceeded (>125°C)
endfunction

logic [4:0]  rm_comb;
logic [4:0]  rm_prev;

assign rm_comb = temp_to_mr4_rm(int'(temp_c));
always_ff @(posedge clk or negedge rst_n) begin
  if (!rst_n) begin
    rm_prev    <= 5'b00011; // 4x at 25C
    hw_tuf_set <= 1'b0;
  end else begin
    hw_tuf_set <= (rm_comb != rm_prev);
    rm_prev    <= rm_comb;
  end
end

endmodule : lpddr5_dram_model
