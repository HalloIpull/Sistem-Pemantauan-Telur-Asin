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

## Pinout & Koneksi Periferal (STM32F103C8T6)

| Pin STM32 | Periferal / Mode | Fungsi | Terhubung ke / Keterangan |
| :--- | :--- | :--- | :--- |
| **PA9** | `USART1_TX` | RS485 TX | MAX485 (`DI`) — `9600 bps`, 8N1 |
| **PA10** | `USART1_RX` (`DMA1 Ch5`) | RS485 RX | MAX485 (`RO`) — `ReceiveToIdle DMA` |
| **PA2** | `USART2_TX` | Debug Log TX | USB-to-TTL (`RX`) — `115200 bps` (IT + ring buffer 1024 byte) |
| **PA3** | `USART2_RX` | Debug Log RX | USB-to-TTL (`TX`) |
| **PA5** | `SPI1_SCK` | SPI Clock | ESP32 Gateway (`SCK`) — Mode 1, Prescaler 64 |
| **PA6** | `SPI1_MISO` | SPI Data In | ESP32 Gateway (`MISO`) |
| **PA7** | `SPI1_MOSI` (`DMA1 Ch3`) | SPI Data Out | ESP32 Gateway (`MOSI`) — frame 64 byte |
| **SPI1_CS_Pin** *(biasanya PA4)* | `GPIO_Output` | SPI Chip Select | ESP32 Gateway (`CS`), aktif LOW |
| **PB10** | `I2C2_SCL` | I2C Clock (`400 kHz`) | LCD 16×2 PCF8574 (`SCL`) |
| **PB11** | `I2C2_SDA` | I2C Data (`400 kHz`) | LCD 16×2 PCF8574 (`SDA`), alamat `0x27` |
| **PB3** | `GPIO_Input` (Pull-Up) | Tombol **SET** | Tekan singkat: cek sensor manual; tahan ≥ 1,5 dtk: setup target |
| **PB4** | `GPIO_Input` (Pull-Up) | Tombol **UP** | Tambah target hari (saat setup mode) |
| **PB5** | `GPIO_Input` (Pull-Up) | Tombol **DOWN** | Kurangi target hari (saat setup mode) |
| **PB6** | `GPIO_Output` | LED Indikator Target | Kedip `200 ms` saat `hari >= target` |
| **PC13** | `GPIO_Output` | LED Onboard | Indikator status lampu Slave 2 (aktif LOW) |
| **btn_Pin** (`EXTI1`) | `GPIO_EXTI` (Pull-Up) | Saklar SPDT Lampu | Trigger *rising/falling* (debounce `30 ms`) |

*Catatan: `TIM2` dikonfigurasi dengan Prescaler `7199` dan Period `9999` (1 detik/tick) untuk penjadwalan polling & timeout. Nama pin `SPI1_CS_Pin` dan `btn_Pin` (EXTI1) didefinisikan di `main.h` oleh CubeMX.*

## Protokol Frame SPI (64 Byte)
* `0xAA` — Kirim data sensor / status (`HARI`, `TARGET`) ke ESP32
* `0xAB` — Request baca balasan dari ESP32
* `0xBB` — Balasan data waktu NTP (`jam`, `menit`, `detik`, `tanggal`)
* `0xCC` — Balasan perintah kontrol lampu dari web
