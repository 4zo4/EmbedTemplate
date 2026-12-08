#include <stdint.h>

#include "log.h"
#include "log_marker.h"

const char *entity_name(uint8_t entity, bool cap)
{
    switch (entity) {
    case ENTITY_NONE:
        return cap ? "" : "none";
    case ENTITY_SIM:
        return cap ? "SIM" : "sim";
    case ENTITY_CLI:
        return cap ? "CLI" : "cli";
    case ENTITY_LOG:
        return cap ? "LOG" : "log";
    case ENTITY_GPIO:
        return cap ? "GPIO" : "gpio";
    case ENTITY_PCI:
        return cap ? "PCI" : "pci";
    case ENTITY_SYSCTRL:
        return cap ? "SYSCTRL" : "sysctrl";
    case ENTITY_TIMER:
        return cap ? "TIMER" : "timer";
    case ENTITY_UART:
        return cap ? "UART" : "uart";
    case ENTITY_DDR:
        return cap ? "DDR" : "ddr";
    case ENTITY_BLE:
        return cap ? "BLE" : "ble";
    case ENTITY_MQTT:
        return cap ? "MQTT" : "mqtt";
    default:
        return "";
    }
}

const char *domain_name(uint8_t domain, bool cap)
{
    switch (domain) {
    case DOMAIN_DEV:
        return cap ? "DEV" : "dev";
    case DOMAIN_SYS:
        return cap ? "SYS" : "sys";
    case DOMAIN_TEST:
        return cap ? "TEST" : "test";
    default:
        return "";
    }
}

const char *level_name(uint8_t level, bool cap)
{
    switch (level) {
    case LOG_LEVEL_NONE:
        return cap ? "NONE" : "none";
    case LOG_LEVEL_CRITICAL:
        return cap ? "CRITICAL" : "critical";
    case LOG_LEVEL_ERROR:
        return cap ? "ERROR" : "error";
    case LOG_LEVEL_WARNING:
        return cap ? "WARN" : "warn";
    case LOG_LEVEL_INFO:
        return cap ? "INFO" : "info";
    case LOG_LEVEL_DEBUG:
        return cap ? "DEBUG" : "debug";
    default:
        return "";
    }
}
