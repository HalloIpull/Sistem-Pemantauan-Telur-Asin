/**
 * 1-Wire DS18B20, non-blocking, digerakkan timer.
 *
 * Timer (mis. TIM7) dipakai sebagai "alarm" 1 us, one-pulse. Setiap alarm
 * berbunyi, OW_TimerISR() mengubah level pin (tarik low / lepas / sampel)
 * lalu memasang alarm berikutnya. Di antara tepi sinyal, CPU bebas.
 *
 * Timer, clock, dan NVIC disiapkan di CubeMX; library tidak mendefinisikan
 * ISR sendiri.
 */
#include "main.h"
#include "ow.h"

/* ============================ Konfigurasi ============================ */
#define OW_PERIOD_MS       1000U   /* satu siklus baca semua sensor */
#define OW_CONV_TIME_MS    800U    /* konversi 12 bit */
#define OW_STALE_MS        5000U   /* data lebih tua dari ini dianggap basi */
#define OW_OP_TIMEOUT_MS   50U     /* pengaman kalau ISR tidak jalan */

typedef struct { GPIO_TypeDef *port; uint16_t pin; } ow_ch_t;

/* Satu pin per sensor, masing-masing wajib pull-up 4.7k ke 3V3.
 * Ganti sesuai kabel kamu (jumlah baris harus = OW_CH_COUNT di ow.h). */
static const ow_ch_t channels[OW_CH_COUNT] = {
    { GPIOC, GPIO_PIN_4 },
    /* { GPIOB, GPIO_PIN_0 }, */
    /* { GPIOB, GPIO_PIN_1 }, */
};

/* ============================ Variabel publik ======================== */
volatile uint8_t  ow_presence[OW_CH_COUNT];
volatile uint32_t ow_ok[OW_CH_COUNT];
volatile uint32_t ow_fail[OW_CH_COUNT];
volatile float    suhu[OW_CH_COUNT];

/* ============================ Engine (ISR) =========================== */
typedef enum {
    PH_IDLE = 0,
    PH_RST_REL, PH_RST_SAMPLE, PH_RST_END,
    PH_WR_REL,  PH_WR_END,
    PH_RD_REL,  PH_RD_SAMPLE,  PH_RD_END
} ph_t;

static TIM_TypeDef *tim;

static volatile ph_t     ph = PH_IDLE;
static volatile uint8_t  busy = 0;
static volatile uint8_t  op_ok = 0;
static volatile uint8_t  rx_buf[9];

static GPIO_TypeDef *volatile g_port;
static volatile uint32_t      g_pin;

static uint8_t tx_buf[2], tx_len, tx_idx;
static uint8_t rx_len, rx_idx;
static uint8_t cur_byte, bit_idx, wr_bit, rd_bit, presence;

static inline void bus_low(void)    { g_port->BSRR = (uint32_t)g_pin << 16; }
static inline void bus_rel(void)    { g_port->BSRR = g_pin; }
static inline uint32_t bus_rd(void) { return (g_port->IDR & g_pin) ? 1U : 0U; }

static inline void tim_arm(uint32_t us)
{
    tim->CNT = 0;
    tim->ARR = us - 1U;             /* one-pulse: berhenti sendiri saat habis */
    tim->CR1 |= TIM_CR1_CEN;
}
static inline void tim_stop(void) { tim->CR1 &= ~TIM_CR1_CEN; }

static void finish(uint8_t ok)
{
    tim_stop();
    bus_rel();
    ph    = PH_IDLE;
    op_ok = ok;
    busy  = 0;
}

static void begin_write_bit(void)
{
    wr_bit = cur_byte & 1U;
    bus_low();
    tim_arm(wr_bit ? 6U : 60U);
    ph = PH_WR_REL;
}

static void begin_read_bit(void)
{
    bus_low();
    tim_arm(2U);
    ph = PH_RD_REL;
}

