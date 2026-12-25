#include <Servo.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Keypad.h>
#include <RTClib.h>

#define S(x) String(F(x))   
const int REGULAR_SERVO_PIN = 9;       
const int GREEN_LED = 7;               
const int RED_LED = 6;               
const int CONTROLLED_SERVO_PIN = 10;   
const int BUZZER_PIN = 8;             
const int CLOSED_ANGLE = 0;
const int OPEN_ANGLE = 90;
const int MAX_DRUGS_PER_ORDER = 10;
const int SINGLE_DRUG_SECONDS = 10;    // وقت الدواء لو الطلب دواء واحد
const int MULTI_DRUG_SECONDS = 6;      // وقت كل دواء لو الطلب أكتر من دواء
const char PASSWORD[] = "1234";        // باسوورد الصيدلي
const int PASSWORD_LENGTH = 4;
const int MAX_PASSWORD_ATTEMPTS = 3;
const unsigned long PASSWORD_TIMEOUT_MS = 30000;   // لو محدش كتب حاجة 30 ثانية يترفض
const bool OPEN_UNKNOWN_DRUGS = false;             // false = الاسم المجهول يتخطى

LiquidCrystal_I2C lcd(0x27, 16, 2);
RTC_DS1307 rtc;
Servo regularServo;
Servo controlledServo;
bool regularOpen = false;

// جدول الأدوية وتواريخ الصلاحية 
// الاسم بحروف صغيرة (حتى 15 حرف)، والتاريخ: يوم، شهر، سنة
// الجدول محفوظ في الذاكرة الدائمة PROGMEM عشان الرام
struct Medicine {
  char name[16];
  int expDay;
  int expMonth;
  int expYear;
};

const Medicine meds[] PROGMEM = {
  // --- منتهية (EXPIRED) ---
  {"brufen",      3, 12, 2026},
  {"tramadol",    1, 11, 2026},
  {"augmentin",  10,  5, 2026},
  {"cataflam",   12,  9, 2026},
  {"diazepam",   15,  9, 2026},
  {"flagyl",     14,  7, 2025},
  // --- صالحة (VALID) ---
  {"panadol",    15,  8, 2027},
  {"ashwaganda",  9, 12, 2028},
  {"cipro",      20, 12, 2026},
  {"congestal",   1,  6, 2027},
  {"paracetamol",20,  3, 2028},
  {"voltaren",    5,  2, 2027},
  {"aspirin",    30, 11, 2027},
  {"morphine",   25, 10, 2027},
  {"fentanyl",   18,  4, 2028},
  {"valium",     10,  1, 2028},
  {"xanax",      22,  6, 2027},
  {"codeine",     7,  3, 2027},
  {"pregabalin", 12, 12, 2027},
  {"lyrica",      4,  4, 2028}
};
const int MEDS_COUNT = sizeof(meds) / sizeof(meds[0]);

// true = دواء مش موجود في الجدول يتعامل على إنه NOT VALID
// false = دواء مش موجود في الجدول يعدّي من غير فحص
const bool REQUIRE_EXPIRY_DATA = false;

const byte ROWS = 4;
const byte COLS = 4;
char keys[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};
byte rowPins[ROWS] = {2, 3, 4, 5};
byte colPins[COLS] = {A0, A1, A2, A3};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// ===== الأدوية العادية (أمثلة شائعة، بحروف صغيرة وبينها |) =====
// القايمة محفوظة في الذاكرة الدائمة PROGMEM عشان ما تاكلش رام الأردوينو
const char REGULAR_DRUGS[] PROGMEM =
  "congestal|panadol|panadol extra|paracetamol|cetal|adol|brufen|ibuprofen|"
  "cataflam|voltaren|diclofenac|aspirin|aspocid|augmentin|amoxicillin|amoxil|"
  "flemoxin|zithromax|azithromycin|cipro|ciprofloxacin|levofloxacin|tavanic|"
  "cefixime|suprax|cefuroxime|zinnat|flagyl|metronidazole|antinal|nifuroxazide|ashwaganda|";

