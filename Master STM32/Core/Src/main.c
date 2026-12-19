/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : STM32 master - cooperative non-blocking revision
  * Runtime state machines; no HAL_Delay or busy-wait in application code.
  * STM32F1 internal Flash and HAL internals can still stall execution briefly.
  * Protokol lama: frame 64 byte; AA/AB/BB/CC tetap kompatibel ESP32 v3.
  * Retry hanya kegagalan transfer lokal; ACK end-to-end belum diaktifkan.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
/* LCD PCF8574 is initialized by the asynchronous state machine below. */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c2;

IWDG_HandleTypeDef hiwdg;

SPI_HandleTypeDef hspi1;
DMA_HandleTypeDef hdma_spi1_tx;

TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;
DMA_HandleTypeDef hdma_usart1_rx;

/* USER CODE BEGIN PV */
#define RX_BUFFER_SIZE 128
#define SPI_FRAME_SIZE 64
#define SPI_HEADER 0xAA
#define SPI_MAX_PAYLOAD (SPI_FRAME_SIZE - 3)
#define LCD_ADDR (0x27 << 1)
#define LCD_COLS     16
#define LCD_TX_SIZE  ((1 + LCD_COLS) * 4)
#define DBG_SIZE 1024
#define HARI_MAX            999
#define SET_TIMEOUT_S       30
#define TIME_READ_DELAY_MS  20
#define interval  1500
#define kedapKedipTarget 200
#define LCD_INIT_STEPS 9U
static volatile uint8_t lcdInitStep = 0;
static volatile uint8_t lcdInitInFlight = 0;
static const uint8_t lcdInitValues[LCD_INIT_STEPS] =
    {0x03, 0x03, 0x03, 0x02, 0x28, 0x08, 0x01, 0x06, 0x0C};
static const uint8_t lcdInitWaitMs[LCD_INIT_STEPS] =
    {5, 1, 1, 1, 1, 1, 3, 1, 1};
static char lcdLine[2][LCD_COLS + 1];
static uint8_t lcdTx[LCD_TX_SIZE];
static volatile uint8_t lcdBusy = 0;
static volatile uint8_t lcdDirty = 0;
static volatile uint32_t lcdRetryAt = 0;
static volatile uint8_t lcdWaitArmed = 0;
static uint32_t lcdT0 = 0, lcdBusySince = 0;
static uint8_t dbgBuf[DBG_SIZE];
static volatile uint16_t dbgHead = 0, dbgTail = 0, dbgInFlight = 0;
static uint8_t spiPend[SPI_FRAME_SIZE];
static volatile uint8_t spiPendFlag = 0;
static volatile uint8_t spiBusy = 0;
static volatile uint8_t spiDone = 0;
static volatile uint8_t spiError = 0;
static volatile uint32_t spiErrorCode = 0;

/* --- BARU: pemulihan SPI yang tersangkut --- */
static uint32_t spiT0 = 0;
#define SPI_CS_SETUP_US 30U
static uint8_t spiSetupPending = 0;
static uint8_t spiCycleCounter = 0;
static uint32_t spiCsAt = 0, spiCsTick = 0;
static uint8_t  spiFail = 0;
#define SPI_STUCK_MS 200U
#define SPI_MAX_RETRY 3U  /* tiga pengiriman ulang setelah percobaan awal */

uint8_t rx_buffer[RX_BUFFER_SIZE];
uint8_t clean_buf[RX_BUFFER_SIZE];
uint8_t spi_frame[SPI_FRAME_SIZE];
volatile uint16_t rx_length = 0;
uint8_t mintaSlave1[] = {0x01, 'G', 'E', 'T', '_', 'T', 'M', 'P'};
uint8_t mintaSlave2[] = {0x02, 'G', 'E', 'T', '_', 'T', 'M', 'P'};

//Lampu
uint8_t ledSlave2[] = {0x02, 'L', 'E', 'D', '_', 'O', 'N'};
uint8_t ledSlave2Mati[] = {0x02, 'L', 'E', 'D', '_', 'O', 'F', 'F'};
typedef enum{
	STATE_IDLE,
	STATE_SEND,
	STATE_TX,
	STATE_REPLY
} STATE_MASTER;
volatile STATE_MASTER currentState = STATE_IDLE;
volatile uint8_t timer = 0;
volatile uint8_t timeout_flag = 0;
volatile uint8_t dataSiap_flag = 0;
/* --- BARU: WATCHDOG --- */
#define WDG_STUCK_MS      3000   // state UART macet > 3 dtk -> recover software
#define WDG_MAX_RECOVER   3      // recover berturut-turut gagal -> biarkan WDG reset MCU
static STATE_MASTER wdgLastState = STATE_IDLE;
static uint32_t wdgStateT0 = 0;
static uint8_t  wdgRecoverCnt = 0;
static volatile uint8_t uartRxAbortPending = 0;
static volatile uint8_t uartAbortPending = 0, uartAbortDone = 0;
static uint32_t uartRxAbortAt = 0, uartAbortAt = 0;
#define UART_ABORT_TIMEOUT_MS 200U
//saklar
volatile uint32_t waktuTombol = 0;
volatile uint8_t button = 0;
uint8_t ledState = 0;
static uint8_t ledRetry = 0;
uint8_t slaveAktif = 1;
volatile uint8_t cmdLed = 0;
static const uint16_t btnPin[3] = {GPIO_PIN_3, GPIO_PIN_4, GPIO_PIN_5};  // SET, UP, DOWN
#define SPI_HDR_READ   0xAB
#define SPI_HDR_TIME   0xBB
#define TIME_RETRY_MS  5000
static uint8_t spiRx[SPI_FRAME_SIZE];
static volatile uint8_t spiRxDone = 0;
static uint8_t spiPendRead = 0;
static uint8_t timeReq = 1;
static uint8_t timeStage = 0;
static uint32_t timeT0 = 0, timeNext = 0;
volatile uint8_t jam = 0, menit = 0, detik = 0;
uint16_t hari = 1;
static uint16_t target = 5, targetBackup = 5;   // target pengasinan
static volatile uint8_t tickFlag = 0;
static uint32_t lastSec = 0;
static uint8_t timeValid = 0, dateValid = 0;
static uint32_t startDay = 0, todayDay = 0;
static uint8_t screen = 0, screenSec = 0, setMode = 0, setIdle = 0;
static char sAir[8] = "--", sLuar[8] = "--";
#define FLASH_SIZE_REG (*(volatile uint16_t*)0x1FFFF7E0UL)
#define SAVE_MAGIC 0xA5A55A5AUL
typedef struct { uint32_t magic; uint32_t startDay; uint16_t hari; uint16_t target; } SaveData;
/* F1 single-bank Flash: poll once per loop, never wait on BSY in software.
 * CPU instruction fetch from the same bank may nevertheless stall.
 * Existing last-page storage format is preserved; page must be reserved.
 */
static SaveData saveSnapshot;
static uint8_t saveRequested = 0, flashStage = 0, flashIndex = 0;
static uint32_t flashStarted = 0, flashRetryAt = 0;
static uint8_t flashRetryArmed = 0;
#define FLASH_JOB_TIMEOUT_MS 200U
#define FLASH_RETRY_MS 5000U
#define SPI_HDR_CMD   0xCC
#define CMD_POLL_MS   1000
static uint8_t  queryCmd = 0;
static uint32_t cmdNext = 0;
static volatile uint8_t webLedPending = 0;
static uint8_t  webLed = 0;
static uint8_t  ledTarget = 0;
static uint16_t sentHari = 0, sentTarget = 0;
static uint32_t cycNext = 0;
/* --- BARU: jeda antar frame SPI + antrean kirim + kesehatan ESP32 --- */
#define SPI_GAP_MS    30        // jeda minimum antar frame (ESP32 perlu waktu re-arm)
#define ESP_DEAD_MS   30000     // tidak ada balasan valid dari ESP32 -> reset SPI
#define TXQ_SIZE      16        // ring buffer: 15 slot + satu frame aktif
typedef struct { uint8_t id; uint8_t len; uint8_t data[SPI_MAX_PAYLOAD]; } TxItem;
static TxItem   txq[TXQ_SIZE];
static uint8_t  txHead = 0, txTail = 0;
static uint32_t spiEndAt = 0;
static uint32_t espLastOk = 0, espRecoverAt = 0, espDbgAt = 0;
#define HEALTH_LOG_MS 10000U
#define SENSOR_STALE_MS 30000U
static uint32_t healthAt = 0;
static uint32_t spiTxOK = 0, spiRxOK = 0, spiErrors = 0;
static uint32_t spiRetries = 0, spiDrops = 0, spiRecoveries = 0, txQOverflow = 0;
static uint32_t lastSensorRx[2] = {0, 0};
static uint32_t lastSensorTx[2] = {0, 0};
static uint32_t sensorRxCount[2] = {0, 0};
static uint32_t sensorTxCount[2] = {0, 0};
/* Startup commissioning and PB3 manual check: one request per slave, no retry. */
typedef enum { COMM_WARMUP, COMM_DRAIN, COMM_SEND1, COMM_WAIT1, COMM_GAP,
               COMM_SEND2, COMM_WAIT2, COMM_PAGE1, COMM_PAGE2,
               COMM_INIT, COMM_READY, COMM_RUN } CommissionState;
