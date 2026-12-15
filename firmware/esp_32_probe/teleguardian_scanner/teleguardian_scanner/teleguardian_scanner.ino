
#include <WiFi.h>
#include "ping/ping_sock.h"
#include "lwip/inet.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <WiFiClientSecure.h>

// =================================================
// TELEGUARDIAN - ESP32 DIAGNOSTIC PROBE
// ESP32 Arduino Core 3.3.11
//
// Metrics:
// RSSI, RSSI Variance, Gateway Ping,
// ICMP Packet Loss, Internet Throughput
//
// Features:
// Multiple Room Diagnostics
// Technician YES/NO Session Control
// =================================================

// Wi-Fi credentials
const char* WIFI_SSID = "Cyber.103.G";
const char* WIFI_PASSWORD = "Panasonic54321";

// Measurement settings
const int RSSI_SAMPLES = 20;
const int PING_COUNT = 10;
const uint32_t DOWNLOAD_BYTES = 2000000;

// Current room
String ROOM_NAME = "ROOM_UNSPECIFIED";

// Room counter
uint32_t roomCounter = 0;

// Ping variables
SemaphoreHandle_t pingSemaphore = NULL;

volatile uint32_t successfulPings = 0;
volatile uint32_t totalPingTime = 0;

uint32_t transmittedPings = 0;
uint32_t receivedPings = 0;

// =================================================
// SERIAL INPUT HANDLER
// Accepts Newline or 1.5-second inactivity
// =================================================

String readSerialInput(const char* prompt) {

  Serial.println();
  Serial.println(prompt);

  String input = "";
  unsigned long lastCharacterTime = 0;

  const unsigned long INPUT_TIMEOUT = 1500;

  bool inputComplete = false;

  while (!inputComplete) {

    while (Serial.available() > 0) {

      char incomingChar = Serial.read();

      if (incomingChar == '\r') {
        continue;
      }

      if (incomingChar == '\n') {
        inputComplete = true;
        break;
      }

      if (input.length() < 40) {

        input += incomingChar;

        Serial.write(incomingChar);

        lastCharacterTime = millis();
      }
    }

    if (input.length() > 0 &&
        millis() - lastCharacterTime >= INPUT_TIMEOUT) {

      inputComplete = true;
    }

    delay(10);
  }

  input.trim();

  Serial.println();

  return input;
}

// =================================================
// ROOM NAME INPUT
// =================================================

bool getRoomName() {

  while (true) {

    String input = readSerialInput(
      "Enter room name (e.g. Living Room, Bedroom, Kitchen):"
    );

    if (input.length() > 0) {

      ROOM_NAME = input;

      roomCounter++;

      Serial.println("-----------------------------------------");

      Serial.print("Room Number: ");
      Serial.println(roomCounter);

      Serial.print("Selected Room: ");
      Serial.println(ROOM_NAME);

      Serial.println("Room identification successful!");

      return true;
    }

    Serial.println("ERROR: Room name cannot be empty.");
  }
}

// =================================================
// ASK IF ANALYSIS IS COMPLETE
// =================================================

bool askContinue() {

  while (true) {

    String answer = readSerialInput(
      "Done with the analysis? Enter YES or NO:"
    );

    answer.toUpperCase();

    if (answer == "YES" || answer == "Y") {

      Serial.println();
      Serial.println("Technician confirmed: YES");

      return false;
    }

    if (answer == "NO" || answer == "N") {

      Serial.println();
      Serial.println("Technician confirmed: NO");

      return true;
    }

    Serial.println("Invalid input. Please enter YES or NO.");
  }
}

// =================================================
// PING CALLBACKS
// =================================================

void onPingSuccess(esp_ping_handle_t handle, void* args) {

  uint32_t elapsed = 0;

  esp_ping_get_profile(
    handle,
    ESP_PING_PROF_TIMEGAP,
    &elapsed,
    sizeof(elapsed)
  );

  successfulPings++;
  totalPingTime += elapsed;
}

void onPingTimeout(esp_ping_handle_t handle, void* args) {
  // No reply received.
}

