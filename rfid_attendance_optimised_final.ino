#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <SPI.h>
#include <MFRC522.h>
#include <HTTPSRedirect.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);

// ─── Config ──────────────────────────────────────────────────────────────────
const char* GScriptId = "AKfycbwBkbsZphL20pgTHMqB9pHGrXRKQu5m1h_qw1TvNTFiX7fUYtmKSJsoCbX-Pe76u_g";
const char* ssid      = "Redmi Note 12";
const char* password  = "#Revlis786";
const char* host      = "script.google.com";
const int   httpsPort = 443;

// Built once at startup, never changes
const String url = String("/macros/s/") + GScriptId + "/exec";

HTTPSRedirect* client = nullptr;

// ─── RFID ────────────────────────────────────────────────────────────────────
#define RST_PIN    D3
#define SS_PIN     D4
#define BUZZER_PIN 16

// Blocks 4,5,6 → sector 1 | Blocks 8,9 → sector 2
const byte blocks[]  = { 4, 5, 6, 8, 9 };
#define TOTAL_BLOCKS (sizeof(blocks) / sizeof(blocks[0]))

MFRC522 mfrc522(SS_PIN, RST_PIN);
MFRC522::MIFARE_Key key;
MFRC522::StatusCode status;

// Kept global to avoid repeated stack allocation inside managementMode()
byte readBlockData[18];

bool scanshown = false;

// ─── Timing ──────────────────────────────────────────────────────────────────
const int short_delay  = 100;
const int medium_delay = 500;
const int long_delay   = 3000;

// ─── Forward declarations ─────────────────────────────────────────────────────
void managementMode();
void WriteDataToBlock(int blockNum, byte blockData[]);
void ReadDataFromBlock(int blockNum, byte outData[]);
void rfidReset();
void dumpSerial(int blockNum, byte* buffer);
String getDeptFromChoice(int choice);
String getClassFromChoice(int choice);

// ─── Buzzer ──────────────────────────────────────────────────────────────────
// Replaces beepOnce() / beepTwice() / beepAlert() — same behavior, one function
void beep(int times = 1, int duration = 100) {
  for (int i = 0; i < times; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(duration);
    digitalWrite(BUZZER_PIN, LOW);
    if (i < times - 1) delay(short_delay);
  }
}

// ─── RFID Helpers ─────────────────────────────────────────────────────────────
void rfidReset() {
  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
  delay(short_delay);
}

void dumpSerial(int blockNum, byte* buffer) {
  Serial.print(F("Block ")); Serial.print(blockNum); Serial.print(F(": "));
  for (int i = 0; i < 16; i++) Serial.write(buffer[i]);
  Serial.println();
}

// Single authentication point — avoids duplicating the key setup everywhere
bool authenticateBlock(int blockNum) {
  for (byte i = 0; i < 6; i++) key.keyByte[i] = 0xFF;
  status = mfrc522.PCD_Authenticate(
    MFRC522::PICC_CMD_MF_AUTH_KEY_A, blockNum, &key, &(mfrc522.uid));
  if (status != MFRC522::STATUS_OK) {
    Serial.print(F("Auth failed: "));
    Serial.println(mfrc522.GetStatusCodeName(status));
    beep(3);
    return false;
  }
  return true;
}

void ReadDataFromBlock(int blockNum, byte outData[]) {
  if (!authenticateBlock(blockNum)) return;
  byte bufLen = 18;
  status = mfrc522.MIFARE_Read(blockNum, outData, &bufLen);
  if (status != MFRC522::STATUS_OK) {
    Serial.print(F("Read failed: "));
    Serial.println(mfrc522.GetStatusCodeName(status));
    beep(3);
    return;
  }
  // must be '\0' to null-terminate the string, otherwise String((char*)outData) can read past valid data.
  outData[16] = '\0';
  outData[17] = '\0';
}

void WriteDataToBlock(int blockNum, byte blockData[]) {
  if (!authenticateBlock(blockNum)) return;
  status = mfrc522.MIFARE_Write(blockNum, blockData, 16);
  if (status != MFRC522::STATUS_OK) {
    Serial.print(F("Write failed: "));
    Serial.println(mfrc522.GetStatusCodeName(status));
    beep(3);
  } else {
    Serial.println(F("Write success"));
  }
}