static CommissionState commState = COMM_WARMUP;
static uint32_t commAt = 0;
/* Manual check borrows UART only for the two diagnostic requests.
 * HOLD prevents new normal requests; OWNED also suppresses the TIM2 ISR.
 * During DRAIN, the existing normal transaction is allowed to finish. */
static uint8_t manualCheck = 0;
static volatile uint8_t manualUartHold = 0, manualUartOwned = 0;
static uint8_t manualSavedSlave = 1;
static uint8_t commGaram = 0, commWater = 0, commAir = 0, commLuar = 0;
static uint8_t commCmd1[] = {0x01, 'G','E','T','_','C','H','K'};
#define COMM_WARMUP_MS 5000U
#define COMM_REPLY_MS 1200U
#define COMM_GAP_MS 200U
#define COMM_PAGE_MS 3000U
#define COMM_MANUAL_WAIT_MS  3000U  // durasi lama manual
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_TIM2_Init(void);
static void MX_SPI1_Init(void);
static void MX_I2C2_Init(void);
static void MX_IWDG_Init(void);
/* USER CODE BEGIN PFP */
static void debugPrint(const char *s);
void requestSlave(void);
void kirimSlave3(uint8_t id, const uint8_t *data, uint16_t len);
static void startRx(void);
static void parseSuhu(const uint8_t *buf, uint16_t len, char *out, uint8_t outSize);
static void setSuhuStr(uint8_t slave, const char *v);
static void lcdSetLine(uint8_t row, const char *label, const char *val);
static void lcdPut(uint8_t row, const char *s);
static void lcdRecover(void);
static void lcdTask(void);
static void updateSuhu(uint8_t slave, const uint8_t *buf, uint16_t len);
static void debugWrite(const uint8_t *d, uint16_t len);
static void debugTask(void);
static void spiRecover(const char *why);
static void spiTask(void);
static uint8_t uartRxReady(void);
static void flashTask(void);
static void timeTask(void);
static void uiRender(void);
static void uiTask(void);
static void buttonTask(void);
static void btnPress(uint8_t i);
static void setExit(uint8_t ok);
static void clockTick(void);
static uint32_t saveAddr(void);
static void saveLoad(void);
static void saveWrite(void);
static uint8_t sendLed(uint8_t on);
static void cycleTask(void);
static void wdgTask(void);
static void txEnqueue(uint8_t id, const uint8_t *d, uint16_t len);
static void txPump(void);
static void espTask(void);
static void spiTransferFailed(const char *why);
static void cancelQuery(uint32_t now);
static void healthTask(void);
static void commissioningTask(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void debugWrite(const uint8_t *d, uint16_t len){
	for(uint16_t i = 0; i < len; i++){
		uint16_t next = (dbgHead + 1) & (DBG_SIZE - 1);
		if(next == dbgTail) break;
		dbgBuf[dbgHead] = d[i];
		dbgHead = next;
	}
}
static void debugPrint(const char *s){
	debugWrite((const uint8_t*)s, strlen(s));
}
static void debugTask(void){
	if(flashStage || dbgInFlight || dbgHead == dbgTail) return;
	if(huart2.gState != HAL_UART_STATE_READY) return;
	uint16_t head = dbgHead, tail = dbgTail;
	uint16_t len = (head > tail) ? (head - tail) : (DBG_SIZE - tail);
	dbgInFlight = len;
	if(HAL_UART_Transmit_IT(&huart2, &dbgBuf[tail], len) != HAL_OK){
		dbgInFlight = 0;
	}
}
void kirimSlave3(uint8_t id, const uint8_t *data, uint16_t len){
	if(len > SPI_MAX_PAYLOAD) len = SPI_MAX_PAYLOAD;
	memset(spiPend, 0, SPI_FRAME_SIZE);
	spiPend[0] = SPI_HEADER;
	spiPend[1] = id;
	spiPend[2] = (uint8_t)len;
	memcpy(&spiPend[3], data, len);
	spiPendRead = 0;
	spiPendFlag = 1;
}
/* --- BARU: antrean kirim, data tidak lagi dibuang diam-diam --- */
static void txEnqueue(uint8_t id, const uint8_t *d, uint16_t len){

    if(d == NULL || len == 0) return;

    if(len > SPI_MAX_PAYLOAD)
        len = SPI_MAX_PAYLOAD;

    uint8_t next = (txHead + 1) & (TXQ_SIZE - 1);

    if(next == txTail){
        txTail = (txTail + 1) & (TXQ_SIZE - 1);
        txQOverflow++;
    }

    txq[txHead].id = id;
    txq[txHead].len = (uint8_t)len;

    memcpy(txq[txHead].data, d, len);

    txHead = next;
}
static void txPump(void){
	if(txHead == txTail) return;
	if(timeStage != 0 || spiPendFlag || spiBusy) return;
	kirimSlave3(txq[txTail].id, txq[txTail].data, txq[txTail].len);
	/* Salinan dalam spiPend tetap dimiliki SPI sampai selesai/retry habis. */
    txTail = (txTail + 1) & (TXQ_SIZE - 1);
    spiFail = 0;
}
/* --- SPI recovery: hentikan transfer lama sebelum init ulang --- */
static void spiRecover(const char *why){
    /* Akhiri transaksi slave sebelum reset peripheral master. */
    SPI1_CS_GPIO_Port->BSRR = SPI1_CS_Pin;
    /* Stop hardware directly; do not wait inside HAL_SPI_Abort().
     * SPI1 TX uses DMA1 channel 3 in the existing CubeMX project. */
    /* Hanya IRQ SPI1 dan DMA TX SPI1; jangan ganggu DMA USART1. */
    HAL_NVIC_DisableIRQ(SPI1_IRQn);
    HAL_NVIC_DisableIRQ(DMA1_Channel3_IRQn);
    CLEAR_BIT(SPI1->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN |
                        SPI_CR2_TXEIE | SPI_CR2_RXNEIE | SPI_CR2_ERRIE);
    CLEAR_BIT(DMA1_Channel3->CCR, DMA_CCR_EN | DMA_CCR_TCIE |
                                  DMA_CCR_HTIE | DMA_CCR_TEIE);
    DMA1->IFCR = DMA_IFCR_CGIF3;
    __HAL_RCC_SPI1_FORCE_RESET();
    __HAL_RCC_SPI1_RELEASE_RESET();
    (void)HAL_SPI_DeInit(&hspi1);
    HAL_NVIC_ClearPendingIRQ(SPI1_IRQn);
    HAL_NVIC_ClearPendingIRQ(DMA1_Channel3_IRQn);
    spiBusy = 0;
    spiSetupPending = 0;
    spiDone = 0;
    spiError = 0;
    spiRxDone = 0;
    MX_SPI1_Init();
    HAL_NVIC_EnableIRQ(DMA1_Channel3_IRQn);
    HAL_NVIC_EnableIRQ(SPI1_IRQn);
    SPI1_CS_GPIO_Port->BSRR = SPI1_CS_Pin;
    spiEndAt = HAL_GetTick();
    spiRecoveries++;
    debugPrint(why);
}

/* GET_TIME/GET_CMD adalah transaksi dua tahap. Jika gagal, mulai query baru,
 * bukan mengulang frame READ secara buta (slave dapat sudah mengonsumsinya). */
static void cancelQuery(uint32_t now){
    if(queryCmd) cmdNext = now + CMD_POLL_MS;
    else         timeNext = now + TIME_RETRY_MS;
    timeStage = 0;
    spiRxDone = 0;
    spiPendFlag = 0;
    spiPendRead = 0;
    spiFail = 0;
}

static void spiTransferFailed(const char *why){
    char log[96];
    spiErrors++;
    snprintf(log, sizeof(log), "SPI FAIL hdr=%02X id=%u err=%08lX try=%u\r\n",
             (unsigned)spiPend[0], (unsigned)spiPend[1],
             (unsigned long)spiErrorCode, (unsigned)(spiFail + 1U));
    debugPrint(log);
    spiRecover(why);

    if(timeStage != 0){
        cancelQuery(HAL_GetTick());
        return;
    }
    if(spiPendFlag && spiFail < SPI_MAX_RETRY){
        spiFail++;
        spiRetries++;
        /* spiPend tidak diubah; spiTask mengirim ulang setelah gap. */
        return;
    }
    if(spiPendFlag){
        spiDrops++;
        debugPrint("SPI DROP: retry habis\r\n");
    }
    spiPendFlag = 0;
    spiPendRead = 0;
    spiFail = 0;
}

static void spiTask(void){
    uint32_t now = HAL_GetTick();
    if(spiBusy && spiError){
        spiTransferFailed("SPI callback error, recovery\r\n");
        return;
    }
    if(spiBusy && (now - spiT0) >= SPI_STUCK_MS){
        spiErrorCode = HAL_SPI_GetError(&hspi1);
        spiTransferFailed("SPI timeout, recovery\r\n");
        return;
    }
    if(spiBusy && spiSetupPending){
        /* DWT elapsed check; fallback to SysTick if cycle counter unavailable. */
        uint32_t cycles = (SystemCoreClock / 1000000U) * SPI_CS_SETUP_US;
        if(spiCycleCounter){
            if((uint32_t)(DWT->CYCCNT - spiCsAt) < cycles &&
               (uint32_t)(now - spiCsTick) < 2U) return;
        } else if((uint32_t)(now - spiCsTick) < 2U) return;

        spiSetupPending = 0;
        if(HAL_SPI_GetState(&hspi1) != HAL_SPI_STATE_READY){
            spiErrorCode = HAL_SPI_GetError(&hspi1);
            spiTransferFailed("SPI not ready after CS setup, recovery\r\n");
            return;
        }
        HAL_StatusTypeDef st = spiPendRead
            ? HAL_SPI_TransmitReceive_IT(&hspi1, spi_frame, spiRx, SPI_FRAME_SIZE)
            : HAL_SPI_Transmit_DMA(&hspi1, spi_frame, SPI_FRAME_SIZE);
        if(st != HAL_OK){
            spiErrorCode = HAL_SPI_GetError(&hspi1);
            spiTransferFailed("SPI HAL start gagal, recovery\r\n");
        }
        return;
    }
    if(spiBusy && spiDone){
        if(SPI1->SR & SPI_SR_BSY) return;
        SPI1_CS_GPIO_Port->BSRR = SPI1_CS_Pin;
        spiDone = 0;
        spiBusy = 0;
        spiEndAt = now;
        if(spiPendRead){
            spiRxOK++;
            spiRxDone = 1; /* hanya setelah transaksi selesai dan CS HIGH */
        } else {
            spiTxOK++;
            /* Statistik transfer lokal, bukan ACK penerimaan ESP32. */
            uint8_t id = spiPend[1];
            if((id == 1 || id == 2) && spiPend[2] > 0 &&
               memcmp(&spiPend[3], "LED_", 4) != 0 &&
               memcmp(&spiPend[3], "NO RESPON", 9) != 0){
                lastSensorTx[id-1] = now;
                sensorTxCount[id-1]++;
            }
        }
        spiPendFlag = 0;
        spiPendRead = 0;
        spiFail = 0;
    }
    if(!flashStage && spiPendFlag && !spiBusy && (now - spiEndAt) >= SPI_GAP_MS){
        /* Cek kesiapan SPI sebelum menandai busy dan menurunkan CS. */
        if(HAL_SPI_GetState(&hspi1) != HAL_SPI_STATE_READY){
            if((now - spiEndAt) >= SPI_STUCK_MS){
                spiErrorCode = HAL_SPI_GetError(&hspi1);
                spiTransferFailed("SPI peripheral not ready, recovery\r\n");
            }
            return;
        }

        memcpy(spi_frame, spiPend, SPI_FRAME_SIZE);
        spiDone = 0;
        spiError = 0;
        spiErrorCode = 0;
        spiBusy = 1;
        spiT0 = now;
        if(spiPendRead){
            spiRxDone = 0;
            memset(spiRx, 0, sizeof(spiRx));
        }
        SPI1_CS_GPIO_Port->BSRR = (uint32_t)SPI1_CS_Pin << 16U;
        spiCsAt = DWT->CYCCNT;
        spiCsTick = HAL_GetTick();
        spiSetupPending = 1;
        /* Return now: UART/LCD/buttons/watchdog remain serviceable. */
    }
}

static uint32_t saveAddr(void){
    uint32_t kb = FLASH_SIZE_REG;
    /* This state machine targets F1 single-bank devices only. */
    if(kb < 32U || kb > 512U) return 0U;
    return 0x08000000UL + kb * 1024UL - (uint32_t)FLASH_PAGE_SIZE;
}
static void saveLoad(void){
    uint32_t addr = saveAddr();
    if(!addr) return;
    const SaveData *s = (const SaveData*)addr;
    if(s->magic == SAVE_MAGIC){
        startDay = s->startDay;
        hari   = (s->hari >= 1 && s->hari <= HARI_MAX) ? s->hari : 1;
        target = (s->target >= 1 && s->target <= HARI_MAX) ? s->target : 5;
    }
}
static void saveWrite(void){
    /* Only request persistence; never wait for erase/program here. */
    saveRequested = 1;
}
static void flashFinish(uint8_t ok){
    CLEAR_BIT(FLASH->CR, FLASH_CR_PER | FLASH_CR_PG);
    FLASH->SR = FLASH_SR_EOP | FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
    (void)HAL_FLASH_Lock();
    flashStage = 0;
    if(!ok){
        saveRequested = 1;
        flashRetryAt = HAL_GetTick();
        flashRetryArmed = 1;
        debugPrint("FLASH SAVE FAIL\r\n");
    } else {
        debugPrint("FLASH SAVE OK\r\n");
    }
}
static void flashTask(void){
    uint32_t now = HAL_GetTick();
    uint32_t addr = saveAddr();
    if(!addr){
        if(saveRequested){
            saveRequested = 0;
            debugPrint("FLASH SAVE unsupported size\r\n");
        }
        return;
    }
    if(flashStage != 0){
        if(FLASH->SR & FLASH_SR_BSY){
            /* Never modify a busy controller. IWDG is the final fallback. */
            if((now - flashStarted) >= FLASH_JOB_TIMEOUT_MS){
                NVIC_SystemReset();
            }
            return;
        }
        if(FLASH->SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)){
            flashFinish(0);
            return;
        }
        if(flashStage == 1){
            CLEAR_BIT(FLASH->CR, FLASH_CR_PER);
            FLASH->SR = FLASH_SR_EOP;
            flashStage = 2;
        } else if(flashStage == 3){
            CLEAR_BIT(FLASH->CR, FLASH_CR_PG);
            FLASH->SR = FLASH_SR_EOP;
            flashIndex++;
            flashStage = 2;
        }
        if(flashIndex >= 6U){
            const SaveData *cur = (const SaveData*)addr;
            flashFinish(cur->magic == saveSnapshot.magic &&
                        cur->startDay == saveSnapshot.startDay &&
                        cur->hari == saveSnapshot.hari &&
                        cur->target == saveSnapshot.target);
            return;
        }
        /* Issue one halfword per pass. Write the validity magic last. */
        static const uint8_t order[6] = {4, 6, 8, 10, 0, 2};
        uint16_t half;
        memcpy(&half, (const uint8_t*)&saveSnapshot + order[flashIndex], sizeof(half));
        SET_BIT(FLASH->CR, FLASH_CR_PG);
        flashStarted = now;
        flashStage = 3;
        *(__IO uint16_t*)(addr + order[flashIndex]) = half;
        return;
    }
    if(!saveRequested) return;
    if(flashRetryArmed){
        if((uint32_t)(now - flashRetryAt) < FLASH_RETRY_MS) return;
        flashRetryArmed = 0;
    }
    /* Do not start a Flash job in the middle of a bus transaction. */
    if(spiBusy || spiPendFlag || timeStage || currentState != STATE_IDLE ||
       uartRxAbortPending || uartAbortPending || lcdBusy || dbgInFlight ||
       huart1.RxState != HAL_UART_STATE_READY ||
       huart1.gState != HAL_UART_STATE_READY ||
       (FLASH->SR & FLASH_SR_BSY)) return;
    const SaveData *cur = (const SaveData*)addr;
    saveRequested = 0;
    if(cur->magic == SAVE_MAGIC && cur->startDay == startDay &&
       cur->hari == hari && cur->target == target) return;
    saveSnapshot = (SaveData){SAVE_MAGIC, startDay, hari, target};
    if(HAL_FLASH_Unlock() != HAL_OK){
        saveRequested = 1;
        flashRetryAt = now;
        flashRetryArmed = 1;
        return;
    }
    FLASH->SR = FLASH_SR_EOP | FLASH_SR_PGERR | FLASH_SR_WRPRTERR;
    flashIndex = 0;
    flashStarted = now;
    flashStage = 1;
    SET_BIT(FLASH->CR, FLASH_CR_PER);
    FLASH->AR = addr;
    SET_BIT(FLASH->CR, FLASH_CR_STRT);
}
static uint32_t daysFromCivil(uint16_t y, uint8_t m, uint8_t d){
	int32_t yy = (int32_t)y - (m <= 2);
	uint32_t era = yy / 400;
	uint32_t yoe = yy - era * 400;
	uint32_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}