// ===== الأدوية المراقَبة (جداول المخدرات والمؤثرات العقلية) =====
// الأسماء اللي بتتحط هنا بتروح للدرج بالباسوورد. لو في شك حط الاسم هنا (الأأمن)
// القايمة أمثلة معروفة فقط، والصيدلي يراجعها مع الجدول الرسمي الحالي
const char CONTROLLED_DRUGS[] PROGMEM =
  "morphine|pethidine|meperidine|fentanyl|tramadol|tramal|codeine|oxycodone|"
  "oxycontin|hydrocodone|methadone|buprenorphine|tapentadol|heroin|cocaine|"
  "opium|cannabis|hashish|marijuana|amphetamine|methamphetamine|ketamine|"
  "diazepam|valium|alprazolam|xanax|clonazepam|rivotril|lorazepam|ativan|"
  "bromazepam|lexotanil|midazolam|phenobarbital|zolpidem|pregabalin|lyrica|"
  "methylphenidate|ritalin|trihexyphenidyl|artane";

int freeRam() {
  extern int __heap_start, *__brkval;
  int v;
  return (int)&v - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}

void setup() {
  Serial.begin(9600);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  regularServo.attach(REGULAR_SERVO_PIN);
  controlledServo.attach(CONTROLLED_SERVO_PIN);
  regularServo.write(CLOSED_ANGLE);
  controlledServo.write(CLOSED_ANGLE);
  lcd.init();
  lcd.backlight();

  if (!rtc.begin()) {
    Serial.println(F("RTC not found"));
  }
  if (!rtc.isrunning()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));  // يظبط الوقت من الكمبيوتر أول مرة
  }

  showIdle();
  Serial.println(F("Pharmacy ready. Send: REQ,304,Brufen;Panadol;Tramadol;Morphine"));
  Serial.print(F("Free RAM: "));
  Serial.println(freeRam());
}

void loop() {
  if (Serial.available() > 0) {
    String msg = Serial.readStringUntil('\n');
    msg.trim();
    if (msg.length() > 0) {
      handleOrder(msg);
    }
  }
}

// ===== الشاشة =====
void showScreen(const String &line1, const String &line2) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1.substring(0, 16));
  lcd.setCursor(0, 1);
  lcd.print(line2.substring(0, 16));
}

void showIdle() {
  showScreen(S("Pharmacy ready"), S("Waiting order..."));
}

// ===== البحث في قوايم الأدوية (PROGMEM) =====
bool inFlashList(const char *list, const String &name) {
  int n = name.length();
  int i = 0;
  while (true) {
    if (pgm_read_byte(list + i) == 0) {
      return false;
    }
    int j = 0;
    while (j < n && pgm_read_byte(list + i + j) == name.charAt(j)) {
      j++;
    }
    char after = pgm_read_byte(list + i + j);
    if (j == n && (after == '|' || after == 0)) {
      return true;
    }
    char c = pgm_read_byte(list + i);
    while (c != '|' && c != 0) {
      i++;
      c = pgm_read_byte(list + i);
    }
    if (c == 0) {
      return false;
    }
    i++;
  }
}

// ===== تقسيم قايمة الأدوية (الفاصل ;) =====
// بترجع الدواء رقم index (من صفر)، أو نص فاضي لو مفيش
String getItem(const String &list, int index) {
  int start = 0;
  int found = 0;
  while (start <= (int)list.length()) {
    int semi = list.indexOf(';', start);
    String item;
    if (semi == -1) {
      item = list.substring(start);
    } else {
      item = list.substring(start, semi);
    }
    item.trim();
    if (item.length() > 0) {
      if (found == index) {
        return item;
      }
      found++;
    }
    if (semi == -1) {
      break;
    }
    start = semi + 1;
  }
  return "";
}

int countItems(const String &list) {
  int count = 0;
  while (getItem(list, count).length() > 0) {
    count++;
  }
  return count;
}

// ===== فحص الصلاحية =====
// ===== الأصوات =====
// تنبيه خفيف: الدواء رايح لدرج المخدرات (نغمتين قصيرتين هادية)
void softAlert() {
  tone(BUZZER_PIN, 700, 100);
  delay(140);
  tone(BUZZER_PIN, 900, 100);
  delay(140);
  noTone(BUZZER_PIN);
}

// صوت إنذار (صفارة بنغمتين) مع LED أحمر: للدواء المنتهي أو الباسوورد الغلط
void alarmSiren(unsigned long durationMs) {
  digitalWrite(RED_LED, HIGH);
  unsigned long start = millis();
  while (millis() - start < durationMs) {
    tone(BUZZER_PIN, 1500);
    delay(200);
    tone(BUZZER_PIN, 700);
    delay(200);
  }
  noTone(BUZZER_PIN);
  digitalWrite(RED_LED, LOW);
}

// دوا منتهي: إنذار 3 ثواني
void expiredAlarm() {
  alarmSiren(3000);
}

