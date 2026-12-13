// =============================================================================
// Behavioral LPDDR5 PHY Top-Level Wrapper (DFI Mux + Read Slicer + Gate Check)
// Connects LiteDRAM / C++ Training Engine to lpddr5_dram_model in Verilator
// =============================================================================
`include "lpddr5_mr_pkg.sv"
module lpddr5_phy
  import lpddr5_mr_pkg::*;
#(
  parameter int unsigned NUM_TAPS   = 64,
  parameter int unsigned VREF_STEPS = 128
) (
  input  logic        clk,
  input  logic        rst_n,
  input  logic        sim_trace,

  // ---------------------------------------------------------------------------
  // 1. DFI Initialization Handshake (Controller <-> PHY)
  // ---------------------------------------------------------------------------
  input  logic        dfi_init_start,
  output logic        dfi_init_complete,
  input  logic        trn_done,             // Driven by ddr_phy_training.cpp

  // ---------------------------------------------------------------------------
  // 2. Mission-Mode Interface (from LiteDRAM Controller)
  // ---------------------------------------------------------------------------
  input  logic        ctrl_wr_valid,
  input  logic [15:0] ctrl_wr_data,
  input  logic [1:0]  ctrl_wr_dmi,
  input  logic        ctrl_rd_valid,

  // ---------------------------------------------------------------------------
  // 3. Training Engine Interface (from ddr_phy_training.cpp)
  // ---------------------------------------------------------------------------
  input  logic        trn_mrw_valid,
  input  logic [6:0]  trn_mrw_addr,
  input  logic [7:0]  trn_mrw_data,

  input  logic        trn_mrr_valid,
  input  logic [6:0]  trn_mrr_addr,

  input  logic        trn_mpc_valid,
  input  logic [7:0]  trn_mpc_op,

  input  logic        trn_wr_fifo_valid,
  input  logic [15:0] trn_wr_fifo_data,
  input  logic [1:0]  trn_wr_fifo_dmi,

  input  logic        trn_rd_fifo_valid,
  input  logic        trn_cbt_ca_valid,
  input  logic [6:0]  trn_cbt_ca_in,

  // ---------------------------------------------------------------------------
  // 4. PHY Delay Lines & Host Receiver Slicer Settings (from ddr_phy_training.cpp)
  // ---------------------------------------------------------------------------
  input  logic [6:0]  phy_ca_tap,           // CA delay line tap
  input  logic [6:0]  phy_wck_tap,          // WCK delay line tap
  input  logic [6:0]  phy_dq_tx_tap,        // Write DQ byte delay tap
  input  logic [6:0]  phy_rdqs_gate_tap,    // Read DQS gate enable delay tap
  input  logic [6:0]  phy_rdqs_rx_tap,      // Read DQS sampling strobe tap
  input  logic [6:0]  phy_host_rx_vref,     // Host PHY internal receiver VREF (0..127)
  input  logic [15:0][3:0] phy_dq_tx_pbd,   // Per-bit TX deskew taps (0..15)
  input  logic [15:0][3:0] phy_dq_rx_pbd,   // Per-bit RX deskew taps (0..15)

  // ---------------------------------------------------------------------------
  // 5. Channel Skew & PVT Drift Injection (from ddr_cosim.cpp / Guest Thermal Sim)
  // ---------------------------------------------------------------------------
  input  logic [15:0][3:0] chan_wr_skew,    // Board/package TX bit skew
  input  logic [15:0][3:0] chan_rd_skew,    // Board/package RX bit skew
  input  logic signed [15:0] temp_c,        // Junction temperature (-45..+215C)
  input  logic signed [7:0] volt_delta_mv,  // Voltage droop (-50..+50mV)
  input  logic signed [4:0] injected_dcd,   // WCK duty-cycle distortion

  // ---------------------------------------------------------------------------
  // 6. Captured Read / MRR Outputs (to both LiteDRAM Controller & Training Engine)
  // ---------------------------------------------------------------------------
  output logic [15:0] phy_rd_data,
  output logic [1:0]  phy_rd_dmi,
  output logic        phy_rd_data_valid,

  output logic [7:0]  phy_mrr_data,
  output logic        phy_mrr_data_valid,

  // ---------------------------------------------------------------------------
  // 7. Telemetry / Debug Outputs
  // ---------------------------------------------------------------------------
  output logic        zq_calibrated,
  output logic        rdqs_gate_locked,
  output logic [15:0] dbg_wck2dqi_cnt,
  output logic [15:0] dbg_wck2dqo_cnt
);

  // ===========================================================================
  // 1. DFI Training Mux Control
  // ===========================================================================
  logic training_active;

  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      dfi_init_complete <= 1'b0;
    end else if (dfi_init_start) begin
      dfi_init_complete <= 1'b0;
    end else if (trn_done) begin
      dfi_init_complete <= 1'b1;
    end
  end

  assign training_active = dfi_init_start || !dfi_init_complete;

  // Muxed command/data signals driving the DRAM model
  logic        dram_mrw_valid;
  logic [6:0]  dram_mrw_addr;
  logic [7:0]  dram_mrw_data;
  logic        dram_mrr_valid;
  logic [6:0]  dram_mrr_addr;
  logic        dram_mpc_valid;
  logic [7:0]  dram_mpc_op;
  logic        dram_wr_fifo_valid;
  logic [15:0] dram_wr_fifo_data;
  logic [1:0]  dram_wr_fifo_dmi;
  logic        dram_rd_fifo_valid;
  logic        dram_cbt_ca_valid;
  logic [6:0]  dram_cbt_ca_in;

  always_comb begin
    if (training_active) begin
      dram_mrw_valid     = trn_mrw_valid;
      dram_mrw_addr      = trn_mrw_addr;
      dram_mrw_data      = trn_mrw_data;
      dram_mrr_valid     = trn_mrr_valid;
      dram_mrr_addr      = trn_mrr_addr;
      dram_mpc_valid     = trn_mpc_valid;
      dram_mpc_op        = trn_mpc_op;
      dram_wr_fifo_valid = trn_wr_fifo_valid;
      dram_wr_fifo_data  = trn_wr_fifo_data;
      dram_wr_fifo_dmi   = trn_wr_fifo_dmi;
      dram_rd_fifo_valid = trn_rd_fifo_valid;
      dram_cbt_ca_valid  = trn_cbt_ca_valid;
      dram_cbt_ca_in     = trn_cbt_ca_in;
    end else begin
      // Mission mode: route LiteDRAM controller traffic + runtime PMU/FW MRW/MRR commands
      dram_mrw_valid     = trn_mrw_valid;
      dram_mrw_addr      = trn_mrw_addr;
      dram_mrw_data      = trn_mrw_data;
      dram_mrr_valid     = trn_mrr_valid;
      dram_mrr_addr      = trn_mrr_addr;
      dram_mpc_valid     = 1'b0;
      dram_mpc_op        = 8'd0;
      dram_wr_fifo_valid = ctrl_wr_valid;
      dram_wr_fifo_data  = ctrl_wr_data;
      dram_wr_fifo_dmi   = ctrl_wr_dmi;
      dram_rd_fifo_valid = ctrl_rd_valid;
      dram_cbt_ca_valid  = 1'b0;
      dram_cbt_ca_in     = 7'd0;
    end
  end

  // Combine board channel skew with PHY per-bit TX deskew (centered at 8)
  logic [15:0][3:0] net_tx_skew;
  always_comb begin
    for (int b = 0; b < 16; b++) begin
      int signed combined;
      combined = int'(chan_wr_skew[b]) + (int'(phy_dq_tx_pbd[b]) - 8);
      if (combined < 0)       net_tx_skew[b] = 4'd0;
      else if (combined > 15) net_tx_skew[b] = 4'd15;
      else                    net_tx_skew[b] = 4'(combined);
    end
  end

  // ===========================================================================
  // 2. Behavioral LPDDR5 DRAM Instantiation
  // ===========================================================================
  logic [15:0] dram_dq_out;
  logic [1:0]  dram_dmi_out;
  logic        dram_dq_out_valid;
  logic        dram_rdqs_toggle;

  lpddr5_dram_model #(
    .NUM_TAPS   (NUM_TAPS),
    .VREF_STEPS (VREF_STEPS),
    .FIFO_DEPTH (5)
  ) u_dram_model (
    .clk              (clk),
    .rst_n            (rst_n),

    .mrw_valid        (dram_mrw_valid),
    .mrw_addr         (dram_mrw_addr),
    .mrw_data         (dram_mrw_data),

    .mrr_valid        (dram_mrr_valid),
    .mrr_addr         (dram_mrr_addr),
    .mrr_data         (phy_mrr_data),
    .mrr_data_valid   (phy_mrr_data_valid),

    .mpc_valid        (dram_mpc_valid),
    .mpc_op           (dram_mpc_op),

    .wr_fifo_valid    (dram_wr_fifo_valid),
    .wr_fifo_data     (dram_wr_fifo_data),
    .wr_fifo_dmi      (dram_wr_fifo_dmi),

    .rd_fifo_valid    (dram_rd_fifo_valid),
    .cbt_ca_valid     (dram_cbt_ca_valid),
    .cbt_ca_in        (dram_cbt_ca_in),

    .dq_out           (dram_dq_out),
    .dmi_out          (dram_dmi_out),
    .dq_out_valid     (dram_dq_out_valid),
    .rdqs_toggle      (dram_rdqs_toggle),

    .ca_phase_tap     (phy_ca_tap),
    .wck_phase_tap    (phy_wck_tap),
    .dq_tx_phase_tap  (phy_dq_tx_tap),
    .bit_skew_taps    (net_tx_skew),
    .temp_c           (temp_c),
    .volt_delta_mv    (volt_delta_mv),
    .injected_dcd     (injected_dcd),

    .zq_calibrated    (zq_calibrated),
    .dbg_wck2dqi_cnt  (dbg_wck2dqi_cnt),
    .dbg_wck2dqo_cnt  (dbg_wck2dqo_cnt)
  );

  // ===========================================================================
  // 3. Host PHY Read Gate & 2D Read Eye Receiver Slicer
  // ===========================================================================
  function automatic logic check_rx_eye_pass(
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
    return ((dt * half_height + dv * half_width) <= (half_width * half_height));
  endfunction

  // Gate window passes when phy_rdqs_gate_tap is aligned within [22..42] (center 32)
  assign rdqs_gate_locked = (phy_rdqs_gate_tap >= 7'd22) && (phy_rdqs_gate_tap <= 7'd42);

  int signed temp_delta_c;
  int signed ideal_rd_tap;
  int signed ideal_rx_vref;
  assign temp_delta_c  = int'(temp_c) - 32'sd25;
  assign ideal_rd_tap  = 32 - (int'(temp_delta_c) / 16);
  assign ideal_rx_vref = 64 + (int'(volt_delta_mv) / 4);

  logic [15:0] sliced_rx_dq;
  always_comb begin
    for (int b = 0; b < 16; b++) begin
      int signed eff_rx_tap;
      logic      rx_bit_ok;

      // Apply channel RX skew and PHY per-bit RX deskew (centered at 8)
      eff_rx_tap = int'(phy_rdqs_rx_tap) + int'(chan_rd_skew[b]) - int'(phy_dq_rx_pbd[b]);

      rx_bit_ok = check_rx_eye_pass(
        eff_rx_tap, ideal_rd_tap, 14,
        int'(phy_host_rx_vref), ideal_rx_vref, 24
      );
      sliced_rx_dq[b] = rx_bit_ok ? dram_dq_out[b] : ~dram_dq_out[b];
    end
  end

  // Register captured read data back toward controller / training engine
  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      phy_rd_data       <= 16'h0000;
      phy_rd_dmi        <= 2'b00;
      phy_rd_data_valid <= 1'b0;
    end else begin
      phy_rd_data_valid <= dram_dq_out_valid;
      if (dram_dq_out_valid) begin
        // During CBT or WCK2CK leveling, DRAM drives static feedback without RDQS strobe
        if (!dram_rdqs_toggle) begin
          phy_rd_data <= dram_dq_out;
          phy_rd_dmi  <= dram_dmi_out;
        end else if (rdqs_gate_locked) begin
          phy_rd_data <= sliced_rx_dq;
          phy_rd_dmi  <= dram_dmi_out;
        end else begin
          // Misaligned RDQS gate captures bus garbage / floating X-state noise
          phy_rd_data <= 16'hDEAD;
          phy_rd_dmi  <= 2'b11;
        end
      end
    end
  end

endmodule : lpddr5_phy
