/*
  Pengingat Setrika dengan ACS712 + Buzzer — ESP32
  ================================================
  Lupa mematikan setrika? Alat ini mengingatkanmu sebelum terlambat.

  Cara kerja:
  Sensor ACS712-05B dipasang SERI di kabel setrika (arus AC 220 V).
  Setrika ~350 W menarik ~1,6 A saat elemen pemanasnya aktif.
  Begitu arus terdeteksi (setrika dipakai), timer 10 menit mulai
  berjalan. Setelah 10 menit tanpa tombol ditekan, buzzer aktif
  berbunyi berkala (3 bip tiap 60 detik) dan LED merah menyala,
  sampai tombol snooze ditekan (snooze 10 menit lagi) atau arus
  hilang total 5 menit (setrika dicabut -> sistem reset ke siaga).

  Angka datasheet ACS712-05B (Allegro):
    - Range ukur            : +/-5 A
    - Sensitivitas          : 185 mV/A
    - Output arus nol       : 2,5 V (VCC/2 pada supply 5 V)
    - Supply                : 4,5-5,5 V (pakai 5 V)
  Karena output sensor bisa sampai 3,425 V pada +5 A (2,5 + 0,925),
  sedangkan ADC ESP32 hanya tahan 0-3,3 V, output sensor dilewatkan
  dulu lewat pembagi tegangan 2x resistor 10k (bagi 2):
    - Arus nol  : 2,5 V  -> 1,25 V  -> ADC sekitar 1551
    - Arus +5 A : 3,425 V -> 1,71 V -> ADC sekitar 2125
    - Arus -5 A : 1,575 V -> 0,79 V -> ADC sekitar 977
  Rumus arus RMS (ampere), dari tegangan RMS terhadap offset nol:
    arus = (teganganRMS_ADC x 2) / 0,185

  Pengukuran arus AC: ADC disampling selama 1 periode listrik (20 ms,
  ~200 sampel), lalu dihitung nilai RMS tegangan terhadap offset
  arus-nol. Arus DC tidak berlaku di sini — setrika memakai AC 220 V.

  Kalibrasi arus nol: saat dinyalakan, setrika HARUS dalam keadaan
  mati (dicabut atau saklar mati). Sketch merata-rata 200 bacaan ADC
  pertama sebagai offset arus nol, jadi selisih kecil tegangan
  supply ikut terkoreksi otomatis.

  PERINGATAN KESELAMATAN: terminal IP+ dan IP- pada ACS712 membawa
  listrik PLN 220 V. Rakit dengan isolasi yang benar, sambungan
  disolder dan dibungkus heatshrink, dan JANGAN PERNAH menyentuh
  terminal atau kabel setrika saat alat menyala. Alat ini hanya
  mengingatkan — alat ini TIDAK mematikan setrika.

  Video penjelasan (60 detik): link menyusul setelah upload
  Repo: https://github.com/oerban70-cloud/pengingat-setrika-acs712
*/

// ---------- Konfigurasi pin ----------
const uint8_t PIN_SENSOR_ARUS   = 34;  // OUT ACS712 (via pembagi tegangan) -> GPIO34 (ADC1)
const uint8_t PIN_BUZZER        = 25;  // buzzer aktif HIGH
const uint8_t PIN_LED_MERAH     = 26;  // LED merah via resistor 220 ohm
const uint8_t PIN_TOMBOL_SNOOZE = 27;  // tombol snooze, INPUT_PULLUP, aktif LOW

