#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ================== SETTINGS ==================
const char* ssid     = "";
const char* password = "";

String baseURL = ""; //input local UPS menu here

LiquidCrystal_I2C lcd(0x27, 16, 4);

#define JOY_Y       35
#define JOY_X       34     // Left/Right axis
#define JOY_BUTTON  32

// Page system
enum Page { PAGE_STATUS, PAGE_ENERGY };
Page currentPage = PAGE_STATUS;

String pageTitle[2] = {"UPS Status", "Energy Report"};

int menuIndex = 0;
int menuSize  = 0;
String menuItems[20];

void setup() {
  Serial.begin(115200);
  pinMode(JOY_BUTTON, INPUT_PULLUP);
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();

  // Scan networks
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  delay(1000);

  lcd.clear();
  lcd.print("Scanning...");
  Serial.println("Scanning networks:");

  int n = WiFi.scanNetworks();
  if (n == 0) {
    Serial.println("No networks found");
    lcd.clear();
    lcd.print("No networks!");
  } else {
    for (int i = 0; i < n; i++) {
      Serial.printf("%d: %s  RSSI: %d\n", i + 1, WiFi.SSID(i).c_str(), WiFi.RSSI(i));
    }
  }
  delay(3000);

  if (connectWiFi()) {
    fetchAllData();
    displayItem();
  } else {
    lcd.clear();
    lcd.print("WiFi Error");
    while (true);
  }
}

unsigned long lastFetch = 0;
unsigned long buttonPressTime = 0;

void loop() {
  // Auto refresh every 30 seconds
  if (millis() - lastFetch > 30000) {
    fetchAllData();
    lastFetch = millis();
  }

  int yValue = analogRead(JOY_Y);
  int xValue = analogRead(JOY_X);

  // Up / Down - Scroll items
  if (yValue < 800) {           
    menuIndex--;
    if (menuIndex < 0) menuIndex = menuSize - 1;
    displayItem();
    delay(200);
  }
  else if (yValue > 3200) {     
    menuIndex++;
    if (menuIndex >= menuSize) menuIndex = 0;
    displayItem();
    delay(200);
  }

  // Left / Right - Change Page
  if (xValue < 800) {           // Left
    currentPage = (currentPage == PAGE_STATUS) ? PAGE_ENERGY : PAGE_STATUS;
    menuIndex = 0;
    fetchAllData();
    delay(300);
  }
  else if (xValue > 3200) {     // Right
    currentPage = (currentPage == PAGE_STATUS) ? PAGE_ENERGY : PAGE_STATUS;
    menuIndex = 0;
    fetchAllData();
    delay(300);
  }

  // Button handling (Long press = show selected)
  if (digitalRead(JOY_BUTTON) == LOW) {
    if (buttonPressTime == 0) buttonPressTime = millis();

    if (millis() - buttonPressTime > 800) {
      lcd.clear();
      //lcd.print("Selected:");
      lcd.setCursor(0,1);
      lcd.print(menuItems[menuIndex]);
      Serial.printf("Selected: %s\n", menuItems[menuIndex].c_str());
      delay(2000);
      displayItem();
      buttonPressTime = 0;
    }
  } else {
    buttonPressTime = 0;
  }
}

// ================== WIFI ==================
bool connectWiFi() {
  WiFi.begin(ssid, password);
  lcd.clear(); 
  lcd.print("Connecting...");
  Serial.println("Connecting to WiFi...");

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(500);
    lcd.setCursor(0, 1); 
    lcd.print("Status: "); 
    lcd.print(WiFi.status());
  }

  if (WiFi.status() == WL_CONNECTED) {
    lcd.clear(); 
    lcd.print("Connected!");
    lcd.setCursor(0, 1); 
    lcd.print(WiFi.localIP());
    Serial.print("Connected! My IP: ");
    Serial.println(WiFi.localIP());
    WiFi.setSleep(false);
    lcd.clear(); 
    lcd.setCursor(0, 1);  lcd.print("/\\_/\\");;
    lcd.setCursor(0, 2);  lcd.print("( o.o )");
    lcd.setCursor(0, 3);  lcd.print(" > ^ <");

    // /\_/\  
    //( o.o ) 
    // > ^ <
    delay(6000);
    return true;
  }

  lcd.clear(); 
  lcd.print("WiFi Failed");
  lcd.setCursor(0, 1);
  lcd.print("Code:"); 
  lcd.print(WiFi.status());
  Serial.print("WiFi failed. Status: ");
  Serial.println(WiFi.status());
  delay(5000);
  return false;
}