void OW_TimerISR(void)
{
    tim->SR = 0;

    switch (ph)
    {
    /* ---------------- Reset ---------------- */
    case PH_RST_REL:
        bus_rel();
        tim_arm(70U);
        ph = PH_RST_SAMPLE;
        break;

    case PH_RST_SAMPLE:
        presence = (uint8_t)!bus_rd();      /* sensor menarik low = ada */
        tim_arm(410U);
        ph = PH_RST_END;
        break;

    case PH_RST_END:
        if (!presence) { finish(0); break; }
        if (tx_len) {
            tx_idx = 0; cur_byte = tx_buf[0]; bit_idx = 0;
            begin_write_bit();
        } else if (rx_len) {
            rx_idx = 0; cur_byte = 0; bit_idx = 0;
            begin_read_bit();
        } else {
            finish(1);
        }
        break;

    /* ---------------- Tulis bit ---------------- */
    case PH_WR_REL:
        bus_rel();
        tim_arm(wr_bit ? 64U : 10U);
        ph = PH_WR_END;
        break;

    case PH_WR_END:
        cur_byte >>= 1;
        bit_idx++;
        if (bit_idx < 8U) {
            begin_write_bit();
        } else {
            bit_idx = 0;
            tx_idx++;
            if (tx_idx < tx_len) {
                cur_byte = tx_buf[tx_idx];
                begin_write_bit();
            } else if (rx_len) {
                rx_idx = 0; cur_byte = 0;
                begin_read_bit();
            } else {
                finish(1);
            }
        }
        break;

    /* ---------------- Baca bit ---------------- */
    case PH_RD_REL:
        bus_rel();
        tim_arm(8U);                        /* sampel 8 us setelah lepas */
        ph = PH_RD_SAMPLE;
        break;

    case PH_RD_SAMPLE:
        rd_bit = (uint8_t)bus_rd();
        tim_arm(54U);                       /* total slot sekitar 64 us */
        ph = PH_RD_END;
        break;

    case PH_RD_END:
        if (rd_bit) cur_byte |= (uint8_t)(1U << bit_idx);
        bit_idx++;
        if (bit_idx < 8U) {
            begin_read_bit();
        } else {
            rx_buf[rx_idx++] = cur_byte;
            cur_byte = 0; bit_idx = 0;
            if (rx_idx < rx_len) begin_read_bit();
            else                 finish(1);
        }
        break;

    default:
        finish(0);
        break;
    }
}

/* Mulai satu transaksi: reset, 0xCC, cmd, lalu baca nrx byte. Return 0 jika sibuk. */
static uint8_t op_begin(uint8_t ch, uint8_t cmd, uint8_t nrx)
{
    if (busy) return 0;
    g_port = channels[ch].port;
    g_pin  = channels[ch].pin;
    tx_buf[0] = 0xCC;           /* Skip ROM */
    tx_buf[1] = cmd;
    tx_len = 2U;
    rx_len = nrx;
    busy  = 1;
    op_ok = 0;
    ph    = PH_RST_REL;
    bus_low();
    tim_arm(480U);
    return 1;
}

static void op_abort(void)
{
    tim->SR = 0;
    finish(0);
}

/* ============================ Aplikasi (main) ======================== */
static uint8_t crc8(const uint8_t *d, uint8_t n)
{
    uint8_t c = 0;
    while (n--) {
        uint8_t b = *d++;
        for (uint8_t i = 0; i < 8U; i++) {
            uint8_t m = (c ^ b) & 1U;
            c >>= 1;
            if (m) c ^= 0x8CU;
            b >>= 1;
        }
    }
    return c;
}

typedef enum {
    S_START_CYCLE,
    S_CONV_BEGIN, S_CONV_WAIT_BUS,
    S_WAIT_CONV,
    S_READ_BEGIN, S_READ_WAIT_BUS,
    S_WAIT_PERIOD
} st_t;

static st_t     st = S_START_CYCLE;
static uint8_t  ch_i = 0;
static uint32_t t_cycle, t_conv, t_op;
static uint8_t  conv_ok[OW_CH_COUNT];
static float    temp[OW_CH_COUNT];
static uint32_t last_ok[OW_CH_COUNT];
static uint8_t  valid[OW_CH_COUNT];

/* Clock masuk timer (Hz). Timer APB1: TIM2/3/4/6/7, selain itu APB2. */
static uint32_t timer_clock_hz(const TIM_TypeDef *t)
{
    uint32_t hclk = HAL_RCC_GetHCLKFreq();
    uint32_t pclk = (t == TIM2 || t == TIM3 || t == TIM4 || t == TIM6 || t == TIM7)
                  ? HAL_RCC_GetPCLK1Freq()
                  : HAL_RCC_GetPCLK2Freq();
    return (pclk != hclk) ? (pclk * 2U) : pclk;     /* prescaler APB != 1 -> timer x2 */
}

