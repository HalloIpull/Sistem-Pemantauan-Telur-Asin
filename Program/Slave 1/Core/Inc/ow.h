#ifndef OW_H
#define OW_H

#include <stdint.h>
#include "main.h"

/* Jumlah sensor (satu pin per sensor). Pin diatur di ow.c -> channels[] */
#define OW_CH_COUNT  1U

/* Variabel diagnosis (Live Expressions) */
extern volatile uint8_t  ow_presence[OW_CH_COUNT];  /* 1 = sensor menjawab reset */
extern volatile uint32_t ow_ok[OW_CH_COUNT];        /* jumlah baca sukses */
extern volatile uint32_t ow_fail[OW_CH_COUNT];      /* jumlah baca gagal  */
extern volatile float    suhu[OW_CH_COUNT];      /* suhu (C), -999 jika belum ada / basi; diperbarui OW_Task() */

/* htim = timer dari CubeMX (mis. &htim7). Library mengatur sendiri
 * prescaler menjadi 1 tick = 1 us, jadi nilai di CubeMX bebas. */
void  OW_Init(TIM_HandleTypeDef *htim);   /* sekali, sebelum while(1) */
void  OW_Task(void);                      /* di while(1), non-blocking */
float OW_GetTemp(uint8_t ch);             /* suhu (C), -999 jika belum ada / basi */

/* Panggil dari HAL_TIM_PeriodElapsedCallback() untuk timer yang sama */
void  OW_TimerISR(void);

#endif /* OW_H */
