// fake: driver/i2c_master.h（ユニットテスト用。バスのハンドルと、応答の確認だけ）
#ifndef FAKES__DRIVER__I2C_MASTER_H_
#define FAKES__DRIVER__I2C_MASTER_H_

#include <cstdint>

#include "esp_err.h"

struct i2c_master_bus_t
{
  int unused;
};
typedef struct i2c_master_bus_t * i2c_master_bus_handle_t;

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int xfer_timeout_ms);

#endif  // FAKES__DRIVER__I2C_MASTER_H_
