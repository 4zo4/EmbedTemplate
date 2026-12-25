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

#include "verilated.h"          // Core Verilator definitions
#include "verilated_vcd_c.h"    // For .vcd waveform generation
#include "Vddr_sim.h"           // Top-level class for sim_top.sv
#include "Vddr_sim___024root.h" // Access to root scope (required for public signals)

#include "system.h" // From LiteDRAM for cdelay()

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

static_assert(IS_POW2(DDR_SYSCTRL_BYTE_SIZE), "DDR_SYSCTRL_BYTE_SIZE must be a power of 2");
static_assert(IS_POW2(DDR_MBOX_BYTE_SIZE), "DDR_MBOX_BYTE_SIZE must be a power of 2");
static_assert(IS_POW2(DDR_MR_BYTE_SIZE), "DDR_MR_BYTE_SIZE must be a power of 2");
static_assert(IS_POW2(DDR_MEM_APERTURE_SIZE), "DDR_MEM_APERTURE_SIZE must be a power of 2");

struct ChannelOffset {
    uint32_t ch;
    uint32_t off;
};

/*
 * Cached DRAM system control configuration and precomputed address-decoding masks.
 *
 * DDR_NUM_CHANNELS must be a power of 2 (2^k):
 *   1. Bitwise channel selection: Selecting a channel via bit-slicing / XOR hashing
 *      (`(addr >> stripe_sh) & (DDR_NUM_CHANNELS - 1)`) requires a contiguous `k`-bit
 *      mask (`ch_mask = 2^k - 1`), avoiding expensive integer division/modulo (`%`).
 *   2. Exact local address compaction: Stripping the `k` channel-select bits out of
 *      the system offset (`((addr >> (stripe_sh + k)) << stripe_sh) | low`) maps the
 *      global address space bijectively (1-to-1 with zero gaps or aliasing) onto `2^k`
 *      equal-sized channel apertures.
 */
struct DramSysctrlCashe {
    DdrSysctrl reg;
    uint32_t   k;
    uint32_t   ch_mask;
    uint32_t   stripe_sh;
    uint32_t   stripe_mask;
    uint32_t   contig_sh;
    uint32_t   contig_mask;
};

static_assert(IS_POW2(DDR_NUM_CHANNELS), "DDR_NUM_CHANNELS must be a power of 2");

// Logging Macros for Simulation specific System-Level Messages
#define LOG_SIM_CRITICAL(...) LOG_ENTITY_CRITICAL(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_ERROR(...) LOG_ENTITY_ERROR(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_WARNING(...) LOG_ENTITY_WARNING(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_INFO(...) LOG_ENTITY_INFO(ID_SYS(ENT_SIM), __VA_ARGS__)
#define LOG_SIM_DEBUG(...) LOG_ENTITY_DEBUG(ID_SYS(ENT_SIM), __VA_ARGS__)

int         log_file_open(const char *file_path);
void        log_file_close(void);
void        init_ddr4_top(const volatile sig_atomic_t &terminated);
static void sync_sysctrl_cache();
static void parse_mmio_dram_msg(MmioUserMsg &msg);
static int  parse_mmio_mbox_msg(MmioUserMsg &msg, DdrMbox *mbox, uint32_t *event_notify);
static void copy_u64(void *dst, const void *src, uint32_t len);

volatile sig_atomic_t terminated = 0;
void (*sim_step[2])(uint32_t){};
constexpr uint32_t DEFAULT_STRIPE_SH = 6U; // Default 64B (2^6)
constexpr uint32_t DEFAULT_CONTIG_SH =
    __builtin_ctz(DDR_MEM_APERTURE_SIZE) - __builtin_ctz(DDR_NUM_CHANNELS);
static struct DramSysctrlCashe dramSysctrlCashe{
    .reg = {
            .interleave_mode = DDR_INTERLEAVE_CONTIGUOUS,
            .stripe_shift_log2 = DEFAULT_STRIPE_SH,
            .contig_shift_log2 = DEFAULT_CONTIG_SH,
            .reserved = 0U,
            .pad = {0U, 0U, 0U},
            },
    .k = __builtin_ctz(DDR_NUM_CHANNELS),
    .ch_mask = DDR_NUM_CHANNELS - 1U,
    .stripe_sh = DEFAULT_STRIPE_SH,
    .stripe_mask = (1U << DEFAULT_STRIPE_SH) - 1U,
    .contig_sh = DEFAULT_CONTIG_SH,
    .contig_mask = (1U << DEFAULT_CONTIG_SH) - 1U,
};

