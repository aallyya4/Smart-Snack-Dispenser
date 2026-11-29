#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>
#include <ESP32Servo.h>
#include <HX711.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

// ====== ISI DATA ANDA ======
#define WIFI_SSID     "Nahdi Jungsu"
#define WIFI_PASSWORD "nahdigaon"
#define API_KEY       "AIzaSyBhoAYuwRrbKktYt63xqhV9DaQxu_yvaAw"
#define DATABASE_URL  "https://smart-snack-dispenser-76b56-default-rtdb.asia-southeast1.firebasedatabase.app"
#define USER_EMAIL    "esp32@snackdispenser.local"
#define USER_PASSWORD "yangngaturesp"

// TELEGRAM
const char* BOT_TOKEN = "9178173375:AAEByuIel_3a7oqoxd4OU1117N8SUbjppyM";
const char* CHAT_ID = "7005982233";
const float BATAS_STOK_RENDAH = 15.0;

// PIN
#define PIN_SERVO_A 2
#define PIN_SERVO_B 13
#define HX_DT 18
#define HX_SCK 5
#define HX_DT_B 21
#define HX_SCK_B 22
#define TRIG_A 4
#define ECHO_A 16
#define TRIG_B 17
#define ECHO_B 19

const int SUDUT_TUTUP = 90, SUDUT_BUKA = 0;

const float FAKTOR_SKALA_A_DEFAULT = 481.4;
const float FAKTOR_SKALA_B_DEFAULT = 493.2;

float FAKTOR_SKALA_A = FAKTOR_SKALA_A_DEFAULT;

const bool LOADCELL_DI_TOPLES = true;
const float ANTISIPASI_A = 3;
const float ANTISIPASI_B = 3;
const unsigned long BATAS_TAKAR_A = 60000;
const unsigned long BATAS_TAKAR_B = 60000;

// KALIBRASI
long OFFSET_A = 0;
long OFFSET_B = 0;
float FAKTOR_SKALA_B = FAKTOR_SKALA_B_DEFAULT;
float KAPASITAS_A = 0, KAPASITAS_B = 0;
float JP_A = 0, JK_A = 0, JP_B = 0, JK_B = 0;

Preferences prefs;
FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;
Servo sA, sB;
HX711 timb;
HX711 timbB;

struct Pesanan {
  String nomor, pilihan, namaA, namaB;
  int gA, gB, hargaA, hargaB, total;
};

bool sedangProses = false;

unsigned long tHeartbeat = 0;
unsigned long tCek = 0;
unsigned long tSinkron = 0;
unsigned long tBerat = 0;
const unsigned long JEDA_BERAT = 15000;
float beratADikirim = -9999;
float beratBDikirim = -9999;
unsigned long tFinal = 0;

const unsigned long JEDA_HEARTBEAT = 10000;
const unsigned long JEDA_CEK = 1500;
const unsigned long JEDA_SINKRON = 120000;

bool notifA = false;
bool notifB = false;

bool beratAAktif() {
  return LOADCELL_DI_TOPLES && OFFSET_A != 0;
}

bool beratBAktif() {
  return OFFSET_B != 0;
}

void sambungWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.print("Menyambung WiFi");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long t0 = millis();

  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("\nWiFi terhubung. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWiFi GAGAL. Cek nama/password, dan pastikan 2,4 GHz.");
  }
}

String urlEncode(String teks) {
  String hasil = "";
  const char hex[] = "0123456789ABCDEF";

  for (int i = 0; i < teks.length(); i++) {
    uint8_t c = (uint8_t)teks[i];

    if ((c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      hasil += (char)c;
    } else {
      hasil += '%';
      hasil += hex[c >> 4];
      hasil += hex[c & 0x0F];
    }
  }
  return hasil;
}

bool kirimTelegram(String pesan) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Telegram gagal: WiFi tidak terhubung.");
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;
  https.setTimeout(10000);

  String url = "https://api.telegram.org/bot";
  url += BOT_TOKEN;
  url += "/sendMessage";

  if (!https.begin(client, url)) {
    Serial.println("Gagal memulai koneksi Telegram.");
    return false;
  }

  https.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String body = "chat_id=" + urlEncode(String(CHAT_ID));
  body += "&text=" + urlEncode(pesan);

  int httpCode = https.POST(body);
  String response = (httpCode > 0) ? https.getString() : "";

  Serial.print("Telegram HTTP Code: ");
  Serial.println(httpCode);

  if (httpCode > 0) {
    Serial.println(response);
  } else {
    Serial.print("Kesalahan: ");
    Serial.println(https.errorToString(httpCode));
  }

  https.end();

  if (httpCode == 401 || httpCode == 404) Serial.println("-> BOT_TOKEN salah atau sudah dicabut.");
  else if (httpCode == 400) Serial.println("-> CHAT_ID salah, atau Anda belum menekan Start di bot.");
  else if (httpCode == 403) Serial.println("-> Bot diblokir atau belum di-Start oleh pemilik chat.");
  else if (httpCode < 0) Serial.println("-> Tidak bisa terhubung ke Telegram (internet/DNS/memori).");

  return httpCode == 200 && response.indexOf("\"ok\":true") >= 0;
}

void cekNotifikasiStok(const char* id, float persen) {
  if (persen < 0) return;

  bool isA = (strcmp(id, "A") == 0);
  bool sudahNotif = isA ? notifA : notifB;
  String namaSnack = isA ? "Snack A" : "Snack B";

  if (persen <= BATAS_STOK_RENDAH && !sudahNotif) {
    // Kunci pembelian saat stok menipis
    Firebase.RTDB.setBool(&fbdo, String("/stok/") + id + "/terkunci", true);

    String pesan = "SMART SNACK BOT\n\n";
    pesan += "PERINGATAN STOK!\n";
    pesan += namaSnack + " tersisa " + String(persen, 0) + "%.\n";
    pesan += "Batas minimum: " + String(BATAS_STOK_RENDAH, 0) + "%.\n";
    pesan += "Status pembelian: TERKUNCI.\n";
    pesan += "Mohon segera isi ulang toples snack.";

    Serial.println("Mengirim notifikasi Telegram...");

    if (kirimTelegram(pesan)) {
      if (isA) { notifA = true; prefs.putBool("notifA", true); }
      else     { notifB = true; prefs.putBool("notifB", true); }
      Serial.println("Notifikasi berhasil dikirim.");
    } else {
      Serial.println("Notifikasi gagal dikirim.");
    }
  } else if (persen > BATAS_STOK_RENDAH && sudahNotif) {
    if (isA) { notifA = false; prefs.putBool("notifA", false); }
    else     { notifB = false; prefs.putBool("notifB", false); }

    // Buka kembali pembelian setelah diisi ulang
    Firebase.RTDB.setBool(&fbdo, String("/stok/") + id + "/terkunci", false);

    String pesan = "SMART SNACK BOT\n\n";
    pesan += namaSnack + " telah diisi ulang.\n";
    pesan += "Stok sekarang: " + String(persen, 0) + "%.\n";
    pesan += "Status pembelian: TERSEDIA.\n\n";
    pesan += namaSnack + " dapat dibeli kembali.";

    kirimTelegram(pesan);

    Serial.print("Notifikasi ");
    Serial.print(id);
    Serial.println(" direset karena stok sudah diisi ulang.");
  }
}

void heartbeat() {
  bool a = Firebase.RTDB.setBool(
    &fbdo, "/perangkat/sibuk", sedangProses
  );

  if (!a) {
    Serial.print("Tulis perangkat/sibuk GAGAL: ");
    Serial.println(fbdo.errorReason());
  }

  bool b = Firebase.RTDB.setTimestamp(
    &fbdo, "/perangkat/lastSeen"
  );

  if (!b) {
    Serial.print("Tulis perangkat/lastSeen GAGAL: ");
    Serial.println(fbdo.errorReason());
  }

  if (a && b) Serial.println("Heartbeat OK");
}

