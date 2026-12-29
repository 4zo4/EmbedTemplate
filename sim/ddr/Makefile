DDRSIM_DIR := $(abspath $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST)))))
PROJECT_ROOT := $(abspath $(DDRSIM_DIR)/../..)
COMMON_DIR := $(PROJECT_ROOT)/common
COMMON_INC_DIR := $(COMMON_DIR)/include
COMMON_SRC_DIR := $(COMMON_DIR)/src
LOG_DIR := $(PROJECT_ROOT)/logs
SIM_DIR := $(abspath $(DDRSIM_DIR)/..)
COMMON_SIM_DIR := $(SIM_DIR)/common
DDRSIM_HDL_DIR := $(DDRSIM_DIR)/hdl

TARGET = ddr_sim
LPDDR5_PHY_TARGET = lpddr5_phy
BUILD_DIR = $(PROJECT_ROOT)/build/$(TARGET)/build
PHY_BUILD_DIR := $(PROJECT_ROOT)/build/$(TARGET)/phy_build

VERILATOR = verilator
NUM_THREADS = 1
TOP_MODULE = $(TARGET)
LPDDR5_PHY_TOP_MODULE = $(LPDDR5_PHY_TARGET)
ENABLE_TEST ?= $(if $(filter test,$(MAKECMDGOALS)),1,0)
ENABLE_TRACE ?= $(if $(filter trace,$(MAKECMDGOALS)),1,0)
ENABLE_DEBUG ?= $(if $(filter debug,$(MAKECMDGOALS)),1,0)

WAVEFORM_NAME ?= $(TARGET)
TRACE_DDR4_CH ?= 0
PHY_WAVEFORM_NAME ?= $(LPDDR5_PHY_TARGET)
TRACE_LPDDR5_CH ?= 0

LITEDRAM_GEN ?= litedram_gen
LITEDRAM_YAML ?= $(PROJECT_ROOT)/tools/sim/litedram/litedram_ddr4_sim.yml
LITEDRAM_NAME ?= $(TARGET)
LITEDRAM_GEN_DIR := $(PROJECT_ROOT)/build/$(TARGET)
LITEDRAM_HDL = $(LITEDRAM_GEN_DIR)/gateware/$(LITEDRAM_NAME).v # integrated LiteDRAM HDLs for DDR4 Memory Controller and PHY

IBISAMI_DIR ?= $(PROJECT_ROOT)/third_party/lib/ibisami
IMPULSE_GEN := $(DDRSIM_DIR)/gen_ddr_impulse.py
IMPULSE_CSVS := $(DDRSIM_DIR)/ddr4_channel_impulse.csv $(DDRSIM_DIR)/lpddr5_channel_impulse.csv

# Process corner profile (1=TT, 2=FF, 3=SS, 4=SF, 5=FS)
EYE_DDR4_CH ?= 0
EYE_DDR4_CORNER ?= 2
EYE_LPDDR5_CH ?= 0 # Relative LPDDR5 channel offset
EYE_LPDDR5_CORNER ?= 3

