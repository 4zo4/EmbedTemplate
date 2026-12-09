#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <glob.h>
#include <string>
#include <iostream>
#include <filesystem>

#include "verilated.h"           // Core Verilator definitions
#include "verilated_vcd_c.h"     // For .vcd waveform generation
#include "Vdram_sim.h"           // Top-level class for sim_top.sv
#include "Vdram_sim___024root.h" // Access to root scope (required for public signals)

#include "system.h" // From LiteDram for cdelay()

#define DDR_SIM_HOST
#include "ddr_sim.h"
#include "ddr_phy_training_if.h"
#include "log.h"
#include "log_marker.h"
#include "utils.h"

extern "C" {
#include "generated/csr.h"
#include "generated/sdram_phy.h"
}

#undef ENABLE_DEBUG
#undef ENABLE_SEFETY_CHECK

// Logging Macros for Simulation specific System-Level Messages
#define LOG_SIM_CRITICAL(...) LOG_ENTITY_CRITICAL(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_ERROR(...) LOG_ENTITY_ERROR(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_WARNING(...) LOG_ENTITY_WARNING(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_INFO(...) LOG_ENTITY_INFO(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_DEBUG(...) LOG_ENTITY_DEBUG(ID_SYS(ENT_SIM), __VA_ARGS__)

void init_lpddr5_top();
int  dispatch_to_ddr4(int mem_type, DdrMbox &mbox);
int  dispatch_to_lpddr5(int mem_type, DdrMbox &mbox, uint32_t event_notify);

Vdram_sim                   *top = nullptr;
static VerilatedVcdC        *tfp = nullptr;
static vluint64_t            sim_time = 0;
static volatile sig_atomic_t terminated = 0;

static inline void topEval()
{
    top->eval();
#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    if (tfp)
        tfp->dump(sim_time);
#endif
    sim_time += 5;
}

std::string get_vcd_path(const char *waveform_name = STR(WAVEFORM_NAME))
{
    std::string filename = std::string(waveform_name) + ".vcd";
#ifdef LOG_DIR
    std::filesystem::path dir(STR(LOG_DIR));
    std::error_code       ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / filename).string();
#else
    return filename;
#endif
}

void simStepCycles(uint32_t cycles)
{
    for (uint32_t i = 0; i < cycles && !terminated; i++) {
        top->clk = 0;
        topEval();
        top->clk = 1;
        topEval();
    }
}

static void sigHandler(int sig)
{
    (void)sig;
    terminated = 1;
}

// Install SIGINT/SIGTERM without SA_RESTART so blocking syscalls wake up immediately
static void installSignalHandlers()
{
    struct sigaction sa{};
    sa.sa_handler = sigHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
}

static void printUsage(const char *prog_name)
{
    std::printf(
        "Usage: %s [-h] [-w] [socket]\n"
        "  Verilated DDR4/LPDDR5 QEMU mmio-user peripheral client\n"
        "Positional arguments:\n"
        "  socket      Path to /tmp/mmio_*.sock (auto-detected if omitted)\n"
        "Options:\n"
        "  -h, --help  Show this help message and exit\n"
        "  -w, --wait  Wait for QEMU MMIO socket if not yet started\n",
        prog_name
    );
}

static std::string findActiveMmioSocket()
{
    glob_t      g{};
    std::string best_path;
    time_t      best_mtime = 0;

    if (glob("/tmp/mmio_*.sock", 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            struct stat st{};
            if (stat(g.gl_pathv[i], &st) == 0 && S_ISSOCK(st.st_mode)) {
                if (st.st_mtime >= best_mtime) {
                    best_mtime = st.st_mtime;
                    best_path = g.gl_pathv[i];
                }
            }
        }
    }
    globfree(&g);
    return best_path;
}

