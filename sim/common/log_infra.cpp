#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

#include "log.h"
#include "log_marker.h"
#include "term_codes.h"
#include "utils.h"

// prototypes without include file
uint64_t get_timestamp48(void);
void     log_formatter(uint8_t domain, uint8_t entity, uint8_t level, uint64_t ts, const char *log_msg, uint16_t len);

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
