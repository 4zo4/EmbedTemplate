// =============================================================================
// File: lpddr5_mr_pkg.sv
// Description: JEDEC JESD209-5C LPDDR5 SDRAM (MR8 OP[1:0] = 00b)
//              Reconciled against Table 58 and individual MR detail tables
// =============================================================================
`ifndef LPDDR5_MR_PKG_SV
`define LPDDR5_MR_PKG_SV
package lpddr5_mr_pkg;

  // ===========================================================================
  // 1. Register Address Map
  // ===========================================================================
  localparam logic [7:0] MR_ADDR_MR0  = 8'h00;
  localparam logic [7:0] MR_ADDR_MR1  = 8'h01;
  localparam logic [7:0] MR_ADDR_MR2  = 8'h02;
  localparam logic [7:0] MR_ADDR_MR3  = 8'h03;
  localparam logic [7:0] MR_ADDR_MR4  = 8'h04;
  localparam logic [7:0] MR_ADDR_MR5  = 8'h05;
  localparam logic [7:0] MR_ADDR_MR6  = 8'h06;
  localparam logic [7:0] MR_ADDR_MR7  = 8'h07;
  localparam logic [7:0] MR_ADDR_MR8  = 8'h08;
  localparam logic [7:0] MR_ADDR_MR9  = 8'h09;
  localparam logic [7:0] MR_ADDR_MR10 = 8'h0A;
  localparam logic [7:0] MR_ADDR_MR11 = 8'h0B;
  localparam logic [7:0] MR_ADDR_MR12 = 8'h0C;
  localparam logic [7:0] MR_ADDR_MR13 = 8'h0D;
  localparam logic [7:0] MR_ADDR_MR14 = 8'h0E;
  localparam logic [7:0] MR_ADDR_MR15 = 8'h0F;
  localparam logic [7:0] MR_ADDR_MR16 = 8'h10;
  localparam logic [7:0] MR_ADDR_MR17 = 8'h11;
  localparam logic [7:0] MR_ADDR_MR18 = 8'h12;
  localparam logic [7:0] MR_ADDR_MR19 = 8'h13;
  localparam logic [7:0] MR_ADDR_MR20 = 8'h14;
  localparam logic [7:0] MR_ADDR_MR21 = 8'h15;
  localparam logic [7:0] MR_ADDR_MR22 = 8'h16;
  localparam logic [7:0] MR_ADDR_MR23 = 8'h17;
  localparam logic [7:0] MR_ADDR_MR24 = 8'h18;
  localparam logic [7:0] MR_ADDR_MR25 = 8'h19;
  localparam logic [7:0] MR_ADDR_MR26 = 8'h1A;
  localparam logic [7:0] MR_ADDR_MR27 = 8'h1B;
  localparam logic [7:0] MR_ADDR_MR28 = 8'h1C;
  localparam logic [7:0] MR_ADDR_MR29 = 8'h1D;
  localparam logic [7:0] MR_ADDR_MR30 = 8'h1E;
  localparam logic [7:0] MR_ADDR_MR31 = 8'h1F;
  localparam logic [7:0] MR_ADDR_MR32 = 8'h20;
  localparam logic [7:0] MR_ADDR_MR33 = 8'h21;
  localparam logic [7:0] MR_ADDR_MR34 = 8'h22;
  localparam logic [7:0] MR_ADDR_MR35 = 8'h23;
  localparam logic [7:0] MR_ADDR_MR36 = 8'h24;
  localparam logic [7:0] MR_ADDR_MR37 = 8'h25;
  localparam logic [7:0] MR_ADDR_MR38 = 8'h26;
  localparam logic [7:0] MR_ADDR_MR39 = 8'h27;
  localparam logic [7:0] MR_ADDR_MR40 = 8'h28;
  localparam logic [7:0] MR_ADDR_MR41 = 8'h29;
  localparam logic [7:0] MR_ADDR_MR42 = 8'h2A;
  localparam logic [7:0] MR_ADDR_MR43 = 8'h2B;
  localparam logic [7:0] MR_ADDR_MR44 = 8'h2C;
  localparam logic [7:0] MR_ADDR_MR45 = 8'h2D;
  localparam logic [7:0] MR_ADDR_MR46 = 8'h2E;
  localparam logic [7:0] MR_ADDR_MR47 = 8'h2F;
  localparam logic [7:0] MR_ADDR_MR48 = 8'h30;
  localparam logic [7:0] MR_ADDR_MR49 = 8'h31;
  localparam logic [7:0] MR_ADDR_MR50 = 8'h32;
  localparam logic [7:0] MR_ADDR_MR51 = 8'h33;
  localparam logic [7:0] MR_ADDR_MR52 = 8'h34;
  localparam logic [7:0] MR_ADDR_MR53 = 8'h35;
  localparam logic [7:0] MR_ADDR_MR54 = 8'h36;
  // MR55 (0x37) is N/A - DNU
  localparam logic [7:0] MR_ADDR_MR56 = 8'h38;
  localparam logic [7:0] MR_ADDR_MR57 = 8'h39;

  // ===========================================================================
  // 2. Mode Register Packed Struct Definitions (MSB [7] down to LSB [0])
  // ===========================================================================

  // MR0: Device Feature & Capability Info (Access: RO)
  typedef struct packed {
    logic [1:0] rsvd_7_6;           // [7:6] RFU
    logic       unified_nt_odt;     // [5]   Unified NT-ODT Behavior
    logic       dmi_out_mode;       // [4]   DMI Output Behavior Mode
    logic       optimized_ref;      // [3]   Optimized Refresh Mode
    logic       enhanced_wck_aon;   // [2]   Enhanced WCK Always On Mode
    logic       latency_mode;       // [1]   Latency Mode
    logic       nt_odt_dq_rdqs;     // [0]   NT-ODT DQ/RDQS Timing Separation
  } mr0_t;

  // MR1: Write Latency, CK Mode & ARFM Support (Access: RW)
  typedef struct packed {
    logic [3:0] wl;                 // [7:4] Write Latency (FSP-banked)
    logic       ck_mode;            // [3]   CK Mode (FSP-banked)
    logic       rsvd_2;             // [2]   RFU
    logic       arfm_support;       // [1]   ARFM Support (RO)
    logic       rsvd_0;             // [0]   RFU
  } mr1_t;

  // MR2: nWR, RL and nRBTP (Access: WO)
  typedef struct packed {
    logic [3:0] nwr;                // [7:4] nWR (FSP-banked)
    logic [3:0] rl_nrbtp;           // [3:0] RL and nRBTP (FSP-banked)
  } mr2_t;

  // MR3: Drive Strength, DBI & Bank Organization (Access: RW)
  typedef struct packed {
    logic       dbi_wr;             // [7]   DBI-WR (FSP-banked)
    logic       dbi_rd;             // [6]   DBI-RD (FSP-banked)
    logic       wls;                // [5]   WLS (FSP-banked)
    logic [1:0] bk_bg_org;          // [4:3] BK/BG ORG (FSP-banked)
    logic [2:0] pdds;               // [2:0] PDDS (FSP-banked)
  } mr3_t;

  // MR4: Refresh Rate & Temperature/ZQ Status (Access: RO)
  typedef struct packed {
    logic       tuf;                // [7]   Temperature Update Flag
    logic       zq_initiator;       // [6]   ZQ Initiator
    logic       zquf;               // [5]   ZQ Update Flag
    logic [4:0] refresh_multiplier; // [4:0] Refresh Multiplier
  } mr4_t;

  // MR5: LPDDR5 Manufacturer ID (Access: RO)
  typedef struct packed {
    logic [7:0] mfg_id;             // [7:0] LPDDR5 Manufacturer ID
  } mr5_t;

  // MR6: Revision ID-1 (Access: RO)
  typedef struct packed {
    logic [7:0] rev_id_1;           // [7:0] Revision ID-1
  } mr6_t;

  // MR7: Revision ID-2 (Access: RO)
  typedef struct packed {
    logic [7:0] rev_id_2;           // [7:0] Revision ID-2
  } mr7_t;

  // MR8: IO Width, Density & Type (Access: RO)
  typedef struct packed {
    logic [1:0] io_width;           // [7:6] IO Width
    logic [3:0] density;            // [5:2] Density
    logic [1:0] dram_type;          // [1:0] Type (00b: LPDDR5)
  } mr8_t;

  // MR9: Vendor Specific Test Register (Access: WO)
  typedef struct packed {
    logic [7:0] vendor_test;        // [7:0] Vendor Specific Test Register
  } mr9_t;

  // MR10: RDQS & WCK Preamble/Postamble (Access: WO)
  typedef struct packed {
    logic [1:0] rdqs_pst;           // [7:6] RDQS PST (FSP-banked)
    logic [1:0] rdqs_pre_1;         // [5:4] RDQS PRE-1 (FSP-banked)
    logic [1:0] wck_pst;            // [3:2] WCK PST (FSP-banked)
    logic       rsvd_1;             // [1]   RFU
    logic       rpst_mode;          // [0]   RPST Mode (FSP-banked)
  } mr10_t;

  // MR11: CA, NT & DQ ODT (Access: RW)
  typedef struct packed {
    logic       rsvd_7;             // [7]   RFU
    logic [2:0] ca_odt;             // [6:4] CA ODT (FSP-banked)
    logic       nt_odt_en;          // [3]   NT-ODT Enable (FSP-banked)
    logic [2:0] dq_odt;             // [2:0] DQ ODT (FSP-banked)
  } mr11_t;

  // MR12: VREF(CA) Setting (Access: RW)
  typedef struct packed {
    logic       vbs;                // [7]   VREF Byte/Range Select (FSP-banked)
    logic [6:0] vref_ca;            // [6:0] VREF(CA) (FSP-banked)
  } mr12_t;

  // MR13: Thermal Offset, VRO & Dual VDD2 (Access: WO)
  typedef struct packed {
    logic       dual_vdd2;          // [7]   Dual VDD2
    logic       cbt_mode;           // [6]   CBT Mode
    logic       dmd;                // [5]   DMD
    logic       dmi_io_ctrl;        // [4]   DMI I/O Control
    logic       rsvd_3;             // [3]   RFU
    logic       vro;                // [2]   VRO
    logic [1:0] thermal_offset;     // [1:0] Thermal Offset
  } mr13_t;

  // MR14: VREF(DQ[7:0]) Setting (Access: RW)
  typedef struct packed {
    logic       vdlc;               // [7]   VDLC (FSP-banked)
    logic [6:0] vref_dq_l;          // [6:0] VREF(DQ[7:0]) (FSP-banked)
  } mr14_t;

  // MR15: VREF(DQ[15:8]) Setting (Access: RW)
  typedef struct packed {
    logic       rsvd_7;             // [7]   RFU
    logic [6:0] vref_dq_u;          // [6:0] VREF(DQ[15:8]) (FSP-banked)
  } mr15_t;

  // MR16: FSP-OP, FSP-WR, CBT & VRCG (Access: RW)
  typedef struct packed {
    logic       cbt_phase;          // [7]   CBT-Phase
    logic       vrcg;               // [6]   VRCG
    logic [1:0] cbt;                // [5:4] CBT
    logic [1:0] fsp_op;             // [3:2] FSP-OP
    logic [1:0] fsp_wr;             // [1:0] FSP-WR
  } mr16_t;

  // MR17: SOC ODT & CA/CS/CK/x8 ODTD (Access: RW)
  typedef struct packed {
    logic       x8_odtd_u;          // [7]   x8 ODTD Upper
    logic       x8_odtd_l;          // [6]   x8 ODTD Lower
    logic       odtd_ca;            // [5]   ODTD-CA (FSP-banked)
    logic       odtd_cs;            // [4]   ODTD-CS (FSP-banked)
    logic       odtd_ck;            // [3]   ODTD-CK (FSP-banked)
    logic [2:0] soc_odt;            // [2:0] SOC ODT (FSP-banked)
  } mr17_t;

  // MR18: WCK ODT, Frequency Mode & CKR (Access: WO)
  typedef struct packed {
    logic       ckr;                // [7]   CKR (FSP-banked)
    logic       wck2ck_leveling;    // [6]   WCK2CK Leveling
    logic       rsvd_5;             // [5]   RFU
    logic       wck_on;             // [4]   WCK ON (FSP-banked)
    logic       wck_fm;             // [3]   WCK_FM (FSP-banked)
    logic [2:0] wck_odt;            // [2:0] WCK ODT (FSP-banked)
  } mr18_t;

  // MR19: DVFSC, DVFSQ & WCK2DQ OSC FM (Access: RW)
  typedef struct packed {
    logic [1:0] rsvd_7_6;           // [7:6] RFU
    logic       wck2dq_osc_fm_sup;  // [5]   WCK2DQ OSC FM support (RO)
    logic       wck2dq_osc_fm;      // [4]   WCK2DQ OSC FM (FSP-banked)
    logic [1:0] dvfsq;              // [3:2] DVFSQ (FSP-banked)
    logic [1:0] dvfsc;              // [1:0] DVFSC (FSP-banked)
  } mr19_t;

  // MR20: RDQS, WCK Mode & Read Calibration Mode (Access: WO)
  typedef struct packed {
    logic       rdc_dq_mode;        // [7]   RDC DQ Mode
    logic       rdc_dmi_mode;       // [6]   RDC DMI Mode
    logic       mrwdu;              // [5]   MRWDU
    logic       mrwdl;              // [4]   MRWDL
    logic [1:0] wck_mode;           // [3:2] WCK Mode (FSP-banked)
    logic [1:0] rdqs;               // [1:0] RDQS (FSP-banked)
  } mr20_t;

  // MR21: Write/Read Data Copy & ODT-CSFS (Access: RW)
  typedef struct packed {
    logic       wxs;                // [7]   WXS
    logic       wxfe;               // [6]   WXFE
    logic       rdcfe;              // [5]   RDCFE
    logic       wdcfe;              // [4]   WDCFE
    logic       odt_csfs;           // [3]   ODT-CSFS
    logic       wxfs;               // [2]   WXFS
    logic       rdcfs;              // [1]   RDCFS
    logic       wdcfs;              // [0]   WDCFS
  } mr21_t;

  // MR22: Read & Write Link ECC (Access: WO)
  typedef struct packed {
    logic [1:0] recc;               // [7:6] RECC (FSP-banked)
    logic [1:0] wecc;               // [5:4] WECC (FSP-banked)
    logic [3:0] rsvd_3_0;           // [3:0] RFU
  } mr22_t;

  // MR23: PASR Segment Mask (Access: WO)
  typedef struct packed {
    logic [7:0] pasr_seg_mask;      // [7:0] PASR Segment Mask
  } mr23_t;

  // MR24: DFE Support & Quantity (Access: RW)
  typedef struct packed {
    logic       dfes;               // [7]   DFE Support (RO)
    logic [2:0] dfequ;              // [6:4] DFE Quantity for Upper Byte (FSP-banked)
    logic       rsvd_3;             // [3]   RFU
    logic [2:0] dfeql;              // [2:0] DFE Quantity for Lower Byte (FSP-banked)
  } mr24_t;

  // MR25: Optimized Refresh, PARC & CA/CK Term (Access: WO)
  typedef struct packed {
    logic       opt_refresh_mode;   // [7]   Optimized Refresh Mode
    logic       parc;               // [6]   PARC
    logic       ca_inputs_term;     // [5]   CA Inputs TERM
    logic       ck_pair_term;       // [4]   CK Pair TERM
    logic [3:0] rsvd_3_0;           // [3:0] RFU
  } mr25_t;

  // MR26: Duty Cycle Monitor (DCM) & RDQSTF (Access: RW)
  typedef struct packed {
    logic       rdqstfe;            // [7]   RDQSTFE
    logic       rdqstfs;            // [6]   RDQSTFS (RO)
    logic       dcmu1;              // [5]   DCMU1 (RO)
    logic       dcmu0;              // [4]   DCMU0 (RO)
    logic       dcml1;              // [3]   DCML1 (RO)
    logic       dcml0;              // [2]   DCML0 (RO)
    logic       dcm_flip;           // [1]   DCM Flip
    logic       dcm_start_stop;     // [0]   DCM Start/Stop
  } mr26_t;

  // MR27: Refresh Management (RFM) Status (Access: RO)
  typedef struct packed {
    logic [1:0] raamult;            // [7:6] RAAMULT
    logic [4:0] raaimt;             // [5:1] RAAIMT
    logic       rfm;                // [0]   RFM Required Flag
  } mr27_t;

  // MR28: ZQ Calibration Control (Access: WO)
  typedef struct packed {
    logic [1:0] rsvd_7_6;           // [7:6] RFU
    logic       zq_mode;            // [5]   ZQ Mode
    logic       rsvd_4;             // [4]   RFU
    logic [1:0] zq_interval;        // [3:2] ZQ Interval
    logic       zq_stop;            // [1]   ZQ Stop
    logic       zq_reset;           // [0]   ZQ Reset
  } mr28_t;

  // MR29: PPR Resource Bank 0 - Bank 7 (Access: RO)
  typedef struct packed {
    logic       ppr_res_bank7;      // [7]   PPR Resource Bank7
    logic       ppr_res_bank6;      // [6]   PPR Resource Bank6
    logic       ppr_res_bank5;      // [5]   PPR Resource Bank5
    logic       ppr_res_bank4;      // [4]   PPR Resource Bank4
    logic       ppr_res_bank3;      // [3]   PPR Resource Bank3
    logic       ppr_res_bank2;      // [2]   PPR Resource Bank2
    logic       ppr_res_bank1;      // [1]   PPR Resource Bank1
    logic       ppr_res_bank0;      // [0]   PPR Resource Bank0
  } mr29_t;

  // MR30: WCK Duty Cycle Adjuster (DCA) (Access: WO)
  typedef struct packed {
    logic [3:0] dca_upper;          // [7:4] DCA for Upper byte (FSP-banked)
    logic [3:0] dca_lower;          // [3:0] DCA for Lower byte (FSP-banked)
  } mr30_t;

  // MR31: Lower-Byte Per-Bit Control for DQ Calibration (Access: WO)
  typedef struct packed {
    logic [7:0] dq_cal_lower_ctrl;  // [7:0] Lower-Byte per-bit control Register
  } mr31_t;

  // MR32: Upper-Byte Per-Bit Control for DQ Calibration (Access: WO)
  typedef struct packed {
    logic [7:0] dq_cal_upper_ctrl;  // [7:0] Upper-Byte per-bit control Register
  } mr32_t;

  // MR33: DQ Calibration Pattern A (Access: WO)
  typedef struct packed {
    logic [7:0] dq_cal_pat_a;       // [7:0] DQ Calibration Pattern A
  } mr33_t;

  // MR34: DQ Calibration Pattern B (Access: WO)
  typedef struct packed {
    logic [7:0] dq_cal_pat_b;       // [7:0] DQ Calibration Pattern B
  } mr34_t;

  // MR35: WCK2DQI Oscillator Count - LSB (Access: RO)
  typedef struct packed {
    logic [7:0] wck2dqi_osc_lsb;    // [7:0] WCK2DQI Oscillator Count - LSB
  } mr35_t;

  // MR36: WCK2DQI Oscillator Count - MSB (Access: RO)
  typedef struct packed {
    logic [7:0] wck2dqi_osc_msb;    // [7:0] WCK2DQI Oscillator Count - MSB
  } mr36_t;

  // MR37: WCK2DQI Interval Timer Run Time Setting (Access: RW)
  typedef struct packed {
    logic [7:0] wck2dqi_timer_rt;   // [7:0] WCK2DQI interval timer run time
  } mr37_t;

  // MR38: WCK2DQO Oscillator Count - LSB (Access: RO)
  typedef struct packed {
    logic [7:0] wck2dqo_osc_lsb;    // [7:0] WCK2DQO Oscillator Count - LSB
  } mr38_t;

  // MR39: WCK2DQO Oscillator Count - MSB (Access: RO)
  typedef struct packed {
    logic [7:0] wck2dqo_osc_msb;    // [7:0] WCK2DQO Oscillator Count - MSB
  } mr39_t;

  // MR40: WCK2DQO Interval Timer Run Time Setting (Access: RW)
  typedef struct packed {
    logic [7:0] wck2dqo_timer_rt;   // [7:0] WCK2DQO interval timer run time
  } mr40_t;

  // MR41: NT DQ ODT & PPRE (Access: WO)
  typedef struct packed {
    logic [2:0] nt_dq_odt;          // [7:5] NT DQ ODT (FSP-banked)
    logic       ppre;               // [4]   PPRE
    logic [3:0] rsvd_3_0;           // [3:0] RFU
  } mr41_t;

  // MR42: PPR KEY Protection (Access: WO)
  typedef struct packed {
    logic [7:0] ppr_key_prot;       // [7:0] PPR KEY Protection
  } mr42_t;

  // MR43: Link ECC DBE Flag, SBEC Rule & SBE Count (Access: RO)
  typedef struct packed {
    logic       dbe_flag;           // [7]   DBE_flag
    logic       sbec_rule;          // [6]   SBEC_Rule
    logic [5:0] sbe_count;          // [5:0] SBE_count
  } mr43_t;

  // MR44: Data ECC Syndrome (Access: RO)
  typedef struct packed {
    logic [7:0] data_ecc_syndrome;  // [7:0] Data ECC Syndrome
  } mr44_t;

  // MR45: Data/DMI ECC Syndrome & Error Byte Lane (Access: RO)
  typedef struct packed {
    logic       data_ecc_syn_bit8;  // [7]   Data ECC Syndrome MSB
    logic       error_byte_lane;    // [6]   Error Byte Lane
    logic [5:0] dmi_ecc_syndrome;   // [5:0] DMI ECC Syndrome
  } mr45_t;

  // MR46: FIFO RDQS Training, RDQS Toggle & Enhanced RDQS (Access: WO)
  typedef struct packed {
    logic [4:0] rsvd_7_3;           // [7:3] RFU
    logic       fifo_rdqs_train;    // [2]   FIFO RDQS Training
    logic       rdqs_toggle;        // [1]   RDQS Toggle
    logic       enhanced_rdqs;      // [0]   Enhanced RDQS
  } mr46_t;

  // MR47: Serial ID-1 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_1;        // [7:0] Serial ID-1
  } mr47_t;

  // MR48: Serial ID-2 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_2;        // [7:0] Serial ID-2
  } mr48_t;

  // MR49: Serial ID-3 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_3;        // [7:0] Serial ID-3
  } mr49_t;

  // MR50: Serial ID-4 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_4;        // [7:0] Serial ID-4
  } mr50_t;

  // MR51: Serial ID-5 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_5;        // [7:0] Serial ID-5
  } mr51_t;

  // MR52: Serial ID-6 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_6;        // [7:0] Serial ID-6
  } mr52_t;

  // MR53: Serial ID-7 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_7;        // [7:0] Serial ID-7
  } mr53_t;

  // MR54: Serial ID-8 (Access: RO)
  typedef struct packed {
    logic [7:0] serial_id_8;        // [7:0] Serial ID-8
  } mr54_t;

  // MR56: Valid 0 or 1 Test Register (Access: WO)
  typedef struct packed {
    logic [7:0] valid_0_or_1;       // [7:0] Valid 0 or 1
  } mr56_t;

  // MR57: Adaptive Refresh Management (ARFM) Control (Access: RW)
  typedef struct packed {
    logic [1:0] arfm;               // [7:6] ARFM
    logic [1:0] rfmsbc;             // [5:4] RFMSBC
    logic [1:0] rfmsb;              // [3:2] RFMSB
    logic [1:0] raadec;             // [1:0] RAADEC
  } mr57_t;

  // ===========================================================================
  // 3. Default Power-Up / Reset Values
  // ===========================================================================
  localparam logic [7:0] MR_RST_MR0  = 8'h00;
  localparam logic [7:0] MR_RST_MR1  = 8'h00;
  localparam logic [7:0] MR_RST_MR2  = 8'h00;
  localparam logic [7:0] MR_RST_MR3  = 8'h11;
  localparam logic [7:0] MR_RST_MR4  = 8'h03;
  localparam logic [7:0] MR_RST_MR5  = 8'hFF;
  localparam logic [7:0] MR_RST_MR6  = 8'h00;
  localparam logic [7:0] MR_RST_MR7  = 8'h00;
  localparam logic [7:0] MR_RST_MR8  = 8'h18; // x16, 16Gb, Type 00b (LPDDR5)
  localparam logic [7:0] MR_RST_MR9  = 8'h00;
  localparam logic [7:0] MR_RST_MR10 = 8'h00;
  localparam logic [7:0] MR_RST_MR11 = 8'h00;
  localparam logic [7:0] MR_RST_MR12 = 8'h5D;
  localparam logic [7:0] MR_RST_MR13 = 8'h00;
  localparam logic [7:0] MR_RST_MR14 = 8'h5D;
  localparam logic [7:0] MR_RST_MR15 = 8'h5D;
  localparam logic [7:0] MR_RST_MR16 = 8'h00;
  localparam logic [7:0] MR_RST_MR17 = 8'h00;
  localparam logic [7:0] MR_RST_MR18 = 8'h00;
  localparam logic [7:0] MR_RST_MR19 = 8'h00;
  localparam logic [7:0] MR_RST_MR20 = 8'h00;
  localparam logic [7:0] MR_RST_MR21 = 8'h00;
  localparam logic [7:0] MR_RST_MR22 = 8'h00;
  localparam logic [7:0] MR_RST_MR23 = 8'h00;
  localparam logic [7:0] MR_RST_MR24 = 8'h00;
  localparam logic [7:0] MR_RST_MR25 = 8'h00;
  localparam logic [7:0] MR_RST_MR26 = 8'h00;
  localparam logic [7:0] MR_RST_MR27 = 8'h00;
  localparam logic [7:0] MR_RST_MR28 = 8'h00;
  localparam logic [7:0] MR_RST_MR29 = 8'hFF;
  localparam logic [7:0] MR_RST_MR30 = 8'h00;
  localparam logic [7:0] MR_RST_MR31 = 8'h00;
  localparam logic [7:0] MR_RST_MR32 = 8'h00;
  localparam logic [7:0] MR_RST_MR33 = 8'h55;
  localparam logic [7:0] MR_RST_MR34 = 8'hAA;
  localparam logic [7:0] MR_RST_MR35 = 8'h00;
  localparam logic [7:0] MR_RST_MR36 = 8'h00;
  localparam logic [7:0] MR_RST_MR37 = 8'h00;
  localparam logic [7:0] MR_RST_MR38 = 8'h00;
  localparam logic [7:0] MR_RST_MR39 = 8'h00;
  localparam logic [7:0] MR_RST_MR40 = 8'h00;
  localparam logic [7:0] MR_RST_MR41 = 8'h00;
  localparam logic [7:0] MR_RST_MR42 = 8'h00;
  localparam logic [7:0] MR_RST_MR43 = 8'h00;
  localparam logic [7:0] MR_RST_MR44 = 8'h00;
  localparam logic [7:0] MR_RST_MR45 = 8'h00;
  localparam logic [7:0] MR_RST_MR46 = 8'h00;
  localparam logic [7:0] MR_RST_MR47 = 8'h00;
  localparam logic [7:0] MR_RST_MR48 = 8'h00;
  localparam logic [7:0] MR_RST_MR49 = 8'h00;
  localparam logic [7:0] MR_RST_MR50 = 8'h00;
  localparam logic [7:0] MR_RST_MR51 = 8'h00;
  localparam logic [7:0] MR_RST_MR52 = 8'h00;
  localparam logic [7:0] MR_RST_MR53 = 8'h00;
  localparam logic [7:0] MR_RST_MR54 = 8'h00;
  localparam logic [7:0] MR_RST_MR56 = 8'h00;
  localparam logic [7:0] MR_RST_MR57 = 8'h00;

endpackage : lpddr5_mr_pkg
`endif