bool updateRetry(const char* path, FirebaseJson &j) {
  for (int i = 0; i < 5; i++) {
    if (Firebase.RTDB.updateNode(&fbdo, path, &j)) return true;

    Serial.print("Gagal menulis ");
    Serial.print(path);
    Serial.print(": ");
    Serial.println(fbdo.errorReason());

    delay(1000);
  }
  return false;
}

float jarakCm(int trig, int echo) {
  float hasil[7];
  int n = 0;

  for (int i = 0; i < 7; i++) {
    digitalWrite(trig, LOW);
    delayMicroseconds(5);
    digitalWrite(trig, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig, LOW);

    long d = pulseIn(echo, HIGH, 38000);

    if (d >= 100) hasil[n++] = d * 0.0343 / 2;
    delay(60);
  }

  if (n == 0) return -1;

  for (int i = 0; i < n - 1; i++) {
    for (int j = i + 1; j < n; j++) {
      if (hasil[j] < hasil[i]) {
        float t = hasil[i];
        hasil[i] = hasil[j];
        hasil[j] = t;
      }
    }
  }

  return hasil[n / 2];
}

void diagJarak(const char* nama, int trig, int echo) {
  Serial.print("Sensor ");
  Serial.print(nama);
  Serial.print(" (TRIG=");
  Serial.print(trig);
  Serial.print(", ECHO=");
  Serial.print(echo);
  Serial.println(")");

  int ok = 0;

  for (int i = 0; i < 5; i++) {
    digitalWrite(trig, LOW);
    delayMicroseconds(5);
    digitalWrite(trig, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig, LOW);

    long d = pulseIn(echo, HIGH, 38000);

    Serial.print("  #");
    Serial.print(i + 1);
    Serial.print(": ");

    if (d == 0) {
      Serial.println("tidak ada echo");
    } else {
      Serial.print(d);
      Serial.print(" us = ");
      Serial.print(d * 0.0343 / 2, 1);
      Serial.println(" cm");
      ok++;
    }
    delay(100);
  }

  if (ok == 0) Serial.println("  -> TIDAK ADA ECHO sama sekali. Lihat daftar cek kabel di bawah.");
  else Serial.println("  -> Sensor terbaca.");
}

float updatePersen(
  const char* id,
  int trig,
  int echo,
  float penuh,
  float kosong
) {
  if (penuh <= 0 || kosong <= 0 || (kosong - penuh) < 1) {
    Serial.print("Kalibrasi jarak ");
    Serial.print(id);
    Serial.print(" belum valid (penuh=");
    Serial.print(penuh, 1);
    Serial.print(" cm, kosong=");
    Serial.print(kosong, 1);
    Serial.println(" cm.");

    if (penuh <= 0 || kosong <= 0) {
      Serial.print("  -> Belum disimpan. Ketik jp");
      Serial.print(id);
      Serial.print(" (toples penuh) dan jk");
      Serial.print(id);
      Serial.println(" (toples kosong).");
    } else {
      Serial.println("  -> Jarak PENUH harus lebih KECIL dari KOSONG (mungkin tertukar), selisih minimal 1 cm.");
    }
    return -1;
  }

  float d = jarakCm(trig, echo);

  if (d <= 0) {
    Serial.println("Sensor jarak tidak terbaca.");
    return -1;
  }

  float p = (kosong - d) / (kosong - penuh) * 100.0;
  p = constrain(p, 0.0, 100.0);

  Firebase.RTDB.setFloat(
    &fbdo,
    String("/stok/") + id + "/persen",
    p
  );

  Serial.print("Jarak ");
  Serial.print(id);
  Serial.print(": ");
  Serial.print(d, 1);
  Serial.println(" cm");

  Serial.print("Persen ");
  Serial.print(id);
  Serial.print(": ");
  Serial.print(p, 1);
  Serial.println("%");

  return p;
}

void tulisBerat(const char* id, float g) {
  if (g < 0) g = 0;
  g = roundf(g * 10) / 10;

  String p = String("/stok/") + id;

  if (!Firebase.RTDB.setFloat(&fbdo, p + "/beratBersih", g)) {
    Serial.print("Tulis beratBersih ");
    Serial.print(id);
    Serial.print(" GAGAL: ");
    Serial.println(fbdo.errorReason());
    return;
  }

  Firebase.RTDB.setTimestamp(&fbdo, p + "/diperbarui");

  Serial.print("Berat ");
  Serial.print(id);
  Serial.print(": ");
  Serial.print(g, 1);
  Serial.println(" g");
}

bool sinkronBeratA() {
  if (!beratAAktif()) return false;

  if (!timb.wait_ready_timeout(2000)) {
    Serial.println("Load cell tidak merespons");
    return false;
  }

  tulisBerat("A", timb.get_units(10));
  return true;
}

bool sinkronBeratB() {
  if (!beratBAktif()) return false;

  if (!timbB.wait_ready_timeout(2000)) {
    Serial.println("Load cell B tidak merespons");
    return false;
  }

  tulisBerat("B", timbB.get_units(10));
  return true;
}

float persenDariBeratA() {
  if (!beratAAktif() || KAPASITAS_A <= 0) return -1;
  if (!timb.wait_ready_timeout(2000)) return -1;

  float p = constrain(timb.get_units(10) / KAPASITAS_A * 100.0, 0.0, 100.0);

  Firebase.RTDB.setFloat(&fbdo, "/stok/A/persen", p);

  Serial.print("Persen A (dari berat): ");
  Serial.print(p, 1);
  Serial.println("%");

  return p;
}

float persenDariBeratB() {
  if (!beratBAktif() || KAPASITAS_B <= 0) return -1;
  if (!timbB.wait_ready_timeout(2000)) return -1;

  float p = constrain(timbB.get_units(10) / KAPASITAS_B * 100.0, 0.0, 100.0);

  Firebase.RTDB.setFloat(&fbdo, "/stok/B/persen", p);

  Serial.print("Persen B (dari berat): ");
  Serial.print(p, 1);
  Serial.println("%");

  return p;
}
void sinkronBeratCepat() {
  if (!beratAAktif()) return;
  if (!timb.wait_ready_timeout(1000)) return;

  float g = timb.get_units(5);
  if (g < 0) g = 0;
  g = roundf(g * 10) / 10;

  if (fabs(g - beratADikirim) < 2.0) return;

  if (Firebase.RTDB.setFloat(&fbdo, "/stok/A/beratBersih", g)) {
    Firebase.RTDB.setTimestamp(&fbdo, "/stok/A/diperbarui");
    beratADikirim = g;
    Serial.print("Berat A terkirim: ");
    Serial.print(g, 1);
    Serial.println(" g");
  } else {
    Serial.print("Kirim berat A GAGAL: ");
    Serial.println(fbdo.errorReason());
  }
}

void sinkronBeratBCepat() {
  if (!beratBAktif()) return;
  if (!timbB.wait_ready_timeout(1000)) return;

  float g = timbB.get_units(5);
  if (g < 0) g = 0;
  g = roundf(g * 10) / 10;

  if (fabs(g - beratBDikirim) < 2.0) return;

  if (Firebase.RTDB.setFloat(&fbdo, "/stok/B/beratBersih", g)) {
    Firebase.RTDB.setTimestamp(&fbdo, "/stok/B/diperbarui");
    beratBDikirim = g;
    Serial.print("Berat B terkirim: ");
    Serial.print(g, 1);
    Serial.println(" g");
  } else {
    Serial.print("Kirim berat B GAGAL: ");
    Serial.println(fbdo.errorReason());
  }
}

void sinkronStok() {
  Serial.println("\n=== SINKRONISASI STOK ===");

  sinkronBeratA();

  float pA = updatePersen("A", TRIG_A, ECHO_A, JP_A, JK_A);
  if (pA < 0) pA = persenDariBeratA();

  if (!beratAAktif() && pA >= 0 && KAPASITAS_A > 0) {
    tulisBerat("A", pA / 100.0 * KAPASITAS_A);
  }

  sinkronBeratB();

  // Persentase stok B dihitung dari sensor ultrasonik.
  // Load cell tetap digunakan untuk membaca dan mengirim berat bersih.
  float pB = updatePersen("B", TRIG_B, ECHO_B, JP_B, JK_B);
  if (pB < 0) pB = persenDariBeratB();

  Serial.println("=== PEMERIKSAAN TELEGRAM ===");

  if (pA >= 0) {
    Serial.print("Stok A: ");
    Serial.print(pA);
    Serial.println("%");
    cekNotifikasiStok("A", pA);
  } else {
    Serial.println("Persentase A belum tersedia.");
  }

  if (pB >= 0) {
    Serial.print("Stok B: ");
    Serial.print(pB);
    Serial.println("%");
    cekNotifikasiStok("B", pB);
  } else {
    Serial.println("Persentase B belum tersedia.");
  }

  Serial.println("===========================\n");
}