void OW_Init(TIM_HandleTypeDef *htim)
{
    GPIO_InitTypeDef g = {0};

    /* Clock port (tambah kalau pakai port lain) */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    for (uint8_t i = 0; i < OW_CH_COUNT; i++) {
        HAL_GPIO_WritePin(channels[i].port, channels[i].pin, GPIO_PIN_SET);
        g.Pin   = channels[i].pin;
        g.Mode  = GPIO_MODE_OUTPUT_OD;
        g.Pull  = GPIO_NOPULL;
        g.Speed = GPIO_SPEED_FREQ_HIGH;
        HAL_GPIO_Init(channels[i].port, &g);
        valid[i] = 0;
        conv_ok[i] = 0;
    }

    /* Timer: 1 tick = 1 us, one-pulse. Jangan panggil HAL_TIM_Base_Start_IT(). */
    tim = htim->Instance;
    tim->CR1  = TIM_CR1_OPM;
    tim->PSC  = (timer_clock_hz(tim) / 1000000U) - 1U;
    tim->ARR  = 0xFFFFU;
    tim->EGR  = TIM_EGR_UG;         /* muat PSC */
    tim->SR   = 0;
    tim->DIER = TIM_DIER_UIE;

    st = S_START_CYCLE;
}

void OW_Task(void)
{
    uint32_t now = HAL_GetTick();

    switch (st)
    {
    case S_START_CYCLE:
        t_cycle = now;
        ch_i = 0;
        st = S_CONV_BEGIN;
        break;

    /* ---- Mulai konversi di semua sensor ---- */
    case S_CONV_BEGIN:
        if (op_begin(ch_i, 0x44U, 0U)) {
            t_op = now;
            st = S_CONV_WAIT_BUS;
        }
        break;

    case S_CONV_WAIT_BUS:
        if (!busy) {
            conv_ok[ch_i]     = op_ok;
            ow_presence[ch_i] = op_ok;
            if (!op_ok) ow_fail[ch_i]++;
            if (++ch_i < OW_CH_COUNT) {
                st = S_CONV_BEGIN;
            } else {
                t_conv = now;
                st = S_WAIT_CONV;
            }
        } else if ((now - t_op) > OW_OP_TIMEOUT_MS) {
            op_abort();
        }
        break;

    /* ---- Tunggu konversi selesai ---- */
    case S_WAIT_CONV:
        if ((now - t_conv) >= OW_CONV_TIME_MS) {
            ch_i = 0;
            st = S_READ_BEGIN;
        }
        break;

    /* ---- Baca hasil tiap sensor ---- */
    case S_READ_BEGIN:
        if (!conv_ok[ch_i]) {                       /* sensor ini tidak menjawab tadi */
            if (++ch_i >= OW_CH_COUNT) st = S_WAIT_PERIOD;
        } else if (op_begin(ch_i, 0xBEU, 9U)) {
            t_op = now;
            st = S_READ_WAIT_BUS;
        }
        break;

    case S_READ_WAIT_BUS:
        if (!busy) {
            uint8_t sp[9];
            for (uint8_t i = 0; i < 9U; i++) sp[i] = rx_buf[i];

            if (op_ok && crc8(sp, 8U) == sp[8]) {
                float t = (float)(int16_t)((sp[1] << 8) | sp[0]) / 16.0f;
                if (t == 85.0f && !valid[ch_i]) {
                    ow_fail[ch_i]++;           /* nilai reset, abaikan */
                } else {
                    temp[ch_i]    = t;
                    valid[ch_i]   = 1;
                    last_ok[ch_i] = now;
                    ow_ok[ch_i]++;
                }
            } else {
                    ow_fail[ch_i]++;
                }
            if (++ch_i < OW_CH_COUNT) st = S_READ_BEGIN;
            else                      st = S_WAIT_PERIOD;
        } else if ((now - t_op) > OW_OP_TIMEOUT_MS) {
            op_abort();
        }
        break;

    case S_WAIT_PERIOD:
        if ((now - t_cycle) >= OW_PERIOD_MS) st = S_START_CYCLE;
        break;

    default:
        st = S_START_CYCLE;
        break;
    }

    /* Perbarui suhu[] (termasuk deteksi data basi) */
    for (uint8_t i = 0; i < OW_CH_COUNT; i++) suhu[i] = OW_GetTemp(i);
}

float OW_GetTemp(uint8_t ch)
{
    if (ch >= OW_CH_COUNT) return -999.0f;
    if (!valid[ch] || (HAL_GetTick() - last_ok[ch]) > OW_STALE_MS) return -999.0f;
    return temp[ch];
}