void onPingEnd(esp_ping_handle_t handle, void* args) {

  esp_ping_get_profile(
    handle,
    ESP_PING_PROF_REQUEST,
    &transmittedPings,
    sizeof(transmittedPings)
  );

  esp_ping_get_profile(
    handle,
    ESP_PING_PROF_REPLY,
    &receivedPings,
    sizeof(receivedPings)
  );

  xSemaphoreGive(pingSemaphore);
}

// =================================================
// WIFI CONNECTION
// =================================================

bool connectWiFi() {

  Serial.println();
  Serial.println("========== WIFI CONNECTION ==========");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);

  Serial.print("Connecting to: ");
  Serial.println(WIFI_SSID);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startTime = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startTime < 30000) {

    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("\nERROR: Wi-Fi connection failed.");

    return false;
  }

  Serial.println("\nWi-Fi connected!");

  Serial.print("SSID: ");
  Serial.println(WiFi.SSID());

  Serial.print("ESP32 IP: ");
  Serial.println(WiFi.localIP());

  Serial.print("Gateway IP: ");
  Serial.println(WiFi.gatewayIP());

  Serial.print("Wi-Fi Channel: ");
  Serial.println(WiFi.channel());

  Serial.print("Access Point BSSID: ");
  Serial.println(WiFi.BSSIDstr());

  return true;
}

// =================================================
// RSSI AND VARIANCE
// =================================================

void measureRSSI() {

  Serial.println();
  Serial.println("========== RSSI ANALYSIS ==========");

  float rssiValues[RSSI_SAMPLES];

  float totalRSSI = 0;

  for (int i = 0; i < RSSI_SAMPLES; i++) {

    if (WiFi.status() != WL_CONNECTED) {

      Serial.println("Wi-Fi disconnected during RSSI test.");

      return;
    }

    rssiValues[i] = WiFi.RSSI();

    totalRSSI += rssiValues[i];

    delay(1000);
  }

  float averageRSSI = totalRSSI / RSSI_SAMPLES;

  float varianceSum = 0;

  for (int i = 0; i < RSSI_SAMPLES; i++) {

    float difference = rssiValues[i] - averageRSSI;

    varianceSum += difference * difference;
  }

  float variance = varianceSum / RSSI_SAMPLES;

  Serial.print("Average RSSI: ");
  Serial.print(averageRSSI, 2);
  Serial.println(" dBm");

  Serial.print("RSSI Variance: ");
  Serial.print(variance, 2);
  Serial.println(" dBm^2");

  Serial.print("Signal Quality: ");

  if (averageRSSI >= -50) {
    Serial.println("EXCELLENT");
  }
  else if (averageRSSI >= -60) {
    Serial.println("GOOD");
  }
  else if (averageRSSI >= -67) {
    Serial.println("FAIR");
  }
  else if (averageRSSI >= -75) {
    Serial.println("WEAK");
  }
  else {
    Serial.println("VERY WEAK");
  }

  Serial.print("Signal Stability: ");

  if (variance < 4) {
    Serial.println("STABLE");
  }
  else if (variance < 16) {
    Serial.println("MODERATELY STABLE");
  }
  else {
    Serial.println("UNSTABLE");
  }
}

// =================================================
// GATEWAY PING AND ICMP PACKET LOSS
// =================================================