void kurangiStok(const char* id, float gram) {
  String p = String("/stok/") + id + "/beratBersih";

  if (!Firebase.RTDB.getFloat(&fbdo, p)) {
    Serial.print("Baca stok GAGAL: ");
    Serial.println(fbdo.errorReason());
    return;
  }

  float baru = fbdo.floatData() - gram;
  if (baru < 0) baru = 0;

  if (!Firebase.RTDB.setFloat(&fbdo, p, baru)) {
    Serial.print("Tulis stok GAGAL: ");
    Serial.println(fbdo.errorReason());
  }
}

void tolak(const char* alasan) {
  FirebaseJson j;
  j.set("status", "ditolak");
  j.set("alasan", alasan);

  if (Firebase.RTDB.updateNode(&fbdo, "/pesananAktif", &j)) {
    Serial.print("-> DITOLAK: ");
    Serial.println(alasan);
  } else {
    Serial.print("Gagal menulis penolakan: ");
    Serial.println(fbdo.errorReason());
  }
}

void setujui() {
  if (Firebase.RTDB.setString(
    &fbdo, "/pesananAktif/status", "disetujui"
  )) {
    Firebase.RTDB.setTimestamp(
      &fbdo, "/pesananAktif/waktuDisetujui"
    );
    Serial.println("-> DISETUJUI");
  } else {
    Serial.print("Gagal menulis persetujuan: ");
    Serial.println(fbdo.errorReason());
  }
}

const char* cekStok(const char* id, int gram) {
  if (gram <= 0) return "";

  String p = String("/stok/") + id;

  if (!Firebase.RTDB.getBool(&fbdo, p + "/terkunci")) {
    return "stok_kurang";
  }

  if (fbdo.boolData()) return "snack_terkunci";

  if (!Firebase.RTDB.getFloat(&fbdo, p + "/beratBersih")) {
    return "stok_kurang";
  }

  if (fbdo.floatData() < gram) return "stok_kurang";

  return "";
}

void tulisProgres(const char* tahap, int pr, float bk) {
  FirebaseJson j;
  j.set("tahap", tahap);
  j.set("progres", constrain(pr, 0, 100));
  j.set("beratKeluar", bk < 0 ? 0 : bk);

  Firebase.RTDB.updateNode(&fbdo, "/pesananAktif", &j);
}

bool takarA(int target, float &hasil) {
  if (!timb.wait_ready_timeout(2000)) {
    Serial.println("Load cell tidak merespons");
    return false;
  }

  float awal = 0;

  if (LOADCELL_DI_TOPLES) {
    awal = timb.get_units(10);

    Serial.print("Isi toples A sebelum: ");
    Serial.print(awal, 1);
    Serial.println(" g");

    if (awal < target) {
      Serial.println("Isi toples A kurang dari target");
      return false;
    }
  } else {
    timb.tare(10);
  }

  Serial.print("Takar A, target ");
  Serial.print(target);
  Serial.println(" g");

  sA.write(SUDUT_BUKA);

  unsigned long t0 = millis();
  unsigned long tTulis = 0;

  float keluar = 0;
  bool macet = false;

  while (millis() - t0 < BATAS_TAKAR_A) {
    if (!timb.wait_ready_timeout(1000)) {
      macet = true;
      break;
    }

    float berat = timb.get_units(1);

    keluar = LOADCELL_DI_TOPLES ? (awal - berat) : berat;

    if (keluar >= target - ANTISIPASI_A) break;

    if (keluar < 0.8 * target && millis() - tTulis > 1000) {
      tTulis = millis();
      tulisProgres("A", (int)(keluar * 100 / target), keluar);
    }
  }

  sA.write(SUDUT_TUTUP);

  if (macet) {
    Serial.println("Load cell berhenti merespons");
    return false;
  }

  delay(1000);

  float akhir = timb.get_units(8);
  hasil = LOADCELL_DI_TOPLES ? (awal - akhir) : akhir;

  if (hasil < 0) hasil = 0;

  Serial.print("A keluar: ");
  Serial.print(hasil, 1);
  Serial.println(" g");

  tulisProgres("A", 100, hasil);

  return hasil >= 0.8 * target;
}

bool takarB(int target, float &hasil) {
  if (!timbB.wait_ready_timeout(2000)) {
    Serial.println("Load cell B tidak merespons");
    return false;
  }

  float awal = timbB.get_units(10);

  Serial.print("Isi toples B sebelum: ");
  Serial.print(awal, 1);
  Serial.println(" g");

  if (awal < target) {
    Serial.println("Isi toples B kurang dari target");
    return false;
  }

  Serial.print("Takar B, target ");
  Serial.print(target);
  Serial.println(" g");

  sB.write(SUDUT_BUKA);

  unsigned long t0 = millis();
  unsigned long tTulis = 0;

  float keluar = 0;
  bool macet = false;

  while (millis() - t0 < BATAS_TAKAR_B) {
    if (!timbB.wait_ready_timeout(1000)) {
      macet = true;
      break;
    }

    float berat = timbB.get_units(1);
    keluar = awal - berat;

    if (keluar >= target - ANTISIPASI_B) break;

    if (keluar < 0.8 * target && millis() - tTulis > 1000) {
      tTulis = millis();
      tulisProgres("B", (int)(keluar * 100 / target), keluar);
    }
  }

  sB.write(SUDUT_TUTUP);

  if (macet) {
    Serial.println("Load cell B berhenti merespons");
    return false;
  }

  delay(1000);

  if (!timbB.wait_ready_timeout(2000)) {
    Serial.println("Load cell B tidak merespons setelah penakaran");
    return false;
  }

  float akhir = timbB.get_units(8);
  hasil = awal - akhir;

  if (hasil < 0) hasil = 0;

  Serial.print("B keluar: ");
  Serial.print(hasil, 1);
  Serial.println(" g");

  tulisProgres("B", 100, hasil);

  return hasil >= 0.8 * target;
}

void gagalkan(const char* pesan) {
  FirebaseJson f;
  f.set("status", "gagal");
  f.set("pesan", pesan);
  updateRetry("/pesananAktif", f);
}

// ===== RIWAYAT PESANAN (Langkah 2) =====
String nomorTercatat = "";        // nomor terakhir yang sudah dicatat (cegah ganda)
Pesanan pesananTerakhir;          // salinan pesanan aktif terakhir yang terbaca
String statusTerakhir = "";       // statusnya, untuk mendeteksi pesanan yang hilang

bool tambahStatistik(const char* kunci) {
  String path = String("/statistik/") + kunci;
  int n = 0;

  if (Firebase.RTDB.getInt(&fbdo, path)) {
    n = fbdo.intData();
  } else if (fbdo.dataType() == "null" || fbdo.errorReason().indexOf("not exist") >= 0) {
    n = 0;
  } else {
    Serial.print("Baca statistik GAGAL: ");
    Serial.println(fbdo.errorReason());
    return false;
  }

  if (!Firebase.RTDB.setInt(&fbdo, path, n + 1)) {
    Serial.print("Tulis statistik GAGAL: ");
    Serial.println(fbdo.errorReason());
    return false;
  }
  return true;
}

