/**
  ******************************************************************************
  * @file    bsp_spi1_w25q.c
  * @brief   W25Q128 SPI Flash 驱动实现
  *
  *  调用约束：任务上下文使用（页编程等待上限 50 毫秒，扇区擦除等待上限 500 毫秒）。
  *  对外读写接口在驱动层取得互斥锁，内部不加锁的函数只供持锁路径调用。
  ******************************************************************************
  */
#include "bsp_spi1_w25q.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

extern SPI_HandleTypeDef hspi1;   /* main.c 中由 CubeMX 生成 */

/* SPI1/W25Q 多任务共享锁：storage_selftest（sensor 任务）与
 * offline_cache（cloud 任务）同为 prio 2，必须串行化整条 SPI 事务，
 * 否则片选/字节交错会让扫描读到脏数据。 */
static SemaphoreHandle_t s_w25_lock;

static void w25_lock(void)
{
    if (s_w25_lock != NULL)
    {
        (void)xSemaphoreTake(s_w25_lock, portMAX_DELAY);
    }
}

static void w25_unlock(void)
{
    if (s_w25_lock != NULL)
    {
        (void)xSemaphoreGive(s_w25_lock);
    }
}

/* 软件片选：低=选中 */
#define W25_CS_LOW()    HAL_GPIO_WritePin(W25_CS_GPIO_Port, W25_CS_Pin, GPIO_PIN_RESET)
#define W25_CS_HIGH()   HAL_GPIO_WritePin(W25_CS_GPIO_Port, W25_CS_Pin, GPIO_PIN_SET)

/* W25Q128 指令集 */
#define W25_CMD_WRITE_ENABLE   0x06u
#define W25_CMD_READ_STATUS1   0x05u
#define W25_CMD_READ_DATA      0x03u
#define W25_CMD_PAGE_PROGRAM   0x02u
#define W25_CMD_SECTOR_ERASE   0x20u
#define W25_CMD_JEDEC_ID       0x9Fu

#define SR1_BUSY               0x01u

/* ------------------------------ 基础收发 ---------------------------------- */
static uint8_t w25_spi_tx(const uint8_t *buf, uint16_t len)
{
    return (HAL_SPI_Transmit(&hspi1, (uint8_t *)buf, len, 100) == HAL_OK) ? W25_OK : W25_ERR_TIMEOUT;
}

static uint8_t w25_spi_rx(uint8_t *buf, uint16_t len)
{
    return (HAL_SPI_Receive(&hspi1, buf, len, 100) == HAL_OK) ? W25_OK : W25_ERR_TIMEOUT;
}

static uint8_t w25_send_addr_cmd(uint8_t cmd, uint32_t addr)
{
    uint8_t hdr[4];
    hdr[0] = cmd;
    hdr[1] = (uint8_t)(addr >> 16);
    hdr[2] = (uint8_t)(addr >> 8);
    hdr[3] = (uint8_t)addr;
    return w25_spi_tx(hdr, 4);
}

/* ------------------------------ 忙等待 ------------------------------------ */
static uint8_t w25_wait_busy(uint32_t timeout_ms)
{
    uint32_t t0 = HAL_GetTick();
    uint8_t cmd = W25_CMD_READ_STATUS1;
    uint8_t sr;

    for (;;)
    {
        W25_CS_LOW();
        if (w25_spi_tx(&cmd, 1) != W25_OK)
        {
            W25_CS_HIGH();
            return W25_ERR_TIMEOUT;
        }
        if (w25_spi_rx(&sr, 1) != W25_OK)
        {
            W25_CS_HIGH();
            return W25_ERR_TIMEOUT;
        }
        W25_CS_HIGH();

        if ((sr & SR1_BUSY) == 0)
        {
            return W25_OK;
        }
        if ((HAL_GetTick() - t0) > timeout_ms)
        {
            return W25_ERR_TIMEOUT;
        }
        vTaskDelay(1);   /* 需 FreeRTOS 上下文；1ms 让出 */
    }
}

/* ------------------------------ 接口 -------------------------------------- */
uint8_t w25_init(void)
{
    /* 必须在创建/启动任务之前调用，保证所有 W25Q 访问都有锁 */
    if (s_w25_lock == NULL)
    {
        s_w25_lock = xSemaphoreCreateMutex();
        configASSERT(s_w25_lock != NULL);
    }
    /* 初始化时主动拉高 PG8，确保首次访问前片选处于释放状态。 */
    W25_CS_HIGH();
    return W25_OK;
}

static uint8_t w25_read_jedec_id_nolock(uint8_t id[3])
{
    uint8_t cmd = W25_CMD_JEDEC_ID;

    W25_CS_LOW();
    if (w25_spi_tx(&cmd, 1) != W25_OK)
    {
        W25_CS_HIGH();
        return W25_ERR_TIMEOUT;
    }
    if (w25_spi_rx(id, 3) != W25_OK)
    {
        W25_CS_HIGH();
        return W25_ERR_TIMEOUT;
    }
    W25_CS_HIGH();
    return W25_OK;
}

