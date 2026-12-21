# Gateway Node (Slave 3) — ESP32 DevKit V1 (SaltingEgg IoT)

Firmware **Gateway IoT** berbasis **ESP32 DevKit V1** yang bertindak sebagai jembatan antara **Master STM32F103C8T6** (melalui **SPI Slave DMA**) dan cloud **EMQX MQTT (TLS)** serta **Supabase**. Mendukung sinkronisasi waktu **NTP (WIB / GMT+7)** dan kontrol lampu dua arah dari dashboard web.

## Fitur Utama
* **SPI Slave DMA (Frame 64 Byte):** Menerima paket data sensor dan status (`HARI`, `TARGET`) dari Master STM32 (`SPI1` Mode 1) serta membalas *request* waktu NTP dan perintah kontrol lampu web.
* **FreeRTOS Dual-Task:** Memisahkan proses komunikasi **SPI Slave** dan koneksi jaringan **Wi-Fi / MQTT** agar transfer data tetap responsif tanpa saling menghambat.
* **MQTT over TLS (EMQX Cloud):** Mengirim data telemetri dan menerima perintah kontrol lampu secara aman melalui port **`8883`** (serta WSS `8084` untuk dashboard web).
* **Sinkronisasi Waktu NTP:** Menyinkronkan jam & tanggal aktual (`GMT+7 / WIB`) dari server NTP lalu meneruskannya ke Master STM32 saat diminta (`GET_TIME`).
* **Fail-Safe & Auto-Recovery:** Dilengkapi **Task Watchdog Timer (TWDT)** dan mekanisme *reconnect* otomatis jika koneksi Wi-Fi atau broker MQTT terputus.

## Pinout & Koneksi Periferal (ESP32 DevKit V1 — VSPI)

| Pin ESP32 | Periferal / Mode | Fungsi | Terhubung ke / Keterangan |
| :--- | :--- | :--- | :--- |
| **GPIO 18** | `SPI_SCLK` | SPI Clock (Slave) | Master STM32 (`PA5` / `SCK`) — Mode 1 |
| **GPIO 19** | `SPI_MISO` | SPI Data Out | Master STM32 (`PA6` / `MISO`) |
| **GPIO 23** | `SPI_MOSI` | SPI Data In | Master STM32 (`PA7` / `MOSI`) — frame 64 byte |
| **GPIO 5** | `SPI_CS` | SPI Chip Select | Master STM32 (`SPI1_CS_Pin` / `PA4`), aktif LOW |

*Catatan: Pastikan **GND** ESP32 terhubung sebagai common ground dengan Master STM32. Jika pin SPI di sketch Anda berbeda (misalnya menggunakan HSPI `12/13/14/15`), tinggal sesuaikan angkanya di tabel di atas.*

## Protokol Frame SPI (64 Byte)
Selaras dengan protokol di `Master_STM32`:

* **`0xAA`** — Data sensor / status (`HARI`, `TARGET`) yang dikirim Master ke ESP32 untuk dipublikasikan ke MQTT.
* **`0xAB`** — Request pembacaan balasan dari Master.
* **`0xBB`** — Balasan waktu **NTP** (`jam`, `menit`, `detik`, `tanggal`) dari ESP32 ke Master.
* **`0xCC`** — Balasan perintah **kontrol lampu dari web** (`ON` / `OFF`) dari ESP32 ke Master.
