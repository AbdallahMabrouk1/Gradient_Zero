/*
  ESP32 Belt Controller (الهاردوير) - يشتغل مع color_sorter_cam.ino (الكاميرا)

  الفكرة:
    1) السير شغال باستمرار.
    2) الألتراسونيك (HC-SR04) تحت الكاميرا بيلقط القطعة -> السير يقف فورا.
    3) السير يفضل واقف لحد ما الـ ESP يخلص: يبعت 'C' للكاميرا، ياخد اللون،
       ويحرك السيرفو.
    4) بعد كده الـ ESP يشغّل السير تاني.

  الشبكة:
    - الـ ESP بيعمل AP اسمه "Belt_ESP32" / "12345678" وTCP server على 5000.
    - الكاميرا بتتوصل، ونبعتلها 'C' فترد بـ R / G / B / U.

  الدبابيس (التفاصيل الكاملة في hardware_wiring.html):
    L298N : ENA=25  IN1=26  IN2=27      (إشارات بس - كهربا الموتور من بنك البطاريات A)
    Servo : signal=18                    (كهربا 5V من بنك B)
    HC-SR04: TRIG=17  ECHO=16            (ECHO لازم يعدي على مقسم جهد 5V -> 3.3V)

  ESP32 Arduino core 3.x
*/

#include <WiFi.h>

// ---------- Wi-Fi ----------
const char* AP_SSID = "Belt_ESP32";
const char* AP_PASS = "12345678";
WiFiServer server(5000);
WiFiClient cam;

// ---------- الدبابيس ----------
#define PIN_ENA    25
#define PIN_IN1    26
#define PIN_IN2    27
#define PIN_SERVO  18
#define PIN_TRIG   17
#define PIN_ECHO   16

// ---------- إعدادات الحساس والسير ----------
#define BELT_SPEED     180     // 0..255
#define DETECT_CM      8.0f    // لو المسافة أقل من كده = في قطعة
#define DETECT_HITS    2       // عدد القراءات المتتالية للتأكيد
#define SENSOR_EVERY   30      // ms بين كل قراءة
#define SETTLE_MS      400     // انتظار تثبيت القطعة قبل التصوير
#define CAM_TIMEOUT_MS 2500    // أقصى انتظار لرد الكاميرا
#define PUSH_AFTER_MS  900     // مدة بقاء السيرفو في وضع التوجيه
#define CLEAR_MS       1500    // بعد ما السير يشتغل تاني، تجاهل الحساس المدة دي
                               // عشان نفس القطعة متتعدش مرتين

// ---------- زوايا السيرفو لكل لون ----------
#define ANGLE_HOME   90
#define ANGLE_RED    30
#define ANGLE_GREEN  90
#define ANGLE_BLUE   150
#define ANGLE_UNK    90

// ---------- السيرفو بـ PWM مباشر ----------
#define SERVO_FREQ 50
#define SERVO_BITS 14

static void servoWrite(int angle) {
  angle = constrain(angle, 0, 180);
  int us = map(angle, 0, 180, 500, 2400);
  uint32_t duty = (uint32_t)((uint64_t)us * ((1 << SERVO_BITS) - 1) / 20000);
  ledcWrite(PIN_SERVO, duty);
}

// ---------- الموتور ----------
static void beltRun(uint8_t speed) {
  digitalWrite(PIN_IN1, HIGH);
  digitalWrite(PIN_IN2, LOW);
  ledcWrite(PIN_ENA, speed);
}

static void beltStop() {
  ledcWrite(PIN_ENA, 0);
  digitalWrite(PIN_IN1, LOW);
  digitalWrite(PIN_IN2, LOW);
}

// ---------- الألتراسونيك ----------
static float readCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(3);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long d = pulseIn(PIN_ECHO, HIGH, 25000);   // timeout 25ms (~4m)
  if (d == 0) return 999.0f;                 // مفيش صدى = مفيش حاجة
  return d * 0.0343f / 2.0f;
}

static bool objectDetected() {
  static int hits = 0;
  static unsigned long last = 0;
  if (millis() - last < SENSOR_EVERY) return false;
  last = millis();
  if (readCm() < DETECT_CM) hits++; else hits = 0;
  if (hits >= DETECT_HITS) { hits = 0; return true; }
  return false;
}

// ---------- سؤال الكاميرا ----------
static char askCamera() {
  while (cam.available()) cam.read();
  cam.print('C');
  unsigned long t0 = millis();
  while (millis() - t0 < CAM_TIMEOUT_MS) {
    if (cam.available()) {
      char c = cam.read();
      if (c == 'R' || c == 'G' || c == 'B' || c == 'U') return c;
    }
    delay(5);
  }
  return 'U';
}

static int angleFor(char c) {
  switch (c) {
    case 'R': return ANGLE_RED;
    case 'G': return ANGLE_GREEN;
    case 'B': return ANGLE_BLUE;
    default:  return ANGLE_UNK;
  }
}

static unsigned long ignoreUntil = 0;

void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN2, OUTPUT);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  ledcAttach(PIN_ENA, 1000, 8);
  ledcAttach(PIN_SERVO, SERVO_FREQ, SERVO_BITS);
  beltStop();
  servoWrite(ANGLE_HOME);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  server.begin();
  server.setNoDelay(true);
  Serial.print("AP up. IP: ");
  Serial.println(WiFi.softAPIP());
  Serial.println("Waiting for camera...");
}

void loop() {
  // استنى الكاميرا تتوصل (السير واقف لحد ما تتوصل)
  if (!cam || !cam.connected()) {
    beltStop();
    WiFiClient n = server.accept();
    if (n) {
      cam = n;
      cam.setNoDelay(true);
      Serial.println("Camera connected");
    }
    delay(50);
    return;
  }

  // السير شغال
  beltRun(BELT_SPEED);

  // لسه في فترة تجاهل بعد آخر قطعة
  if (millis() < ignoreUntil) { delay(5); return; }

  // الحساس لقط قطعة -> السير يقف ويفضل واقف لحد ما نخلص
  if (objectDetected()) {
    beltStop();
    Serial.println("Object detected - belt stopped");
    delay(SETTLE_MS);

    char c = askCamera();
    Serial.printf("Color: %c\n", c);

    servoWrite(angleFor(c));
    delay(PUSH_AFTER_MS);
    servoWrite(ANGLE_HOME);
    delay(300);

    // الأمر بتاع التشغيل: السير يرجع يشتغل
    ignoreUntil = millis() + CLEAR_MS;
    beltRun(BELT_SPEED);
    Serial.println("Belt resumed");
  }
}
