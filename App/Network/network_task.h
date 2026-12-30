#ifndef NETWORK_TASK_H
#define NETWORK_TASK_H

void vNetworkTask(void *argument);
/* 仅限网络任务。OTA 在两次 SPI 操作之间调用，不会递归启动下载。 */
void network_poll(void);

#endif
