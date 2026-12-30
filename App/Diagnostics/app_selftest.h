#ifndef APP_SELFTEST_H
#define APP_SELFTEST_H

/* 采集任务在启动时运行一次，显示任务在使用外部内存之前等待完成。 */
void app_selftest_run(void);
void app_selftest_wait(void);

#endif
