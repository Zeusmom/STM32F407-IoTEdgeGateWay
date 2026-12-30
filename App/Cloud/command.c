#include "command.h"
#include "app_config.h"
#include "app_ota.h"
#include "app_tasks.h"
#include "bsp_gpio.h"
#include "bsp_uart.h"
#include "eth_mqtt.h"
#include "runtime_config.h"
#include "cJSON.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>
#include <stdlib.h>

#define COMMAND_QUEUE_DEPTH 4u

typedef struct
{
    uint16_t length;
    char payload[CLOUD_COMMAND_MAX_PAYLOAD];
} command_slot_t;

static command_slot_t s_queue[COMMAND_QUEUE_DEPTH];
static uint8_t s_read;
static uint8_t s_write;
static uint8_t s_count;
static uint8_t s_beep_pulse;
static TickType_t s_beep_deadline;

int command_enqueue(const char *payload, uint16_t length)
{
    if (payload == NULL || length == 0u || length >= CLOUD_COMMAND_MAX_PAYLOAD) return -1;
    if (s_count >= COMMAND_QUEUE_DEPTH) return -1;
    command_slot_t *slot = &s_queue[s_write];
    memcpy(slot->payload, payload, length);
    slot->payload[length] = '\0';
    slot->length = length;
    s_write = (uint8_t)((s_write + 1u) % COMMAND_QUEUE_DEPTH);
    ++s_count;
    return 0;
}

static int json_integer(const cJSON *item, int32_t *value)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < -2147483648.0 ||
        item->valuedouble > 2147483647.0 || item->valuedouble != (double)item->valueint)
        return 0;
    *value = (int32_t)item->valueint;
    return 1;
}

static int value_on(const cJSON *value, int *out)
{
    int32_t integer;
    if (cJSON_IsBool(value))
    {
        *out = cJSON_IsTrue(value) ? 1 : 0;
        return 1;
    }
    if (json_integer(value, &integer) && (integer == 0 || integer == 1))
    {
        *out = integer;
        return 1;
    }
    return 0;
}

static int parse_crc(const cJSON *item, uint32_t *crc)
{
    if (cJSON_IsString(item) && item->valuestring != NULL)
    {
        char *end = NULL;
        if (item->valuestring[0] == '-') return 0;
        unsigned long long parsed = strtoull(item->valuestring, &end, 0);
        if (end == item->valuestring || *end != '\0' || parsed > UINT32_MAX) return 0;
        *crc = (uint32_t)parsed;
        return 1;
    }
    if (cJSON_IsNumber(item) && item->valuedouble >= 0.0 &&
        item->valuedouble <= 4294967295.0 &&
        item->valuedouble == (double)(uint32_t)item->valuedouble)
    {
        *crc = (uint32_t)item->valuedouble;
        return 1;
    }
    return 0;
}

static void send_ack(int32_t id, const char *name, const char *status)
{
    cJSON *ack = cJSON_CreateObject();
    cJSON *state = cJSON_CreateObject();
    if (ack == NULL || state == NULL)
    {
        if (ack != NULL) cJSON_Delete(ack);
        if (state != NULL) cJSON_Delete(state);
        return;
    }

    cJSON_AddNumberToObject(ack, "cmd_id", id);
    cJSON_AddStringToObject(ack, "status", status);
    cJSON_AddStringToObject(ack, "cmd", name);
    if (strcmp(name, "led") == 0) cJSON_AddNumberToObject(state, "led", LED0_IS_ON() ? 1 : 0);
    if (strcmp(name, "beep") == 0) cJSON_AddNumberToObject(state, "beep", BEEP_IS_ON() ? 1 : 0);
    cJSON_AddNumberToObject(state, "interval", runtime_config_interval_s());
    if (!cJSON_AddItemToObject(ack, "state", state))
    {
        cJSON_Delete(state);
        cJSON_Delete(ack);
        return;
    }

    char *printed = cJSON_PrintUnformatted(ack);
    if (printed != NULL)
    {
        size_t length = strlen(printed);
        if (length <= UINT16_MAX &&
            eth_mqtt_publish_ack(printed, (uint16_t)length) != 0)
        {
            log_printf("[ACK] publish failed cmd_id=%ld\r\n", (long)id);
        }
        cJSON_free(printed);
    }
    cJSON_Delete(ack);
}

