idf_component_register(
  SRCS
    src/can_bus.cpp
    src/debug_led.cpp
    src/serial_port.cpp
    src/half_duplex_serial.cpp
    src/pwm_out.cpp
    src/audio_out.cpp
    src/beep.cpp
    src/sd_card.cpp
    src/sound_player.cpp
    src/wav_file.cpp
  INCLUDE_DIRS include
  REQUIRES
    esp_driver_twai esp_driver_gpio esp_driver_uart esp_driver_ledc
    esp_driver_i2s esp_driver_i2c esp_driver_spi esp_timer fatfs sdmmc
    esp_codec_dev)