bool readAllBlocks(String* out) {
  byte buffer[18];
  byte bufLen = 18;

  // Authenticate sector 1 once → valid for blocks 4, 5, 6
  if (!authenticateBlock(4)) return false;
  for (int i = 0; i < 3; i++) {
    status = mfrc522.MIFARE_Read(blocks[i], buffer, &bufLen);
    if (status != MFRC522::STATUS_OK) { beep(3); return false; }
    buffer[16] = '\0';
    out[i] = (char*)buffer;
    out[i].trim();
    dumpSerial(blocks[i], buffer);
  }

  // Authenticate sector 2 once → valid for blocks 8, 9
  if (!authenticateBlock(8)) return false;
  for (int i = 3; i < (int)TOTAL_BLOCKS; i++) {
    status = mfrc522.MIFARE_Read(blocks[i], buffer, &bufLen);
    if (status != MFRC522::STATUS_OK) { beep(3); return false; }
    buffer[16] = '\0';
    out[i] = (char*)buffer;
    out[i].trim();
    dumpSerial(blocks[i], buffer);
  }
  return true;
}


void connectToWiFi() {
  auto tryConnect = [](const char* s, const char* p) {
    WiFi.disconnect(true);
    WiFi.begin(s, p);
    Serial.print(F("Connecting to ")); Serial.println(s);
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print(F("Connecting to"));
    lcd.setCursor(0, 1); lcd.print(F("WiFi..."));
    for (int i = 0; i < 20; i++) {   // 10 second timeout
      if (WiFi.status() == WL_CONNECTED) return true;
      delay(500); Serial.print('.');
    }
    return false;
  };

  // Try default credentials first
  if (tryConnect(ssid, password)) {
    Serial.println(F("\nConnected!"));
    Serial.println(WiFi.localIP());
    lcd.clear(); lcd.setCursor(0, 0); lcd.print(F("WiFi Connected!"));
    beep(1); delay(medium_delay);
    return;
  }

  // Keep prompting until connected
  char newSSID[32], newPass[64];
  while (true) {
    Serial.println(F("\nFailed to connect."));
    lcd.clear(); lcd.setCursor(0, 0); lcd.print(F("WiFi Failed!"));
    lcd.setCursor(0, 1); lcd.print(F("Check Serial..."));
    beep(3);

    Serial.println(F("Enter SSID:"));
    Serial.setTimeout(60000L);
    int sLen = Serial.readBytesUntil('\n', newSSID, sizeof(newSSID) - 1);
    newSSID[sLen] = '\0';
    // Trim trailing \r if present (Windows Serial Monitor sends \r\n)
    if (sLen > 0 && newSSID[sLen - 1] == '\r') newSSID[--sLen] = '\0';

    Serial.println(F("Enter Password (leave blank for open networks):"));
    int pLen = Serial.readBytesUntil('\n', newPass, sizeof(newPass) - 1);
    newPass[pLen] = '\0';
    if (pLen > 0 && newPass[pLen - 1] == '\r') newPass[--pLen] = '\0';

    if (tryConnect(newSSID, newPass)) {
      Serial.println(F("\nConnected!"));
      Serial.println(WiFi.localIP());
      lcd.clear(); lcd.setCursor(0, 0); lcd.print(F("WiFi Connected!"));
      beep(1); delay(medium_delay);
      return;
    }
  }
}

bool scanCard() {
  if (!scanshown) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("Scan your Card"));
    scanshown = true;
  }
  if (!mfrc522.PICC_IsNewCardPresent()) return false;
  if (!mfrc522.PICC_ReadCardSerial()) {
    lcd.clear();
    lcd.print(F("Scan Failed!"));
    lcd.setCursor(0, 1);
    lcd.print(F("Try Again"));
    beep(3);
    delay(long_delay);
    scanshown = false;
    return false;
  }
  return true;
}