// true = sudah beres (tercatat / sudah ada / tidak perlu dicoba lagi)
// false = gagal sementara (jaringan), boleh dicoba lagi nanti
bool catatRiwayat(const Pesanan &p, const char* status, const char* alasan) {
  if (p.nomor.length() == 0) return true;
  if (p.nomor == nomorTercatat) return true;

  FirebaseJson r;
  r.set("nomor", p.nomor);
  r.set("status", status);
  r.set("pilihan", p.pilihan);
  r.set("gramA", p.gA);
  r.set("gramB", p.gB);
  r.set("namaA", p.namaA);
  r.set("namaB", p.namaB);
  r.set("hargaA", p.hargaA);
  r.set("hargaB", p.hargaB);
  r.set("total", p.total);
  r.set("waktu/.sv", "timestamp");
  if (alasan != nullptr && alasan[0] != 0) r.set("alasan", alasan);

  String path = String("/riwayat/") + p.nomor;
  bool ok = false;

  for (int i = 0; i < 2; i++) {
    if (Firebase.RTDB.setJSON(&fbdo, path, &r)) { ok = true; break; }
    if (fbdo.errorReason().indexOf("ermission") >= 0) break;
    delay(500);
  }

  if (!ok) {
    String e = fbdo.errorReason();
    Serial.print("Catat riwayat ");
    Serial.print(p.nomor);
    Serial.print(" GAGAL: ");
    Serial.println(e);

    if (e.indexOf("ermission") >= 0) {
      Serial.println("-> Ditolak database: nomor sudah tercatat, ATAU akun ESP32 belum diizinkan (cek UID di Rules).");
      nomorTercatat = p.nomor;   // jangan diulang terus
      return true;
    }
    return false;
  }

  nomorTercatat = p.nomor;

  Serial.print("Riwayat tercatat: ");
  Serial.print(p.nomor);
  Serial.print(" (");
  Serial.print(status);
  Serial.println(")");

  tambahStatistik(status);
  return true;
}

// Pesanan aktif sudah tidak ada. Kalau terakhir masih menunggu/disetujui, berarti dibatalkan.
void cekPesananHilang() {
  if (statusTerakhir == "menunggu_validasi" || statusTerakhir == "disetujui") {
    if (!catatRiwayat(pesananTerakhir, "dibatalkan", "dibatalkan pembeli")) return;
  }
  statusTerakhir = "";
}

String waktuSekarangWIB() {
  time_t t = time(nullptr);
  if (t < 1700000000) return "-";   // jam belum tersinkron

  t += 7 * 3600;
  struct tm tmv;
  gmtime_r(&t, &tmv);

  const char* bln[] = {"Jan","Feb","Mar","Apr","Mei","Jun",
                       "Jul","Agu","Sep","Okt","Nov","Des"};
  char b[32];
  snprintf(b, sizeof(b), "%d %s %d, %02d:%02d",
           tmv.tm_mday, bln[tmv.tm_mon], tmv.tm_year + 1900,
           tmv.tm_hour, tmv.tm_min);
  return String(b);
}

String teksSisaStok(const char* id) {
  if (Firebase.RTDB.getFloat(&fbdo, String("/stok/") + id + "/persen")) {
    return String(fbdo.floatData(), 0) + "%";
  }
  return "belum terukur";
}

void kirimNotifTransaksi(const Pesanan &p) {
  String s = "SMART SNACK BOT\n\n";
  s += "No. Pesanan: " + p.nomor + "\n\n";
  if (p.gA > 0) s += "Snack A: " + String(p.gA) + " gram\n";
  if (p.gB > 0) s += "Snack B: " + String(p.gB) + " gram\n";
  s += "\nTotal: Rp" + rupiah(p.total) + "\n";
  s += "Waktu: " + waktuSekarangWIB() + "\n";
  s += "Pembayar: Simulasi\n";
  s += "Sumber dana: Simulasi\n\n";
  s += "Sisa stok A: " + teksSisaStok("A") + "\n";
  s += "Sisa stok B: " + teksSisaStok("B");

  kirimTelegram(s);
}

// ===== AKHIR BLOK RIWAYAT =====

void proses(const Pesanan &p) {
  Serial.print("Pembayaran diterima, mulai takar: ");
  Serial.println(p.nomor);

  if (p.gA > 0 && LOADCELL_DI_TOPLES && OFFSET_A == 0) {
    Serial.println("Belum kalibrasi: ketik 'nol'.");
    gagalkan("Offset A belum diisi");
    catatRiwayat(p, "gagal", "Offset A belum diisi");
    return;
  }

  if (p.gB > 0 && OFFSET_B == 0) {
    Serial.println("Belum kalibrasi: kosongkan toples B lalu ketik 'nolB'.");
    gagalkan("Offset B belum diisi");
    catatRiwayat(p, "gagal", "Offset B belum diisi");
    return;
  }

  sedangProses = true;

  Firebase.RTDB.setBool(&fbdo, "/perangkat/sibuk", true);

  FirebaseJson j0;
  j0.set("status", "diproses");
  j0.set("tahap", "");
  j0.set("progres", 0);
  j0.set("beratKeluar", 0);

  if (!updateRetry("/pesananAktif", j0)) {
    sedangProses = false;
    return;
  }

  float bA = 0, bB = 0;
  bool ok = true;

  // Untuk pesanan mix, A dikeluarkan lebih dahulu, lalu B.
  if (p.gA > 0) ok = takarA(p.gA, bA);
  if (ok && p.gB > 0) ok = takarB(p.gB, bB);

  if (!ok) {
    sA.write(SUDUT_TUTUP);
    sB.write(SUDUT_TUTUP);

    if (p.gA > 0) {
      if (beratAAktif()) sinkronBeratA();
      else if (bA > 0) kurangiStok("A", bA);
    }

    if (p.gB > 0 && beratBAktif()) sinkronBeratB();

    gagalkan("Penakaran gagal");
    catatRiwayat(p, "gagal", "Penakaran gagal");

    Serial.println("-> GAGAL (penakaran tidak selesai)");

    sedangProses = false;
    heartbeat();
    return;
  }

  FirebaseJson t;

  t.set("nomor", p.nomor);
  t.set("pilihan", p.pilihan);
  t.set("gramA", p.gA);
  t.set("gramB", p.gB);
  t.set("namaA", p.namaA);
  t.set("namaB", p.namaB);
  t.set("hargaA", p.hargaA);
  t.set("hargaB", p.hargaB);
  t.set("total", p.total);
  t.set("waktu/.sv", "timestamp");
  t.set("pembayar", "Simulasi");
  t.set("sumberDana", "Simulasi");
  t.set("beratAktualA", bA);
  t.set("beratAktualB", bB);

  if (!Firebase.RTDB.setJSON(
    &fbdo,
    String("/transaksi/") + p.nomor,
    &t
  )) {
    Serial.print("Simpan transaksi GAGAL: ");
    Serial.println(fbdo.errorReason());
  }

  if (p.gA > 0) {
    if (beratAAktif()) sinkronBeratA();
    else kurangiStok("A", bA);
  }

  if (p.gB > 0 && beratBAktif()) sinkronBeratB();

  if (p.gA > 0) {
    if (updatePersen("A", TRIG_A, ECHO_A, JP_A, JK_A) < 0) {
      persenDariBeratA();
    }
  }

  if (p.gB > 0) {
    // Perbarui persentase stok B dari sensor ultrasonik setelah penakaran.
    // Jika sensor jarak gagal terbaca/kalibrasi belum valid, gunakan fallback load cell.
    if (updatePersen("B", TRIG_B, ECHO_B, JP_B, JK_B) < 0) {
      persenDariBeratB();
    }
  }

  FirebaseJson f;
  f.set("status", "selesai");
  f.set("tahap", "");
  f.set("progres", 100);
  f.set("beratAktualA", bA);
  f.set("beratAktualB", bB);

  updateRetry("/pesananAktif", f);

  Serial.println("-> SELESAI");

  sedangProses = false;
  heartbeat();

  catatRiwayat(p, "berhasil", nullptr);
  kirimNotifTransaksi(p);
}