// بتدور على الدواء في الجدول (الاسم بحروف صغيرة). true لو لقته وبتملى out
bool findMed(const String &drug, Medicine &out) {
  for (int i = 0; i < MEDS_COUNT; i++) {
    memcpy_P(&out, &meds[i], sizeof(Medicine));
    if (drug == out.name) {
      return true;
    }
  }
  return false;
}

String two(int n) {
  return (n < 10) ? String("0") + String(n) : String(n);
}

// بتعرض تاريخ الصلاحية على الشاشة مع VALID أو EXPIRED
// بترجع true لو الدوا valid، و false لو not valid
bool checkExpiry(const String &title, const String &drug) {
  Medicine med;
  if (!findMed(drug, med)) {
    if (!REQUIRE_EXPIRY_DATA) {
      return true;   // مفيش بيانات صلاحية، يعدّي من غير فحص
    }
    Serial.println(F("NO_EXPIRY_DATA"));
    showScreen(title, S("NO DATE"));
    expiredAlarm();
    return false;
  }

  DateTime expiry(med.expYear, med.expMonth, med.expDay, 23, 59, 59);  // صالح لحد آخر اليوم
  bool valid = (rtc.now().unixtime() <= expiry.unixtime());

  String dateText = two(med.expDay) + S("/") + two(med.expMonth) + S("/") + two(med.expYear % 100);
  Serial.print(valid ? F("VALID,") : F("EXPIRED,"));
  Serial.print(drug);
  Serial.print(F(","));
  Serial.println(dateText);

  if (valid) {
    showScreen(title, dateText + S(" VALID"));
    delay(2500);
  } else {
    showScreen(title, dateText + S(" EXPIRED"));
    expiredAlarm();
  }
  return valid;
}

// ===== فهم الطلب وتنفيذه =====
void handleOrder(String msg) {
  Serial.print(F("Got: "));
  Serial.println(msg);

  if (!msg.startsWith("REQ,")) {
    rejectOrder(S("BAD_MESSAGE"), S("Bad message"), S(""));
    return;
  }
  int firstComma = msg.indexOf(',');
  int secondComma = msg.indexOf(',', firstComma + 1);
  if (secondComma == -1) {
    rejectOrder(S("BAD_MESSAGE"), S("Bad message"), S(""));
    return;
  }

  String room = msg.substring(firstComma + 1, secondComma);
  String list = msg.substring(secondComma + 1);
  int count = countItems(list);

  if (count == 0) {
    rejectOrder(S("BAD_MESSAGE"), S("Bad message"), S(""));
    return;
  }
  if (count > MAX_DRUGS_PER_ORDER) {
    rejectOrder(S("TOO_MANY_DRUGS"), S("Max 10 drugs"), S("Order rejected"));
    return;
  }

  Serial.print(F("Order from room "));
  Serial.print(room);
  Serial.print(F(", drugs: "));
  Serial.println(count);
  Serial.print(F("Free RAM: "));
  Serial.println(freeRam());
  showScreen(S("Room ") + room, String(count) + S(" drug(s)"));
  delay(1500);

  int secondsPerDrug = (count == 1) ? SINGLE_DRUG_SECONDS : MULTI_DRUG_SECONDS;
  int output = 0;
  int routed = 0;
  int approved = 0;
  int denied = 0;
  int unknown = 0;
  int expired = 0;

  for (int i = 0; i < count; i++) {
    String shown = getItem(list, i);
    String drug = shown;
    drug.toLowerCase();
    String title = String(i + 1) + S("/") + String(count) + S(" ") + shown;

    // فحص الصلاحية قبل أي درج
    if (!checkExpiry(title, drug)) {
      closeRegularDrawer();
      expired++;
      continue;   // يتخطى الدوا ومايفتحلوش أي درج
    }

    if (inFlashList(CONTROLLED_DRUGS, drug)) {
      closeRegularDrawer();
      softAlert();   // تنبيه خفيف إن الدوا رايح لدرج الباسوورد
      routed++;
      Serial.print(F("ROUTE_TO_CONTROLLED_DRAWER,"));
      Serial.print(room);
      Serial.print(F(","));
      Serial.println(drug);
      if (controlledProcess(title, secondsPerDrug)) {
        approved++;
        Serial.println(F("CONTROLLED_APPROVED"));
      } else {
        denied++;
        Serial.println(F("CONTROLLED_DENIED"));
      }
    } else if (inFlashList(REGULAR_DRUGS, drug) || OPEN_UNKNOWN_DRUGS) {
      giveDrug(title, secondsPerDrug);
      output++;
    } else {
      closeRegularDrawer();
      Serial.print(F("UNKNOWN_DRUG,"));
      Serial.println(drug);
      showScreen(title, S("Unknown drug"));
      blinkRed(2);
      unknown++;
    }
  }

  closeRegularDrawer();

  Serial.print(F("SUMMARY,"));
  Serial.print(room);
  Serial.print(F(",output="));
  Serial.print(output);
  Serial.print(F(",password="));
  Serial.print(routed);
  Serial.print(F(",approved="));
  Serial.print(approved);
  Serial.print(F(",denied="));
  Serial.print(denied);
  Serial.print(F(",unknown="));
  Serial.print(unknown);
  Serial.print(F(",expired="));
  Serial.println(expired);
  Serial.print(F("ORDER_DONE,"));
  Serial.println(room);

  showScreen(S("Output: ") + String(output), S("To password: ") + String(routed));
  delay(3000);
  if (routed > 0) {
    showScreen(S("Approved: ") + String(approved), S("Denied: ") + String(denied));
    delay(2000);
  }
  if (unknown > 0) {
    showScreen(S("Unknown: ") + String(unknown), S("Not given"));
    delay(2000);
  }
  if (expired > 0) {
    showScreen(S("Expired: ") + String(expired), S("Not given"));
    delay(2000);
  }
  showIdle();
}

