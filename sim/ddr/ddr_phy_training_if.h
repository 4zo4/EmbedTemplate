#pragma once

#define EVT_DDR_START_TRAIN (1U << 0) // start DDR training event
#define EVT_DDR_CTRL_UPDATE (1U << 1) // DDR control update event
#define EVT_DDR_CFG_UPDATE (1U << 2)  // DDR configuration update event

void init_axi(int ch);
void init_lpddr5_top();
void close_ddr4_top();
void close_lpddr5_top();
void config_ddr4_impairments(uint32_t config);
void config_lpddr5_impairments(int chl, uint32_t config);
void setup_log_file(const char *file_path_str, int max_backups = 2);
int  dispatch_to_ddr4(DdrMbox *mbox, int ch, uint32_t event_notify);
int  dispatch_to_lpddr5(DdrMbox *mbox, int ch, uint32_t event_notify);
int  dispatch_to_lpddr5_mode_register(int ch, uint32_t mr_addr, uint32_t *val, bool is_write);

void     axiWriteLiteDram(int ch, uint32_t offset, uint64_t val, uint32_t size);
uint64_t axiReadLiteDram(int ch, uint32_t offset, uint32_t size);
uint64_t impair_ddr_channel(int ch, uint32_t addr, uint64_t data);
uint64_t impair_ddr4_channel(uint64_t addr, uint64_t data);
uint64_t impair_lpddr5_channel(int ch, uint64_t addr, uint64_t data);

std::string get_vcd_path(const char *waveform_name);

extern void (*sim_step[2])(uint32_t);
