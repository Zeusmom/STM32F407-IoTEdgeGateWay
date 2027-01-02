/**
  ******************************************************************************
  * @file    app_gui_task.h
  * @brief   跨任务请求和读取图形库内存统计
  *
  *  - 请求只设置标志，多次请求可合并，由界面任务完成堆遍历。
  *  - 查询返回总量和可用字节数；快照超过十五秒时两项均返回零。
  ******************************************************************************
  */
#ifndef APP_GUI_TASK_H
#define APP_GUI_TASK_H

/* 其他任务只能读取内存快照或提交打印请求。 */
void app_gui_request_mem(void);
void app_gui_get_mem(unsigned *total, unsigned *available);

#endif
