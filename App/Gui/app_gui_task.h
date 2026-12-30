#ifndef APP_GUI_TASK_H
#define APP_GUI_TASK_H

/* 其他任务只能读取内存快照或提交打印请求。 */
void app_gui_request_mem(void);
void app_gui_get_mem(unsigned *total, unsigned *available);

#endif
