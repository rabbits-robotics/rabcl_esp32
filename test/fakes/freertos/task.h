// fake: freertos/task.h（ユニットテスト用。タスクは作るだけで、動かさない。
// fake_state::RunTask() が、記録した関数をテストのスレッドでそのまま呼ぶ）
#ifndef FAKES__FREERTOS__TASK_H_
#define FAKES__FREERTOS__TASK_H_

#include "freertos/FreeRTOS.h"

typedef void (* TaskFunction_t)(void * arg);
typedef struct FakeTask * TaskHandle_t;

BaseType_t xTaskCreate(
  TaskFunction_t entry, const char * name, uint32_t stack_bytes, void * arg, UBaseType_t priority,
  TaskHandle_t * handle);
void vTaskDelay(TickType_t ticks);  // 偽の時計を進める
BaseType_t xTaskNotifyGive(TaskHandle_t task);
// 通知が来ていればすぐ戻る。来ていなければ、タスクが眠るところなので、テストへ戻す（fake_state::TaskSleeps を投げる）
uint32_t ulTaskNotifyTake(BaseType_t clear_on_exit, TickType_t ticks_to_wait);
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task);

#endif  // FAKES__FREERTOS__TASK_H_