// Connect to explicit socket path or auto-discover /tmp/mmio_*.sock
static int connectMmioUds(const std::string &explicit_path, bool wait_mode)
{
    bool printed_wait = false;

    while (!terminated) {
        std::string target = explicit_path.empty() ? findActiveMmioSocket() : explicit_path;

        if (!target.empty()) {
            int fd = socket(AF_UNIX, SOCK_STREAM, 0);
            if (fd < 0) {
                perror("[ddr_sim] socket");
                return -1;
            }

            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, target.c_str(), sizeof(addr.sun_path) - 1);

            if (connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) == 0) {
                LOG_SIM_INFO("Connected to QEMU MMIO socket %s fd=%d", target.c_str(), fd);
                return fd;
            }
            close(fd);
        }

        if (!wait_mode) {
            if (explicit_path.empty()) {
                std::fprintf(stderr, "No active /tmp/mmio_*.sock found (use -w to wait).\n");
            } else {
                std::fprintf(stderr, "Failed to connect to %s (use -w to wait).\n", explicit_path.c_str());
            }
            return -1;
        }

        if (!printed_wait) {
            std::printf("Waiting for active QEMU MMIO socket %s (Ctrl+C to abort)...\n", explicit_path.empty() ? "/tmp/mmio_*.sock" : explicit_path.c_str());
            std::fflush(stdout);
            printed_wait = true;
        }

        struct timespec ts{0, 20 * 1000 * 1000}; /* 20 ms interruptible sleep */
        nanosleep(&ts, nullptr);
    }

    return -1; /* Interrupted by Ctrl-C */
}

static int recvAll(int fd, void *buf, size_t len)
{
    size_t got = 0;
    auto  *p = static_cast<uint8_t *>(buf);
    while (got < len && !terminated) {
        ssize_t n = read(fd, p + got, len - got);
        if (n == 0)
            return 0; /* QEMU closed socket */
        if (n < 0) {
            if (errno == EINTR)
                continue; /* Re-check terminated */
            return -1;
        }
        got += static_cast<size_t>(n);
    }
    return got == len;
}

// LiteDRAM CSR & Delay Hooks (Required by generated/csr.h & sdram_phy.h)
extern "C" uint32_t csr_read_simple(unsigned long addr)
{
    top->wb_ctrl_adr = static_cast<uint32_t>(addr >> 2);
    top->wb_ctrl_sel = 0xF;
    top->wb_ctrl_cti = 0;
    top->wb_ctrl_bte = 0;
    top->wb_ctrl_we = 0;
    top->wb_ctrl_cyc = 1;
    top->wb_ctrl_stb = 1;

    uint32_t timeout = 1000;
    do {
        simStepCycles(1);
    } while (!top->wb_ctrl_ack && --timeout);

    uint32_t val = top->wb_ctrl_dat_r;
    top->wb_ctrl_cyc = 0;
    top->wb_ctrl_stb = 0;
    simStepCycles(1);
    return val;
}

extern "C" void csr_write_simple(uint32_t val, unsigned long addr)
{
    top->wb_ctrl_adr = static_cast<uint32_t>(addr >> 2);
    top->wb_ctrl_dat_w = val;
    top->wb_ctrl_sel = 0xF;
    top->wb_ctrl_cti = 0;
    top->wb_ctrl_bte = 0;
    top->wb_ctrl_we = 1;
    top->wb_ctrl_cyc = 1;
    top->wb_ctrl_stb = 1;

    uint32_t timeout = 1000;
    do {
        simStepCycles(1);
    } while (!top->wb_ctrl_ack && --timeout);

    top->wb_ctrl_cyc = 0;
    top->wb_ctrl_stb = 0;
    top->wb_ctrl_we = 0;
    simStepCycles(1);
}

extern "C" void cdelay(int i)
{
    if (i > 0)
        simStepCycles(static_cast<uint32_t>(i));
}

#define MAX_DDR_TRANSACTION_CYCLES 250
#define TRANSACTION_CYCLES_COUNT(tran_cycles) uint32_t tran_cycles = 0
#define STATS_PRINT_TRANSACTION_CYCLES(tran_cycles) "max transaction cycles: %u", tran_cycles
#define STATS_TRANSACTION_CYCLES(n, tran_cycles) \
    if (n > tran_cycles) \
    tran_cycles = n