void cekPesanan() {
  if (!Firebase.RTDB.getJSON(&fbdo, "/pesananAktif")) {
    tFinal = 0;

    String e = fbdo.errorReason();

    if (e.indexOf("not exist") < 0) {
      Serial.print("Baca pesananAktif GAGAL: ");
      Serial.println(e);
    } else {
      cekPesananHilang();
    }
    return;
  }

  if (fbdo.dataType() == "null") {
    tFinal = 0;
    cekPesananHilang();
    return;
  }

  FirebaseJson &j = fbdo.jsonObject();
  FirebaseJsonData d;
  Pesanan p;
  String status;

  j.get(d, "status");
  status = d.stringValue;

  j.get(d, "nomor");
  p.nomor = d.stringValue;

  j.get(d, "pilihan");
  p.pilihan = d.stringValue;

  j.get(d, "namaA");
  p.namaA = d.stringValue;

  j.get(d, "namaB");
  p.namaB = d.stringValue;

  j.get(d, "gramA");
  p.gA = d.intValue;

  j.get(d, "gramB");
  p.gB = d.intValue;

  j.get(d, "hargaA");
  p.hargaA = d.intValue;

  j.get(d, "hargaB");
  p.hargaB = d.intValue;

  j.get(d, "total");
  p.total = d.intValue;

  pesananTerakhir = p;
  statusTerakhir = status;

  if (status == "selesai" ||
      status == "gagal" ||
      status == "ditolak" ||
      status == "dibatalkan") {

    // cadangan bila catatan langsung belum sempat tertulis (mis. ESP32 restart)
    String al = "";
    if (j.get(d, "alasan")) al = d.stringValue;
    if (al.length() == 0 && j.get(d, "pesan")) al = d.stringValue;
    if (al.length() > 40) al = al.substring(0, 40);

    if (status == "selesai") catatRiwayat(p, "berhasil", nullptr);
    else catatRiwayat(p, status.c_str(), al.c_str());

    if (tFinal == 0) {
      tFinal = millis();
    } else if (millis() - tFinal > 30000) {
      Firebase.RTDB.deleteNode(&fbdo, "/pesananAktif");
      Serial.println("Pesanan final dibersihkan");
      tFinal = 0;
    }
    return;
  }

  tFinal = 0;

  if (status == "sudah_dibayar") {
    proses(p);
    return;
  }

  if (status != "menunggu_validasi") return;

  Serial.print("Pesanan masuk: ");
  Serial.print(p.nomor);
  Serial.print(" pilihan=");
  Serial.print(p.pilihan);
  Serial.print(" gramA=");
  Serial.print(p.gA);
  Serial.print(" gramB=");
  Serial.println(p.gB);

  bool valid =
    (p.pilihan == "A" || p.pilihan == "B" || p.pilihan == "M")
    && p.gA >= 0 && p.gA <= 200
    && p.gB >= 0 && p.gB <= 200
    && p.gA % 10 == 0
    && p.gB % 10 == 0
    && (p.gA + p.gB) > 0
    && (p.gA + p.gB) <= 400
    && (p.pilihan != "A" || p.gB == 0)
    && (p.pilihan != "B" || p.gA == 0)
    && (p.pilihan != "M" || (p.gA >= 10 && p.gB >= 10));

  if (!valid) {
    tolak("data_tidak_valid");
    catatRiwayat(p, "ditolak", "data_tidak_valid");
    return;
  }

  if (p.gA > 0) sinkronBeratA();
  if (p.gB > 0) sinkronBeratB();

  const char* r = cekStok("A", p.gA);

  if (r[0] == 0) r = cekStok("B", p.gB);

  if (r[0] != 0) {
    tolak(r);
    catatRiwayat(p, "ditolak", r);
    return;
  }

  setujui();
}
void tampilStatus() {
  Serial.println(F("---- KALIBRASI TERSIMPAN ----"));

  Serial.print("OFFSET_A     : ");
  Serial.println(OFFSET_A);

  Serial.print("OFFSET_B     : ");
  Serial.println(OFFSET_B);

  Serial.print("SKALA_A      : ");
Serial.println(FAKTOR_SKALA_A, 5);

  Serial.print("SKALA_B      : ");
  Serial.println(FAKTOR_SKALA_B, 5);

  Serial.print("KAPASITAS A/B: ");
  Serial.print(KAPASITAS_A, 0);
  Serial.print(" / ");
  Serial.println(KAPASITAS_B, 0);

  Serial.print("Jarak A penuh/kosong: ");
  Serial.print(JP_A, 1);
  Serial.print(" / ");
  Serial.println(JK_A, 1);

  Serial.print("Jarak B penuh/kosong: ");
  Serial.print(JP_B, 1);
  Serial.print(" / ");
  Serial.println(JK_B, 1);
}

void bantuan() {
  Serial.println(F("Perintah (Serial Monitor, Newline):"));

  Serial.println(F(" nol          toples A KOSONG -> simpan titik nol"));
  Serial.println(F(" w            baca isi toples A (gram)"));
  Serial.println(F(" nolB         toples B KOSONG -> simpan titik nol"));
  Serial.println(F(" wB           baca isi toples B (gram)"));
  Serial.println(F(" kalB <gram>  kalibrasi faktor skala B"));
  Serial.println(F(" kalA <gram>  kalibrasi faktor skala A"));
  Serial.println(F(" kapA <g>     isi bersih toples A penuh"));
  Serial.println(F(" kapB <g>     isi bersih toples B penuh"));
  Serial.println(F(" jpA / jkA    jarak toples A PENUH / KOSONG"));
  Serial.println(F(" jpB / jkB    jarak toples B PENUH / KOSONG"));
  Serial.println(F(" status       tampilkan angka tersimpan"));
  Serial.println(F(" jarak        tes sensor jarak A dan B"));
  Serial.println(F(" sync         sinkron stok ke Firebase sekarang"));
  Serial.println(F(" tele         kirim pesan tes ke Telegram"));
  Serial.println(F(" resetnotif   izinkan notifikasi stok dikirim lagi"));
}

void simpanJarak(
  const char* kunci,
  float &var,
  int trig,
  int echo
) {
  float d = jarakCm(trig, echo);

  if (d <= 0) {
    Serial.println("Sensor jarak tidak terbaca");
    return;
  }

  var = d;
  prefs.putFloat(kunci, d);

  Serial.print(kunci);
  Serial.print(" = ");
  Serial.print(d, 1);
  Serial.println(" cm (tersimpan)");
}