static uint8_t* lcdPack(uint8_t *p, uint8_t b, uint8_t rs){
	uint8_t hi = b & 0xF0;
	uint8_t lo = (b << 4) & 0xF0;
	uint8_t f  = rs ? 0x09 : 0x08;
	*p++ = hi | f | 0x04;
	*p++ = hi | f;
	*p++ = lo | f | 0x04;
	*p++ = lo | f;
	return p;
}
static void lcdPut(uint8_t row, const char *s){
	char tmp[LCD_COLS + 1];
	snprintf(tmp, sizeof(tmp), "%-16.16s", s);
	if(strcmp(tmp, lcdLine[row]) == 0) return;
	memcpy(lcdLine[row], tmp, sizeof(tmp));
	lcdDirty |= (1 << row);
}
static void lcdSetLine(uint8_t row, const char *label, const char *val){
	char tmp[LCD_COLS + 1];
	uint8_t num = (val[0] >= '0' && val[0] <= '9') ||
	              (val[0] == '-' && val[1] >= '0' && val[1] <= '9');
	if(num){
		snprintf(tmp, sizeof(tmp), "%s%-7s", label, val);
		tmp[14] = (char)0xDF;
		tmp[15] = 'C';
		tmp[16] = '\0';
	} else {
		snprintf(tmp, sizeof(tmp), "%s%s", label, val);
	}
	lcdPut(row, tmp);
}
static void lcdRecover(void){
    HAL_I2C_DeInit(&hi2c2);
    __HAL_RCC_I2C2_FORCE_RESET();
    __HAL_RCC_I2C2_RELEASE_RESET();
    MX_I2C2_Init();
    lcdBusy = 0;
    lcdBusySince = 0;
    lcdInitStep = 0;
    lcdInitInFlight = 0;
    lcdRetryAt = HAL_GetTick() + 50U;
    lcdWaitArmed = 1;
    lcdDirty = 0x03;
}
static void lcdTask(void){
	uint32_t now = HAL_GetTick();
	if(lcdBusy){
		if((now - lcdT0) > 100) lcdRecover();
		return;
	}
    if(flashStage) return;
    if(lcdInitStep >= LCD_INIT_STEPS && lcdDirty == 0) return;
    if(lcdWaitArmed){
        if((int32_t)(now - lcdRetryAt) < 0) return;
        lcdWaitArmed = 0;
    }
	if(HAL_I2C_GetState(&hi2c2) != HAL_I2C_STATE_READY ||
	   __HAL_I2C_GET_FLAG(&hi2c2, I2C_FLAG_BUSY)){
		if(lcdBusySince == 0) lcdBusySince = now;
		else if((now - lcdBusySince) > 50) lcdRecover();
		return;
	}
    lcdBusySince = 0;
    if(lcdInitStep < LCD_INIT_STEPS){
        uint8_t value = lcdInitValues[lcdInitStep];
        uint16_t len;
        if(lcdInitStep < 4U){
            uint8_t v = (uint8_t)((value << 4) | 0x08U);
            lcdTx[0] = v | 0x04U;
            lcdTx[1] = v;
            len = 2;
        } else {
            (void)lcdPack(lcdTx, value, 0);
            len = 4;
        }
        lcdInitInFlight = 1;
        lcdBusy = 1;
        lcdT0 = now;
        if(HAL_I2C_Master_Transmit_IT(&hi2c2, LCD_ADDR, lcdTx, len) != HAL_OK){
            lcdBusy = 0;
            lcdInitInFlight = 0;
            lcdRetryAt = now + 5U;
            lcdWaitArmed = 1;
        }
        return;
    }
    uint8_t row = (lcdDirty & 0x01) ? 0 : 1;
	lcdDirty &= ~(1 << row);
	uint8_t *p = lcdTx;
	p = lcdPack(p, row ? 0xC0 : 0x80, 0);
	for(int i = 0; i < LCD_COLS; i++){
		p = lcdPack(p, (uint8_t)lcdLine[row][i], 1);
	}
	lcdBusy = 1;
	lcdT0 = now;
	if(HAL_I2C_Master_Transmit_IT(&hi2c2, LCD_ADDR, lcdTx, LCD_TX_SIZE) != HAL_OK){
		lcdBusy = 0;
		lcdDirty |= (1 << row);
	}
}
static void uiRender(void){
    if(commState != COMM_RUN) return;
	char b[32];
	if(setMode){
		lcdPut(0, "SETUP MODE");
		snprintf(b, sizeof(b), "TARGET -> %u", (unsigned)target);
		lcdPut(1, b);
	} else if(screen == 0){
		lcdSetLine(0, "TMP AIR : ", sAir);
		lcdSetLine(1, "TMP LUAR: ", sLuar);
	} else {
		snprintf(b, sizeof(b), "DAY -> %u (DAY %u)", (unsigned)hari, (unsigned)target);
		lcdPut(0, b);
		if(timeValid) snprintf(b, sizeof(b), "JAM -> %02u:%02u:%02u",
		                       (unsigned)jam, (unsigned)menit, (unsigned)detik);
		else          snprintf(b, sizeof(b), "JAM -> --:--:--");
		lcdPut(1, b);
	}
}
static void parseSuhu(const uint8_t *buf, uint16_t len, char *out, uint8_t outSize){
	uint16_t i = 0;
	uint8_t n = 0;
	while(i < len){
		char c = buf[i];
		if((c >= '0' && c <= '9') ||
		   (c == '-' && (i + 1) < len && buf[i + 1] >= '0' && buf[i + 1] <= '9')) break;
		i++;
	}
	while(i < len && n < (outSize - 1)){
		char c = buf[i];
		if((c >= '0' && c <= '9') || c == '.' || (c == '-' && n == 0)){
			out[n++] = c;
			i++;
		} else break;
	}
	if(n == 0){
		strcpy(out, "ERR");
	} else {
		out[n] = '\0';
	}
}
static void setSuhuStr(uint8_t slave, const char *v){
	char *dst = (slave == 1) ? sAir : sLuar;
	strncpy(dst, v, 7);
	dst[7] = '\0';
	uiRender();
}
static void updateSuhu(uint8_t slave, const uint8_t *buf, uint16_t len){
	char val[8];
	parseSuhu(buf, len, val, sizeof(val));
	setSuhuStr(slave, val);
}
static void clockTick(void){
	if(++detik >= 60){
		detik = 0;
		if(++menit >= 60){
			menit = 0;
			if(++jam >= 24){
				jam = 0;
				todayDay++;
				if(hari < HARI_MAX) hari++;
				saveWrite();
			}
		}
	}
	if(jam == 0 && menit == 0 && detik == 5) timeReq = 1;
}
static void setExit(uint8_t ok){
	if(ok){
		hari = 1;
		startDay = dateValid ? todayDay : 0;
		saveWrite();
	} else {
		target = targetBackup;
	}
	setMode = 0;
	screen = 1;
	screenSec = 0;
}
static void uiTask(void){
	if(!tickFlag) return;
		tickFlag = 0;
		if(timeValid) clockTick();
		if(setMode){
			if(++setIdle >= SET_TIMEOUT_S) setExit(0);
		} else if(++screenSec >= 5){
			screenSec = 0;
			screen ^= 1;
		}
		uiRender();
}
static void btnPress(uint8_t i){
	if(i == 0){
		if(setMode) setExit(1);
	} else if(setMode){
		setIdle = 0;
		if(i == 1 && target < HARI_MAX) target++;
		if(i == 2 && target > 1)        target--;
	}
	uiRender();
}
static void buttonTask(void){
    static uint8_t raw[3] = {1,1,1}, stable[3] = {1,1,1};
    static uint32_t changed[3], tRep[3];
    static uint8_t setArmed = 0;
    static uint32_t tDownSet = 0;
    uint32_t now = HAL_GetTick();
    for(int i = 0; i < 3; i++){
        uint8_t r = (HAL_GPIO_ReadPin(GPIOB, btnPin[i]) == GPIO_PIN_SET);
        if(r != raw[i]){ raw[i] = r; changed[i] = now; }
        if(raw[i] != stable[i] && now - changed[i] >= 30U){
            stable[i] = raw[i];
            if(!stable[i]){
                if(i == 0){
                    if(setMode) btnPress(0);
                    else if(!manualCheck){ setArmed = 1; tDownSet = now; }
                } else if(setMode){
                    btnPress(i); tRep[i] = now + 500U;
                }
            } else if(i == 0){
                if(setArmed && !setMode && !manualCheck){
                    setArmed = 0;
                    if(now - tDownSet >= interval){
                        /* Long press that ended between dispatcher passes. */
                        setMode = 1; setIdle = 0; targetBackup = target;
                        uiRender();
                    } else {
                        manualUartHold = 1;
                        manualCheck = 1;
                        commGaram = commWater = commAir = commLuar = 0;
                        commState = COMM_DRAIN;
                        commAt = now;
                        lcdPut(0, "CHECKING SENSOR");
                        lcdPut(1, "PLEASE WAIT...");
                        debugPrint("MANUAL CHECK START\r\n");
                    }
                }
                setArmed = 0;
            }
        } else if(!stable[i] && i != 0 && setMode &&
                  (int32_t)(now - tRep[i]) >= 0){
            tRep[i] = now + 120U; btnPress(i);
        }
    }
    if(setArmed && !setMode && !manualCheck && !raw[0] &&
       now - tDownSet >= interval){
        setArmed = 0;
        setMode = 1;
        setIdle = 0;
        targetBackup = target;
        uiRender();
    }
}
static void timeTask(void){
    if(flashStage) return;
	uint32_t now = HAL_GetTick();
    if(timeStage != 0 && (now - timeT0) > 500U){
        if(spiBusy){
            spiErrorCode = HAL_SPI_GetError(&hspi1);
            spiTransferFailed("SPI query timeout, recovery\r\n");
        } else {
            debugPrint("SPI query timeout\r\n");
            cancelQuery(now);
        }
        return;
    }
	switch(timeStage){
	case 0:
		if(!spiPendFlag && !spiBusy){
			if(timeReq && (int32_t)(now - timeNext) >= 0){
				kirimSlave3(3, (const uint8_t*)"GET_TIME", 8);
				queryCmd = 0; timeStage = 1; timeT0 = now;
			}
			else if((int32_t)(now - cmdNext) >= 0){
				kirimSlave3(3, (const uint8_t*)"GET_CMD", 7);
				queryCmd = 1; timeStage = 1; timeT0 = now;
			}
		}
		break;
	case 1:
		if(!spiPendFlag && !spiBusy && (now - spiEndAt) >= TIME_READ_DELAY_MS){
			memset(spiPend, 0, SPI_FRAME_SIZE);
			spiPend[0] = SPI_HDR_READ;
			spiPendRead = 1;
			spiPendFlag = 1;
			spiRxDone = 0;
			timeStage = 2;
		}
		break;
	case 2:
		if(spiRxDone){
			spiRxDone = 0;
			timeStage = 0;
			if((queryCmd && spiRx[0] == SPI_HDR_CMD && spiRx[1] <= 1 && spiRx[2] <= 1) ||
               (!queryCmd && spiRx[0] == SPI_HDR_TIME && spiRx[1] <= 1)){
				espLastOk = now;
			} else if((now - espDbgAt) > 5000){
				espDbgAt = now;
				char dbg[32];
				snprintf(dbg, sizeof(dbg), "SPI RX: %02X %02X\r\n", spiRx[0], spiRx[1]);
				debugPrint(dbg);
			}
			if(queryCmd){
				cmdNext = now + CMD_POLL_MS;
				if(spiRx[0] == SPI_HDR_CMD && spiRx[1] == 1 && spiRx[2] <= 1){
					webLed = spiRx[2] ? 1 : 0;
					webLedPending = 1;
				}
			}
			else if(spiRx[0] == SPI_HDR_TIME && spiRx[1] == 1 &&
			        spiRx[2] < 24 && spiRx[3] < 60 && spiRx[4] < 60 &&
			        spiRx[5] >= 1 && spiRx[5] <= 31 &&
			        spiRx[6] >= 1 && spiRx[6] <= 12 &&
			        spiRx[7] >= 26 && spiRx[7] <= 99){
				jam = spiRx[2]; menit = spiRx[3]; detik = spiRx[4];
				todayDay = daysFromCivil(2000 + spiRx[7], spiRx[6], spiRx[5]);
				timeValid = 1; dateValid = 1; timeReq = 0;
				lastSec = HAL_GetTick();
				tickFlag = 0;
				if(!setMode){
					if(startDay == 0 || todayDay < startDay){
						startDay = todayDay - (hari - 1);
					} else {
						uint32_t h = todayDay - startDay + 1;
						hari = (h > HARI_MAX) ? HARI_MAX : (uint16_t)h;
					}
					saveWrite();
				}
				debugPrint("NTP OK\r\n");
				uiRender();
			} else {
				timeNext = now + TIME_RETRY_MS;
				debugPrint("NTP belum siap\r\n");
			}
		}
		break;
	}
}
static uint8_t uartRxReady(void){
    if(uartAbortPending || uartRxAbortPending) return 0;
    if(huart1.RxState == HAL_UART_STATE_READY) return 1;
    uartRxAbortPending = 1;
    uartRxAbortAt = HAL_GetTick();
    if(HAL_UART_AbortReceive_IT(&huart1) != HAL_OK){
        /* Callback may not come; watchdog enforces the deadline. */
        debugPrint("UART RX abort start gagal\r\n");
    }
    return 0;
}
static uint8_t sendLed(uint8_t on){
    if(!uartRxReady()) return 0;
	ledTarget = on;
	memset(rx_buffer, 0, RX_BUFFER_SIZE);
	debugPrint("======= Kirim Slave 2 =======\r\n");
	uint8_t *cmd = on ? ledSlave2 : ledSlave2Mati;
	uint16_t len = on ? sizeof(ledSlave2) : sizeof(ledSlave2Mati);
	cmdLed = 1;
	currentState = STATE_TX;
	if(HAL_UART_Transmit_IT(&huart1, cmd, len) != HAL_OK){
		currentState = STATE_IDLE;
		return 0;
	}
	return 1;
}
void requestSlave(void){
    if(flashStage || uartAbortPending || uartRxAbortPending) return;
    if(!manualUartHold && webLedPending && currentState == STATE_IDLE){
        if(!uartRxReady()) return;
		webLedPending = 0;
		button = 0;
		ledRetry = 0;
		if(sendLed(webLed)){
			ledState = webLed;
			HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, webLed ? GPIO_PIN_RESET : GPIO_PIN_SET);
		} else {
			webLedPending = 1;
		}
		return;
	}
	if(!manualUartHold && button == 1 && currentState == STATE_IDLE && (HAL_GetTick() - waktuTombol) >= 30){
        if(!uartRxReady()) return;
		button = 0;
		uint8_t switchOn = (HAL_GPIO_ReadPin(btn_GPIO_Port, btn_Pin) == GPIO_PIN_RESET);
		if(switchOn == ledState) return;
		if(sendLed(switchOn)){
			ledState = switchOn;
			HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, switchOn ? GPIO_PIN_RESET : GPIO_PIN_SET);
		} else {
			button = 1;
			waktuTombol = HAL_GetTick();
		}
		return;
	}
	if(currentState == STATE_SEND){
        if(!uartRxReady()) return;
		memset(rx_buffer, 0, RX_BUFFER_SIZE);
		uint8_t *cmd;
		uint16_t len;
		if(slaveAktif == 1){
			debugPrint("======= Data Slave 1 =======\r\n");
			cmd = mintaSlave1; len = sizeof(mintaSlave1);
		} else {
			debugPrint("======= Data Slave 2 =======\r\n");
			cmd = mintaSlave2; len = sizeof(mintaSlave2);
		}
		cmdLed = 0;
		currentState = STATE_TX;
		if(HAL_UART_Transmit_IT(&huart1, cmd, len) != HAL_OK){
			currentState = STATE_SEND;
		}
	}
	if(dataSiap_flag == 1 && currentState == STATE_REPLY){
		dataSiap_flag = 0;
		wdgRecoverCnt = 0;      /* BARU: slave membalas -> sistem sehat */
		uint16_t rl = rx_length;
		if(rl > RX_BUFFER_SIZE) rl = RX_BUFFER_SIZE;
		uint16_t n = 0;
		for(int i = 0; i < rl && n < sizeof(clean_buf); i++){
			char c = rx_buffer[i];
			if((c >= 32 && c <= 126) || c == '\n' || c == '\r'){
				clean_buf[n++] = c;
			}
		}
		debugWrite(clean_buf, n);
		debugPrint("\r\n");
		if(cmdLed == 0){
            updateSuhu(slaveAktif, clean_buf, n);
            if(n > 0 && strcmp(slaveAktif == 1 ? sAir : sLuar, "ERR") != 0){
                lastSensorRx[slaveAktif-1] = HAL_GetTick();
                sensorRxCount[slaveAktif-1]++;
            }
            txEnqueue(slaveAktif, clean_buf, n);
			slaveAktif = (slaveAktif == 1) ? 2 : 1;
		} else {
			txEnqueue(2, clean_buf, n);
			ledRetry = 0;
		}
		currentState = STATE_IDLE;
		timeout_flag = 0;
	}
	if(timeout_flag == 1 && currentState == STATE_REPLY){
		timeout_flag = 0;
		if(cmdLed){
			debugPrint("Slave 2 LED NO RESPON\r\n");
			ledState = 0xFF;
			if(ledRetry < 2){
				ledRetry++;
				webLed = ledTarget;
				webLedPending = 1;
			}
		} else {
			debugPrint(slaveAktif == 1 ? "Slave 1 NO RESPON\r\n" : "Slave 2 NO RESPON\r\n");
			setSuhuStr(slaveAktif, "NO RESPON");
			txEnqueue(slaveAktif, (const uint8_t*)"NO RESPON", 9);
			slaveAktif = (slaveAktif == 1) ? 2 : 1;
		}
		currentState = STATE_IDLE;
	}
}
static void startRx(void){
	__HAL_UART_CLEAR_OREFLAG(&huart1);
    if(HAL_UARTEx_ReceiveToIdle_DMA(&huart1, rx_buffer, RX_BUFFER_SIZE) == HAL_OK){
        __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    } else {
        timeout_flag = 1;
    }
}
static void cycleTask(void){
	uint32_t now = HAL_GetTick();
	if(setMode) return;
	if(hari == sentHari && target == sentTarget && (int32_t)(now - cycNext) < 0) return;
	char b[24];
	int n = snprintf(b, sizeof(b), "HARI:%u,TARGET:%u", (unsigned)hari, (unsigned)target);
	txEnqueue(4, (const uint8_t*)b, (uint16_t)n);
	sentHari = hari;
	sentTarget = target;
	cycNext = now + 5000;
}
/* --- BARU: ESP32 tidak membalas > 30 detik -> reset SPI & minta ulang --- */
static void espTask(void){
    if(flashStage) return;
	uint32_t now = HAL_GetTick();
	if((now - espLastOk) < ESP_DEAD_MS) return;
    if((int32_t)(now - espRecoverAt) < 0) return;
    /* Jangan batalkan paket sensor aktif hanya karena respons query hilang. */
    if(spiBusy || spiPendFlag || timeStage != 0) return;
    espRecoverAt = now + ESP_DEAD_MS;
    spiRecover("ESP32 tidak merespon, reset SPI\r\n");
    timeReq = 1;
    timeNext = HAL_GetTick();
}
/* Diagnostik UART2 (115200). RX = data dari sensor; TX = SPI lokal selesai.
 * Tidak mengklaim ESP32 menerima data karena protokol lama belum memiliki ACK. */