TRANSACTION_CYCLES_COUNT(tran_cycles);

// LiteDRAM 64-bit AXI4 User Port Read/Write
static void axiWriteLiteDram(uint32_t offset, uint64_t val, uint32_t size)
{
    uint32_t lane = offset & 0x7U;
    uint64_t mask = (size >= 8) ? ~0ULL : ((1ULL << (size * 8)) - 1ULL);
    uint8_t  strb = ((size >= 8) ? 0xFFU : ((1U << size) - 1U)) << lane;

    // Drive AW, W, and BREADY while clk is LOW
    top->clk = 0;
    top->user_port_axi_0_awid = 0;
    top->user_port_axi_0_awaddr = offset & ~0x7U;
    top->user_port_axi_0_awlen = 0;
    top->user_port_axi_0_awsize = 3;  /* 8 bytes */
    top->user_port_axi_0_awburst = 1; /* INCR */
    top->user_port_axi_0_awvalid = 1;

    top->user_port_axi_0_wdata = (val & mask) << (lane * 8);
    top->user_port_axi_0_wstrb = strb;
    top->user_port_axi_0_wlast = 1;
    top->user_port_axi_0_wvalid = 1;
    top->user_port_axi_0_bready = 1;
    topEval();

    int  n = 0;
    bool aw_done = false, w_done = false, b_done = false;
    while ((!aw_done || !w_done || !b_done) && n++ < MAX_DDR_TRANSACTION_CYCLES) {
        // Determine which handshakes will fire on this rising edge
        bool aw_fire = top->user_port_axi_0_awvalid && top->user_port_axi_0_awready;
        bool w_fire = top->user_port_axi_0_wvalid && top->user_port_axi_0_wready;
        bool b_fire = top->user_port_axi_0_bvalid && top->user_port_axi_0_bready;

        // Rising edge: RTL flops sample inputs
        top->clk = 1;
        topEval();

        if (aw_fire)
            aw_done = true;
        if (w_fire)
            w_done = true;
        if (b_fire)
            b_done = true;

        // Falling edge: deassert valid/ready for completed channels
        top->clk = 0;
        if (aw_done)
            top->user_port_axi_0_awvalid = 0;
        if (w_done) {
            top->user_port_axi_0_wvalid = 0;
            top->user_port_axi_0_wlast = 0;
        }
        if (b_done)
            top->user_port_axi_0_bready = 0;
        topEval();
    }

    STATS_TRANSACTION_CYCLES(n, tran_cycles);
    if (!b_done) {
        std::cout << __func__ << " ERROR: Timeout at off=0x" << std::hex << offset
                  << " aw_done=" << aw_done << " w_done=" << w_done
                  << " awready=" << (int)top->user_port_axi_0_awready
                  << " wready=" << (int)top->user_port_axi_0_wready
                  << " bvalid=" << (int)top->user_port_axi_0_bvalid
                  << std::dec << std::endl;
        top->user_port_axi_0_awvalid = 0;
        top->user_port_axi_0_wvalid = 0;
        top->user_port_axi_0_wlast = 0;
        top->user_port_axi_0_bready = 0;
    }

    // Flush LiteDRAMNativePortConverter partial-line buffer with awvalid=0
    simStepCycles(64);
}