// ---------- Konfigurasi ACS712 + ADC ----------
// ACS712-05B: sensitivitas 185 mV/A, output arus nol = VCC/2 = 2,5 V.
const float SENSITIVITAS_V_PER_A = 0.185;  // 185 mV/A
// Pembagi tegangan 2x resistor 10k: faktor 2 (tegangan sensor = 2x tegangan ADC).
const float FAKTOR_PEMBAGI        = 2.0;
// ADC ESP32 12-bit: 0-4095 pada tegangan referensi 3,3 V.
const float TEGANGAN_ADC_MAX_V    = 3.3;
const uint16_t NILAI_ADC_MAX      = 4095;
// Frekuensi listrik PLN 50 Hz -> 1 periode = 20 ms.
const unsigned long DURASI_SAMPLING_MS = 20;   // 1 periode listrik 50 Hz
const uint16_t JUMLAH_SAMPEL_RMS       = 200;  // sampel dalam 1 periode
const uint16_t JUMLAH_SAMPEL_KALIBRASI = 200;  // bacaan saat kalibrasi arus nol
// Jeda antar sampel RMS (20 ms / 200 sampel = 100 mikrodetik).
const uint16_t JEDA_SAMPEL_US          = 100;

// ---------- Konfigurasi ambang dan timer ----------
// Setrika ~350 W menarik ~1,6 A; ambang 0,5 A membedakan setrika
// dipakai dari arus bocor/noise sensor.
const float AMBANG_ARUS_PAKAI_A = 0.5;
// Timer pengingat: 10 menit setelah setrika dipakai tanpa tombol ditekan.
const unsigned long WAKTU_PAKAI_MS  = 10UL * 60UL * 1000UL;
// Snooze: 10 menit lagi sebelum buzzer berbunyi kembali.
const unsigned long WAKTU_SNOOZE_MS = 10UL * 60UL * 1000UL;
// Reset ke siaga bila arus hilang total 5 menit (setrika dicabut).
const unsigned long WAKTU_RESET_ARUS_HILANG_MS = 5UL * 60UL * 1000UL;
// Buzzer berkala: 3 bip tiap 60 detik selama pengingat aktif.
const unsigned long PERIODE_BIP_MS      = 60UL * 1000UL;
const uint8_t JUMLAH_BIP_PER_SIKLUS    = 3;
const unsigned long DURASI_BIP_MS       = 200;  // satu bip menyala 200 ms
const unsigned long JEDA_ANTAR_BIP_MS   = 200;  // jeda antar bip 200 ms
// Ukur arus tiap 1 detik; debounce tombol 50 ms.
const unsigned long PERIODE_UKUR_MS  = 1000;
const unsigned long DEBOUNCE_TOMBOL_MS = 50;
const unsigned long BAUD_SERIAL        = 115200;

// ---------- State ----------
enum StatusSistem {
  STATUS_SIAGA,    // menunggu setrika dipakai (arus < ambang)
  STATUS_PAKAI,    // setrika dipakai, timer 10 menit berjalan
  STATUS_INGAT,    // 10 menit habis: buzzer berkala + LED menyala
  STATUS_SNOOZE    // snooze 10 menit, lalu kembali ke STATUS_INGAT
};

StatusSistem statusSistem      = STATUS_SIAGA;
float offsetNolAdc             = 1551.0;  // nilai ADC saat arus nol (hasil kalibrasi)
float arusRmsA                 = 0.0;     // arus RMS setrika saat ini (ampere)
unsigned long waktuArusMulaiMs = 0;       // kapan arus pertama terdeteksi
unsigned long waktuArusHilangMs = 0;      // kapan arus terakhir hilang
unsigned long waktuSnoozeMulaiMs = 0;     // kapan snooze ditekan
unsigned long waktuSiklusBipMulaiMs = 0;  // awal siklus 60 detik buzzer
unsigned long waktuUkurTerakhirMs = 0;
bool tombolTerakhirDitekan     = false;   // untuk debounce tombol
unsigned long waktuTombolTerakhirMs = 0;

// Kalibrasi arus nol (setrika harus mati): rata-rata 200 bacaan ADC.
float kalibrasiArusNol() {
  unsigned long jumlah = 0;
  for (uint16_t i = 0; i < JUMLAH_SAMPEL_KALIBRASI; i++) {
    jumlah += analogRead(PIN_SENSOR_ARUS);
    delay(2);
  }
  return (float)jumlah / JUMLAH_SAMPEL_KALIBRASI;
}

