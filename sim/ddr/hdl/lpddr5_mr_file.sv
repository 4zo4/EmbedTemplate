// =============================================================================
// File: lpddr5_mr_file.sv
// Description: Behavioral LPDDR5 Mode Register File (MR0 - MR57) synced to
//              JESD209-5C Table 58 bit-level FSP banking & RO bit masks.
// =============================================================================
`include "lpddr5_mr_pkg.sv"
module lpddr5_mr_file
  import lpddr5_mr_pkg::*;
(
  input  logic        clk,
  input  logic        rst_n,

  // Command Interface
  input  logic        mrw_valid,
  input  logic [6:0]  mrw_addr,
  input  logic [7:0]  mrw_data,

  input  logic        mrr_valid,
  input  logic [6:0]  mrr_addr,
  output logic [7:0]  mrr_data,
  output logic        mrr_data_valid,

  // Hardware Status Inputs (for RO / Mixed Status Registers)
  input  logic        hw_tuf_set,
  input  logic        hw_zquf_set,
  input  logic [4:0]  hw_refresh_multiplier,
  input  logic        hw_rdqstfs,         // MR26[6]
  input  logic [1:0]  hw_dcmu,            // MR26[5:4]
  input  logic [1:0]  hw_dcml,            // MR26[3:2]
  input  logic        hw_rfm_req,         // MR27[0]
  input  logic [7:0]  hw_ppr_res_banks,   // MR29[7:0]
  input  logic [15:0] hw_wck2dqi_cnt,     // MR36, MR35
  input  logic [15:0] hw_wck2dqo_cnt,     // MR39, MR38
  input  logic        hw_ecc_dbe_set,     // MR43[7]
  input  logic        hw_ecc_sbec_rule,   // MR43[6]
  input  logic [5:0]  hw_ecc_sbe_count,   // MR43[5:0]
  input  logic [8:0]  hw_data_ecc_syn,    // MR45[7], MR44[7:0]
  input  logic        hw_err_byte_lane,   // MR45[6]
  input  logic [5:0]  hw_dmi_ecc_syn,     // MR45[5:0]

  // Active Operating Mode Register Struct Outputs (Driven by FSP-OP)
  output mr0_t        mr0,
  output mr1_t        mr1,
  output mr2_t        mr2,
  output mr3_t        mr3,
  output mr4_t        mr4,
  output mr10_t       mr10,
  output mr11_t       mr11,
  output mr12_t       mr12,
  output mr13_t       mr13,
  output mr14_t       mr14,
  output mr15_t       mr15,
  output mr16_t       mr16,
  output mr17_t       mr17,
  output mr18_t       mr18,
  output mr19_t       mr19,
  output mr20_t       mr20,
  output mr21_t       mr21,
  output mr22_t       mr22,
  output mr23_t       mr23,
  output mr24_t       mr24,
  output mr25_t       mr25,
  output mr26_t       mr26,
  output mr28_t       mr28,
  output mr30_t       mr30,
  output mr41_t       mr41,
  output mr42_t       mr42,
  output mr46_t       mr46,
  output mr57_t       mr57
);

  // Storage covers MR0 (0x00) through MR57 (0x39) across 3 FSP banks
  logic [7:0] mr_mem [0:2][0:57];

  mr16_t mr16_reg;
  assign mr16_reg = mr16_t'(mr_mem[0][MR_ADDR_MR16]);

  logic [1:0] fsp_wr_idx;
  logic [1:0] fsp_op_idx;
  assign fsp_wr_idx = (mr16_reg.fsp_wr < 2'd3) ? mr16_reg.fsp_wr : 2'd0;
  assign fsp_op_idx = (mr16_reg.fsp_op < 2'd3) ? mr16_reg.fsp_op : 2'd0;

  // ---------------------------------------------------------------------------
  // Bit-level FSP Banked Mask (1 = Bit replicates across FSP0/1/2, 0 = Bank 0)
  // ---------------------------------------------------------------------------
  function automatic logic [7:0] get_fsp_bit_mask(input logic [6:0] addr);
    case ({1'b0, addr})
      MR_ADDR_MR1:  return 8'b1111_1000; // [7:3] wl, ck_mode
      MR_ADDR_MR2:  return 8'b1111_1111; // [7:0] nwr, rl_nrbtp
      MR_ADDR_MR3:  return 8'b1111_1111; // [7:0] all fields
      MR_ADDR_MR10: return 8'b1111_1101; // [7:2], [0]
      MR_ADDR_MR11: return 8'b0111_1111; // [6:0] ca_odt, nt_odt, dq_odt
      MR_ADDR_MR12: return 8'b1111_1111; // [7:0] vbs, vref_ca
      MR_ADDR_MR14: return 8'b1111_1111; // [7:0] vdlc, vref_dq_l
      MR_ADDR_MR15: return 8'b0111_1111; // [6:0] vref_dq_u
      MR_ADDR_MR17: return 8'b0011_1111; // [5:0] odtd_ca/cs/ck, soc_odt
      MR_ADDR_MR18: return 8'b1001_1111; // [7], [4:0] ckr, wck_on, wck_fm, wck_odt
      MR_ADDR_MR19: return 8'b0001_1111; // [4:0] wck2dq_osc_fm, dvfsq, dvfsc
      MR_ADDR_MR20: return 8'b0000_1111; // [3:0] wck_mode, rdqs
      MR_ADDR_MR22: return 8'b1111_0000; // [7:4] recc, wecc
      MR_ADDR_MR24: return 8'b0111_0111; // [6:4], [2:0] dfe_qty_upper/lower
      MR_ADDR_MR30: return 8'b1111_1111; // [7:0] dca_upper, dca_lower
      MR_ADDR_MR41: return 8'b1110_0000; // [7:5] nt_dq_odt
      default:      return 8'b0000_0000;
    endcase
  endfunction

  // ---------------------------------------------------------------------------
  // Write Mask (1 = Writable via MRW, 0 = RO / RFU / DNU per Table 58)
  // ---------------------------------------------------------------------------
  function automatic logic [7:0] get_write_mask(input logic [6:0] addr);
    case ({1'b0, addr})
      // Pure Read-Only & DNU Registers
      MR_ADDR_MR0,  MR_ADDR_MR4,  MR_ADDR_MR5,  MR_ADDR_MR6,
      MR_ADDR_MR7,  MR_ADDR_MR8,  MR_ADDR_MR27, MR_ADDR_MR29,
      MR_ADDR_MR35, MR_ADDR_MR36, MR_ADDR_MR38, MR_ADDR_MR39,
      MR_ADDR_MR43, MR_ADDR_MR44, MR_ADDR_MR45, MR_ADDR_MR47,
      MR_ADDR_MR48, MR_ADDR_MR49, MR_ADDR_MR50, MR_ADDR_MR51,
      MR_ADDR_MR52, MR_ADDR_MR53, MR_ADDR_MR54, 8'h37: return 8'h00;

      // Mixed RW/RO Registers
      MR_ADDR_MR1:  return 8'b1111_1000; // [1] arfm_support is RO, [2],[0] RFU
      MR_ADDR_MR19: return 8'b0001_1111; // [5] wck2dq_osc_fm_sup is RO, [7:6] RFU
      MR_ADDR_MR24: return 8'b0111_0111; // [7] dfe_support is RO, [3] RFU
      MR_ADDR_MR26: return 8'b1000_0011; // [6:2] status flags are RO

      // Fully Writable Registers (W and R/W)
      default:      return 8'hFF;
    endcase
  endfunction

  // ---------------------------------------------------------------------------
  // Reset & MRW (Mode Register Write) Logic
  // ---------------------------------------------------------------------------
  logic [7:0] wmask, fsp_mask, b0_mask, fsp_b_mask;

  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      for (int b = 0; b < 3; b++) begin
        mr_mem[b][MR_ADDR_MR0]  <= MR_RST_MR0;
        mr_mem[b][MR_ADDR_MR1]  <= MR_RST_MR1;
        mr_mem[b][MR_ADDR_MR2]  <= MR_RST_MR2;
        mr_mem[b][MR_ADDR_MR3]  <= MR_RST_MR3;
        mr_mem[b][MR_ADDR_MR4]  <= MR_RST_MR4;
        mr_mem[b][MR_ADDR_MR5]  <= MR_RST_MR5;
        mr_mem[b][MR_ADDR_MR6]  <= MR_RST_MR6;
        mr_mem[b][MR_ADDR_MR7]  <= MR_RST_MR7;
        mr_mem[b][MR_ADDR_MR8]  <= MR_RST_MR8;
        mr_mem[b][MR_ADDR_MR9]  <= MR_RST_MR9;
        mr_mem[b][MR_ADDR_MR10] <= MR_RST_MR10;
        mr_mem[b][MR_ADDR_MR11] <= MR_RST_MR11;
        mr_mem[b][MR_ADDR_MR12] <= MR_RST_MR12;
        mr_mem[b][MR_ADDR_MR13] <= MR_RST_MR13;
        mr_mem[b][MR_ADDR_MR14] <= MR_RST_MR14;
        mr_mem[b][MR_ADDR_MR15] <= MR_RST_MR15;
        mr_mem[b][MR_ADDR_MR16] <= MR_RST_MR16;
        mr_mem[b][MR_ADDR_MR17] <= MR_RST_MR17;
        mr_mem[b][MR_ADDR_MR18] <= MR_RST_MR18;
        mr_mem[b][MR_ADDR_MR19] <= MR_RST_MR19;
        mr_mem[b][MR_ADDR_MR20] <= MR_RST_MR20;
        mr_mem[b][MR_ADDR_MR21] <= MR_RST_MR21;
        mr_mem[b][MR_ADDR_MR22] <= MR_RST_MR22;
        mr_mem[b][MR_ADDR_MR23] <= MR_RST_MR23;
        mr_mem[b][MR_ADDR_MR24] <= MR_RST_MR24;
        mr_mem[b][MR_ADDR_MR25] <= MR_RST_MR25;
        mr_mem[b][MR_ADDR_MR26] <= MR_RST_MR26;
        mr_mem[b][MR_ADDR_MR27] <= MR_RST_MR27;
        mr_mem[b][MR_ADDR_MR28] <= MR_RST_MR28;
        mr_mem[b][MR_ADDR_MR29] <= MR_RST_MR29;
        mr_mem[b][MR_ADDR_MR30] <= MR_RST_MR30;
        mr_mem[b][MR_ADDR_MR31] <= MR_RST_MR31;
        mr_mem[b][MR_ADDR_MR32] <= MR_RST_MR32;
        mr_mem[b][MR_ADDR_MR33] <= MR_RST_MR33;
        mr_mem[b][MR_ADDR_MR34] <= MR_RST_MR34;
        mr_mem[b][MR_ADDR_MR35] <= MR_RST_MR35;
        mr_mem[b][MR_ADDR_MR36] <= MR_RST_MR36;
        mr_mem[b][MR_ADDR_MR37] <= MR_RST_MR37;
        mr_mem[b][MR_ADDR_MR38] <= MR_RST_MR38;
        mr_mem[b][MR_ADDR_MR39] <= MR_RST_MR39;
        mr_mem[b][MR_ADDR_MR40] <= MR_RST_MR40;
        mr_mem[b][MR_ADDR_MR41] <= MR_RST_MR41;
        mr_mem[b][MR_ADDR_MR42] <= MR_RST_MR42;
        mr_mem[b][MR_ADDR_MR43] <= MR_RST_MR43;
        mr_mem[b][MR_ADDR_MR44] <= MR_RST_MR44;
        mr_mem[b][MR_ADDR_MR45] <= MR_RST_MR45;
        mr_mem[b][MR_ADDR_MR46] <= MR_RST_MR46;
        mr_mem[b][MR_ADDR_MR47] <= MR_RST_MR47;
        mr_mem[b][MR_ADDR_MR48] <= MR_RST_MR48;
        mr_mem[b][MR_ADDR_MR49] <= MR_RST_MR49;
        mr_mem[b][MR_ADDR_MR50] <= MR_RST_MR50;
        mr_mem[b][MR_ADDR_MR51] <= MR_RST_MR51;
        mr_mem[b][MR_ADDR_MR52] <= MR_RST_MR52;
        mr_mem[b][MR_ADDR_MR53] <= MR_RST_MR53;
        mr_mem[b][MR_ADDR_MR54] <= MR_RST_MR54;
        mr_mem[b][8'h37]        <= 8'h00; // MR55 DNU
        mr_mem[b][MR_ADDR_MR56] <= MR_RST_MR56;
        mr_mem[b][MR_ADDR_MR57] <= MR_RST_MR57;
      end
    end else begin
      // 1. Hardware Status Updates (Bank 0)
      if (hw_tuf_set)     mr_mem[0][MR_ADDR_MR4][7]  <= 1'b1;
      if (hw_zquf_set)    mr_mem[0][MR_ADDR_MR4][5]  <= 1'b1;
      mr_mem[0][MR_ADDR_MR4][4:0]  <= hw_refresh_multiplier;
      mr_mem[0][MR_ADDR_MR26][6]   <= hw_rdqstfs;
      mr_mem[0][MR_ADDR_MR26][5:4] <= hw_dcmu;
      mr_mem[0][MR_ADDR_MR26][3:2] <= hw_dcml;
      mr_mem[0][MR_ADDR_MR27][0]   <= hw_rfm_req;
      mr_mem[0][MR_ADDR_MR29]      <= hw_ppr_res_banks;
      mr_mem[0][MR_ADDR_MR35]      <= hw_wck2dqi_cnt[7:0];
      mr_mem[0][MR_ADDR_MR36]      <= hw_wck2dqi_cnt[15:8];
      mr_mem[0][MR_ADDR_MR38]      <= hw_wck2dqo_cnt[7:0];
      mr_mem[0][MR_ADDR_MR39]      <= hw_wck2dqo_cnt[15:8];

      // ECC Status & Syndrome Registers (MR43 - MR45)
      if (hw_ecc_dbe_set) mr_mem[0][MR_ADDR_MR43][7] <= 1'b1;
      mr_mem[0][MR_ADDR_MR43][6]   <= hw_ecc_sbec_rule;
      mr_mem[0][MR_ADDR_MR43][5:0] <= hw_ecc_sbe_count;
      mr_mem[0][MR_ADDR_MR44]      <= hw_data_ecc_syn[7:0];
      mr_mem[0][MR_ADDR_MR45][7]   <= hw_data_ecc_syn[8];
      mr_mem[0][MR_ADDR_MR45][6]   <= hw_err_byte_lane;
      mr_mem[0][MR_ADDR_MR45][5:0] <= hw_dmi_ecc_syn;

      // Clear MR4.tuf & MR4.zquf when MR4 is read via MRR
      if (mrr_valid && ({1'b0, mrr_addr} == MR_ADDR_MR4)) begin
        mr_mem[0][MR_ADDR_MR4][7] <= 1'b0;
        mr_mem[0][MR_ADDR_MR4][5] <= 1'b0;
      end

      // Self-clearing ZQ Reset pulse in MR28[0]
      mr_mem[0][MR_ADDR_MR28][0] <= 1'b0;

      // 2. MRW Command Execution
      if (mrw_valid && (mrw_addr <= 7'd57) && (mrw_addr != 7'd55)) begin
        wmask      = get_write_mask(mrw_addr);
        fsp_mask   = get_fsp_bit_mask(mrw_addr);
        b0_mask    = wmask & ~fsp_mask;
        fsp_b_mask = wmask & fsp_mask;

        mr_mem[0][mrw_addr] <= (mr_mem[0][mrw_addr] & ~b0_mask) | (mrw_data & b0_mask);

        if ((fsp_b_mask != 8'h00) && (mr16_reg.fsp_wr < 2'd3)) begin
          if (fsp_wr_idx == 2'd0) begin
            mr_mem[0][mrw_addr] <= (mr_mem[0][mrw_addr] & ~wmask) |
                                   (mrw_data & wmask);
          end else begin
            mr_mem[fsp_wr_idx][mrw_addr] <= (mr_mem[fsp_wr_idx][mrw_addr] & ~fsp_b_mask) |
                                            (mrw_data & fsp_b_mask);
          end
        end
      end
    end
  end

  // ---------------------------------------------------------------------------
  // Helper: Assemble Effective Register Byte for Active FSP Bank
  // ---------------------------------------------------------------------------
  function automatic logic [7:0] get_effective_mr(
    input logic [6:0] addr,
    input logic [1:0] bank
  );
    logic [7:0] fsp_mask;
    case ({1'b0, addr})
      MR_ADDR_MR29: return hw_ppr_res_banks; // Live PPR Resource Bank 0-7 (RO)
      MR_ADDR_MR35: return hw_wck2dqi_cnt[7:0];
      MR_ADDR_MR36: return hw_wck2dqi_cnt[15:8];
      MR_ADDR_MR38: return hw_wck2dqo_cnt[7:0];
      MR_ADDR_MR39: return hw_wck2dqo_cnt[15:8];
      default: begin
        fsp_mask = get_fsp_bit_mask(addr);
        return (mr_mem[bank][addr] & fsp_mask) | (mr_mem[0][addr] & ~fsp_mask);
      end
    endcase
  endfunction

  // ---------------------------------------------------------------------------
  // MRR (Mode Register Read) Logic
  // ---------------------------------------------------------------------------
  logic [1:0] rd_bank;

  always_comb begin
    if (({1'b0, mrr_addr} inside {MR_ADDR_MR12, MR_ADDR_MR14, MR_ADDR_MR15}) &&
        (mr16_reg.cbt != 2'b00)) begin
      rd_bank = fsp_wr_idx;
    end else begin
      rd_bank = fsp_op_idx;
    end
  end

  always_ff @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
      mrr_data       <= 8'h00;
      mrr_data_valid <= 1'b0;
    end else begin
      mrr_data_valid <= mrr_valid;
      if (mrr_valid) begin
        mrr_data <= ((mrr_addr <= 7'd57) && (mrr_addr != 7'd55)) ?
                    get_effective_mr(mrr_addr, rd_bank) : 8'h00;
      end
    end
  end

  // ---------------------------------------------------------------------------
  // Continuous Struct Casts for Active Operating Bank (FSP-OP)
  // ---------------------------------------------------------------------------
  assign mr0  = mr0_t'(get_effective_mr(MR_ADDR_MR0[6:0],  fsp_op_idx));
  assign mr1  = mr1_t'(get_effective_mr(MR_ADDR_MR1[6:0],  fsp_op_idx));
  assign mr2  = mr2_t'(get_effective_mr(MR_ADDR_MR2[6:0],  fsp_op_idx));
  assign mr3  = mr3_t'(get_effective_mr(MR_ADDR_MR3[6:0],  fsp_op_idx));
  assign mr4  = mr4_t'(get_effective_mr(MR_ADDR_MR4[6:0],  fsp_op_idx));
  assign mr10 = mr10_t'(get_effective_mr(MR_ADDR_MR10[6:0], fsp_op_idx));
  assign mr11 = mr11_t'(get_effective_mr(MR_ADDR_MR11[6:0], fsp_op_idx));
  assign mr12 = mr12_t'(get_effective_mr(MR_ADDR_MR12[6:0], fsp_op_idx));
  assign mr13 = mr13_t'(get_effective_mr(MR_ADDR_MR13[6:0], fsp_op_idx));
  assign mr14 = mr14_t'(get_effective_mr(MR_ADDR_MR14[6:0], fsp_op_idx));
  assign mr15 = mr15_t'(get_effective_mr(MR_ADDR_MR15[6:0], fsp_op_idx));
  assign mr16 = mr16_reg;
  assign mr17 = mr17_t'(get_effective_mr(MR_ADDR_MR17[6:0], fsp_op_idx));
  assign mr18 = mr18_t'(get_effective_mr(MR_ADDR_MR18[6:0], fsp_op_idx));
  assign mr19 = mr19_t'(get_effective_mr(MR_ADDR_MR19[6:0], fsp_op_idx));
  assign mr20 = mr20_t'(get_effective_mr(MR_ADDR_MR20[6:0], fsp_op_idx));
  assign mr21 = mr21_t'(get_effective_mr(MR_ADDR_MR21[6:0], fsp_op_idx));
  assign mr22 = mr22_t'(get_effective_mr(MR_ADDR_MR22[6:0], fsp_op_idx));
  assign mr23 = mr23_t'(get_effective_mr(MR_ADDR_MR23[6:0], fsp_op_idx));
  assign mr24 = mr24_t'(get_effective_mr(MR_ADDR_MR24[6:0], fsp_op_idx));
  assign mr25 = mr25_t'(get_effective_mr(MR_ADDR_MR25[6:0], fsp_op_idx));
  assign mr26 = mr26_t'(get_effective_mr(MR_ADDR_MR26[6:0], fsp_op_idx));
  assign mr28 = mr28_t'(get_effective_mr(MR_ADDR_MR28[6:0], fsp_op_idx));
  assign mr30 = mr30_t'(get_effective_mr(MR_ADDR_MR30[6:0], fsp_op_idx));
  assign mr41 = mr41_t'(get_effective_mr(MR_ADDR_MR41[6:0], fsp_op_idx));
  assign mr42 = mr42_t'(get_effective_mr(MR_ADDR_MR42[6:0], fsp_op_idx));
  assign mr46 = mr46_t'(get_effective_mr(MR_ADDR_MR46[6:0], fsp_op_idx));
  assign mr57 = mr57_t'(get_effective_mr(MR_ADDR_MR57[6:0], fsp_op_idx));

endmodule : lpddr5_mr_file