void perintah(String s) {
  s.trim();

  if (s.length() == 0) return;

  if (sedangProses) {
    Serial.println("Sedang menakar, coba lagi nanti.");
    return;
  }

  if (s == "nol") {
    if (!timb.wait_ready_timeout(2000)) {
      Serial.println("Load cell tidak merespons");
      return;
    }

    timb.set_scale(FAKTOR_SKALA_A);
    timb.tare(30);

    OFFSET_A = timb.get_offset();
    prefs.putLong("offA", OFFSET_A);

    Serial.print("OFFSET_A tersimpan: ");
    Serial.println(OFFSET_A);

    Serial.println("Sekarang isi toples, ketik 'w' dan cocokkan dengan timbangan dapur.");
  }

  else if (s == "w") {
    if (!timb.wait_ready_timeout(2000)) {
      Serial.println("Load cell tidak merespons");
      return;
    }

    Serial.print("Raw HX711: ");
    Serial.println(timb.read_average(10));

    Serial.print("Offset: ");
    Serial.println(timb.get_offset());

    Serial.print("Berat: ");
    Serial.print(timb.get_units(10), 2);
    Serial.println(" g");
  }
  else if (s.startsWith("kalA ")) {
  float beratAcuan = s.substring(5).toFloat();

  if (beratAcuan <= 0) {
    Serial.println("Masukkan berat pembanding yang valid.");
    return;
  }

  if (!timb.wait_ready_timeout(2000)) {
    Serial.println("Load cell A tidak merespons");
    return;
  }

  long nilaiRaw = timb.get_value(20);

  if (labs(nilaiRaw) < 100) {
    Serial.println("Pembacaan tidak valid. Periksa beban dan kabel.");
    return;
  }

  FAKTOR_SKALA_A = (float)nilaiRaw / beratAcuan;

  timb.set_scale(FAKTOR_SKALA_A);

  prefs.putFloat("skalaA", FAKTOR_SKALA_A);

  Serial.print("FAKTOR_SKALA_A tersimpan: ");
  Serial.println(FAKTOR_SKALA_A, 5);

  Serial.println("Lepaskan beban, lalu ketik w untuk memeriksa hasil.");
}
  else if (s == "nolB") {
    if (!timbB.wait_ready_timeout(2000)) {
      Serial.println("Load cell B tidak merespons");
      return;
    }

    timbB.set_scale(FAKTOR_SKALA_B);
    timbB.tare(30);

    OFFSET_B = timbB.get_offset();
    prefs.putLong("offB", OFFSET_B);

    Serial.print("OFFSET_B tersimpan: ");
    Serial.println(OFFSET_B);

    Serial.println("Letakkan beban pembanding, lalu ketik kalB <berat_gram>.");
  }

  else if (s == "wB") {
    if (!timbB.wait_ready_timeout(2000)) {
      Serial.println("Load cell B tidak merespons");
      return;
    }

    Serial.print("Raw HX711 B: ");
    Serial.println(timbB.read_average(10));

    Serial.print("Offset B: ");
    Serial.println(timbB.get_offset());

    Serial.print("Berat B: ");
    Serial.print(timbB.get_units(10), 2);
    Serial.println(" g");
  }

  else if (s.startsWith("kalB ")) {
    float beratAcuan = s.substring(5).toFloat();

    if (beratAcuan <= 0) {
      Serial.println("Masukkan berat pembanding yang valid.");
      return;
    }

    if (!timbB.wait_ready_timeout(2000)) {
      Serial.println("Load cell B tidak merespons");
      return;
    }

    long nilaiRaw = timbB.get_value(20);

    if (labs(nilaiRaw) < 100) {
      Serial.println("Pembacaan tidak valid. Periksa beban dan kabel.");
      return;
    }

    FAKTOR_SKALA_B = (float)nilaiRaw / beratAcuan;
    timbB.set_scale(FAKTOR_SKALA_B);
    prefs.putFloat("skalaB", FAKTOR_SKALA_B);

    Serial.print("FAKTOR_SKALA_B tersimpan: ");
    Serial.println(FAKTOR_SKALA_B, 5);

    Serial.println("Lepaskan beban, lalu ketik wB untuk memeriksa hasil.");
  }

  else if (s.startsWith("kapA ")) {
    KAPASITAS_A = s.substring(5).toFloat();
    prefs.putFloat("kapA", KAPASITAS_A);
    Serial.println("kapA tersimpan");
  }

  else if (s.startsWith("kapB ")) {
    KAPASITAS_B = s.substring(5).toFloat();
    prefs.putFloat("kapB", KAPASITAS_B);
    Serial.println("kapB tersimpan");
  }

  else if (s == "jpA") simpanJarak("jpA", JP_A, TRIG_A, ECHO_A);
  else if (s == "jkA") simpanJarak("jkA", JK_A, TRIG_A, ECHO_A);
  else if (s == "jpB") simpanJarak("jpB", JP_B, TRIG_B, ECHO_B);
  else if (s == "jkB") simpanJarak("jkB", JK_B, TRIG_B, ECHO_B);
  else if (s == "status") tampilStatus();

  else if (s == "jarak") {
    diagJarak("A", TRIG_A, ECHO_A);
    diagJarak("B", TRIG_B, ECHO_B);
  }

  else if (s == "sync") sinkronStok();

  else if (s == "tele") {
    Serial.println(
      kirimTelegram("Tes notifikasi dari Smart Snack Dispenser.")
      ? "Telegram OK" : "Telegram GAGAL"
    );
  }

  else if (s == "resetnotif") {
    notifA = false;
    notifB = false;
    prefs.putBool("notifA", false);
    prefs.putBool("notifB", false);
    Serial.println("Status notifikasi direset.");
  }

  else bantuan();
}

// ===== PERINTAH TELEGRAM (Langkah 3) =====
long teleOffset = 0;                 // update berikutnya yang akan diambil
bool teleSiap = false;               // true setelah pesan lama dibuang
unsigned long tTele = 0;
const unsigned long JEDA_TELE = 5000;

// Memanggil getUpdates; true bila HTTP 200 dan jawabannya masuk ke 'response'
bool ambilUpdateTelegram(String body, String &response) {
  if (WiFi.status() != WL_CONNECTED) return false;

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;
  https.setTimeout(8000);

  String url = "https://api.telegram.org/bot";
  url += BOT_TOKEN;
  url += "/getUpdates";

  if (!https.begin(client, url)) return false;

  https.addHeader("Content-Type", "application/x-www-form-urlencoded");

  int code = https.POST(body);

  if (code != 200) {
    Serial.print("Telegram getUpdates HTTP: ");
    Serial.println(code);

    if (code == 401 || code == 404) Serial.println("-> BOT_TOKEN salah atau sudah dicabut.");
    if (code == 409) Serial.println("-> Bot punya webhook aktif, atau ada program lain yang juga membaca pesan bot ini.");

    https.end();
    return false;
  }

  response = https.getString();
  https.end();
  return true;
}

// Buang pesan lama yang menumpuk saat ESP32 mati
void teleSinkronAwal() {
  String resp;

  if (!ambilUpdateTelegram("offset=-1&limit=1&timeout=0", resp)) return;

  FirebaseJson j;
  j.setJsonData(resp);
  FirebaseJsonData d;

  if (j.get(d, "result/[0]/update_id")) teleOffset = d.intValue + 1;

  teleSiap = true;
  Serial.println("Telegram siap menerima perintah.");
}

String teksProdukSatu(const char* id) {
  String s = String("Snack ") + id + ": ";

  if (!Firebase.RTDB.getJSON(&fbdo, String("/produk/") + id)) {
    return s + "gagal dibaca (" + fbdo.errorReason() + ")\n";
  }

  FirebaseJson &j = fbdo.jsonObject();
  FirebaseJsonData d;

  String nama = "-", des = "-";
  int harga = 0;

  if (j.get(d, "nama")) nama = d.stringValue;
  if (j.get(d, "deskripsi")) des = d.stringValue;
  if (j.get(d, "harga")) harga = d.intValue;

  s = nama + " (Snack " + id + ")\n";
  s += "  Deskripsi: " + des + "\n";
  s += "  Harga: Rp" + String(harga) + " per gram\n";
  return s;
}

String teksProduk() {
  String s = "PRODUK\n\n";
  s += teksProdukSatu("A");
  s += "\n";
  s += teksProdukSatu("B");
  return s;
}

String teksStokSatu(const char* id) {
  String s = String("Snack ") + id + ": ";

  if (!Firebase.RTDB.getJSON(&fbdo, String("/stok/") + id)) {
    return s + "gagal dibaca (" + fbdo.errorReason() + ")\n";
  }

  FirebaseJson &j = fbdo.jsonObject();
  FirebaseJsonData d;

  float persen = -1, berat = -1;
  bool kunci = false;

  if (j.get(d, "persen")) persen = d.floatValue;
  if (j.get(d, "beratBersih")) berat = d.floatValue;
  if (j.get(d, "terkunci")) kunci = d.boolValue;

  s += "stok ";
  s += (persen >= 0) ? String(persen, 1) + "%" : String("belum terukur");
  s += ", berat ";
  s += (berat >= 0) ? String(berat, 0) + " g" : String("belum terbaca");
  s += kunci ? ", TERKUNCI\n" : ", terbuka\n";
  return s;
}

String teksStok() {
  String s = "STOK SAAT INI\n\n";
  s += teksStokSatu("A");
  s += teksStokSatu("B");
  return s;
}

// ===== /riwayat dan /ubah (Langkah 4 dan 5) =====

String teksBantuan() {
  String s = "PERINTAH BOT\n\n";
  s += "/produk - nama, deskripsi, dan harga snack\n";
  s += "/stok - persen, berat, dan status kunci tiap snack\n";
  s += "/riwayat - jumlah transaksi dan 10 transaksi terakhir\n";
  s += "/ubah A nama Keripik Pedas\n";
  s += "/ubah A harga 60\n";
  s += "/ubah A deskripsi Pedas gurih\n";
  s += "   (snack A atau B; harga rupiah per gram, 1-1000)\n";
  s += "/bantuan - daftar perintah ini";
  return s;
}