// Ukur arus RMS AC: sampling ADC selama 1 periode listrik (20 ms),
// hitung RMS selisih terhadap offset arus-nol, lalu ubah ke ampere.
// Langkah: selisih ADC -> tegangan ADC -> tegangan sensor (x faktor
// pembagi) -> bagi sensitivitas. Nilai negatif dibaca 0 (arus AC
// bolak-balik, RMS selalu positif).
float ukurArusRms() {
  float jumlahKuadrat = 0.0;
  for (uint16_t i = 0; i < JUMLAH_SAMPEL_RMS; i++) {
    float selisih = (float)analogRead(PIN_SENSOR_ARUS) - offsetNolAdc;
    jumlahKuadrat += selisih * selisih;
    delayMicroseconds(JEDA_SAMPEL_US);
  }
  float rmsAdc = sqrt(jumlahKuadrat / JUMLAH_SAMPEL_RMS);
  float teganganRmsSensorV = rmsAdc * TEGANGAN_ADC_MAX_V / NILAI_ADC_MAX * FAKTOR_PEMBAGI;
  float arus = teganganRmsSensorV / SENSITIVITAS_V_PER_A;
  if (arus < 0.0) {
    arus = 0.0;
  }
  return arus;
}

// Tombol snooze ditekan (aktif LOW) dengan debounce 50 ms.
// Mengembalikan true hanya sekali per tekanan.
bool tombolSnoozeDitekan() {
  bool ditekan = digitalRead(PIN_TOMBOL_SNOOZE) == LOW;
  unsigned long sekarang = millis();
  if (ditekan && !tombolTerakhirDitekan &&
      sekarang - waktuTombolTerakhirMs >= DEBOUNCE_TOMBOL_MS) {
    tombolTerakhirDitekan = true;
    waktuTombolTerakhirMs = sekarang;
    return true;
  }
  if (!ditekan) {
    tombolTerakhirDitekan = false;
  }
  return false;
}

// Buzzer berkala: 3 bip tiap 60 detik. Non-blocking: posisi di dalam
// siklus 60 detik menentukan buzzer menyala atau mati.
void kelolaBuzzerBerkala(unsigned long sekarang) {
  unsigned long posisiSiklus = sekarang - waktuSiklusBipMulaiMs;
  if (posisiSiklus >= PERIODE_BIP_MS) {
    waktuSiklusBipMulaiMs = sekarang;
    posisiSiklus = 0;
  }
  // Satu siklus bip memakan DURASI_BIP + JEDA_ANTAR_BIP per bip.
  unsigned long durasiSatuBip = DURASI_BIP_MS + JEDA_ANTAR_BIP_MS;
  bool buzzerMenyala = false;
  if (posisiSiklus < durasiSatuBip * JUMLAH_BIP_PER_SIKLUS) {
    unsigned long posisiDalamBip = posisiSiklus % durasiSatuBip;
    buzzerMenyala = posisiDalamBip < DURASI_BIP_MS;
  }
  digitalWrite(PIN_BUZZER, buzzerMenyala ? HIGH : LOW);
}

// Matikan semua output pengingat (buzzer + LED).
void matikanPengingat() {
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED_MERAH, LOW);
}

// Nama status untuk log Serial.
const char* namaStatus(StatusSistem status) {
  switch (status) {
    case STATUS_SIAGA:  return "SIAGA";
    case STATUS_PAKAI:  return "PAKAI";
    case STATUS_INGAT:  return "INGAT";
    case STATUS_SNOOZE: return "SNOOZE";
    default:            return "?";
  }
}

