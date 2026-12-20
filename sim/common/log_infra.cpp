#include <atomic>
#include <filesystem>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <system_error>
#include <unistd.h>

#include "log.h"
#include "log_marker.h"
#include "term_codes.h"
#include "utils.h"

// prototypes without include file
uint64_t get_timestamp48(void);

#define MAX_DATA_SIZE 255

// clang-format off
typedef struct log_data_s {
    struct {
        char buf[MAX_DATA_SIZE + 1]; // 255 bytes for payload + 1 byte for null terminator
    };
} log_data_t;
// clang-format on

typedef struct log_stats_atomic_s {
    std::atomic_uint_least32_t sum;
    std::atomic_uint_least32_t drop_cnt;
} __attribute__((aligned(8))) log_stats_atomic_t;

static_assert((sizeof(log_stats_atomic_t) % 8) == 0, "log_stats_atomic_t size must be 8-byte aligned");

alignas(8) static uint8_t log_level[LOG_LEVEL_SIZE]; // log level per entity + domain
alignas(8) static log_stats_atomic_t log_stats{};

void log_set_level(int did, int eid, int level)
{
    if (did < MAX_DOMAIN && eid < MAX_ENTITY && level <= MAX_LOG_LEVEL) {
        log_level[PACK_ID(did, eid)] = static_cast<uint8_t>(level);
    }
}

int log_get_level(int did, int eid)
{
    if (did < MAX_DOMAIN && eid < MAX_ENTITY) {
        return log_level[PACK_ID(did, eid)];
    }
    return -1;
}

int log_is_dirty(void)
{
    return log_stats.sum.load(std::memory_order_relaxed) > 0;
}

void log_flash(log_writer_t writer)
{
    // Implementation for flashing log data
}

static FILE *log_fp = nullptr;

int log_file_open(const char *file_path)
{
    if (log_fp != nullptr) {
        std::fclose(log_fp);
        log_fp = nullptr;
    }
    if (file_path == nullptr || file_path[0] == '\0') {
        return 0;
    }
    log_fp = std::fopen(file_path, "w");
    if (log_fp == nullptr) {
        return -1;
    }
    std::setvbuf(log_fp, nullptr, _IOLBF, 0);
    return 0;
}

void log_file_close(void)
{
    if (log_fp != nullptr) {
        std::fflush(log_fp);
        std::fclose(log_fp);
        log_fp = nullptr;
    }
}

namespace fs = std::filesystem;

void setup_log_file(const char *file_path_str, int max_backups = 2)
{
    if (!file_path_str || file_path_str[0] == '\0')
        return;

    fs::path        file_path(file_path_str);
    std::error_code ec;

    if (file_path.has_parent_path())
        fs::create_directories(file_path.parent_path(), ec);

    if (!fs::exists(file_path, ec) || fs::file_size(file_path, ec) == 0)
        return;

    if (max_backups <= 0) {
        fs::remove(file_path, ec);
        return;
    }

    fs::path oldest = file_path.string() + "." + std::to_string(max_backups);
    fs::remove(oldest, ec);

    for (int i = max_backups - 1; i >= 1; --i) {
        fs::path src = file_path.string() + "." + std::to_string(i);
        fs::path dst = file_path.string() + "." + std::to_string(i + 1);
        if (fs::exists(src, ec)) {
            fs::rename(src, dst, ec);
        }
    }

    fs::path first_backup = file_path.string() + ".1";
    fs::rename(file_path, first_backup, ec);
}

static void log_formatter(uint8_t domain, uint8_t entity, uint8_t level, uint64_t ts, const char *log_msg, uint16_t len)
{
    (void)len;

    uint32_t us = static_cast<uint32_t>(ts % 1000000ULL);
    uint32_t tsec = static_cast<uint32_t>(ts / 1000000ULL);
    uint32_t sec = tsec % 60U;
    uint32_t min = (tsec / 60U) % 60U;
    uint32_t hour = (tsec / 3600U) % 24U;
    uint32_t days = tsec / 86400U;

    const char *dom_str = domain_name(domain, 1);
    const char *ent_sep = entity ? ":" : "";
    const char *ent_str = entity_name(entity, 1);
    const char *lvl_str = level_name(level, 1);

    // clang-format off
    if (isatty(STDOUT_FILENO) != 0) {
        const char *color = (domain == DOMAIN_SYS) ? UI_COLOR_YELLOW :
                            (domain == DOMAIN_DEV) ? UI_COLOR_GREEN :
                                                    UI_COLOR_CYAN;
        std::printf("\033[2m[%03u:%02u:%02u:%02u.%06u]\033[0m%s[%s%s%s]\033[0m[%s] %s",
            days, hour, min, sec, us, color, dom_str, ent_sep, ent_str, lvl_str, log_msg);
    } else {
        std::printf("[%03u:%02u:%02u:%02u.%06u][%s%s%s][%s] %s",
            days, hour, min, sec, us, dom_str, ent_sep, ent_str, lvl_str, log_msg);
    }

    if (log_fp != nullptr) {
        std::fprintf(log_fp, "[%03u:%02u:%02u:%02u.%06u][%s%s%s][%s] %s\n",
            days, hour, min, sec, us, dom_str, ent_sep, ent_str, lvl_str, log_msg);
    }
    // clang-format on
}

static void log_dispatch(uint8_t domain, uint8_t entity, uint8_t level, const char *fmt, va_list args)
{
    log_data_t write_data;
    uint64_t   ts = get_timestamp48();
    int        len = std::vsnprintf(write_data.buf, sizeof(write_data.buf), fmt, args);
    if (len <= 0) {
        std::printf("\r%s: " UI_COLOR_RED "[LOG] Error: invalid log length %d" UI_STYLE_RESET "\r\n", __func__, len);
        return;
    }
    if (len > MAX_DATA_SIZE)
        len = MAX_DATA_SIZE;
    log_formatter(domain, entity, level, ts, write_data.buf, static_cast<uint16_t>(len));
    std::putchar('\n');
    std::fflush(stdout);
    log_stats.sum.fetch_add(1, std::memory_order_relaxed);
}

void log_msg(const char *fmt, ...)
{
    uint8_t raw = (uint8_t)fmt[0];
    uint8_t level = (raw == 0xff) ? 0 : raw;
    raw = (uint8_t)fmt[1];
    uint8_t domain = (raw == 0xff) ? 0 : raw;
    raw = (uint8_t)fmt[2];
    uint8_t entity = (raw == 0xff) ? 0 : raw;

    const char *efmt = &fmt[4]; // real format

    if (level > log_level[PACK_ID(domain, entity)])
        return;

    va_list args;
    va_start(args, fmt);
    log_dispatch(domain, entity, level, efmt, args);
    va_end(args);
}

void log_get_stats(log_stats_t *stats)
{
    stats->sum = log_stats.sum.load(std::memory_order_relaxed);
    stats->drop_cnt = log_stats.drop_cnt.load(std::memory_order_relaxed);
}