// ================== FETCH ==================
void fetchAllData() {
  lcd.clear();
  lcd.print(currentPage == PAGE_STATUS ? "Fetching Status" : "Fetching Energy");

  if (currentPage == PAGE_STATUS) {
    fetchStatus();
  } else {
    fetchEnergy();
  }
}

void fetchStatus() {
  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(12000);

  HTTPClient https;
  https.begin(client, baseURL + "/status");
  int httpCode = https.GET();

  if (httpCode == 200) {
    parseUPSData(https.getString());
  } else {
    Serial.printf("Status failed: %d\n", httpCode);
  }
  https.end();
}

void fetchEnergy() {
  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(12000);

  HTTPClient https;
  https.begin(client, baseURL + "/energyreporting");
  int httpCode = https.GET();

  if (httpCode == 200) {
    parseEnergyData(https.getString());
  } else {
    Serial.printf("Energy failed: %d\n", httpCode);
  }
  https.end();
}

// ================== PARSERS ==================
void parseUPSData(String html) {
  menuSize = 0;
  menuItems[menuSize++] = "Status: " + extractValue(html, "Device Status", "On Line");
  menuItems[menuSize++] = "Load: " + extractValue(html, "UPS Load", "0") + "%";
  menuItems[menuSize++] = "Runtime: " + extractValue(html, "Runtime Remaining", "0") + "min";
  menuItems[menuSize++] = "Battery: " + extractValue(html, "Battery Charge", "100") + "%";
  menuItems[menuSize++] = "Input: " + extractValue(html, "Input Voltage", "120") + "V";
  menuItems[menuSize++] = "BattV: " + extractValue(html, "Battery Voltage", "27.4") + "V";
}

void parseEnergyData(String html) {
  menuSize = 0;
  
  String energy = extractEnergyValue(html, "Energy", "0.00");
  String cost   = extractEnergyValue(html, "Cost", "$0.00");
  String co2    = extractEnergyValue(html, "CO2", "0.00");

  menuItems[menuSize++] = "Energy: " + energy + " kWh";
  menuItems[menuSize++] = "Cost: " + cost;
  menuItems[menuSize++] = "CO2: " + co2 + " lb";

  Serial.println("=== Energy Parsed Successfully ===");
  Serial.println(menuItems[0]);
  Serial.println(menuItems[1]);
  Serial.println(menuItems[2]);
}

// ================== EXTRACTORS ==================
String extractValue(String html, String label, String fallback) {
  int pos = html.indexOf(label);
  if (pos == -1) return fallback;

  String chunk = html.substring(pos, pos + 180);
  int valStart = chunk.indexOf("value_");
  if (valStart == -1) return fallback;

  valStart = chunk.indexOf('>', valStart) + 1;
  int valEnd = chunk.indexOf('<', valStart);
  
  if (valStart > 0 && valEnd > valStart) {
    String val = chunk.substring(valStart, valEnd);
    val.trim();
    return val;
  }
  return fallback;
}

String extractEnergyValue(String html, String section, String fallback) {
  int pos = html.indexOf(section);
  if (pos == -1) return fallback;

  String chunk = html.substring(pos, pos + 300);
  int valPos = chunk.indexOf("pcbeenergytextvalue");
  if (valPos == -1) return fallback;

  valPos = chunk.indexOf('>', valPos) + 1;
  int endPos = chunk.indexOf('<', valPos);

  if (valPos > 0 && endPos > valPos) {
    String value = chunk.substring(valPos, endPos);
    value.trim();
    value.replace("&nbsp;", "");
    return value;
  }
  return fallback;
}

// ================== DISPLAY ==================
void displayItem() {
  lcd.clear(); 
  lcd.setCursor(0, 0); 
  lcd.print(pageTitle[currentPage]);
  lcd.setCursor(0, 1); 
  if (menuSize > 0) {
    lcd.print(menuItems[menuIndex]);
  } else {
    lcd.print("No Data");
  }
}