// Mesin status utama: SIAGA -> PAKAI -> INGAT -> SNOOZE -> INGAT ...
// Arus hilang total 5 menit dari status apa pun -> reset ke SIAGA.
void perbaruiStatus(unsigned long sekarang, bool tombolDitekan) {
  bool arusTerasa = arusRmsA >= AMBANG_ARUS_PAKAI_A;

  if (arusTerasa) {
    waktuArusHilangMs = sekarang;  // arus masih ada, reset penghitung hilang
  } else if (sekarang - waktuArusHilangMs >= WAKTU_RESET_ARUS_HILANG_MS) {
    // Setrika dicabut: arus hilang total 5 menit -> reset ke siaga.
    if (statusSistem != STATUS_SIAGA) {
      Serial.println("Arus hilang 5 menit, reset ke SIAGA.");
      statusSistem = STATUS_SIAGA;
      matikanPengingat();
    }
    return;
  }

  switch (statusSistem) {
    case STATUS_SIAGA:
      if (arusTerasa) {
        waktuArusMulaiMs = sekarang;
        waktuArusHilangMs = sekarang;
        statusSistem = STATUS_PAKAI;
        Serial.println("Setrika dipakai, timer 10 menit mulai.");
      }
      break;

    case STATUS_PAKAI:
      if (tombolDitekan) {
        // Tombol ditekan sebelum 10 menit: timer diulang dari awal.
        waktuArusMulaiMs = sekarang;
        Serial.println("Tombol ditekan, timer 10 menit diulang.");
      } else if (sekarang - waktuArusMulaiMs >= WAKTU_PAKAI_MS) {
        statusSistem = STATUS_INGAT;
        waktuSiklusBipMulaiMs = sekarang;
        digitalWrite(PIN_LED_MERAH, HIGH);
        Serial.println("10 menit! Buzzer berkala + LED menyala.");
      }
      break;

    case STATUS_INGAT:
      kelolaBuzzerBerkala(sekarang);
      if (tombolDitekan) {
        waktuSnoozeMulaiMs = sekarang;
        statusSistem = STATUS_SNOOZE;
        matikanPengingat();
        Serial.println("Snooze ditekan, diam 10 menit lagi.");
      }
      break;

    case STATUS_SNOOZE:
      if (tombolDitekan) {
        // Tekan lagi saat snooze: perpanjang snooze 10 menit dari sekarang.
        waktuSnoozeMulaiMs = sekarang;
        Serial.println("Snooze diperpanjang 10 menit.");
      } else if (sekarang - waktuSnoozeMulaiMs >= WAKTU_SNOOZE_MS) {
        if (arusTerasa) {
          statusSistem = STATUS_INGAT;
          waktuSiklusBipMulaiMs = sekarang;
          digitalWrite(PIN_LED_MERAH, HIGH);
          Serial.println("Snooze habis, pengingat berbunyi lagi.");
        } else {
          // Arus sudah hilang: tunggu reset 5 menit di atas.
          statusSistem = STATUS_PAKAI;
          waktuArusMulaiMs = sekarang;
        }
      }
      break;
  }
}

void setup() {
  Serial.begin(BAUD_SERIAL);
  pinMode(PIN_SENSOR_ARUS, INPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_MERAH, OUTPUT);
  pinMode(PIN_TOMBOL_SNOOZE, INPUT_PULLUP);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED_MERAH, LOW);
  analogReadResolution(12);  // ADC 12-bit: 0-4095

  Serial.println("Pengingat setrika: kalibrasi arus nol...");
  Serial.println("Setrika HARUS mati saat dinyalakan!");
  offsetNolAdc = kalibrasiArusNol();
  Serial.print("Offset arus nol (ADC): ");
  Serial.println(offsetNolAdc, 1);
  waktuArusHilangMs = millis();
  Serial.println("Pengingat setrika siap. Menunggu setrika dipakai...");
}

void loop() {
  unsigned long sekarang = millis();
  bool tombolDitekan = tombolSnoozeDitekan();
  if (sekarang - waktuUkurTerakhirMs >= PERIODE_UKUR_MS) {
    waktuUkurTerakhirMs = sekarang;
    arusRmsA = ukurArusRms();
    Serial.print("Arus: ");
    Serial.print(arusRmsA, 2);
    Serial.print(" A  status: ");
    Serial.println(namaStatus(statusSistem));
  }
  // Dipanggil tiap putaran: buzzer berkala tetap berjalan dan tombol
  // langsung direspons tanpa menunggu jadwal ukur 1 detik.
  perbaruiStatus(sekarang, tombolDitekan);
}