static uint64_t axiReadLiteDram(uint32_t offset, uint32_t size)
{
    uint32_t lane = offset & 0x7U;
    uint64_t mask = (size >= 8) ? ~0ULL : ((1ULL << (size * 8)) - 1ULL);

    // Drive AR and RREADY while clk is LOW
    top->clk = 0;
    top->user_port_axi_0_arid = 0;
    top->user_port_axi_0_araddr = offset & ~0x7U;
    top->user_port_axi_0_arlen = 0;
    top->user_port_axi_0_arsize = 3;
    top->user_port_axi_0_arburst = 1;
    top->user_port_axi_0_arvalid = 1;
    top->user_port_axi_0_rready = 1;
    topEval();

    int      n = 0;
    uint64_t rdata = 0;
    bool     ar_done = false, r_done = false;
    while ((!ar_done || !r_done) && n++ < MAX_DDR_TRANSACTION_CYCLES) {
        bool ar_fire = top->user_port_axi_0_arvalid && top->user_port_axi_0_arready;
        bool r_fire = top->user_port_axi_0_rvalid && top->user_port_axi_0_rready;

        if (r_fire)
            rdata = (top->user_port_axi_0_rdata >> (lane * 8)) & mask;

        // Rising edge
        top->clk = 1;
        topEval();

        if (ar_fire)
            ar_done = true;
        if (r_fire)
            r_done = true;

        // Falling edge
        top->clk = 0;
        if (ar_done)
            top->user_port_axi_0_arvalid = 0;
        if (r_done)
            top->user_port_axi_0_rready = 0;
        topEval();
    }

    STATS_TRANSACTION_CYCLES(n, tran_cycles);
    if (!r_done) {
        std::cout << __func__ << " ERROR: Timeout at off=0x" << std::hex << offset
                  << " ar_done=" << ar_done << " rvalid=" << (int)top->user_port_axi_0_rvalid
                  << std::dec << std::endl;
    }
    return rdata;
}

static bool isMessagePending(int fd)
{
    struct pollfd pfd{fd, POLLIN, 0};
    return poll(&pfd, 1, 1) > 0 && (pfd.revents & POLLIN);
}

static void sendAll(int fd, const void *buf, size_t len)
{
    size_t      sent = 0;
    const auto *p = static_cast<const uint8_t *>(buf);
    while (sent < len && !terminated) {
        ssize_t w = write(fd, p + sent, len - sent);
        if (w > 0) {
            sent += static_cast<size_t>(w);
        } else if (w < 0 && errno != EINTR && errno != EAGAIN) {
            perror("[ddr_sim] write");
            break;
        }
    }
}

static inline void copy_u64(void *dst, const void *src, uint32_t len)
{
    uint8_t       *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    uint32_t misalign = (uint32_t)((uintptr_t)d & 0x7U);
    uint32_t align_bytes = (8U - misalign) & 0x7U;

    if (align_bytes > 0U && align_bytes <= len) {
        if (align_bytes & 1U) {
            *d = *s;
            d += 1;
            s += 1;
        }
        if (align_bytes & 2U) {
            *(uint16_t *)d = *(const uint16_t *)s;
            d += 2;
            s += 2;
        }
        if (align_bytes & 4U) {
            *(uint32_t *)d = *(const uint32_t *)s;
            d += 4;
            s += 4;
        }
        len -= align_bytes;
    }

    // 64-bit (QWORD) Copy - High Speed
    while (len >= 8) {
        *(uint64_t *)d = *(const uint64_t *)s;
        d += 8;
        s += 8;
        len -= 8;
    }

    // 32-bit (DWORD) Copy - Remainder
    if (len >= 4) {
        *(uint32_t *)d = *(const uint32_t *)s;
        d += 4;
        s += 4;
        len -= 4;
    }

    // 16-bit (WORD) Copy - Remainder
    if (len >= 2) {
        *(uint16_t *)d = *(const uint16_t *)s;
        d += 2;
        s += 2;
        len -= 2;
    }

    // Final Byte
    if (len > 0) {
        *d = *s;
    }
}