static void healthTask(void){
    uint32_t now = HAL_GetTick();
    if((now - healthAt) < HEALTH_LOG_MS) return;
    healthAt = now;
    char log[160];
    snprintf(log, sizeof(log), "[SPI] TX=%lu READ=%lu ERR=%lu RETRY=%lu DROP=%lu QDROP=%lu REC=%lu Q=%u ESP_RSP_AGE=%lums\r\n",
        (unsigned long)spiTxOK, (unsigned long)spiRxOK,
        (unsigned long)spiErrors, (unsigned long)spiRetries,
        (unsigned long)spiDrops, (unsigned long)txQOverflow,
        (unsigned long)spiRecoveries,
        (unsigned)((txHead - txTail + TXQ_SIZE) & (TXQ_SIZE-1)),
        (unsigned long)(now - espLastOk));
    debugPrint(log);
    for(unsigned i=0; i<2; i++){
        snprintf(log, sizeof(log), "[S%u] RX=%lu TX_LOCAL=%lu RX_AGE=%lums TX_AGE=%lums\r\n",
            i+1, (unsigned long)sensorRxCount[i], (unsigned long)sensorTxCount[i],
            (unsigned long)(now-lastSensorRx[i]), (unsigned long)(now-lastSensorTx[i]));
        debugPrint(log);
        if((now-lastSensorRx[i]) >= SENSOR_STALE_MS){
            snprintf(log, sizeof(log), "WARN S%u: data UART tidak valid/berhenti\r\n", i+1);
            debugPrint(log);
        } else if((now-lastSensorTx[i]) >= SENSOR_STALE_MS){
            snprintf(log, sizeof(log), "WARN S%u: transfer SPI sensor berhenti\r\n", i+1);
            debugPrint(log);
        }
    }
}

