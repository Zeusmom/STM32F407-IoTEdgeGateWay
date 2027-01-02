/**
  ******************************************************************************
  * @file    command.c
  * @brief   下行命令的排队、参数检查、执行与回执
  *
  *  - 网络回调复制完整报文，网络任务每轮最多从队列取出一条执行。
  *  - 涉及总线的请求转给采集任务，完成后再按原命令编号发送回执。
  *  - 改址需引用本次会话中有效的探测编号；断线时撤销尚未使用的编号。
  ******************************************************************************
  */
#include "command.h"
#include "app_config.h"
#include "app_ota.h"
#include "app_tasks.h"
#include "device_control.h"
#include "bsp_log.h"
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

/* 只有网络任务投递操作，只有采集任务访问串口；结果由网络任务取走后才能复用此槽。 */
static const char *const rs_names[] = {"rs485_probe", "rs485_set_addr", "rs485_verify"};
static struct {
    volatile enum { EMPTY, QUEUED, RUNNING, DONE } phase;
    rs_action_t action;
    int32_t id, probe;
    TickType_t queued, armed;
    const char *status;
} rs;

int command_rs_take(rs_action_t *action)
{
    int taken = 0;
    taskENTER_CRITICAL();
    if (rs.phase == QUEUED) {
        /* 超过两秒仍未被采集任务取走的请求直接过期，避免延迟执行旧的写命令。 */
        if (xTaskGetTickCount() - rs.queued >= pdMS_TO_TICKS(2000u)) {
            rs.status = "expired";
            rs.phase = DONE;
        } else {
            rs.phase = RUNNING;
            *action = rs.action;
            taken = 1;
        }
    }
    taskEXIT_CRITICAL();
    return taken;
}

void command_rs_finish(const char *status)
{
    /* 这里只保存指针，调用方传入的状态字符串须一直有效到网络任务发出回执。 */
    taskENTER_CRITICAL();
    rs.status = status;
    rs.phase = DONE;
    taskEXIT_CRITICAL();
}

static int queue_rs(rs_action_t action, int32_t id, int32_t probe)
{
    if (!SENSOR_EN_RS485 || SENSOR_SIMULATE || app_ota_pending() || rs.phase != EMPTY)
        return 0;
    TickType_t now = xTaskGetTickCount();
    /* 写操作只能引用最近一次成功探测的命令编号，有效期从网络任务取走探测结果时算起。 */
    if (action == RS_WRITE && (!rs.probe || probe != rs.probe ||
        now - rs.armed >= pdMS_TO_TICKS(45000u))) return 0;
    rs.probe = 0; /* 探测编号只用一次，本次写入失败也不退回。 */
    taskENTER_CRITICAL();
    rs.action = action;
    rs.id = id;
    rs.queued = now;
    rs.phase = QUEUED;
    taskEXIT_CRITICAL();
    return 1;
}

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

/* 先检查数值能否无损表示为整数，防止小数命令编号被截断后与其他请求混淆。 */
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
    if (strcmp(name, "led") == 0) cJSON_AddNumberToObject(state, "led", device_led_on());
    if (strcmp(name, "beep") == 0) cJSON_AddNumberToObject(state, "beep", device_beep_on());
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
            LOG_WARN("[ACK] publish failed cmd_id=%ld\r\n", (long)id);
        }
        cJSON_free(printed);
    }
    cJSON_Delete(ack);
}

static void execute_command(const char *payload, uint16_t length)
{
    /* 命令必须是完整的 JSON 对象，回执按正整数编号关联。 */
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
            device_led_set((uint8_t)on);
            status = "executed";
        }
    }
    else if (strcmp(name, "beep") == 0)
    {
        int on = 1;
        if (value == NULL || value_on(value, &on))
        {
            if (device_beep_test((uint8_t)on)) status = "executed";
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
    else if (strncmp(name, "rs485_", 6) == 0)
    {
        int32_t probe = 0, old_addr, new_addr;
        /* 检测和验证只读；写入还需操作者明确确认已单独连接光照设备，并指定从 1 改为 2。 */
        int queued = 0;
        if (!strcmp(name, rs_names[RS_PROBE])) queued = queue_rs(RS_PROBE, id, 0);
        else if (!strcmp(name, rs_names[RS_VERIFY])) queued = queue_rs(RS_VERIFY, id, 0);
        else if (!strcmp(name, rs_names[RS_WRITE]) &&
                 cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "isolated")) &&
                 json_integer(cJSON_GetObjectItemCaseSensitive(root, "old_addr"), &old_addr) &&
                 json_integer(cJSON_GetObjectItemCaseSensitive(root, "new_addr"), &new_addr) &&
                 old_addr == 1 && new_addr == 2 && json_integer(value, &probe))
            queued = queue_rs(RS_WRITE, id, probe);
        if (queued) {
            cJSON_Delete(root);
            return; /* 等待采集任务完成，再发送最终回执。 */
        }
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
        if (rs.phase == EMPTY && !app_ota_pending() && cJSON_IsString(host) && host->valuestring != NULL &&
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
        LOG_WARN("[CMD] unknown: %s\r\n", name);
    }

    send_ack(id, name, status);
    cJSON_Delete(root);
}

void command_step(uint8_t online)
{
    if (!online)
    {
        /* 断线后丢弃旧会话中尚未执行的命令。 */
        s_read = s_write = s_count = 0u;
        taskENTER_CRITICAL();
        /* 已开始的串口事务允许结束，但清除旧编号，防止重连后向新会话发送旧回执。 */
        rs.probe = 0;
        if (rs.phase != RUNNING) rs.phase = EMPTY;
        else rs.id = 0;
        taskEXIT_CRITICAL();
        return;
    }
    taskENTER_CRITICAL();
    int done = rs.phase == DONE;
    if (done) rs.phase = EMPTY;
    taskEXIT_CRITICAL();
    if (done && rs.id) {
        if (!strcmp(rs.status, "probe_ok")) {
            rs.probe = rs.id;
            rs.armed = xTaskGetTickCount();
        }
        send_ack(rs.id, rs_names[rs.action], rs.status);
    }
    if (rs.probe && xTaskGetTickCount() - rs.armed >= pdMS_TO_TICKS(45000u))
        rs.probe = 0;
    if (s_count == 0u) return;
    command_slot_t *slot = &s_queue[s_read];
    execute_command(slot->payload, slot->length);
    s_read = (uint8_t)((s_read + 1u) % COMMAND_QUEUE_DEPTH);
    --s_count;
}
