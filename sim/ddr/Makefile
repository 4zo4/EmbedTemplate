
DDRSIM_DIR := $(abspath $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST)))))
PROJECT_ROOT := $(abspath $(DDRSIM_DIR)/../..)
COMMON_DIR := $(PROJECT_ROOT)/common
COMMON_INC_DIR := $(COMMON_DIR)/include
COMMON_SRC_DIR := $(COMMON_DIR)/src
LOG_DIR := $(PROJECT_ROOT)/logs
SIM_DIR := $(abspath $(DDRSIM_DIR)/..)

TARGET = dram_sim
BUILD_DIR = $(PROJECT_ROOT)/build/$(TARGET)/build

VERILATOR = verilator
NUM_THREADS = 1
TOP_MODULE = $(TARGET)
ENABLE_TEST ?= $(if $(filter test,$(MAKECMDGOALS)),1,0)
ENABLE_TRACE ?= $(if $(filter trace,$(MAKECMDGOALS)),1,0)
ENABLE_DEBUG ?= $(if $(filter debug,$(MAKECMDGOALS)),1,0)
WAVEFORM_NAME ?= $(TARGET)

LITEDRAM_GEN ?= litedram_gen
LITEDRAM_YAML ?= $(PROJECT_ROOT)/tools/sim/litedram/litedram_ddr4_sim.yml
LITEDRAM_NAME ?= $(TARGET)
LITEDRAM_GEN_DIR := $(PROJECT_ROOT)/build/$(TARGET)
LITEDRAM_RTL = $(LITEDRAM_GEN_DIR)/gateware/$(LITEDRAM_NAME).v
HDL_SOURCES = $(LITEDRAM_RTL)

CPP_SOURCES = \
	$(DDRSIM_DIR)/ddr_cosim.cpp \
	$(DDRSIM_DIR)/ddr_phy_training.cpp \
	$(SIM_DIR)/common/log_infra.cpp \
	$(COMMON_SRC_DIR)/cli/cli_common.c \
	$(COMMON_SRC_DIR)/lib/libc/posix_time.c \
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

NFLAGS = -Wno-WIDTHTRUNC -Wno-WIDTHEXPAND -Wno-CASEX -Wno-CASEINCOMPLETE -Wno-COMBDLY -Wno-UNOPTFLAT --no-timing -Wno-fatal
DFLAGS = --converge-limit 2000 --x-assign unique --x-initial unique -DVL_DEBUG
OFLAGS ?= $(if $(filter 1,$(ENABLE_DEBUG)),-g -O0,-O3)

VFLAGS = $(strip -I$(LITEDRAM_GEN_DIR)/gateware $(NFLAGS))
CFLAGS = $(strip -fPIC $(OFLAGS) $(INC_FLAGS))
LDFLAGS = -lpthread

ifeq ($(ENABLE_DEBUG),1)
    VFLAGS += $(DFLAGS)
endif

ifeq ($(ENABLE_TRACE),1)
    VFLAGS += --trace --trace-structs
    CFLAGS += -DENABLE_TRACE=1 -DWAVEFORM_NAME=$(WAVEFORM_NAME) -DLOG_DIR=$(LOG_DIR)
endif

ifeq ($(ENABLE_TEST),1)
    CPP_SOURCES += $(TEST_CPP_SOURCES)
    CFLAGS += -DENABLE_TEST=1
endif

TARGET_PATH := $(BUILD_DIR)/$(TARGET)
BUILD_FLAGS_FILE := $(BUILD_DIR)/.build_flags
CUR_BUILD_FLAGS := TRACE=$(ENABLE_TRACE) TEST=$(ENABLE_TEST) DEBUG=$(ENABLE_DEBUG) WAVE=$(WAVEFORM_NAME)
OLD_BUILD_FLAGS := $(shell cat $(BUILD_FLAGS_FILE) 2>/dev/null)

ifneq ($(CUR_BUILD_FLAGS),$(OLD_BUILD_FLAGS))
.PHONY: $(TARGET_PATH)
endif

all: $(TARGET_PATH)

gen: $(LITEDRAM_RTL)

debug trace: $(TARGET_PATH)
	@:

test: $(TARGET_PATH)
	@echo "Running DDR Simulation Test..."
	@$(TARGET_PATH) -w 2>&1 | tee $(LOG_DIR)/ddr_sim_test.log

$(LITEDRAM_RTL): $(LITEDRAM_YAML)
	@mkdir -p $(LITEDRAM_GEN_DIR)
	$(LITEDRAM_GEN) $(LITEDRAM_YAML) \
		--sim \
		--name $(LITEDRAM_NAME) \
		--output-dir $(LITEDRAM_GEN_DIR) \
		--csr-csv $(LITEDRAM_GEN_DIR)/csr.csv

$(TARGET_PATH): $(HDL_SOURCES) $(CPP_SOURCES)
ifneq ($(CUR_BUILD_FLAGS),$(OLD_BUILD_FLAGS))
	@$(MAKE) clean_obj
endif
	$(VERILATOR) -cc --exe -j 24 \
		--top-module $(TOP_MODULE) \
		$(HDL_SOURCES) \
		$(CPP_SOURCES) \
		$(COSIM_CPP_SOURCES) \
		$(INC_FLAGS) \
		--threads $(NUM_THREADS) \
		--Mdir $(BUILD_DIR) \
		$(VFLAGS) \
		-CFLAGS "$(CFLAGS)" \
		-LDFLAGS "$(strip $(LDFLAGS))" \
		-o $(TARGET) \
		--build 2>&1 | tr -s ' '
	@echo "$(CUR_BUILD_FLAGS)" > $(BUILD_FLAGS_FILE)

wave:
	gtkwave $(WAVEFORM_NAME).vcd &

clean_obj:
	@echo "Cleaning build artifacts..."
	@rm -rf $(BUILD_DIR)

clean: clean_obj
	@echo "Cleaning generated LiteDRAM RTL..."
	@rm -rf $(LITEDRAM_GEN_DIR)

.PHONY: all gen trace clean clean_obj wave debug