/* --- BARU: refresh watchdog hanya jika sistem sehat --- */
static void wdgTask(void){
    uint32_t now = HAL_GetTick();
    if(uartRxAbortPending && (now - uartRxAbortAt) >= UART_ABORT_TIMEOUT_MS){
        debugPrint("UART RX abort timeout\r\n");
        NVIC_SystemReset();
        return;
    }
    if(uartAbortPending){
        if(uartAbortDone){
            uartAbortDone = 0;
            uartAbortPending = 0;
            uartRxAbortPending = 0;
            memset(rx_buffer, 0, RX_BUFFER_SIZE);
            timeout_flag = 0;
            dataSiap_flag = 0;
            currentState = STATE_IDLE;
            wdgLastState = STATE_IDLE;
            wdgStateT0 = now;
            wdgRecoverCnt++;
            debugPrint("UART macet, recover selesai\r\n");
        } else if((now - uartAbortAt) >= UART_ABORT_TIMEOUT_MS){
            NVIC_SystemReset();
            return;
        }
    } else if(!uartRxAbortPending){
        if(currentState != wdgLastState){
            wdgLastState = currentState;
            wdgStateT0 = now;
        }
        if(currentState != STATE_IDLE && (now - wdgStateT0) > WDG_STUCK_MS){
            uartAbortPending = 1;
            uartAbortDone = 0;
            uartAbortAt = now;
            if(HAL_UART_Abort_IT(&huart1) != HAL_OK){
                debugPrint("UART abort start gagal\r\n");
            }
        }
    }
    if(wdgRecoverCnt >= WDG_MAX_RECOVER) return;
    HAL_IWDG_Refresh(&hiwdg);
}
static void ledTask(void){
    static uint32_t lastBlink = 0;
    if (hari >= target) {
        if ((HAL_GetTick() - lastBlink) >= kedapKedipTarget) {
            lastBlink = HAL_GetTick();
            GPIOB->ODR ^= GPIO_PIN_6;
        }
    } else {
        GPIOB->ODR &= ~GPIO_PIN_6;
    }
}
/* Commissioning uses the same UART IT TX / DMA RX callbacks as runtime.
 * Startup gates normal tasks; manual check only reserves UART during requests. */