String rupiah(long v) {
  String s = String(v);
  String out = "";
  int c = 0;

  for (int i = s.length() - 1; i >= 0; i--) {
    out = String(s[i]) + out;
    c++;
    if (c % 3 == 0 && i > 0) out = "." + out;
  }
  return out;
}

String formatWaktuWIB(double ms) {
  if (ms <= 0) return "-";

  time_t t = (time_t)(ms / 1000.0) + 7 * 3600;
  struct tm tmv;
  gmtime_r(&t, &tmv);

  char b[20];
  strftime(b, sizeof(b), "%d/%m %H:%M", &tmv);
  return String(b);
}

// Mengambil nama-nama kunci tingkat atas dari teks JSON: {"TRX010":{...},"TRX011":{...}}
int ambilKunciAtas(const String &js, String kunci[], int maks) {
  int n = 0, depth = 0;
  bool dalamStr = false;
  String cur = "";

  for (unsigned int i = 0; i < js.length(); i++) {
    char c = js[i];

    if (dalamStr) {
      if (c == '\\') { i++; continue; }

      if (c == '"') {
        dalamStr = false;
        if (depth == 1 && i + 1 < js.length() && js[i + 1] == ':' && n < maks) {
          kunci[n++] = cur;
        }
      } else {
        cur += c;
      }
      continue;
    }

    if (c == '"') { dalamStr = true; cur = ""; }
    else if (c == '{' || c == '[') depth++;
    else if (c == '}' || c == ']') depth--;
  }
  return n;
}

String teksRiwayat() {
  String s = "RIWAYAT TRANSAKSI\n\n";

  // Ringkasan angka dari statistik/ (node belum ada = semua 0)
  int nBerhasil = 0, nBatal = 0, nGagal = 0, nTolak = 0;
  bool statOk = true;

  if (Firebase.RTDB.getJSON(&fbdo, "/statistik")) {
    if (fbdo.dataType() != "null") {
      FirebaseJson &js = fbdo.jsonObject();
      FirebaseJsonData d;

      if (js.get(d, "berhasil")) nBerhasil = d.intValue;
      if (js.get(d, "dibatalkan")) nBatal = d.intValue;
      if (js.get(d, "gagal")) nGagal = d.intValue;
      if (js.get(d, "ditolak")) nTolak = d.intValue;
    }
  } else if (fbdo.errorReason().indexOf("not exist") < 0) {
    statOk = false;
    s += "(statistik gagal dibaca: " + fbdo.errorReason() + ")\n";
  }

  int total = nBerhasil + nBatal + nGagal + nTolak;

  if (statOk) {
    s += "Berhasil   : " + String(nBerhasil) + "\n";
    s += "Dibatalkan : " + String(nBatal) + "\n";
    s += "Gagal      : " + String(nGagal) + "\n";
    s += "Ditolak    : " + String(nTolak) + "\n";
    s += "Total      : " + String(total) + "\n";

    if (total == 0) return s + "\nBelum ada transaksi tercatat.";
  }

  // 10 transaksi terakhir dari riwayat/
  QueryFilter query;
  query.orderBy("waktu");
  query.limitToLast(10);

  bool ok = Firebase.RTDB.getJSON(&fbdo, "/riwayat", &query);

  if (!ok && fbdo.errorReason().indexOf("not exist") >= 0) {
    return s + "\nBelum ada transaksi tercatat.";
  }

  if (!ok) {                       // coba sekali lagi bila gangguan sementara
    delay(300);
    ok = Firebase.RTDB.getJSON(&fbdo, "/riwayat", &query);
  }

  if (!ok) return s + "\nRiwayat gagal dibaca: " + fbdo.errorReason();

  if (fbdo.dataType() == "null") return s + "\nBelum ada transaksi tercatat.";

  String js = fbdo.jsonString();
  String kunci[12];
  int n = ambilKunciAtas(js, kunci, 12);

  if (n == 0) return s + "\nBelum ada transaksi tercatat.";

  FirebaseJson j;
  j.setJsonData(js);
  FirebaseJsonData d;

  double wk[12];
  int urut[12];

  for (int i = 0; i < n; i++) {
    wk[i] = 0;
    if (j.get(d, kunci[i] + "/waktu")) wk[i] = d.doubleValue;
    urut[i] = i;
  }

  // urutkan dari yang terbaru
  for (int a = 1; a < n; a++) {
    int k = urut[a];
    int b = a - 1;
    while (b >= 0 && wk[urut[b]] < wk[k]) {
      urut[b + 1] = urut[b];
      b--;
    }
    urut[b + 1] = k;
  }

  s += "\nTRANSAKSI TERAKHIR (maks 10)\n\n";

  for (int x = 0; x < n; x++) {
    int i = urut[x];
    String k = kunci[i];

    String st = "-", pil = "", na = "", nb = "", al = "";
    int ga = 0, gb = 0;
    long tot = 0;

    if (j.get(d, k + "/status")) st = d.stringValue;
    if (j.get(d, k + "/pilihan")) pil = d.stringValue;
    if (j.get(d, k + "/namaA")) na = d.stringValue;
    if (j.get(d, k + "/namaB")) nb = d.stringValue;
    if (j.get(d, k + "/gramA")) ga = d.intValue;
    if (j.get(d, k + "/gramB")) gb = d.intValue;
    if (j.get(d, k + "/total")) tot = d.intValue;
    if (j.get(d, k + "/alasan")) al = d.stringValue;

    String isi;
    if (pil == "A") isi = (na.length() ? na : String("Snack A")) + " " + String(ga) + " g";
    else if (pil == "B") isi = (nb.length() ? nb : String("Snack B")) + " " + String(gb) + " g";
    else isi = "Mix " + String(ga) + "+" + String(gb) + " g";

    s += k + " | " + st + " | " + isi + " | Rp" + rupiah(tot) + " | " + formatWaktuWIB(wk[i]);
    if (al.length()) s += " (" + al + ")";
    s += "\n";
  }

  return s;
}