static void execute_command(const char *payload, uint16_t length)
{
    /* RK3568 commands are complete JSON objects with a positive correlation ID. */
    if (memchr(payload, '\0', length) != NULL) return;
    cJSON *root = cJSON_ParseWithLengthOpts(payload, (size_t)length + 1u, NULL, 1);
    if (root == NULL) return;

    const cJSON *id_item = cJSON_GetObjectItemCaseSensitive(root, "cmd_id");
    const cJSON *cmd_item = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(root, "val");
    int32_t id = 0;
    const char *name = cJSON_IsString(cmd_item) ? cmd_item->valuestring : NULL;
    const char *status = "rejected";

    if (!json_integer(id_item, &id) || id <= 0 ||
        name == NULL || *name == '\0')
    {
        cJSON_Delete(root);
        return;
    }

    if (strcmp(name, "led") == 0)
    {
        int on;
        if (value_on(value, &on))
        {
            if (on) LED0_ON(); else LED0_OFF();
            status = "executed";
        }
    }
    else if (strcmp(name, "beep") == 0)
    {
        int on = 1;
        if (value == NULL || value_on(value, &on))
        {
            if (on)
            {
                BEEP_ON();
                s_beep_pulse = 1u;
                s_beep_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(200u);
            }
            else
            {
                s_beep_pulse = 0u;
                BEEP_OFF();
            }
            status = "executed";
        }
    }
    else if (strcmp(name, "interval") == 0)
    {
        int32_t seconds;
        if (json_integer(value, &seconds) && seconds >= (int32_t)CLOUD_PUB_MIN_S &&
            seconds <= (int32_t)CLOUD_PUB_MAX_S)
        {
            runtime_config_set_interval_s((uint32_t)seconds);
            status = "executed";
        }
    }
    else if (strcmp(name, "mem") == 0)
    {
        app_tasks_log_mem();
        status = "executed";
    }
    else if (strcmp(name, "ota") == 0)
    {
        const cJSON *host = cJSON_GetObjectItemCaseSensitive(root, "host");
        const cJSON *port = cJSON_GetObjectItemCaseSensitive(root, "port");
        const cJSON *size = cJSON_GetObjectItemCaseSensitive(root, "size");
        const cJSON *crc_item = cJSON_GetObjectItemCaseSensitive(root, "crc");
        const cJSON *proto = cJSON_GetObjectItemCaseSensitive(root, "proto");
        int32_t port_value, size_value;
        uint32_t crc;
        if (!app_ota_pending() && cJSON_IsString(host) && host->valuestring != NULL &&
            cJSON_IsString(proto) && strcmp(proto->valuestring, "chunk1") == 0 &&
            json_integer(port, &port_value) && port_value > 0 && port_value <= UINT16_MAX &&
            json_integer(size, &size_value) && size_value > 0 &&
            parse_crc(crc_item, &crc))
        {
            app_ota_request(host->valuestring, (uint16_t)port_value,
                            (uint32_t)size_value, crc);
            status = app_ota_pending() ? "accepted" : "rejected";
        }
    }
    else
    {
        log_printf("[CMD] unknown: %s\r\n", name);
    }

    send_ack(id, name, status);
    cJSON_Delete(root);
}

void command_step(uint8_t online)
{
    if (s_beep_pulse && (int32_t)(xTaskGetTickCount() - s_beep_deadline) >= 0)
    {
        s_beep_pulse = 0u;
        BEEP_OFF();
    }
    if (!online)
    {
        /* Discard unexecuted commands from the previous MQTT session. */
        s_read = s_write = s_count = 0u;
        return;
    }
    if (s_count == 0u) return;
    command_slot_t *slot = &s_queue[s_read];
    execute_command(slot->payload, slot->length);
    s_read = (uint8_t)((s_read + 1u) % COMMAND_QUEUE_DEPTH);
    --s_count;
}
