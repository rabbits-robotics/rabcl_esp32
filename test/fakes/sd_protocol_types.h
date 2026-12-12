// fake: sd_protocol_types.h（ユニットテスト用。使う項目だけ）
#ifndef FAKES__SD_PROTOCOL_TYPES_H_
#define FAKES__SD_PROTOCOL_TYPES_H_

typedef struct {
  int slot;
  int max_freq_khz;
} sdmmc_host_t;

struct sdmmc_card_t
{
  int unused;
};

#endif  // FAKES__SD_PROTOCOL_TYPES_H_
