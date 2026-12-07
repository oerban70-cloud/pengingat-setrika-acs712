# Pengingat Setrika — ESP32 + ACS712 + Buzzer

Lupa mematikan setrika? Alat kecil ini mengingatkanmu sebelum terlambat:
sensor arus membaca setrika yang sedang dipakai, dan setelah 10 menit
tanpa tombol ditekan, buzzer berbunyi berkala + LED merah menyala.

Video penjelasan (60 detik): https://www.youtube.com/shorts/ZVNqaflvnok

Repo: https://github.com/oerban70-cloud/pengingat-setrika-acs712

## Cara kerja

1. Sensor ACS712-05B dipasang SERI di kabel setrika (arus AC 220 V).
   Setrika ~350 W menarik ~1,6 A saat elemen pemanasnya aktif.
2. Begitu arus terdeteksi (≥ 0,5 A), timer 10 menit mulai berjalan.
3. Setelah 10 menit tanpa tombol ditekan, buzzer aktif berbunyi
   berkala (3 bip tiap 60 detik) dan LED merah menyala.
4. Tekan tombol snooze: pengingat diam 10 menit lagi, lalu berbunyi
   kembali bila setrika masih dipakai.
5. Bila arus hilang total 5 menit (setrika dicabut), sistem reset
   ke siaga dan menunggu setrika dipakai lagi.
6. Arus diukur sebagai RMS AC: ADC disampling selama 1 periode
   listrik (20 ms, ~200 sampel), lalu dihitung RMS terhadap offset
   arus-nol yang dikalibrasi saat dinyalakan (setrika HARUS mati
   saat dinyalakan). Rumus: `arus = (Vrms_ADC x 2) / 0,185`.

## Wiring

| ESP32 | Komponen |
|-------|----------|
| GPIO34 (ADC1) | OUT ACS712, lewat pembagi tegangan 2x resistor 10k (bagi 2) |
| VIN 5V | VCC ACS712 (supply sensor 4,5–5,5 V) |
| GND | GND ACS712, katoda LED, kaki tombol, buzzer − |
| GPIO25 | Buzzer aktif + (HIGH = bunyi) |
| GPIO26 | LED merah, anoda via resistor 220 ohm |
| GPIO27 | Tombol snooze, INPUT_PULLUP, aktif LOW (kaki lain ke GND) |

Jalur arus 220 V: stopkontak L → ACS712 IP+ → ACS712 IP− → setrika →
stopkontak N. Semua GND digabung. Lihat `schematic.png`.

## Konfigurasi

| Pengaturan | Nilai |
|------------|-------|
| Ambang "setrika dipakai" | arus RMS ≥ 0,5 A |
| Timer pengingat | 10 menit |
| Snooze | 10 menit |
| Bip pengingat | 3 bip tiap 60 detik (bip 200 ms, jeda 200 ms) |
| Reset ke siaga | arus hilang total 5 menit |
| Kalibrasi arus nol | rata-rata 200 bacaan ADC saat start (setrika harus mati) |

## Angka datasheet ACS712-05B

- Range ukur: ±5 A
- Sensitivitas: 185 mV/A
- Output arus nol: 2,5 V (VCC/2 pada supply 5 V)
- Supply: 4,5–5,5 V

## Compile terverifikasi

```
Sketch uses 301709 bytes (23%) of program storage space. Maximum is 1310720 bytes.
Global variables use 23352 bytes (7%) of dynamic memory, leaving 304328 bytes for local variables. Maximum is 327680 bytes.
```

FQBN: `esp32:esp32:esp32`, Arduino CLI. Sketch hanya memakai library
bawaan (tanpa library eksternal).

## Peringatan keselamatan

Terminal IP+ dan IP− pada ACS712 membawa listrik PLN 220 V. Rakit
dengan isolasi yang benar, sambungan disolder dan dibungkus
heatshrink, dan JANGAN PERNAH menyentuh terminal atau kabel setrika
saat alat menyala. Alat ini hanya mengingatkan — alat ini TIDAK
mematikan setrika.

## Lisensi

MIT — lihat `LICENSE`.