constexpr uint32_t MR_MASK = DDR_MR_BYTE_SIZE - 1U;
constexpr uint32_t MR_SHIFT = __builtin_ctz(DDR_MR_BYTE_SIZE);
constexpr uint32_t MBOX_MASK = DDR_MBOX_BYTE_SIZE - 1U;
constexpr uint32_t MBOX_SHIFT = __builtin_ctz(DDR_MBOX_BYTE_SIZE);

static std::string get_log_path(const std::string &filename)
{
    std::filesystem::path dir(STR(LOG_DIR));
    std::error_code       ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / filename).string();
}

std::string get_vcd_path(const char *waveform_name)
{
    std::string filename = std::string(waveform_name) + ".vcd";
    return get_log_path(filename);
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
        "Usage: %s [-h] [-w] [-l <file>] [socket]\n"
        "Verilated DDR4/LPDDR5 QEMU mmio-user peripheral client\n"
        "Positional arguments:\n"
        "  socket                  Path to /tmp/mmio_*.sock (auto-detected if omitted)\n"
        "Options:\n"
        "  -h, --help              Show this help message and exit\n"
        "  -w, --wait              Wait for QEMU MMIO socket if not yet started\n"
        "  -l, --log-file <file>   Write simulation logs to file (default: logs/ddr_sim.log)\n",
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
            // clang-format off
            std::printf("Waiting for active QEMU MMIO socket %s (Ctrl+C to abort)...\n",
                explicit_path.empty() ? "/tmp/mmio_*.sock" : explicit_path.c_str());
            std::fflush(stdout);
            // clang-format on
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

static inline ChannelOffset decode_dram_addr(uint32_t off)
{
    const DramSysctrlCashe &c = dramSysctrlCashe;

    switch (c.reg.interleave_mode) {
    case DDR_INTERLEAVE_CONTIGUOUS:
        return {
            (off >> c.contig_sh) & c.ch_mask, off & c.contig_mask
        };
    case DDR_INTERLEAVE_CACHELINE_64: {
        uint32_t ch = (off >> c.stripe_sh) & c.ch_mask;
        uint32_t low = off & c.stripe_mask;
        uint32_t high = (off >> (c.stripe_sh + c.k)) << c.stripe_sh;
        return {ch, high | low};
    }
    case DDR_INTERLEAVE_XOR_HASH: {
        uint32_t ch = ((off >> c.stripe_sh) ^ (off >> (c.stripe_sh + 6U))) & c.ch_mask;
        uint32_t low = off & c.stripe_mask;
        uint32_t high = (off >> (c.stripe_sh + c.k)) << c.stripe_sh;
        return {ch, high | low};
    }
    default:
        return {0U, off};
    }
}

static void simStepCycles(uint32_t cycles)
{
    sim_step[0](cycles);
    sim_step[1](cycles);
}

int main(int argc, char **argv)
{
    bool        wait_mode = false;
    bool        enable_log_file = false;
    std::string mmio_sock{};
    std::string log_file{};

    std::setvbuf(stdout, nullptr, _IOLBF, 0);

    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "-h") == 0 || std::strcmp(argv[i], "--help") == 0) {
            printUsage(argv[0]);
            return 0;
        } else if (std::strcmp(argv[i], "-w") == 0 || std::strcmp(argv[i], "--wait") == 0) {
            wait_mode = true;
        } else if (std::strcmp(argv[i], "-l") == 0 || std::strcmp(argv[i], "--log-file") == 0) {
            enable_log_file = true;
            if ((i + 1 < argc) && (argv[i + 1][0] != '-')) {
                std::string_view           next_arg(argv[i + 1]);
                constexpr std::string_view suffix(".sock");
                const bool                 is_sock = (next_arg.size() >= suffix.size()) &&
                    (next_arg.compare(next_arg.size() - suffix.size(), suffix.size(), suffix) == 0);
                if (!is_sock)
                    log_file = argv[++i];
            }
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

    if (enable_log_file) {
        if (log_file.empty())
            log_file = get_log_path("ddr_sim.log");
        setup_log_file(log_file.c_str());
        log_file_open(log_file.c_str());
    }

    installSignalHandlers();
    log_set_level(DOMAIN_SYS, ENTITY_DDR, LOG_LEVEL_INFO);
    log_set_level(DOMAIN_SYS, ENTITY_SIM, LOG_LEVEL_INFO);

    LOG_SIM_INFO("Starting RTL Reset Sequence...");

    Verilated::commandArgs(argc, argv);
#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    Verilated::traceEverOn(true);
#endif
    init_ddr4_top(terminated);
    init_lpddr5_top();

    LOG_SIM_INFO("RTL reset released. Connecting to QEMU MMIO socket...");

    int fd = connectMmioUds(mmio_sock, wait_mode);
    if (fd < 0) {
        if (mmio_sock.empty())
            mmio_sock = "/tmp/mmio_*.sock";
        LOG_SIM_ERROR("Failed to connect to %s", mmio_sock.c_str());
        return 1;
    }

    alignas(8) static DdrMbox mbox[DDR_NUM_CHANNELS]{};
    static uint32_t           event_notify[DDR_NUM_CHANNELS] = {0};

    while (!Verilated::gotFinish() && !terminated) {
        simStepCycles(1);
        int ch = 0;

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

            if (msg.addr >= DDR_SYSCTRL_OFFSET && msg.addr < DDR_SYSCTRL_OFFSET + DDR_SYSCTRL_APERTURE_SIZE) {
                const uint32_t off = static_cast<uint32_t>(msg.addr - DDR_SYSCTRL_OFFSET);
                auto          *ptr = reinterpret_cast<uint8_t *>(&dramSysctrlCashe.reg);

                if (msg.op == MMIO_USER_WRITE) {
                    copy_u64(ptr + off, &msg.data, msg.size);
                    sync_sysctrl_cache();
                    // clang-format off
                    LOG_SIM_INFO("Sysctrl update to mode=%u stripe_sh=%u contig_sh=%u",
                                dramSysctrlCashe.reg.interleave_mode,
                                dramSysctrlCashe.stripe_sh, dramSysctrlCashe.contig_sh);
                    // clang-format on
                } else {
                    msg.data = 0;
                    copy_u64(&msg.data, ptr + off, msg.size);
                }
            } else if (msg.addr >= DDR_MBOX_OFFSET && msg.addr < DDR_MBOX_OFFSET + DDR_MBOX_APERTURE_SIZE) {
                ch = parse_mmio_mbox_msg(msg, mbox, event_notify);
            } else if (msg.addr >= DDR_MR_OFFSET && msg.addr < DDR_MR_OFFSET + DDR_MR_APERTURE_SIZE) {
                const uint32_t addr = static_cast<uint32_t>(msg.addr) - DDR_MR_OFFSET;
                const uint32_t chl = addr >> MR_SHIFT;
                const uint32_t off = addr & MR_MASK;
                if (msg.op == MMIO_USER_WRITE) {
                    uint32_t val = static_cast<uint32_t>(msg.data);
                    dispatch_to_lpddr5_mode_register(chl, off, &val, true);
                } else {
                    uint32_t val = 0;
                    dispatch_to_lpddr5_mode_register(chl, off, &val, false);
                    msg.data = val;
                }
            } else if (msg.addr >= DDR_MEM_OFFSET && msg.addr < DDR_MEM_OFFSET + DDR_MEM_APERTURE_SIZE) {
                parse_mmio_dram_msg(msg);
            } else {
                LOG_SIM_WARNING("Unmapped MMIO offset 0x%08X", msg.addr);
            }

            sendAll(fd, &msg, sizeof(msg));
        }

        if (event_notify[ch]) {
            int mem_type = DDR_GET_MEM_TYPE(mbox[ch].config);
            int rc = 0;
            if (mem_type == MEM_TYPE_DDR4) {
                rc = dispatch_to_ddr4(mbox, ch, event_notify[ch]);
            } else if (mem_type == MEM_TYPE_LPDDR5) {
                rc = dispatch_to_lpddr5(mbox, ch, event_notify[ch]);
            } else {
                LOG_SIM_ERROR("Unsupported memory type 0x%X in config=0x%08X", mem_type, mbox[ch].config);
            }
            if (rc) {
                LOG_SIM_WARNING("Memory ops failed with rc=%d", rc);
            }
            event_notify[ch] = 0;
            mbox[ch].dirty_bm = 0;
        }
    }

    LOG_SIM_INFO("Terminating DDR Sim...");
    close(fd);
    close_lpddr5_top();
    close_ddr4_top();
    LOG_SIM_INFO("DDR Sim terminated.");
    log_file_close();
    return 0;
}