bool isManagementCard() {
  static const byte adminUID[] = { 0x1C, 0x6A, 0xBB, 0x06 };
  if (mfrc522.uid.size != 4) return false;
  for (byte i = 0; i < 4; i++)
    if (mfrc522.uid.uidByte[i] != adminUID[i]) return false;
  return true;
}

// ─── Dept / Class Helpers ──────────────────────────────────────────────────────
String getDeptFromChoice(int c) {
  switch (c) {
    case 1: return F("CS");
    case 2: return F("IT");
    case 3: return F("AIDS");
    case 4: return F("EXTC");
    default: return F("Invalid");
  }
}

String getClassFromChoice(int c) {
  switch (c) {
    case 1: return F("FY");
    case 2: return F("SY");
    case 3: return F("TY");
    case 4: return F("LY");
    default: return F("Invalid");
  }
}

// ─── Management Mode ──────────────────────────────────────────────────────────
void managementMode() {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(F("Entered"));
  lcd.setCursor(0, 1); lcd.print(F("Management Mode!"));
  beep(1);

  bool mssgshown = false;

  while (true) {
    rfidReset();
    if (!mssgshown) {
      Serial.println(F("Scan management card again to exit..."));
      mssgshown = true;
    }
    scanshown = false;
    if (!scanCard()) continue;

    beep(1);
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("Card Detected!"));

    if (isManagementCard()) break;  // exit loop → exit management mode

    byte buffer[18];
    byte len;
    Serial.setTimeout(20000L);

    lcd.clear();
    lcd.setCursor(0, 0); lcd.print(F("Writing..."));
    lcd.setCursor(0, 1); lcd.print(F("Dont Remove Card"));

    // ── Student ID ──
    Serial.println(F("---------------------------------------"));
    Serial.println(F("Enter Student ID"));
    len = Serial.readBytesUntil('\n', (char*)buffer, 16);
    for (byte i = len; i < 16; i++) buffer[i] = ' ';
    WriteDataToBlock(4, buffer);
    ReadDataFromBlock(4, readBlockData); dumpSerial(4, readBlockData); beep(1);

    // ── First Name ──
    Serial.println(F("\nEnter First Name:"));
    len = Serial.readBytesUntil('\n', (char*)buffer, 16);
    for (byte i = len; i < 16; i++) buffer[i] = ' ';
    WriteDataToBlock(5, buffer);
    ReadDataFromBlock(5, readBlockData); dumpSerial(5, readBlockData); beep(1);

    // ── Last Name ──
    Serial.println(F("\nEnter Last Name:"));
    len = Serial.readBytesUntil('\n', (char*)buffer, 16);
    for (byte i = len; i < 16; i++) buffer[i] = ' ';
    WriteDataToBlock(6, buffer);
    ReadDataFromBlock(6, readBlockData); dumpSerial(6, readBlockData); beep(1);

    // ── Department ──
    Serial.println(F("\nSelect Department:"));
    Serial.println(F("1. Computer Science\n2. IT\n3. AI & Data Science\n4. EXTC"));
    while (!Serial.available());
    int deptChoice = Serial.parseInt();
    while (Serial.available()) Serial.read();
    String deptStr = getDeptFromChoice(deptChoice);
    if (deptStr == F("Invalid")) {
      Serial.println(F("Invalid choice!"));
      beep(3);
      continue;  // FIX: original used return (dropped out of mgmt mode entirely)
    }
    deptStr.toCharArray((char*)buffer, 16);
    for (byte i = deptStr.length(); i < 16; i++) buffer[i] = ' ';
    WriteDataToBlock(8, buffer);
    ReadDataFromBlock(8, readBlockData); dumpSerial(8, readBlockData); beep(1);

    // ── Class/Year ──
    Serial.println(F("\nSelect Class:"));
    Serial.println(F("1. First Year\n2. Second Year\n3. Third Year\n4. Last Year"));
    while (!Serial.available());
    int classChoice = Serial.parseInt();
    while (Serial.available()) Serial.read();
    String classStr = getClassFromChoice(classChoice);
    if (classStr == F("Invalid")) {
      Serial.println(F("Invalid choice!"));
      beep(3);
      continue;  // FIX: same as above
    }
    classStr.toCharArray((char*)buffer, 16);
    for (byte i = classStr.length(); i < 16; i++) buffer[i] = ' ';
    WriteDataToBlock(9, buffer);
    ReadDataFromBlock(9, readBlockData); dumpSerial(9, readBlockData); beep(1);

    lcd.clear();
    lcd.setCursor(0, 0); lcd.print(F("Write Complete!"));
    lcd.setCursor(0, 1); lcd.print(F("Remove Card"));
    delay(medium_delay);
  }

  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(F("Exiting"));
  lcd.setCursor(0, 1); lcd.print(F("Management Mode"));
  beep(2);
  rfidReset();
  delay(long_delay);
  scanshown = false;
}