void measureGatewayPing() {

  Serial.println();
  Serial.println("========== GATEWAY PING ==========");

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("ERROR: Wi-Fi disconnected.");

    return;
  }

  IPAddress gateway = WiFi.gatewayIP();

  ip_addr_t targetAddress;

  String gatewayString = gateway.toString();

  if (!ipaddr_aton(gatewayString.c_str(), &targetAddress)) {

    Serial.println("ERROR: Invalid gateway address.");

    return;
  }

  successfulPings = 0;
  totalPingTime = 0;

  transmittedPings = 0;
  receivedPings = 0;

  while (xSemaphoreTake(pingSemaphore, 0) == pdTRUE) {
    // Clear previous semaphore signal.
  }

  esp_ping_config_t pingConfig = ESP_PING_DEFAULT_CONFIG();

  pingConfig.target_addr = targetAddress;
  pingConfig.count = PING_COUNT;
  pingConfig.interval_ms = 500;
  pingConfig.timeout_ms = 1000;

  esp_ping_callbacks_t callbacks = {};

  callbacks.on_ping_success = onPingSuccess;
  callbacks.on_ping_timeout = onPingTimeout;
  callbacks.on_ping_end = onPingEnd;

  esp_ping_handle_t pingHandle = NULL;

  esp_err_t result = esp_ping_new_session(
    &pingConfig,
    &callbacks,
    &pingHandle
  );

  if (result != ESP_OK) {

    Serial.println("ERROR: Could not create ping session.");

    return;
  }

  Serial.print("Testing gateway: ");
  Serial.println(gateway);

  result = esp_ping_start(pingHandle);

  if (result != ESP_OK) {

    Serial.println("ERROR: Could not start ping.");

    esp_ping_delete_session(pingHandle);

    return;
  }

  if (xSemaphoreTake(
        pingSemaphore,
        pdMS_TO_TICKS(15000)
      ) != pdTRUE) {

    Serial.println("ERROR: Ping test timed out.");

    esp_ping_stop(pingHandle);

    esp_ping_delete_session(pingHandle);

    return;
  }

  esp_ping_delete_session(pingHandle);

  Serial.print("Packets Sent: ");
  Serial.println(transmittedPings);

  Serial.print("Packets Received: ");
  Serial.println(receivedPings);

  uint32_t lostPackets = 0;

  if (transmittedPings > receivedPings) {

    lostPackets = transmittedPings - receivedPings;
  }

  float packetLoss = 0;

  if (transmittedPings > 0) {

    packetLoss =
      (lostPackets * 100.0) / transmittedPings;
  }

  Serial.print("ICMP Packet Loss: ");
  Serial.print(packetLoss, 2);
  Serial.println("%");

  if (receivedPings > 0) {

    float averageReplyTime =
      (float)totalPingTime / receivedPings;

    Serial.print("Average Gateway Reply Time: ");
    Serial.print(averageReplyTime, 2);
    Serial.println(" ms");
  }
  else {

    Serial.println("Gateway Reply Time: N/A");
  }
}

// =================================================
// INTERNET DOWNLOAD THROUGHPUT
// =================================================

void measureInternetThroughput() {

  Serial.println();
  Serial.println("========== INTERNET THROUGHPUT ==========");

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("ERROR: Wi-Fi disconnected.");

    return;
  }

  const char* host = "speed.cloudflare.com";

  const char* path = "/__down?bytes=2000000";

  WiFiClientSecure client;

  // Temporary diagnostic setting.
  // Certificate verification is required
  // for final deployment.

  client.setInsecure();

  client.setTimeout(1000);

  Serial.println("Connecting to speed test server...");

  if (!client.connect(host, 443)) {

    Serial.println("ERROR: Speed test server connection failed.");

    client.stop();

    return;
  }

  client.print(String("GET ") + path + " HTTP/1.1\r\n");

  client.print(String("Host: ") + host + "\r\n");

  client.print("User-Agent: TeleGuardian-ESP32\r\n");

  client.print("Accept: */*\r\n");

  client.print("Connection: close\r\n\r\n");

  String statusLine = client.readStringUntil('\n');

  statusLine.trim();

  Serial.print("Server Response: ");
  Serial.println(statusLine);

  if (statusLine.indexOf("200") == -1) {

    Serial.println("ERROR: Server returned an unsuccessful response.");

    client.stop();

    return;
  }

  int contentLength = -1;

  unsigned long headerStart = millis();

  while (client.connected() &&
         millis() - headerStart < 10000) {

    String header = client.readStringUntil('\n');

    header.trim();

    if (header.length() == 0) {
      break;
    }

    String lowerHeader = header;

    lowerHeader.toLowerCase();

    if (lowerHeader.startsWith("content-length:")) {

      contentLength = lowerHeader.substring(15).toInt();
    }
  }

  if (contentLength <= 0) {

    Serial.println("ERROR: Content-Length unavailable.");

    client.stop();

    return;
  }

  uint32_t targetBytes = min(
    (uint32_t)contentLength,
    DOWNLOAD_BYTES
  );

  uint32_t downloadedBytes = 0;

  uint8_t buffer[1024];

  unsigned long startTime = millis();

  unsigned long lastDataTime = millis();

  while (downloadedBytes < targetBytes &&
         millis() - startTime < 20000) {

    int availableBytes = client.available();

    if (availableBytes > 0) {

      size_t bytesToRead = min(
        (size_t)availableBytes,
        sizeof(buffer)
      );

      int received = client.read(buffer, bytesToRead);

      if (received > 0) {

        downloadedBytes += received;

        lastDataTime = millis();
      }
    }
    else {

      if (!client.connected() &&
          client.available() == 0) {

        break;
      }

      if (millis() - lastDataTime > 5000) {

        break;
      }

      delay(1);
    }
  }

  unsigned long elapsed = millis() - startTime;

  client.stop();

  Serial.print("Downloaded Bytes: ");
  Serial.println(downloadedBytes);

  Serial.print("Download Duration: ");
  Serial.print(elapsed);
  Serial.println(" ms");

  if (downloadedBytes == 0 || elapsed == 0) {

    Serial.println("Internet Throughput: N/A");

    return;
  }

  float throughputMbps =
    (downloadedBytes * 8.0) / (elapsed * 1000.0);

  Serial.print("Internet Download Throughput: ");
  Serial.print(throughputMbps, 2);
  Serial.println(" Mbps");

  if (downloadedBytes < targetBytes) {

    Serial.println("WARNING: Partial download. Result may be unreliable.");
  }
  else {

    Serial.println("Download test completed.");
  }
}