PLOT_EYE_GEN := $(DDRSIM_DIR)/plot_eye_heatmap.py
EYE_CSVS := $(wildcard $(LOG_DIR)/*_eye_heatmap.csv)
EYE_PNGS := $(EYE_CSVS:.csv=.png)

# Rotate log file before redirecting output: $(call setup_log_file,<file_path>,[max_backups])
define setup_log_file
	@mkdir -p $(dir $(1))
	@rm -f $(1).$(or $(2),2)
	@for i in $$(seq $$(($(or $(2),2) - 1)) -1 1); do \
		[ -f $(1).$$i ] && mv $(1).$$i $(1).$$((i + 1)) || true; \
	done
	@[ -s $(1) ] && mv $(1) $(1).1 || true
endef

# --- HDL Sources ---
# Custom LPDDR5 PHY HDL sources
LPDDR5_PHY_HDL_SOURCES = \
	$(DDRSIM_HDL_DIR)/lpddr5_dram_model.sv \
	$(DDRSIM_HDL_DIR)/lpddr5_mr_file.sv \
	$(DDRSIM_HDL_DIR)/lpddr5_mr_pkg.sv \
	$(DDRSIM_HDL_DIR)/lpddr5_phy.sv

# --- C++ Sources ---
CPP_SOURCES = \
	$(DDRSIM_DIR)/ddr_cosim.cpp \
	$(DDRSIM_DIR)/ddr_ami_channel.cpp \
	$(DDRSIM_DIR)/ddr4_phy_training.cpp \
	$(DDRSIM_DIR)/ddr4_phy_training_if.cpp \
	$(DDRSIM_DIR)/lpddr5_phy_training.cpp \
	$(DDRSIM_DIR)/lpddr5_phy_training_if.cpp \
	$(COMMON_SIM_DIR)/log_infra.cpp \
	$(COMMON_SRC_DIR)/lib/libc/posix_time.c \
	$(COMMON_SRC_DIR)/sim/ddr/ddr_sim_config.c \
	$(COMMON_SRC_DIR)/diagnostic/logging/log_str.c

TEST_CPP_SOURCES = \
	$(DDRSIM_DIR)/ddr_cosim_test_driver.cpp

INC_FLAGS = \
	-I$(COMMON_INC_DIR) \
	-I$(COMMON_INC_DIR)/sim/ddr \
	-I$(COMMON_INC_DIR)/diagnostic/logging \
	-I$(PROJECT_ROOT)/sim/ddr \
	-I$(LITEDRAM_GEN_DIR)/software/include \
	-I$(LITEDRAM_GEN_DIR)/gateware

# NFLAGS - Normal Flags
# DFLAGS - Debug Flags
# VFLAGS - Verilation Flags
# OFLAGS - Optimization Flags
# CFLAGS - Compilation Flags
# LDFLAGS - Linker Flags
NFLAGS = -Wno-WIDTHTRUNC -Wno-WIDTHEXPAND -Wno-CASEX -Wno-CASEINCOMPLETE -Wno-COMBDLY -Wno-UNOPTFLAT --no-timing -Wno-fatal
DFLAGS = --converge-limit 2000 --x-assign unique --x-initial unique -DVL_DEBUG
OFLAGS ?= $(if $(filter 1,$(ENABLE_DEBUG)),-g -O0,-O3)

VFLAGS := $(NFLAGS)
PHY_VFLAGS = $(strip -I$(DDRSIM_HDL_DIR) $(NFLAGS))
CFLAGS = $(strip -fPIC -ffunction-sections -fdata-sections $(OFLAGS) $(INC_FLAGS) -I$(PHY_BUILD_DIR) \
              -DLOG_DIR=$(LOG_DIR) -DDDRSIM_DIR=$(DDRSIM_DIR) -DIBISAMI_DIR=$(IBISAMI_DIR)) \
			  -DEYE_DDR4_CH=$(EYE_DDR4_CH) -DEYE_DDR4_CORNER=$(EYE_DDR4_CORNER) \
              -DEYE_LPDDR5_CH=$(EYE_LPDDR5_CH) -DEYE_LPDDR5_CORNER=$(EYE_LPDDR5_CORNER)
LDFLAGS = -Wl,--gc-sections -lpthread -ldl

ifeq ($(ENABLE_DEBUG),1)
    VFLAGS += $(DFLAGS)
endif

ifeq ($(ENABLE_TRACE),1)
    VFLAGS += --trace --trace-structs
    CFLAGS += -DENABLE_TRACE=1 \
              -DTRACE_DDR4_CH=$(TRACE_DDR4_CH) \
              -DTRACE_LPDDR5_CH=$(TRACE_LPDDR5_CH) \
              -DWAVEFORM_NAME=$(WAVEFORM_NAME) \
              -DPHY_WAVEFORM_NAME=$(PHY_WAVEFORM_NAME)
endif

ifeq ($(ENABLE_TEST),1)
	CPP_SOURCES := $(filter-out $(DDRSIM_DIR)/ddr_cosim.cpp,$(CPP_SOURCES))
    CPP_SOURCES += $(TEST_CPP_SOURCES)
    CFLAGS += -DENABLE_TEST=1
endif

VFLAGS := $(strip -I$(LITEDRAM_GEN_DIR)/gateware $(VFLAGS))
PHY_VFLAGS := $(strip -I$(DDRSIM_HDL_DIR) $(VFLAGS))

TARGET_PATH := $(BUILD_DIR)/$(TARGET)
PHY_LIB := $(PHY_BUILD_DIR)/V$(LPDDR5_PHY_TARGET)__ALL.a
BUILD_FLAGS_FILE := $(BUILD_DIR)/.build_flags
CUR_BUILD_FLAGS := TRACE=$(ENABLE_TRACE) TEST=$(ENABLE_TEST) DEBUG=$(ENABLE_DEBUG) \
	WAVE=$(WAVEFORM_NAME) PHY_WAVE=$(PHY_WAVEFORM_NAME) \
	TRACE_DDR4_CH=$(TRACE_DDR4_CH) TRACE_LPDDR5_CH=$(TRACE_LPDDR5_CH) \
	EYE_DDR4_CH=$(EYE_DDR4_CH) EYE_DDR4_CORNER=$(EYE_DDR4_CORNER) \
	EYE_LPDDR5_CH=$(EYE_LPDDR5_CH) EYE_LPDDR5_CORNER=$(EYE_LPDDR5_CORNER)
OLD_BUILD_FLAGS := $(shell cat $(BUILD_FLAGS_FILE) 2>/dev/null)

$(IMPULSE_CSVS): $(IMPULSE_GEN)
	@cd $(DDRSIM_DIR) && $(IMPULSE_GEN)

ifneq ($(CUR_BUILD_FLAGS),$(OLD_BUILD_FLAGS))
.PHONY: $(TARGET_PATH)
endif

all: $(TARGET_PATH)

gen: $(LITEDRAM_HDL)

debug trace: $(TARGET_PATH)
	@:

$(LPDDR5_EYE_CSV):
	@$(MAKE) test

test: $(TARGET_PATH)
	@echo "Running DDR Simulation Test..."
	$(call setup_log_file,$(LOG_DIR)/ddr_sim_test.log,2)
	@$(TARGET_PATH) 2>&1 | tee -a $(LOG_DIR)/ddr_sim_test.log

$(LITEDRAM_HDL): $(LITEDRAM_YAML)
	@mkdir -p $(LITEDRAM_GEN_DIR)
	$(LITEDRAM_GEN) $(LITEDRAM_YAML) \
		--sim \
		--name $(LITEDRAM_NAME) \
		--output-dir $(LITEDRAM_GEN_DIR) \
		--csr-csv $(LITEDRAM_GEN_DIR)/csr.csv
	@sed -i -E 's/(por_count\s*<=\s*[0-9]+'\''d)6553[56]/\164/g; s/(por_count\s*<=\s*[0-9]+'\''h)[fF]{4}/\140/g' $(LITEDRAM_HDL)

$(PHY_LIB): $(LPDDR5_PHY_HDL_SOURCES)
	$(VERILATOR) -cc -j 24 \
		--top-module $(LPDDR5_PHY_TOP_MODULE) \
		$(LPDDR5_PHY_HDL_SOURCES) \
		--threads $(NUM_THREADS) \
		--Mdir $(PHY_BUILD_DIR) \
		$(PHY_VFLAGS) \
		-CFLAGS "$(CFLAGS)" \
		--build 2>&1 | tr -s ' '

$(TARGET_PATH): $(LITEDRAM_HDL) $(PHY_LIB) $(CPP_SOURCES) $(IMPULSE_CSVS)
ifneq ($(CUR_BUILD_FLAGS),$(OLD_BUILD_FLAGS))
	@$(MAKE) clean_obj
endif
	$(VERILATOR) -cc --exe -j $(shell nproc) \
		--top-module $(TOP_MODULE) \
		$(LITEDRAM_HDL) \
		$(CPP_SOURCES) \
		$(PHY_LIB) \
		$(INC_FLAGS) \
		--threads $(NUM_THREADS) \
		--Mdir $(BUILD_DIR) \
		$(VFLAGS) \
		-CFLAGS "$(CFLAGS)" \
		-LDFLAGS "$(strip $(LDFLAGS) $(PHY_LIB))" \
		-o $(TARGET) \
		--build 2>&1 | tr -s ' '
	@echo "$(CUR_BUILD_FLAGS)" > $(BUILD_FLAGS_FILE)

$(LOG_DIR)/%_eye_heatmap.png: $(LOG_DIR)/%_eye_heatmap.csv $(PLOT_EYE_GEN)
	@python3 $(PLOT_EYE_GEN) -i $< -o $@

plot:
ifeq ($(EYE_CSVS),)
	@$(MAKE) test
	@$(MAKE) plot
else
	@$(MAKE) $(EYE_PNGS)
endif

wave:
	gtkwave $(WAVEFORM_NAME).vcd &

clean_obj:
	@echo "Cleaning build artifacts..."
	@rm -rf $(BUILD_DIR)

clean: clean_obj
	@echo "Cleaning generated LiteDRAM RTL..."
	@rm -rf $(LITEDRAM_GEN_DIR)
	@echo "Cleaning impulse csv..."
	@rm -f $(IMPULSE_CSVS)

.PHONY: all gen trace clean clean_obj wave debug plot
