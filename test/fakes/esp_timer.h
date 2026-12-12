// fake: esp_timer.h（ユニットテスト用。偽の時計。vTaskDelay で進む）
#ifndef FAKES__ESP_TIMER_H_
#define FAKES__ESP_TIMER_H_

#include <cstdint>

int64_t esp_timer_get_time(void);

#endif  // FAKES__ESP_TIMER_H_
