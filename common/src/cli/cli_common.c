#include <stdint.h>
#include <stdio.h>

#include "log.h"
#include "log_marker.h"
#include "term_codes.h"
#include "utils.h"

// log writer callback
void log_formatter(uint8_t domain, uint8_t entity, uint8_t level, uint64_t ts, const char *log_msg, uint16_t len)
{
    (void)len; // unused

    uint32_t us = (uint32_t)(ts % 1000000), tsec = (uint32_t)(ts / 1000000);
    uint32_t sec = tsec % 60, min = (tsec / 60) % 60, hour = (tsec / 3600) % 24, days = tsec / 86400;
    // clang-format off
    const char *color = (domain == DOMAIN_SYS) ? UI_COLOR_YELLOW :
                        (domain == DOMAIN_DEV) ? UI_COLOR_GREEN :
                                                 UI_COLOR_CYAN;
    // clang-format on
    int target_line = (domain == DOMAIN_TEST) ? LOG_REGION_START : (LOG_REGION_START + LOG_REGION_OFFSET);

    printf(TERM_CURSOR_SAVE);
    printf(TERM_RESET_SCROLL_REGION);
    printf("\033[%d;%dr", LOG_REGION_START, LOG_REGION_END);
    printf("\033[%d;1H", target_line);                 // move cursor to the target line
    printf(TERM_INSERT_LINE);                          // insert a blank line and push others down
    printf(TERM_TRUNCATION_SAFETY_ON TERM_CLEAR_LINE); // no-wrap for long lines + clear line
    printf("\033[2m[%03u:%02u:%02u:%02u.%06u]\033[0m", days, hour, min, sec, us);
    printf(
        "%s[%s%s%s]\033[0m[%s] %s", color, domain_name(domain, 1), entity ? ":" : "", entity_name(entity, 1),
        level_name(level, 1), log_msg
    );
    printf(TERM_TRUNCATION_SAFETY_OFF);
    printf(TERM_SET_SCROLL_REGION(MENU_REGION_START, MENU_REGION_END));
    printf(TERM_CURSOR_RESTORE);
    fflush(stdout);
}
