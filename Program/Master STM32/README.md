# Master Node — STM32F103C8T6 (SaltingEgg IoT)

Firmware **Master** berbasis **STM32F103C8T6** (72 MHz) dengan arsitektur *cooperative non-blocking* (state machine penuh tanpa `HAL_Delay()` atau *busy-wait* di kode aplikasi). Bertugas mengatur *polling* data sensor dari Slave 1 & Slave 2 lewat **RS485**, mengelola tampilan **LCD 16×2 I2C**, tombol/saklar lokal, timer hari pengasinan di **Flash internal**, serta meneruskan data dan sinkronisasi waktu/perintah ke **ESP32** lewat **SPI DMA**.

## Fitur Utama
* **Cooperative Non-Blocking:** Semua task (`requestSlave`, `spiTask`, `lcdTask`, `flashTask`, `timeTask`, `buttonTask`, `uiTask`, `debugTask`, `healthTask`, `wdgTask`) jalan bergantian di `while(1)` tanpa blocking.
* **Commissioning Otomatis & Manual:** Cek kesehatan sensor saat *startup* (`COMM_WARMUP` → `GET_CHK` ke Slave 1 & `GET_TMP` ke Slave 2) serta cek ulang manual lewat tekan singkat tombol **SET (`PB3`)**.
* **RS485 Polling & Kontrol Lampu:** *Polling* bergantian tiap **3 detik** (via `TIM2`) ke Slave 1 (`0x01`) dan Slave 2 (`0x02`) pakai `USART1` DMA `ReceiveToIdle`, plus pengiriman perintah `LED_ON` / `LED_OFF` ke Slave 2 (dari saklar lokal atau web lewat ESP32).
* **SPI Master ke ESP32 (Frame 64 Byte):** Pakai `SPI1` Mode 1 (`CPOL=0, CPHA=1`), antrean *ring buffer* 16 slot, *retry* otomatis (hingga 3×), serta *recovery* otomatis kalau transfer tersangkut atau ESP32 tidak merespon > 30 detik.
* **LCD 16×2 Asinkron & UI Lokal:** Inisialisasi dan update LCD PCF8574 (`0x27`) lewat `I2C2` interrupt dengan *auto-recovery*. Menampilkan 2 halaman bergantian tiap 5 detik (Suhu Air/Luar dan Hari/Target/Jam).
* **Penyimpanan Flash Non-Blocking:** Menyimpan `startDay`, `hari`, dan `target` di halaman terakhir Flash internal (dengan *magic number* `0xA5A55A5A` yang ditulis paling akhir).
* **Watchdog & Diagnostik:** Menggunakan **IWDG** (reset otomatis jika macet) dan log kesehatan berkala tiap 10 detik lewat `USART2` (`115200 bps`).

## Konfigurasi Periferal & Pin
| Periferal / Pin | Fungsi | Keterangan |
| :--- | :--- | :--- |
| **USART1** (`DMA1 Ch5` RX) | Bus RS485 ke Slave 1 & 2 | `9600 bps`, 8N1 |
| **USART2** | Debug Log Serial | `115200 bps`, 8N1 (IT + ring buffer 1024 byte) |
| **SPI1** (`DMA1 Ch3` TX) | Komunikasi ke ESP32 Gateway | Master, Mode 1, frame 64 byte, Prescaler 64 |
| **I2C2** | LCD 16×2 (PCF8574) | `400 kHz`, alamat `0x27` |
| **TIM2** | Timer *polling* & timeout | Prescaler `7199`, Period `9999` (1 detik/tick) |
| **PB3 / PB4 / PB5** | Tombol **SET**, **UP**, **DOWN** | Input *pull-up*, debounce 30 ms (*long press* `PB3` ≥ 1,5 dtk masuk mode setup target) |
| **PB6** | LED indikator target tercapai | Kedip 200 ms saat `hari >= target` |
| **PC13** | LED onboard (indikator lampu) | Mengikuti status lampu Slave 2 |
| **btn_Pin** (`EXTI1`) | Saklar SPDT lampu lokal | Trigger *rising/falling* + debounce 30 ms |

## Protokol Frame SPI (64 Byte)
* `0xAA` — Kirim data sensor / status (`HARI`, `TARGET`) ke ESP32
* `0xAB` — Request baca balasan dari ESP32
* `0xBB` — Balasan data waktu NTP (`jam`, `menit`, `detik`, `tanggal`)
* `0xCC` — Balasan perintah kontrol lampu dari web
