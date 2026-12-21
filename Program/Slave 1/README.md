# Slave 1 Node — STM32G431 (SaltingEgg IoT)

Firmware **Slave 1** (ID `0x01`) berbasis **STM32G431** (170 MHz) yang bertugas membaca **suhu air** (DS18B20 via OneWire), **salinitas / kadar garam (PPM)** dengan kompensasi suhu, serta **ketinggian air (*water level*)** secara *non-blocking*, lalu mengirimkannya ke Master lewat **RS485**.

## Fitur Utama
* **Pembacaan Sensor Salinitas (PPM) & Kompensasi Suhu:** Membaca tegangan sensor lewat `ADC1_CH1` dengan *trigger* periodik `TIM6`, dihaluskan dengan *low-pass filter* ($\alpha = 0.1$), dikompensasi terhadap suhu air (koefisien `0.02 / °C` relatif terhadap `25 °C`), lalu dikonversi ke nilai **PPM** dan **persen** menggunakan persamaan polinomial kubik.
* **Pembacaan Suhu Air (DS18B20):** Menggunakan *driver* OneWire non-blocking (`OW_Task()` + `TIM7` berbasis resolusi 1 µs) pada pin *open-drain* `PC4`. Jika pembacaan tidak valid, otomatis fallback ke `25.0 °C` agar kompensasi suhu tetap aman.
* **Sensor Water Level Anti-Korosi (`levelTask`):** Daya sensor (`PA4` / `pwrWater_Pin`) tidak disuplai terus-menerus, melainkan hanya dinyalakan tiap **5 detik** (`LEVEL_INTERVAL_MS`), diberi waktu *settle* **100 ms**, lalu di-*sampling* selama **200 ms** sebelum dimatikan kembali untuk menekan elektrolisis/korosi di air garam. Data juga dihaluskan dengan *low-pass filter* ($\alpha = 0.3$) dan dipetakan dari `0`–`2200` ADC ke `0–100%`.
* **Komunikasi RS485 Full DMA & Auto-Recovery:** Memakai `USART1` (`9600 bps`, 8N1) dengan `ReceiveToIdle_DMA` untuk RX dan DMA untuk TX. Fungsi `cekRx()` otomatis melakukan *abort* & *re-arm* jika terjadi error UART atau tidak ada trafik selama 30 detik.
* **Commissioning Mandiri (`GET_CHK`):** Melaporkan status kesegaran sampel masing-masing sensor (garam, water level, suhu) ke Master saat proses *commissioning* startup atau pengecekan manual.
* **Hemat Daya & Watchdog:** Loop utama dilengkapi **IWDG** dan instruksi `__WFI()` (*Wait For Interrupt*).

## Pinout & Koneksi Periferal (STM32G431)

| Pin STM32 | Periferal / Mode | Fungsi | Terhubung ke / Keterangan |
| :--- | :--- | :--- | :--- |
| **PA9** | `USART1_TX` (DMA) | RS485 TX | MAX485 (`DI`) — `9600 bps`, 8N1 |
| **PA10** | `USART1_RX` (DMA) | RS485 RX | MAX485 (`RO`) — `ReceiveToIdle DMA` |
| **PA0** *(CH1)* | `ADC1_IN1` (DMA) | Input Sensor Garam | Modul TDS / Salinitas (12-bit, *sampling* `47.5 cycles`) |
| **PA1** *(CH2)* | `ADC1_IN2` (DMA) | Input Water Level | Sensor level air (12-bit, *sampling* `247.5 cycles`) |
| **PA4** | `GPIO_Output` (`pwrWater_Pin`) | Power Sensor Level | Menyalakan sensor level air tiap 5 detik (durasi ~300 ms) |
| **PC4** | `GPIO_Output_OD` | Data OneWire | Sensor Suhu Air **DS18B20** (butuh *pull-up* eksternal 4.7 kΩ) |

*Catatan: Konfigurasi clock berjalan di **170 MHz** (HSE, `PLLM=2, PLLN=85, PLLR=2`). `TIM6` (`PSC=16999, ARR=499`) men-trigger ADC secara berkala tiap **50 ms** (`20 Hz`), dan `TIM7` (`PSC=169, ARR=65535`) digunakan sebagai basis waktu OneWire (`1 MHz` / `1 µs` per tick). Mapping kanal `ADC1_IN1` / `ADC1_IN2` ke pin fisik mengikuti default STM32G431 (PA0/PA1).*

## Protokol RS485 (Slave ID: `0x01`)
Semua perintah dari Master berukuran **8 byte** (`[ID][7-byte command]`):

* **`[0x01]GET_TMP`** — Mengembalikan data pembacaan sensor saat ini:
  ```text
  SUHU  -> 27.5
  GARAM -> 1250.4
  WATER -> 65%