String ubahProduk(String t) {
  const String pakai =
    "Cara pakai:\n"
    "/ubah A nama Keripik Pedas\n"
    "/ubah A harga 60\n"
    "/ubah A deskripsi Pedas gurih\n"
    "(snack A atau B; harga rupiah per gram, 1-1000)";

  t.trim();
  t.replace("\n", " ");

  // "/ubah" "A" "nama" "sisanya adalah nilai"
  int p1 = t.indexOf(' ');
  String sisa = (p1 > 0) ? t.substring(p1 + 1) : "";
  sisa.trim();

  int p2 = sisa.indexOf(' ');
  String id = (p2 > 0) ? sisa.substring(0, p2) : sisa;
  String r2 = (p2 > 0) ? sisa.substring(p2 + 1) : "";
  r2.trim();

  int p3 = r2.indexOf(' ');
  String field = (p3 > 0) ? r2.substring(0, p3) : r2;
  String nilai = (p3 > 0) ? r2.substring(p3 + 1) : "";
  nilai.trim();

  id.toUpperCase();
  field.toLowerCase();

  if ((id != "A" && id != "B") ||
      (field != "nama" && field != "harga" && field != "deskripsi")) {
    return pakai;
  }

  if (nilai.length() == 0) return "Nilainya belum ditulis.\n\n" + pakai;

  int harga = 0;

  if (field == "harga") {
    bool angka = (nilai.length() <= 4);
    for (unsigned int i = 0; i < nilai.length(); i++) {
      if (!isDigit(nilai[i])) angka = false;
    }
    if (angka) harga = nilai.toInt();
    if (!angka || harga < 1 || harga > 1000) {
      return "Harga harus bilangan bulat 1 sampai 1000 (rupiah per gram), tanpa titik atau tulisan Rp.";
    }
  } else if (field == "nama") {
    if (nilai.length() > 30) return "Nama terlalu panjang (maksimal 30 karakter).";
  } else {
    if (nilai.length() > 60) return "Deskripsi terlalu panjang (maksimal 60 karakter).";
  }

  // Jangan ubah data saat ada pesanan berjalan
  if (sedangProses) return "Alat sedang menakar. Coba lagi setelah selesai.";

  if (!Firebase.RTDB.getJSON(&fbdo, "/pesananAktif")) {
    if (fbdo.errorReason().indexOf("not exist") < 0) {
      return "Gagal memeriksa pesanan aktif: " + fbdo.errorReason();
    }
  } else if (fbdo.dataType() != "null") {
    FirebaseJson &pj = fbdo.jsonObject();
    FirebaseJsonData pd;
    String st = "";

    if (pj.get(pd, "status")) st = pd.stringValue;

    if (st == "menunggu_validasi" || st == "disetujui" ||
        st == "sudah_dibayar" || st == "diproses") {
      return "Ada pesanan yang sedang berjalan (" + st + "). Coba lagi setelah selesai.";
    }
  }

  String path = String("/produk/") + id + "/" + field;

  // nilai lama
  String lama = "-";
  if (field == "harga") {
    if (Firebase.RTDB.getInt(&fbdo, path)) lama = "Rp" + String(fbdo.intData()) + " per gram";
  } else {
    if (Firebase.RTDB.getString(&fbdo, path)) lama = fbdo.stringData();
  }

  bool ok = (field == "harga")
    ? Firebase.RTDB.setInt(&fbdo, path, harga)
    : Firebase.RTDB.setString(&fbdo, path, nilai);

  if (!ok) {
    String e = fbdo.errorReason();
    Serial.print("Ubah produk GAGAL: ");
    Serial.println(e);
    return "Gagal menyimpan: " + e + "\nTidak ada yang berubah.";
  }

  String baru = (field == "harga") ? "Rp" + String(harga) + " per gram" : nilai;

  Serial.print("Produk diubah: ");
  Serial.println(path);

  String s = "TERSIMPAN\n\n";
  s += "Snack " + id + " - " + field + "\n";
  s += "Sebelum : " + lama + "\n";
  s += "Sekarang: " + baru + "\n\n";
  s += "Website pembeli langsung memakai nilai baru. Pesanan yang sudah dibuat tetap memakai harga lama.";
  return s;
}

void prosesPerintahTelegram(String t) {
  t.trim();

  String cmd = t;
  int sp = cmd.indexOf(' ');
  if (sp > 0) cmd = cmd.substring(0, sp);

  int at = cmd.indexOf('@');             // "/stok@namabot" -> "/stok"
  if (at > 0) cmd = cmd.substring(0, at);

  cmd.toLowerCase();

  Serial.print("Telegram perintah: ");
  Serial.println(cmd);

  if (cmd == "/produk") kirimTelegram(teksProduk());
  else if (cmd == "/stok") kirimTelegram(teksStok());
  else if (cmd == "/riwayat") kirimTelegram(teksRiwayat());
  else if (cmd == "/ubah") kirimTelegram(ubahProduk(t));
  else kirimTelegram(teksBantuan());     // /start, /bantuan, dan teks lain
}

void cekTelegram() {
  if (!teleSiap) {
    teleSinkronAwal();
    return;
  }

  String resp;

  if (!ambilUpdateTelegram("offset=" + String(teleOffset) + "&limit=5&timeout=0", resp)) return;

  FirebaseJson j;
  j.setJsonData(resp);
  FirebaseJsonData d;

  for (int i = 0; i < 5; i++) {
    String pu = "result/[" + String(i) + "]";

    if (!j.get(d, pu + "/update_id")) break;

    long uid = d.intValue;
    if (uid + 1 > teleOffset) teleOffset = uid + 1;   // tandai sudah diproses

    // hanya chat ID pemilik yang boleh memberi perintah
    bool diizinkan = false;

    if (j.get(d, pu + "/message/chat/id")) {
      diizinkan = (d.stringValue == String(CHAT_ID)) ||
                  ((long long)d.doubleValue == atoll(CHAT_ID));
    }

    if (!diizinkan) {
      Serial.println("Telegram: pesan dari chat tidak dikenal diabaikan.");
      continue;
    }

    String teks = "";
    if (j.get(d, pu + "/message/text")) teks = d.stringValue;

    prosesPerintahTelegram(teks);
  }
}
// ===== AKHIR BLOK PERINTAH TELEGRAM =====

void setup() {
  Serial.begin(115200);
  delay(500);

  prefs.begin("snack", false);

OFFSET_A = prefs.getLong("offA", 0);
OFFSET_B = prefs.getLong("offB", 0);

FAKTOR_SKALA_A = prefs.getFloat("skalaA", FAKTOR_SKALA_A_DEFAULT);
FAKTOR_SKALA_B = prefs.getFloat("skalaB", FAKTOR_SKALA_B_DEFAULT);

  KAPASITAS_A = prefs.getFloat("kapA", 0);
  KAPASITAS_B = prefs.getFloat("kapB", 0);

  JP_A = prefs.getFloat("jpA", 0);
  JK_A = prefs.getFloat("jkA", 0);
  JP_B = prefs.getFloat("jpB", 0);
  JK_B = prefs.getFloat("jkB", 0);

  notifA = prefs.getBool("notifA", false);
  notifB = prefs.getBool("notifB", false);

  pinMode(TRIG_A, OUTPUT);
  pinMode(ECHO_A, INPUT);
  pinMode(TRIG_B, OUTPUT);
  pinMode(ECHO_B, INPUT);

  sA.attach(PIN_SERVO_A);
  sB.attach(PIN_SERVO_B);

  sA.write(SUDUT_TUTUP);
  sB.write(SUDUT_TUTUP);

  // Load cell A - konfigurasi asli
  timb.begin(HX_DT, HX_SCK);
  timb.set_scale(FAKTOR_SKALA_A);

  if (OFFSET_A != 0) {
    timb.set_offset(OFFSET_A);
  }

  // Load cell B - HX711 kedua
  timbB.begin(HX_DT_B, HX_SCK_B);
  timbB.set_scale(FAKTOR_SKALA_B);

  if (OFFSET_B != 0) {
    timbB.set_offset(OFFSET_B);
  }

  tampilStatus();

  if (LOADCELL_DI_TOPLES && OFFSET_A == 0) {
    Serial.println("PERINGATAN: belum 'nol'. Kosongkan toples A lalu ketik: nol");
  }

  if (OFFSET_B == 0) {
    Serial.println("PERINGATAN: belum 'nolB'. Kosongkan toples B lalu ketik: nolB");
  }

  bantuan();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  sambungWiFi();

  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;

  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;

  config.token_status_callback = tokenStatusCallback;
  config.max_token_generation_retry = 5;

  fbdo.setResponseSize(4096);

  Firebase.begin(&config, &auth);

  Serial.print("Login Firebase");

  unsigned long t0 = millis();

  while (!Firebase.ready() && millis() - t0 < 20000) {
    delay(500);
    Serial.print(".");
  }

  if (Firebase.ready()) {
    Serial.print("\nLOGIN OK. UID ESP32: ");
    Serial.println(auth.token.uid.c_str());

    heartbeat();
    sinkronStok();
  } else {
    Serial.println("\nLogin GAGAL. Lihat pesan error di atas.");
  }
}

void loop() {
  if (Serial.available()) {
    perintah(Serial.readStringUntil('\n'));
  }

  if (WiFi.status() != WL_CONNECTED) {
    sambungWiFi();
    delay(2000);
    return;
  }

  if (!Firebase.ready()) return;

  if (millis() - tHeartbeat > JEDA_HEARTBEAT) {
    tHeartbeat = millis();
    heartbeat();
  }

  if (millis() - tCek > JEDA_CEK) {
    tCek = millis();
    cekPesanan();
  }

  if (!sedangProses && millis() - tSinkron > JEDA_SINKRON) {
    tSinkron = millis();
    sinkronStok();
  }

  if (!sedangProses && millis() - tBerat > JEDA_BERAT) {
    tBerat = millis();
    sinkronBeratCepat();
    sinkronBeratBCepat();
  }

  if (!sedangProses && millis() - tTele > JEDA_TELE) {
    tTele = millis();
    cekTelegram();
  }
}