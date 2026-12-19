# SaltingEgg IoT — Monitoring Larutan Pengasinan Telur Bebek

Proyek tugas *Workshop Mikrokontroler Lanjut dan Teknik Antarmuka* di **Politeknik Elektronika Negeri Surabaya (PENS)** (2026)[cite: 8]. Alat ini dipakai buat memantau kondisi larutan garam selama proses pengasinan telur bebek—mulai dari kepekatan (TDS), suhu larutan, ketinggian air, sampai suhu dan kelembapan ruang—sekalian bisa nyalain/matiin lampu 5V dari jarak jauh[cite: 11, 28, 30].

## Hardware & Pembagian Tugas

Sistemnya pakai arsitektur **Master–Slave** lewat bus **RS485**, terus diteruskan ke **ESP32** pakai **SPI** biar bisa online[cite: 10, 29]:

* **Master (`Master_STM32/`)** — STM32F103C8T6 (72 MHz)
  Ngasih perintah polling tiap 3 detik ke Slave, ngatur timer hari pengasinan, nampilin data di LCD 16×2 (I2C), dan baca input 3 tombol + saklar SPDT buat kontrol lampu lokal.
* **Slave 1 (`Slave_1_STM32/`)** — STM32G431CBU6 (170 MHz, ID `0x01`)
  Baca sensor larutan: **TDS** (pakai low-pass filter + kompensasi suhu), **DS18B20** (suhu air), dan **Water Level** (pakai *power-gating* PA4 biar agak awet dari korosi).
* **Slave 2 (`Slave_2_Nano/`)** — Arduino Nano (ID `0x02`)
  Baca suhu & kelembapan ruang pakai **DHT22** dan nyalain/matiin **lampu 5 VDC** lewat MOSFET.
* **Gateway (`Gateway_ESP32/`)** — ESP32 DevKit V1
  Jembatan ke Wi-Fi dan **MQTT EMQX Cloud** (TLS port 8883). Pakai 2 task FreeRTOS (SPI Slave DMA + MQTT), sinkronisasi jam NTP, plus *watchdog* biar nggak gampang *hang*.

Catu daya utama dari adaptor **9 VDC / 2 A** yang dibagi berantai (*daisy-chain*), diturunin ke 5 V pakai **LM2596** (di Master & Slave 1) dan **LM7805** (di Slave 2)[cite: 32, 33]. Untuk tampilan webnya, data dari EMQX disimpan otomatis ke **Supabase** tiap 3 jam (8 sesi/hari)[cite: 46, 52].

## Catatan Hasil Uji

Diambil dari dua siklus pengujian lapangan (masing-masing 32 sesi)[cite: 71]:
* **Tegangan 5 V:** stabil di semua board, error antara **0,98% – 2,38%** (Master `5,049 V`, Slave 1 `5,119 V`, Slave 2 `5,075 V`)[cite: 59].
* **Koneksi & Web:** pengiriman EMQX → Supabase tembus `462/462` sukses[cite: 65, 66], kontrol lampu dari web ada jeda sekitar 1–2 detik[cite: 63, 64].
* **Siklus 1 (27–30 Nov 2026, H3–H6):** suhu air rata-rata `31,04 °C`, TDS `978,97 ppm`, suhu ruang `33,78 °C`, kelembapan `69,89 %RH`[cite: 71]. Ketinggian air turun dari `44%` ke `7%`[cite: 62]. (Di H1–H2 sempat ada data error[cite: 69]).
* **Siklus 2 (4–8 Des 2026, H1–H5):** data error awal sudah beres, terekam penuh sejak hari pertama[cite: 71]. Suhu air `31,16 °C`, TDS `982,92 ppm`[cite: 71].

### Kendala yang Ditemuin
* **Sensor Water Level korosi:** meskipun udah dikasih *power-gating*, papan sensor PCB yang dicelup langsung ke air garam tetap kena korosi[cite: 42, 70, 74]. Di siklus kedua nilainya langsung drop ke `0%–2%`[cite: 71, 72]. Ke depannya mending ganti yang non-kontak (seperti **JSN-SR04T** atau kapasitif **XKC-Y25**)[cite: 74, 80].
* **Sensor TDS mentok:** larutan garam pengasinan terlalu pekat buat modul TDS biasa yang batasnya di kisaran `~1000 ppm`[cite: 70].
* **DHT22 sempat bolong:** di siklus kedua ada 8 sesi kosong, kemungkinan karena uap garam atau interval pembacaan[cite: 71, 72].

## Isi Folder

```text
Pemantauan-telur-asin/
├── Master_STM32/      # Project STM32CubeIDE (STM32F103C8T6)
├── Slave_1_STM32/     # Project STM32CubeIDE (STM32G431CBU6)
├── Slave_2_Nano/      # Sketch Arduino Nano
├── Gateway_ESP32/     # Sketch ESP32 DevKit V1
├── docs/              # Laporan PDF & slide PPT
└── .gitignore