// =================================================
// RUN ONE ROOM DIAGNOSTIC
// =================================================

void runRoomDiagnostics() {

  Serial.println();
  Serial.println("=========================================");
  Serial.print("STARTING ROOM ANALYSIS: ");
  Serial.println(ROOM_NAME);
  Serial.println("=========================================");

  Serial.print("Room Number: ");
  Serial.println(roomCounter);

  Serial.print("Room Name: ");
  Serial.println(ROOM_NAME);

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("Wi-Fi disconnected. Reconnecting...");

    if (!connectWiFi()) {

      Serial.println("Room analysis could not continue.");

      return;
    }
  }

  Serial.println();
  Serial.println("========== MEASUREMENT RECORD ==========");

  Serial.print("Room Name: ");
  Serial.println(ROOM_NAME);

  Serial.print("Connected Wi-Fi: ");
  Serial.println(WiFi.SSID());

  measureRSSI();

  measureGatewayPing();

  measureInternetThroughput();

  Serial.println();
  Serial.println("=========================================");
  Serial.print("ROOM: ");
  Serial.println(ROOM_NAME);
  Serial.println("DIAGNOSTIC COMPLETE");
  Serial.println("=========================================");
}

// =================================================
// SETUP
// =================================================

void setup() {

  Serial.begin(115200);

  delay(1500);

  Serial.println();
  Serial.println("======================================");
  Serial.println("       TELEGUARDIAN DIAGNOSTIC");
  Serial.println("       MULTIPLE ROOM MODE");
  Serial.println("======================================");

  pingSemaphore = xSemaphoreCreateBinary();

  if (pingSemaphore == NULL) {

    Serial.println("ERROR: Semaphore creation failed.");

    return;
  }

  // Connect Wi-Fi once at startup
  if (!connectWiFi()) {

    Serial.println("Diagnostic stopped: Wi-Fi unavailable.");

    return;
  }

  // Multiple room diagnostic session
  while (true) {

    // Ask technician for room name
    getRoomName();

    // Run room measurements
    runRoomDiagnostics();

    // Ask if all room analysis is complete
    bool continueAnalysis = askContinue();

    if (!continueAnalysis) {

      Serial.println();
      Serial.println("======================================");
      Serial.println("TELEGUARDIAN SESSION COMPLETED");
      Serial.print("Total Rooms Entered: ");
      Serial.println(roomCounter);
      Serial.println("No more room input required.");
      Serial.println("You may safely stop the device.");
      Serial.println("======================================");

      break;
    }

    Serial.println();
    Serial.println("Preparing next room analysis...");
  }
}

// =================================================
// MAIN LOOP
// =================================================

void loop() {

  // Session finished: remain idle.
  delay(1000);
}
