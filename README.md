# SaltingEgg IoT — Monitoring Larutan Pengasinan Telur Bebek

Proyek tugas *Workshop Mikrokontroler Lanjut dan Teknik Antarmuka* di **Politeknik Elektronika Negeri Surabaya (PENS)** (2026). Alat ini dipakai buat memantau kondisi larutan garam selama proses pengasinan telur bebek—mulai dari kepekatan (TDS), suhu larutan, ketinggian air, sampai suhu dan kelembapan ruang—sekalian bisa nyalain/matiin lampu 5V dari jarak jauh.

## Hardware & Pembagian Tugas

Sistemnya pakai arsitektur **Master–Slave** lewat bus **RS485**, terus diteruskan ke **ESP32** pakai **SPI** biar bisa online:

* **Master (`Master_STM32/`)** — STM32F103C8T6 (72 MHz)
  Ngasih perintah polling tiap 3 detik ke Slave, ngatur timer hari pengasinan, nampilin data di LCD 16×2 (I2C), dan baca input 3 tombol + saklar SPDT buat kontrol lampu lokal.
* **Slave 1 (`Slave 1/`)** — STM32G431CBU6 (170 MHz, ID `0x01`)
  Baca sensor larutan: **TDS** (pakai low-pass filter + kompensasi suhu), **DS18B20** (suhu air), dan **Water Level** (pakai *power-gating* PA4 biar agak awet dari korosi).
* **Slave 2 (`Slave 2/`)** — Arduino Nano (ID `0x02`)
  Baca suhu & kelembapan ruang pakai **DHT22** dan nyalain/matiin **lampu 5 VDC** lewat MOSFET.
* **Gateway (`ESP32/`)** — ESP32 DevKit V1
  Jembatan ke Wi-Fi dan **MQTT EMQX Cloud** (TLS port 8883). Pakai 2 task FreeRTOS (SPI Slave DMA + MQTT), sinkronisasi jam NTP, plus *watchdog* biar nggak gampang *hang*.

Catu daya utama dari adaptor **9 VDC / 2 A** yang dibagi berantai (*daisy-chain*), diturunin ke 5 V pakai **LM2596** (di Master & Slave 1) dan **LM7805** (di Slave 2). Untuk tampilan webnya, data dari EMQX disimpan otomatis ke **Supabase** tiap 3 jam (8 sesi/hari).

## Catatan Hasil Uji

Diambil dari dua siklus pengujian lapangan (masing-masing 32 sesi):
* **Tegangan 5 V:** stabil di semua board, error antara **0,98% – 2,38%** (Master `5,049 V`, Slave 1 `5,119 V`, Slave 2 `5,075 V`).
* **Koneksi & Web:** pengiriman EMQX → Supabase tembus `462/462` sukses, kontrol lampu dari web ada jeda sekitar 1–2 detik.
* **Siklus 1 (27–30 Nov 2026, H3–H6):** suhu air rata-rata `31,04 °C`, TDS `978,97 ppm`, suhu ruang `33,78 °C`, kelembapan `69,89 %RH`. Ketinggian air turun dari `44%` ke `7%`. (Di H1–H2 sempat ada data error).
* **Siklus 2 (4–8 Des 2026, H1–H5):** data error awal sudah beres, terekam penuh sejak hari pertama. Suhu air `31,16 °C`, TDS `982,92 ppm`.

### Kendala yang Ditemuin
* **Sensor Water Level korosi:** meskipun udah dikasih *power-gating*, papan sensor PCB yang dicelup langsung ke air garam tetap kena korosi. Di siklus kedua nilainya langsung drop ke `0%–2%`. Ke depannya mending ganti yang non-kontak (seperti **JSN-SR04T** atau kapasitif **XKC-Y25**).
* **Sensor TDS mentok:** larutan garam pengasinan terlalu pekat buat modul TDS biasa yang batasnya di kisaran `~1000 ppm`.
* **DHT22 sempat bolong:** di siklus kedua ada 8 sesi kosong, kemungkinan karena uap garam atau interval pembacaan.

## Isi Folder

```text
Pemantauan-telur-asin/
├── Master_STM32/  # Project STM32CubeIDE (STM32F103C8T6)
├── Slave 1/       # Project STM32CubeIDE (STM32G431CBU6)
├── Slave 2/       # Sketch Arduino Nano
├── ESP32/         # Sketch ESP32 DevKit V1
└── .gitignore