static void sync_sysctrl_cache()
{
    const DdrSysctrl &r = dramSysctrlCashe.reg;

    dramSysctrlCashe.stripe_sh = (r.stripe_shift_log2 >= 6U) ? r.stripe_shift_log2 : 6U;
    dramSysctrlCashe.stripe_mask = (1U << dramSysctrlCashe.stripe_sh) - 1U;

    constexpr uint32_t default_contig_sh = __builtin_ctz(DDR_MEM_APERTURE_SIZE) - __builtin_ctz(DDR_NUM_CHANNELS);
    dramSysctrlCashe.contig_sh = (r.contig_shift_log2 > 0U) ? r.contig_shift_log2 : default_contig_sh;
    dramSysctrlCashe.contig_mask = (1U << dramSysctrlCashe.contig_sh) - 1U;
}

static int parse_mmio_mbox_msg(MmioUserMsg &msg, DdrMbox *mbox, uint32_t *event_notify)
{
    const uint32_t addr = static_cast<uint32_t>(msg.addr) - DDR_MBOX_OFFSET;
    const uint32_t ch = addr >> MBOX_SHIFT;
    const uint32_t off = addr & MBOX_MASK;
    const uint32_t idx = off >> 2;
    const uint32_t size = static_cast<uint32_t>(msg.size);

    auto *mbox_ptr = reinterpret_cast<uint8_t *>(&mbox[ch]);

    if (msg.op == MMIO_USER_WRITE) {
        mbox[ch].dirty_bm |= BIT(idx);
        switch (off) {
        case DDR_CTRL_REG:
            copy_u64(mbox_ptr + off, &msg.data, size);
            if (mbox[ch].ctrl == DDR_CTRL_START_TRAIN) {
                mbox[ch].status = DDR_STATUS_BUSY;
                event_notify[ch] |= EVT_DDR_START_TRAIN;
                LOG_DDR_INFO("Doorbell channel %u START_TRAIN latched (BUSY=1)", ch);
            } else if (mbox[ch].status & DDR_STATUS_TRAIN_DONE) {
                event_notify[ch] |= EVT_DDR_CTRL_UPDATE;
                LOG_DDR_INFO("Control update to channel %u 0x%08x (TRAIN_DONE=1, BUSY=0)", ch, mbox[ch].ctrl);
            }
            break;
        case DDR_STATUS_REG:
            // Status is RO from guest firmware; ignore writes (or support W1C if needed)
            break;
        case DDR_CONFIG_REG:
            copy_u64(mbox_ptr + off, &msg.data, size);
            event_notify[ch] |= EVT_DDR_CFG_UPDATE;
            // clang-format off
            LOG_DDR_INFO("Config channel %u set to 0x%08x (mem_type=%u, corner=%u)",
                ch, mbox[ch].config, DDR_GET_MEM_TYPE(mbox[ch].config), DDR_GET_PROCESS_CORNER(mbox[ch].config));
            // clang-format on
            break;
        case DDR_DIRTY_REG:
            // W1C (Write-1-to-Clear) from guest firmware if needed
            break;
        default:
            // Generic write to mbox.data (e.g. stage_mask, MR overrides, etc.)
            copy_u64(mbox_ptr + off, &msg.data, size);
            break;
        }
    }

    if (msg.op == MMIO_USER_READ) {
        msg.data = 0;
        copy_u64(&msg.data, mbox_ptr + off, size);
    }
    return ch;
}