static uint8_t w25_read_nolock(uint32_t addr, uint8_t *buf, uint32_t len)
{
    if (buf == NULL || len == 0 || (addr + len) > W25_TOTAL_SIZE)
    {
        return W25_ERR_PARAM;
    }

    W25_CS_LOW();
    if (w25_send_addr_cmd(W25_CMD_READ_DATA, addr) != W25_OK)
    {
        W25_CS_HIGH();
        return W25_ERR_TIMEOUT;
    }
    uint8_t ret = w25_spi_rx(buf, (uint16_t)len);
    W25_CS_HIGH();
    return ret;
}

/* 同一次跨页写入在外层持锁，每到新页都要重新写使能并等待该页编程完成。 */
static uint8_t w25_write_nolock(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    if (buf == NULL || len == 0 || (addr + len) > W25_TOTAL_SIZE)
    {
        return W25_ERR_PARAM;
    }

    while (len > 0u)
    {
        uint32_t page_off = addr % W25_PAGE_SIZE;
        uint32_t chunk = W25_PAGE_SIZE - page_off;
        if (chunk > len)
        {
            chunk = len;
        }

        /* 每一页编程前都要重新使能写入 */
        uint8_t cmd = W25_CMD_WRITE_ENABLE;
        W25_CS_LOW();
        if (w25_spi_tx(&cmd, 1) != W25_OK)
        {
            W25_CS_HIGH();
            return W25_ERR_TIMEOUT;
        }
        W25_CS_HIGH();

        /* 发送页编程指令、起始地址和本页数据 */
        W25_CS_LOW();
        if (w25_send_addr_cmd(W25_CMD_PAGE_PROGRAM, addr) != W25_OK)
        {
            W25_CS_HIGH();
            return W25_ERR_TIMEOUT;
        }
        if (w25_spi_tx(buf, (uint16_t)chunk) != W25_OK)
        {
            W25_CS_HIGH();
            return W25_ERR_TIMEOUT;
        }
        W25_CS_HIGH();

        if (w25_wait_busy(50) != W25_OK)   /* 页编程 tPP 典型 0.7ms / 最大 3ms */
        {
            return W25_ERR_TIMEOUT;
        }

        addr += chunk;
        buf  += chunk;
        len  -= chunk;
    }
    return W25_OK;
}

static uint8_t w25_erase_sector_nolock(uint32_t addr)
{
    addr -= (addr % W25_SECTOR_SIZE);   /* 对齐到 4KB 扇区边界 */

    uint8_t cmd = W25_CMD_WRITE_ENABLE;
    W25_CS_LOW();
    if (w25_spi_tx(&cmd, 1) != W25_OK)
    {
        W25_CS_HIGH();
        return W25_ERR_TIMEOUT;
    }
    W25_CS_HIGH();

    W25_CS_LOW();
    if (w25_send_addr_cmd(W25_CMD_SECTOR_ERASE, addr) != W25_OK)
    {
        W25_CS_HIGH();
        return W25_ERR_TIMEOUT;
    }
    W25_CS_HIGH();

    return w25_wait_busy(500);          /* 扇区擦除典型 45ms / 最大 400ms */
}

static uint8_t w25_read_status1_nolock(void)
{
    uint8_t cmd = W25_CMD_READ_STATUS1;
    uint8_t sr = 0;

    W25_CS_LOW();
    if (w25_spi_tx(&cmd, 1) == W25_OK)
    {
        w25_spi_rx(&sr, 1);
    }
    W25_CS_HIGH();
    return sr;
}

/* ---------------------------- 带锁的对外接口 ------------------------------ */
uint8_t w25_read_jedec_id(uint8_t id[3])
{
    uint8_t ret;
    w25_lock();
    ret = w25_read_jedec_id_nolock(id);
    w25_unlock();
    return ret;
}

uint8_t w25_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint8_t ret;
    w25_lock();
    ret = w25_read_nolock(addr, buf, len);
    w25_unlock();
    return ret;
}

uint8_t w25_write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    uint8_t ret;
    w25_lock();
    ret = w25_write_nolock(addr, buf, len);
    w25_unlock();
    return ret;
}

uint8_t w25_erase_sector(uint32_t addr)
{
    uint8_t ret;
    w25_lock();
    ret = w25_erase_sector_nolock(addr);
    w25_unlock();
    return ret;
}

uint8_t w25_read_status1(void)
{
    uint8_t ret;
    w25_lock();
    ret = w25_read_status1_nolock();
    w25_unlock();
    return ret;
}