static void commPage(uint8_t page){
    char line[17];
    if(page == 1){
        snprintf(line, sizeof(line), "GARAM : %s", commGaram ? "AMAN" : "ERROR");
        lcdPut(0, line);
        snprintf(line, sizeof(line), "WATER : %s", commWater ? "AMAN" : "ERROR");
        lcdPut(1, line);
    } else {
        snprintf(line, sizeof(line), "T.AIR : %s", commAir ? "AMAN" : "ERROR");
        lcdPut(0, line);
        snprintf(line, sizeof(line), "T.LUAR: %s", commLuar ? "AMAN" : "ERROR");
        lcdPut(1, line);
    }
}
static void commDecode(uint8_t slave){
    char msg[RX_BUFFER_SIZE + 1];
    uint16_t n = rx_length;
    if(n > RX_BUFFER_SIZE) n = RX_BUFFER_SIZE;
    memcpy(msg, rx_buffer, n); msg[n] = '\0';
    if(slave == 1){
        /* Fixed format with explicit per-sensor flags, no fallback numeric data. */
        const char pattern[] = "CHK1 GARAM=0 WATER=0 SUHU=0\r\n";
        if(n == sizeof(pattern)-1U){
            uint8_t match = 1;
            for(uint16_t i=0; i<n; i++){
                if(i == 11U || i == 19U || i == 26U){
                    if(msg[i] != '0' && msg[i] != '1') match = 0;
                } else if(msg[i] != pattern[i]) match = 0;
            }
            if(match){
                commGaram = msg[11]-'0'; commWater = msg[19]-'0'; commAir = msg[26]-'0';
            }
        }
    } else {
        /* Only the complete temperature field is needed for commissioning.
         * SoftwareSerial/ReceiveToIdle can split the following lines. */
        const char prefix[] = "Suhu Luar -> ";
        if(strncmp(msg, prefix, sizeof(prefix)-1U) == 0){
            char *end;
            const char *start = msg + sizeof(prefix)-1U;
            float t = strtof(start, &end);
            if(end != start && isfinite(t) && t >= -40.0f && t <= 80.0f &&
               strncmp(end, "\xC2\xB0" "C", 3U) == 0){
                commLuar = 1;
            }
        }
        debugPrint(commLuar ? "COMM S2: TEMP OK\r\n" : "COMM S2: INVALID TEMP RESPONSE\r\n");
    }
    debugWrite((const uint8_t*)msg, n);
    debugPrint("\r\n");
}
static void commFinishRequest(uint8_t slave, uint8_t received){
    if(received) commDecode(slave);
    else debugPrint(slave == 1 ? "COMM S1: NO RESPONSE\r\n" : "COMM S2: NO RESPONSE\r\n");
    /* Close an outstanding RX/TX asynchronously before another request. */
    uint8_t busy = (huart1.RxState != HAL_UART_STATE_READY ||
                    huart1.gState != HAL_UART_STATE_READY);
    currentState = STATE_IDLE;
    dataSiap_flag = 0; timeout_flag = 0; rx_length = 0;
    if(manualCheck && busy && huart1.gState == HAL_UART_STATE_READY &&
       !uartAbortPending && !uartRxAbortPending){
        /* An absent sensor is not a stuck TX: cancel RX without counting
         * an expected timeout as a watchdog recovery. */
        (void)uartRxReady();
    } else if(busy && !uartAbortPending && !uartRxAbortPending){
        uartAbortPending = 1;
        uartAbortDone = 0;
        uartAbortAt = HAL_GetTick();
        if(HAL_UART_Abort_IT(&huart1) != HAL_OK)
            debugPrint("COMM UART abort start failed\r\n");
    }
    commAt = HAL_GetTick();
    if(slave == 1){
        commState = COMM_GAP;
    } else {
        commState = COMM_PAGE1;
        commPage(1);
    }
}
static void commStartRequest(uint8_t slave){
    if(uartAbortPending || uartRxAbortPending) return;
    if(!uartRxReady()) return;
    slaveAktif = slave;
    memset(rx_buffer, 0, RX_BUFFER_SIZE);
    rx_length = 0; dataSiap_flag = 0; timeout_flag = 0; cmdLed = 0;
    currentState = STATE_TX;
    commState = slave == 1 ? COMM_WAIT1 : COMM_WAIT2;
    commAt = HAL_GetTick();
    uint8_t *cmd = slave == 1 ? commCmd1 : mintaSlave2;
    debugPrint(slave == 1 ? "COMM S1: GET_CHK\r\n" : "COMM S2: GET_TMP\r\n");
    if(HAL_UART_Transmit_IT(&huart1, cmd, 8U) != HAL_OK)
        commFinishRequest(slave, 0);
}
static void commissioningTask(void){
    uint32_t now = HAL_GetTick();
    switch(commState){
    case COMM_WARMUP:
        if(now - commAt >= COMM_WARMUP_MS){
            commState = COMM_SEND1; commAt = now;
        }
        break;
    case COMM_DRAIN:
        /* No extra warm-up. Let an active normal transaction/Flash job end. */
        if(flashStage || currentState != STATE_IDLE || uartAbortPending || uartRxAbortPending){
            commAt = now; break;
        }
        if(huart1.gState != HAL_UART_STATE_READY || !uartRxReady()){
            commAt = now; break;
        }
        /* Also allow any trailing SoftwareSerial bytes to clear. */
        if(now - commAt < COMM_MANUAL_WAIT_MS) break;
        manualSavedSlave = slaveAktif;
        manualUartOwned = 1;
        timer = 0;
        commState = COMM_SEND1; commAt = now;
        break;
    case COMM_SEND1:
    case COMM_SEND2:
        if(now - commAt >= COMM_REPLY_MS){
            commFinishRequest(commState == COMM_SEND1 ? 1 : 2, 0);
        } else commStartRequest(commState == COMM_SEND1 ? 1 : 2);
        break;
    case COMM_WAIT1:
    case COMM_WAIT2: {
        uint8_t id = commState == COMM_WAIT1 ? 1 : 2;
        if(dataSiap_flag && currentState == STATE_REPLY) commFinishRequest(id, 1);
        else if(timeout_flag || now - commAt >= COMM_REPLY_MS) commFinishRequest(id, 0);
        break;
    }
    case COMM_GAP:
        if(now - commAt >= COMM_GAP_MS && !uartAbortPending && !uartRxAbortPending){
            commState = COMM_SEND2; commAt = now;
        }
        break;
    case COMM_PAGE1:
        /* Keep the bus quiet briefly after the last diagnostic response,
         * then restore normal UART polling while both LCD pages are shown. */
        if(manualCheck && manualUartOwned && now - commAt >= COMM_GAP_MS &&
           !uartAbortPending && !uartRxAbortPending &&
           huart1.gState == HAL_UART_STATE_READY && huart1.RxState == HAL_UART_STATE_READY){
            slaveAktif = manualSavedSlave;
            timer = 0;
            dataSiap_flag = 0; timeout_flag = 0;
            __HAL_TIM_SET_COUNTER(&htim2, 0);
            __HAL_TIM_CLEAR_FLAG(&htim2, TIM_FLAG_UPDATE);
            manualUartOwned = 0;
            manualUartHold = 0;
        }
        if(now - commAt >= COMM_PAGE_MS && (!manualCheck || !manualUartHold)){
            commPage(2); commState = COMM_PAGE2; commAt = now;
        }
        break;
    case COMM_PAGE2:
        if(now - commAt >= COMM_PAGE_MS){
            if(manualCheck){
                lcdPut(0, "CHECK COMPLETE");
                lcdPut(1, (commGaram && commWater && commAir && commLuar) ? "ALL SENSOR OK" : "SENSOR WARNING");
                commState = COMM_READY; commAt = now;
            } else {
                lcdPut(0, "INITIALIZING"); lcdPut(1, "SYSTEM...");
                commState = COMM_INIT; commAt = now;
            }
        }
        break;
    case COMM_INIT:
        if(now - commAt >= 1000U){
            lcdPut(0, "SYSTEM READY");
            lcdPut(1, (commGaram && commWater && commAir && commLuar) ? "SEMUA SIAP" : "SENSOR WARNING");
            commState = COMM_READY; commAt = now;
        }
        break;
    case COMM_READY:
        if(manualCheck){
            if(now - commAt >= 2000U){
                /* Do not reset normal state, time, day, target or counters. */
                manualCheck = 0;
                commState = COMM_RUN;
                screen = 0; screenSec = 0;
                uiRender();
                debugPrint("MANUAL CHECK FINISHED\r\n");
            }
            break;
        }
        if(now - commAt >= 2000U && !uartAbortPending && !uartRxAbortPending){
            currentState = STATE_IDLE; slaveAktif = 1; timer = 0;
            wdgRecoverCnt = 0;
            dataSiap_flag = 0; timeout_flag = 0; tickFlag = 0;
            lastSec = now; healthAt = now; espLastOk = now;
            lastSensorRx[0] = lastSensorRx[1] = now;
            lastSensorTx[0] = lastSensorTx[1] = now;
            button = 1; waktuTombol = now;
            commState = COMM_RUN;
            __HAL_TIM_SET_COUNTER(&htim2, 0);
            __HAL_TIM_CLEAR_FLAG(&htim2, TIM_FLAG_UPDATE);
            HAL_TIM_Base_Start_IT(&htim2);
            uiRender();
            debugPrint("COMM FINISHED: normal operation\r\n");
        }
        break;
    case COMM_RUN: break;
    }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  __HAL_DBGMCU_FREEZE_IWDG();   /* WDG berhenti saat breakpoint debug */
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  __HAL_RCC_AFIO_CLK_ENABLE();
  __HAL_AFIO_REMAP_SWJ_NOJTAG();
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_TIM2_Init();
  MX_SPI1_Init();
  MX_I2C2_Init();
  MX_IWDG_Init();
  /* USER CODE BEGIN 2 */
  HAL_IWDG_Refresh(&hiwdg);
  SPI1_CS_GPIO_Port->BSRR = SPI1_CS_Pin;
  /* Enable cycle counter, no spin loop. LCD power-up wait is scheduled. */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  spiCycleCounter = (DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) != 0U;
  lcdRetryAt = HAL_GetTick() + 50U;
  lcdWaitArmed = 1;
  lcdDirty = 0x03;
  HAL_IWDG_Refresh(&hiwdg);
  saveLoad();
  commAt = HAL_GetTick();
  lcdPut(0, "COMMISSIONING");
  lcdPut(1, "CHECKING SENSOR");
  debugPrint("Commissioning start\r\n");
  if(__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST)){
	  debugPrint("!! RESET OLEH WATCHDOG !!\r\n");
  }
  __HAL_RCC_CLEAR_RESET_FLAGS();
  button = 1;
  waktuTombol = HAL_GetTick();
  lastSec = HAL_GetTick();
  wdgStateT0 = HAL_GetTick();
  espLastOk = HAL_GetTick();
  spiEndAt = espLastOk;
  healthAt = espLastOk;
  lastSensorRx[0] = lastSensorRx[1] = espLastOk;
  lastSensorTx[0] = lastSensorTx[1] = espLastOk;
  debugPrint("STM32 peripheral siap, commissioning aktif\r\n");
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
      if(!manualCheck && commState != COMM_RUN){
          commissioningTask();
          lcdTask();
          debugTask();
          wdgTask();
          continue;
      }
	  if((HAL_GetTick() - lastSec) >= 1000){
		  lastSec += 1000;
		  tickFlag = 1;
	  }
      if(!manualUartOwned) requestSlave();
      buttonTask();
      if(manualCheck) commissioningTask();
      uiTask();
      spiTask();
      espTask();
      timeTask();
      cycleTask();
      txPump();
      healthTask();
	  lcdTask();
	  debugTask();
	  ledTask();
      if(!manualUartHold || flashStage) flashTask();
	  wdgTask();
      /* Cooperative dispatcher: no sleep, no busy-wait delay. */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C2_Init(void)
{

  /* USER CODE BEGIN I2C2_Init 0 */
  /* USER CODE END I2C2_Init 0 */

  /* USER CODE BEGIN I2C2_Init 1 */
  /* USER CODE END I2C2_Init 1 */
  hi2c2.Instance = I2C2;
  hi2c2.Init.ClockSpeed = 400000;
  hi2c2.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c2.Init.OwnAddress1 = 0;
  hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c2.Init.OwnAddress2 = 0;
  hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C2_Init 2 */
  /* USER CODE END I2C2_Init 2 */

}

