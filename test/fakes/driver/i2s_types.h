// fake: driver/i2s_types.h（ユニットテスト用。使う型だけ）
#ifndef FAKES__DRIVER__I2S_TYPES_H_
#define FAKES__DRIVER__I2S_TYPES_H_

typedef enum { I2S_NUM_0 = 0, I2S_NUM_1, I2S_NUM_2, I2S_NUM_AUTO } i2s_port_t;
typedef enum { I2S_ROLE_MASTER = 0, I2S_ROLE_SLAVE } i2s_role_t;
typedef enum {
  I2S_DATA_BIT_WIDTH_8BIT = 8,
  I2S_DATA_BIT_WIDTH_16BIT = 16,
  I2S_DATA_BIT_WIDTH_24BIT = 24,
  I2S_DATA_BIT_WIDTH_32BIT = 32
} i2s_data_bit_width_t;
typedef enum { I2S_SLOT_MODE_MONO = 1, I2S_SLOT_MODE_STEREO = 2 } i2s_slot_mode_t;

struct i2s_channel_obj_t
{
  bool enabled;
};
typedef struct i2s_channel_obj_t * i2s_chan_handle_t;

#endif  // FAKES__DRIVER__I2S_TYPES_H_
