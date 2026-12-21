# Slave 2 Node — Arduino Nano (SaltingEgg IoT)

Firmware **Slave 2** (ID `0x02`) berbasis **Arduino Nano (ATmega328P)** yang bertugas membaca **suhu dan kelembapan lingkungan** menggunakan sensor **DHT22** serta mengendalikan **lampu / LED 5 VDC** atas perintah Master melalui bus **RS485**.

## Fitur Utama
* **Pembacaan Sensor Lingkungan (DHT22):** Membaca suhu (`°C`), kelembapan (`%RH`), dan *heat index* secara non-blocking tiap **2 detik** (`INTERVAL_BACA`). Jika sensor terputus (`isnan`), status otomatis ditandai `SENSOR LEPAS!!`.
* **Kendali Lampu / LED Jarak Jauh:** Menerima perintah `LED_ON` dan `LED_OFF` dari Master (baik dari saklar lokal di Master maupun dashboard web lewat ESP32) dan menyertakan status lampu terbaru (`NYALA` / `MATI`) di setiap balasan data sensor.
* **Penanganan Gema (*Echo Rejection*) RS485:** Menggunakan `SoftwareSerial` pada `9600 bps` dengan jeda sebelum membalas (`5 ms`) dan jendela buang gema (`10 ms`) setelah pengiriman agar data pantulan di bus *half-duplex* tidak terbaca ulang sebagai perintah baru.
* **Timeout Buffer Otomatis:** Jika ada jeda antar-byte lebih dari `50 ms`, buffer penerima otomatis di-reset agar sinkronisasi frame tetap aman.
* **Debug Serial:** Dilengkapi opsi `#define DEBUG_RX 1` untuk memantau byte hex yang masuk lewat Serial Monitor (`9600 bps`).

## Pinout & Koneksi Periferal (Arduino Nano)

| Pin Arduino | Mode / Library | Fungsi | Terhubung ke / Keterangan |
| :--- | :--- | :--- | :--- |
| **D2** | `DHT22` | Data Sensor Lingkungan | Pin data **DHT22** (suhu & kelembapan ruang) |
| **D3** | `SoftwareSerial` RX | RS485 RX | MAX485 (`RO`) — `9600 bps`, 8N1 |
| **D4** | `SoftwareSerial` TX | RS485 TX | MAX485 (`DI`) — `9600 bps`, 8N1 |
| **D5** | `OUTPUT` | Kontrol Lampu / LED | Driver MOSFET / LED indikator lampu (`HIGH` = NYALA, `LOW` = MATI) |

*Catatan: Pastikan **GND** Arduino Nano terhubung sebagai common ground dengan Master dan Slave 1.*

## Protokol RS485 (Slave ID: `0x02`)
Semua perintah diawali byte ID `0x02`:

* **`[0x02]GET_TMP`** *(8 byte)* — Meminta data suhu, kelembapan, dan status lampu:
  ```text
  Suhu Luar -> 31.2°C
  Kelembaban -> 68.5%
  Lampu: NYALA