// ===== الدرج العادي =====
// ندي الدواء وقته والدرج مفتوح (لو كان مقفول نفتحه). الدرج يفضل مفتوح للدواء اللي بعده
void giveDrug(const String &title, int seconds) {
  if (!regularOpen) {
    digitalWrite(GREEN_LED, HIGH);
    regularServo.write(OPEN_ANGLE);
    regularOpen = true;
    Serial.println(F("DRAWER_OPENED"));
  }
  for (int s = seconds; s > 0; s--) {
    showScreen(title, S("Open ") + String(s) + S("s"));
    delay(1000);
  }
}

void closeRegularDrawer() {
  if (regularOpen) {
    regularServo.write(CLOSED_ANGLE);
    digitalWrite(GREEN_LED, LOW);
    regularOpen = false;
    Serial.println(F("DRAWER_CLOSED"));
  }
}

// ===== الدرج بالباسوورد =====
String stars(int n) {
  String r = "";
  for (int i = 0; i < n; i++) {
    r += '*';
  }
  return r;
}

void openControlledDrawer(const String &title, int seconds) {
  digitalWrite(GREEN_LED, HIGH);
  controlledServo.write(OPEN_ANGLE);
  Serial.println(F("CONTROLLED_DRAWER_OPENED"));
  for (int s = seconds; s > 0; s--) {
    showScreen(title, S("Open ") + String(s) + S("s"));
    delay(1000);
  }
  controlledServo.write(CLOSED_ANGLE);
  digitalWrite(GREEN_LED, LOW);
  Serial.println(F("CONTROLLED_DRAWER_CLOSED"));
}

// يطلب الباسوورد من الصيدلي. true = وافق والدرج اتفتح، false = اترفض
bool controlledProcess(const String &title, int seconds) {
  String entered = "";
  int attempts = 0;
  unsigned long lastKey = millis();
  showScreen(title, S("Password:"));

  while (attempts < MAX_PASSWORD_ATTEMPTS) {
    if (millis() - lastKey > PASSWORD_TIMEOUT_MS) {
      showScreen(title, S("Timeout"));
      return false;
    }
    char k = keypad.getKey();
    if (!k) {
      continue;
    }
    lastKey = millis();
    if (k == '*') {
      entered = "";
    } else if (k >= '0' && k <= '9' && (int)entered.length() < PASSWORD_LENGTH) {
      entered += k;
    }
    showScreen(title, S("Pass: ") + stars(entered.length()));

    if ((int)entered.length() == PASSWORD_LENGTH) {
      if (entered == PASSWORD) {
        openControlledDrawer(title, seconds);
        return true;
      }
      attempts++;
      showScreen(title, S("Wrong password"));
      alarmSiren(1500);   // باسوورد غلط: نفس صوت الإنذار
      entered = "";
      showScreen(title, S("Password:"));
    }
  }

  showScreen(title, S("Denied"));
  return false;
}

// ===== رفض وتنبيه =====
void rejectOrder(const String &reason, const String &line1, const String &line2) {
  Serial.println(reason);
  showScreen(line1, line2);
  blinkRed(3);
  showIdle();
}

void blinkRed(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(RED_LED, HIGH);
    delay(200);
    digitalWrite(RED_LED, LOW);
    delay(200);
  }
}