static void parse_mmio_dram_msg(MmioUserMsg &msg)
{
    const uint32_t off = static_cast<uint32_t>(msg.addr) - DDR_MEM_OFFSET;
    const uint32_t size = static_cast<uint32_t>(msg.size);
    const uint32_t in_stripe = off & dramSysctrlCashe.stripe_mask;
    const uint32_t stripe_size = 1U << dramSysctrlCashe.stripe_sh;

    // Fast path: access fits completely within a single stripe (or CONTIGUOUS/NONE mode)
    if (dramSysctrlCashe.reg.interleave_mode == DDR_INTERLEAVE_NONE ||
        dramSysctrlCashe.reg.interleave_mode == DDR_INTERLEAVE_CONTIGUOUS ||
        (in_stripe + size) <= stripe_size) {
        const ChannelOffset slice = decode_dram_addr(off);
        if (msg.op == MMIO_USER_WRITE) {
            axiWriteLiteDram(slice.ch, slice.off, msg.data, msg.size);
        } else {
            msg.data = axiReadLiteDram(slice.ch, slice.off, msg.size);
        }
        return;
    }

    const uint32_t      lo_bytes = stripe_size - in_stripe;
    const uint32_t      hi_bytes = size - lo_bytes;
    const ChannelOffset lo_slice = decode_dram_addr(off);
    const ChannelOffset hi_slice = decode_dram_addr(off + lo_bytes);

    if (msg.op == MMIO_USER_WRITE) {
        const uint64_t lo_mask = (1ULL << (lo_bytes * 8U)) - 1ULL;
        const uint64_t lo_val = msg.data & lo_mask;
        const uint64_t hi_val = msg.data >> (lo_bytes * 8U);
        axiWriteLiteDram(lo_slice.ch, lo_slice.off, lo_val, lo_bytes);
        axiWriteLiteDram(hi_slice.ch, hi_slice.off, hi_val, hi_bytes);
    } else {
        const uint64_t lo_val = axiReadLiteDram(lo_slice.ch, lo_slice.off, lo_bytes);
        const uint64_t hi_val = axiReadLiteDram(hi_slice.ch, hi_slice.off, hi_bytes);
        msg.data = lo_val | (hi_val << (lo_bytes * 8U));
    }
}

static void copy_u64(void *dst, const void *src, uint32_t len)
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