static void parse_mmio_msg(MmioUserMsg &msg, DdrMbox &mbox, uint32_t &event_notify)
{
#ifdef ENABLE_DEBUG
    if (msg.addr & 3U) {
        LOG_SIM_WARNING("Unaligned MMIO access at addr=0x%08x", msg.addr);
    }
#endif
    const uint32_t off = static_cast<uint32_t>(msg.addr);
    const uint32_t idx = off >> 2;
    const uint32_t size = static_cast<uint32_t>(msg.size);
    const uint32_t mbox_size = DDR_GET_MBOX_SIZE(mbox.config) * sizeof(uint32_t);
#ifdef ENABLE_SEFETY_CHECK
    if (off > mbox_size) {
        LOG_SIM_WARNING("Out-of-bounds MMIO access at 0x%08X", msg.addr);
    }
#endif
    auto *mbox_ptr = reinterpret_cast<uint8_t *>(&mbox);

    if (msg.op == MMIO_USER_WRITE) {
        mbox.dirty_bm |= BIT(idx);
        switch (off) {
        case DDR_CTRL_REG:
            copy_u64(mbox_ptr + off, &msg.data, size);
            if (mbox.ctrl == DDR_CTRL_START_TRAIN) {
                mbox.status = DDR_STATUS_BUSY;
                event_notify |= EVT_DDR_START_TRAIN;
                LOG_DDR_INFO("Doorbell START_TRAIN latched (BUSY=1)");
            } else if (mbox.status & DDR_STATUS_TRAIN_DONE) {
                event_notify |= EVT_DDR_CTRL_UPDATE;
                LOG_DDR_INFO("Control update to 0x%08x (TRAIN_DONE=1, BUSY=0)", mbox.ctrl);
            }
            break;
        case DDR_STATUS_REG:
            // Status is RO from guest firmware; ignore writes (or support W1C if needed)
            break;
        case DDR_CONFIG_REG:
            copy_u64(mbox_ptr + off, &msg.data, size);
            event_notify |= EVT_DDR_CFG_UPDATE;
            LOG_DDR_INFO("Config set to 0x%08x (mem_type=%u, corner=%u, mbox.size=%u)", mbox.config, DDR_GET_MEM_TYPE(mbox.config), DDR_GET_PROCESS_CORNER(mbox.config), mbox_size);
            break;
        case DDR_DIRTY_REG:
            // W1C (Write-1-to-Clear) from guest firmware if needed
            break;
        default: {
            // Generic write to mbox.data (e.g. stage_mask, MR overrides, etc.)
            copy_u64(mbox_ptr + off, &msg.data, size);
            event_notify |= EVT_DDR_DATA_UPDATE;
        } break;
        }
        return;
    }

    if (msg.op == MMIO_USER_READ) {
        msg.data = 0;
        copy_u64(&msg.data, mbox_ptr + off, size);
    }
}

int main(int argc, char **argv)
{
    bool        wait_mode = false;
    std::string mmio_sock{};

    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            printUsage(argv[0]);
            return 0;
        } else if (std::strcmp(argv[i], "-w") == 0 || std::strcmp(argv[i], "--wait") == 0) {
            wait_mode = true;
        } else if ((std::strcmp(argv[i], "--socket") == 0) && (i + 1 < argc)) {
            mmio_sock = argv[++i];
        } else if (argv[i][0] != '-') {
            mmio_sock = argv[i];
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
            printUsage(argv[0]);
            return 1;
        }
    }
    installSignalHandlers();
    log_set_level(DOMAIN_SYS, ENTITY_DDR, LOG_LEVEL_INFO);
    log_set_level(DOMAIN_SYS, ENTITY_SIM, LOG_LEVEL_INFO);

    LOG_SIM_INFO("Starting RTL Reset Sequence...");

    Verilated::commandArgs(argc, argv);
    top = new Vdram_sim;

#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    Verilated::traceEverOn(true);
    tfp = new VerilatedVcdC;
    top->trace(tfp, 99);
    std::string vcd_path = get_vcd_path();
    tfp->open(vcd_path.c_str());
    top->sim_trace = 1;
#else
    top->sim_trace = 0;