// ─── Setup ────────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(9600);
  delay(short_delay);
  SPI.begin();
  mfrc522.PCD_Init();

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(F("Connecting to"));
  lcd.setCursor(0, 1); lcd.print(F("WiFi..."));
  connectToWiFi();

  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(F("Connecting to"));
  lcd.setCursor(0, 1); lcd.print(F("Google..."));

  client = new HTTPSRedirect(httpsPort);
  client->setInsecure();
  client->setPrintResponseBody(true);
  client->setContentTypeHeader("application/json");

  bool connected = false;
  for (int i = 0; i < 5 && !connected; i++) {
    if (client->connect(host, httpsPort) == 1) {
      connected = true;
      Serial.println(F("Connected. OK"));
      lcd.clear();
      lcd.setCursor(0, 0); lcd.print(F("Google Connected"));
      beep(1);
      delay(medium_delay);
    } else {
      Serial.println(F("Retrying..."));
    }
  }

  if (!connected) {
    lcd.clear();
    lcd.print(F("Connection fail"));
    Serial.println(F("Could not connect to server."));
    delay(long_delay);
  }

  delete client;
  client = nullptr;
}

// ─── Loop ─────────────────────────────────────────────────────────────────────
void loop() {
  mfrc522.PCD_Init();

  // Create client on first run or if it was cleaned up
  // Using nullptr check is more robust than the original static flag approach
  if (client == nullptr) {
    client = new HTTPSRedirect(httpsPort);
    client->setInsecure();
    client->setPrintResponseBody(true);
    client->setContentTypeHeader("application/json");
  }
  if (!client->connected()) client->connect(host, httpsPort);

  if (!scanCard()) return;

  if (isManagementCard()) {
    managementMode();
    return;
  }

  beep(1);

  // All data variables are local — no need for globals
  String blockData[TOTAL_BLOCKS];
  if (!readAllBlocks(blockData)) {
    rfidReset();
    lcd.clear();
    lcd.print(F("Read Error"));
    lcd.setCursor(0, 1); lcd.print(F("Try Again"));
    delay(long_delay);
    scanshown = false;
    return;
  }

  const String& student_id = blockData[0];  // block 4
  const String& name       = blockData[1];  // block 5
  // blockData[2] = last name (block 6) — included in values string below
  const String& dept       = blockData[3];  // block 8
  const String& year       = blockData[4];  // block 9

  // Build JSON payload — kept as local strings, no globals needed
  String values = "\"" + student_id;
  for (int i = 1; i < (int)TOTAL_BLOCKS; i++) values += "," + blockData[i];
  values += "\"";

  String payload = String(F("{\"command\": \"append_row\", \"sheet_name\": \""))
                   + year + "-" + dept
                   + F("\", \"values\": ") + values + "}";

  rfidReset();

  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(F("Publishing..."));
  lcd.setCursor(0, 1); lcd.print(F("Please Wait..."));

  Serial.println(F("Publishing data..."));
  Serial.println(payload);

  if (client->POST(url, host, payload)) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(name.substring(0, 10) + ": " + student_id.substring(0, 4));
    lcd.setCursor(0, 1); lcd.print(F("Logged"));
    beep(2);
  } else {
    Serial.println(F("POST failed"));
    lcd.clear();
    lcd.print(F("Failed."));
    lcd.setCursor(0, 1); lcd.print(F("Try Again"));
    beep(3);
  }

  delay(long_delay);
  scanshown = false;
}