/**
  * @brief IWDG Initialization Function
  * @param None
  * @retval None
  */
static void MX_IWDG_Init(void)
{

  /* USER CODE BEGIN IWDG_Init 0 */
  /* USER CODE END IWDG_Init 0 */

  /* USER CODE BEGIN IWDG_Init 1 */
  /* USER CODE END IWDG_Init 1 */
  hiwdg.Instance = IWDG;
  hiwdg.Init.Prescaler = IWDG_PRESCALER_64;
  hiwdg.Init.Reload = 2500;
  if (HAL_IWDG_Init(&hiwdg) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN IWDG_Init 2 */
  /* USER CODE END IWDG_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */
  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */
  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_2EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */
  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */
  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */
  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 7199;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 9999;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */
  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */
  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */
  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 9600;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */
  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */
  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */
  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */
  /* USER CODE END USART2_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel3_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel3_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel3_IRQn);
  /* DMA1_Channel5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel5_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel5_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */
  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(SPI1_CS_GPIO_Port, SPI1_CS_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET);

  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : btn_Pin */
  GPIO_InitStruct.Pin = btn_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(btn_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : SPI1_CS_Pin */
  GPIO_InitStruct.Pin = SPI1_CS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SPI1_CS_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : PB3 PB4 PB5 */
  GPIO_InitStruct.Pin = GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pin : PB6 */
  GPIO_InitStruct.Pin = GPIO_PIN_6;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI1_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI1_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
void HAL_UART_AbortReceiveCpltCallback(UART_HandleTypeDef *huart){
    if(huart->Instance == USART1) uartRxAbortPending = 0;
}
void HAL_UART_AbortCpltCallback(UART_HandleTypeDef *huart){
    if(huart->Instance == USART1) uartAbortDone = 1;
}
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size){
	if(huart -> Instance == USART1 && !uartAbortPending && !uartRxAbortPending){
		rx_length = Size;
		if(currentState == STATE_REPLY){
			dataSiap_flag = 1;
		}
	}
}
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim){
	if(htim -> Instance == TIM2){
        if(uartAbortPending || uartRxAbortPending) return;
        /* Manual requests use their own HAL_GetTick deadline. During drain,
         * TIM2 may time out an old reply but cannot schedule new polling. */
        if(manualUartOwned || (manualUartHold && currentState == STATE_IDLE)) return;
		if(currentState == STATE_IDLE){
			timer++;
			if(timer >= 3){
				timer = 0;
				currentState = STATE_SEND;
			}
		}else if (currentState == STATE_REPLY) timeout_flag = 1;
	}
}
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin){
	if(GPIO_Pin == btn_Pin){
		ledRetry = 0;
		button = 1;
		waktuTombol = HAL_GetTick();
	}
}
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart){
	if(huart -> Instance == USART1){
		if(currentState == STATE_TX && !uartAbortPending && !uartRxAbortPending){
			timeout_flag = 0;
			dataSiap_flag = 0;
			__HAL_TIM_SET_COUNTER(&htim2, 0);
			currentState = STATE_REPLY;
			startRx();
		}
	}
	else if(huart -> Instance == USART2){
		dbgTail = (dbgTail + dbgInFlight) & (DBG_SIZE - 1);
		dbgInFlight = 0;
	}
}
void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *hi2c){
    if(hi2c->Instance == I2C2){
        if(lcdInitInFlight && lcdInitStep < LCD_INIT_STEPS){
            lcdRetryAt = HAL_GetTick() + lcdInitWaitMs[lcdInitStep];
            lcdWaitArmed = 1;
            lcdInitStep++;
            lcdInitInFlight = 0;
        }
        lcdBusy = 0;
    }
}
void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c){
	if(hi2c -> Instance == I2C2){
        if(lcdInitInFlight){
            lcdInitInFlight = 0;
            lcdInitStep = 0;
        }
		lcdBusy = 0;
		lcdDirty = 0x03;
		lcdRetryAt = HAL_GetTick() + 200;
		lcdWaitArmed = 1;
	}
}
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi){
	if(hspi -> Instance == SPI1 && spiBusy) spiDone = 1;
}
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi){
	if(hspi -> Instance == SPI1 && spiBusy) spiDone = 1;
}
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi){
    if(hspi->Instance == SPI1 && spiBusy){
        spiErrorCode = HAL_SPI_GetError(hspi);
        spiError = 1;
    }
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  /* No endless application-level error loop, including before IWDG init. */
  __disable_irq();
  NVIC_SystemReset();
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