#endif
    init_lpddr5_top();

    // Wait for LiteDRAM internal POR counter to release user_rst
    while (top->user_rst && !terminated) {
        simStepCycles(1);
    }
    simStepCycles(10);

    LOG_SIM_INFO("RTL reset released. Connecting to QEMU MMIO socket...");

    int fd = connectMmioUds(mmio_sock, wait_mode);
    if (fd < 0) {
        if (mmio_sock.empty())
            mmio_sock = "/tmp/mmio_*.sock";
        LOG_SIM_ERROR("Failed to connect to %s", mmio_sock.c_str());
        return 1;
    }

    alignas(8) static DdrMbox mbox{};
    static uint32_t           event_notify = 0;

    while (!Verilated::gotFinish() && !terminated) {
        simStepCycles(1);

        if (isMessagePending(fd)) {
            MmioUserMsg msg{};
            int         n = recvAll(fd, &msg, sizeof(msg));
            if (n == 0) {
                LOG_SIM_INFO("QEMU closed MMIO socket, exiting loop.");
                break;
            } else if (n < 0) {
                LOG_SIM_ERROR("MMIO socket %s on recvAll, exiting loop.", mmio_sock.c_str());
                break;
            }
#ifdef ENABLE_DEBUG
            std::cout << "[ddr_sim] <-- RX MMIO " << (msg.op == MMIO_USER_WRITE ? "WR" : "RD")
                      << " addr=0x" << std::hex << msg.addr
                      << " size=" << std::dec << msg.size
                      << " data=0x" << std::hex << msg.data << std::dec << std::endl;
            std::fflush(stdout);
#endif
            if (msg.addr < MAX_DDR_MBOX_BYTE_SIZE) {
                parse_mmio_msg(msg, mbox, event_notify);
            } else if (msg.addr >= DDR_MEM_OFFSET && msg.addr < DDR_MEM_OFFSET + DDR_MEM_SIZE) {
                uint32_t ddr_off = static_cast<uint32_t>(msg.addr - DDR_MEM_OFFSET);
                if (msg.op == MMIO_USER_WRITE) {
#ifdef ENABLE_DEBUG
                    std::cout << "[ddr_sim] AXI4 WR off=0x" << std::hex << ddr_off
                              << " val=0x" << msg.data << std::dec << std::endl;
#endif
                    axiWriteLiteDram(ddr_off, msg.data, msg.size);
                } else {
                    msg.data = axiReadLiteDram(ddr_off, msg.size);
#ifdef ENABLE_DEBUG
                    std::cout << "[ddr_sim] AXI4 RD off=0x" << std::hex << ddr_off
                              << " -> 0x" << msg.data << std::dec << std::endl;
#endif
                }
            } else {
                LOG_SIM_WARNING("Unmapped MMIO offset 0x%08X", msg.addr);
            }

            sendAll(fd, &msg, sizeof(msg));
#ifdef ENABLE_DEBUG
            std::cout << "[ddr_sim] --> TX ACK data=0x" << std::hex << msg.data << std::dec << std::endl;
            std::fflush(stdout);
#endif
        }

        if (event_notify) {
            int mem_type = DDR_GET_MEM_TYPE(mbox.config);
            int rc = 0;
            if (mem_type == MEM_TYPE_DDR4) {
                rc = dispatch_to_ddr4(MEM_TYPE_DDR4, mbox);
            } else if (mem_type == MEM_TYPE_LPDDR5) {
                rc = dispatch_to_lpddr5(MEM_TYPE_LPDDR5, mbox, event_notify);
            } else {
                LOG_SIM_ERROR("Unsupported memory type 0x%X in config=0x%08X", mem_type, mbox.config);
            }
            if (rc) {
                LOG_SIM_WARNING("Memory ops failed with rc=%d", rc);
            }
            event_notify = 0;
            mbox.dirty_bm = 0;
        }
    }

    LOG_SIM_INFO("Terminating DDR Sim...");
    close(fd);
#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    if (tfp) {
        tfp->close();
        delete tfp;
        LOG_SIM_INFO("Waveform saved to: %s", vcd_path.c_str());
    }
#endif
    delete top;
    LOG_SIM_INFO("stats: " STATS_PRINT_TRANSACTION_CYCLES(tran_cycles));
    LOG_SIM_INFO("DDR Sim terminated.");
    return 0;
}
