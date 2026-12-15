
#include <WiFi.h>
#include <ESPping.h>
#include <WiFiClientSecure.h>
#include <math.h>

/*
  TELEGUARDIAN - ESP32 DIAGNOSTIC PROBE
  ESP32-WROOM-32U
  Arduino ESP32 Core 3.3.11

  Serial-only logging.
  microSD disabled.

  Raw CSV columns:
  spot,rssi,rssi_variance,latency_ms,packet_loss_pct,throughput_mbps

  Throughput is measured ONCE per spot batch.
  Its batch-level value is repeated in valid rows.
*/

// =====================================
// WIFI CREDENTIALS
// =====================================

const char* WIFI_SSID = "Multi-Sohail@03312025872";
const char* WIFI_PASSWORD = "pakistanarmy786";

// =====================================
// MEASUREMENT SETTINGS
// =====================================

// RSSI: 10 samples, 200 ms apart
const int RSSI_SAMPLE_COUNT = 10;
const int RSSI_INTERVAL_MS = 200;

// Gateway ping: 10 attempts
const int PING_COUNT = 10;
const int PING_INTERVAL_MS = 100;

// Throughput: once per spot batch
const bool ENABLE_THROUGHPUT_TEST = true;
const uint32_t THROUGHPUT_BYTES = 2000000;
const uint32_t THROUGHPUT_TIMEOUT_MS = 20000;

// Number of readings
const int EXPERIMENT_READINGS = 30;
const int SURVEY_READINGS = 5;
const int MAX_READINGS = 30;

// =====================================
// GLOBAL VARIABLES
// =====================================

String currentSpot;

struct Reading {
  float rssi;
  float variance;
  float latency;
  float packetLoss;
  bool valid;
};

Reading readings[MAX_READINGS];

// =====================================
// SERIAL INPUT
// =====================================

String readLine() {
  String input = "";

  while (true) {
    while (Serial.available()) {
      char c = Serial.read();

      if (c == '\r') continue;

      if (c == '\n') {
        input.trim();
        return input;
      }

      input += c;
    }

    delay(10);
  }
}

String readNonEmpty(const char* message) {
  while (true) {
    Serial.println(message);

    String input = readLine();

    if (input.length() > 0) {
      return input;
    }

    Serial.println("Input cannot be empty.");
  }
}

bool askYesNo(const char* message) {
  while (true) {
    Serial.println(message);

    String answer = readLine();
    answer.toLowerCase();

    if (answer == "yes" || answer == "y") return true;
    if (answer == "no" || answer == "n") return false;

    Serial.println("Enter YES or NO.");
  }
}

// =====================================
// WIFI CONNECTION
// =====================================

bool connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.println("Connecting to Wi-Fi...");

  uint32_t startTime = millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - startTime < 30000
  ) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("ERROR: Wi-Fi connection failed.");
    return false;
  }

  Serial.println("Wi-Fi connected.");
  Serial.print("Gateway IP: ");
  Serial.println(WiFi.gatewayIP());

  Serial.print("Wi-Fi channel: ");
  Serial.println(WiFi.channel());

  return true;
}

// =====================================
// RSSI MEASUREMENT
// =====================================

bool measureRSSI(float &meanRSSI, float &varianceRSSI) {
  if (WiFi.status() != WL_CONNECTED) return false;

  float samples[RSSI_SAMPLE_COUNT];
  float sum = 0;

  for (int i = 0; i < RSSI_SAMPLE_COUNT; i++) {
    if (WiFi.status() != WL_CONNECTED) return false;

    samples[i] = WiFi.RSSI();
    sum += samples[i];

    delay(RSSI_INTERVAL_MS);
  }

  meanRSSI = sum / RSSI_SAMPLE_COUNT;

  float squaredDifference = 0;

  for (int i = 0; i < RSSI_SAMPLE_COUNT; i++) {
    float difference = samples[i] - meanRSSI;
    squaredDifference += difference * difference;
  }

  // Population variance
  varianceRSSI = squaredDifference / RSSI_SAMPLE_COUNT;

  return true;
}

// =====================================
// GATEWAY PING MEASUREMENT
// =====================================

bool measureGatewayPing(float &latency, float &packetLoss) {
  if (WiFi.status() != WL_CONNECTED) return false;

  IPAddress gateway = WiFi.gatewayIP();

  int successfulPings = 0;
  float totalLatency = 0;

  for (int i = 0; i < PING_COUNT; i++) {
    if (WiFi.status() != WL_CONNECTED) return false;

    bool success = Ping.ping(gateway, 1);

    if (success) {
      successfulPings++;
      totalLatency += Ping.averageTime();
    }

    if (i < PING_COUNT - 1) {
      delay(PING_INTERVAL_MS);
    }
  }

  packetLoss =
    ((float)(PING_COUNT - successfulPings) /
    PING_COUNT) * 100.0;

  if (successfulPings > 0) {
    latency = totalLatency / successfulPings;
  } else {
    latency = NAN;
  }

  return true;
}

// =====================================
// INTERNET THROUGHPUT
// =====================================

float measureThroughput() {
  if (
    !ENABLE_THROUGHPUT_TEST ||
    WiFi.status() != WL_CONNECTED
  ) {
    return NAN;
  }

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(5000);

  const char* host = "speed.cloudflare.com";

  String path =
    String("/__down?bytes=") + String(THROUGHPUT_BYTES);

  uint32_t startTime = millis();

  Serial.println("Running batch throughput test...");

  if (!client.connect(host, 443)) {
    Serial.println("Throughput connection failed.");
    client.stop();
    return NAN;
  }

  client.print(
    String("GET ") + path + " HTTP/1.1\r\n" +
    "Host: " + host + "\r\n" +
    "User-Agent: TeleGuardian-ESP32\r\n" +
    "Connection: close\r\n\r\n"
  );

  String status = client.readStringUntil('\n');

  if (
    !status.startsWith("HTTP/1.1 200") &&
    !status.startsWith("HTTP/1.0 200")
  ) {
    Serial.println("Invalid HTTP response.");
    client.stop();
    return NAN;
  }

  bool headersComplete = false;

  while (client.connected() || client.available()) {
    if (millis() - startTime > THROUGHPUT_TIMEOUT_MS) break;

    String line = client.readStringUntil('\n');

    if (line == "\r" || line.length() == 0) {
      headersComplete = true;
      break;
    }
  }

  if (!headersComplete) {
    Serial.println("HTTP headers incomplete.");
    client.stop();
    return NAN;
  }

  uint32_t downloadedBytes = 0;
  uint8_t buffer[1024];

  while (
    (client.connected() || client.available()) &&
    millis() - startTime < THROUGHPUT_TIMEOUT_MS &&
    downloadedBytes < THROUGHPUT_BYTES
  ) {
    int availableBytes = client.available();

    if (availableBytes > 0) {
      int bytesToRead = availableBytes;

      if (bytesToRead > sizeof(buffer)) {
        bytesToRead = sizeof(buffer);
      }

      int received = client.read(buffer, bytesToRead);

      if (received > 0) {
        downloadedBytes += received;
      }
    } else {
      delay(2);
    }
  }

  uint32_t duration = millis() - startTime;
  client.stop();

  if (downloadedBytes == 0 || duration == 0) {
    Serial.println("Throughput measurement unavailable.");
    return NAN;
  }

  float throughput =
    ((float)downloadedBytes * 8.0) /
    ((float)duration * 1000.0);

  Serial.print("Downloaded bytes: ");
  Serial.println(downloadedBytes);

  Serial.print("Download duration: ");
  Serial.print(duration);
  Serial.println(" ms");

  Serial.print("Batch throughput: ");
  Serial.print(throughput, 2);
  Serial.println(" Mbps");

  if (downloadedBytes < THROUGHPUT_BYTES) {
    Serial.println("WARNING: Partial download.");
  }

  return throughput;
}

// =====================================
// ONE DIAGNOSTIC READING
// =====================================

void runOneReading(int sampleNumber) {
  Reading &r = readings[sampleNumber - 1];

  r.rssi = NAN;
  r.variance = NAN;
  r.latency = NAN;
  r.packetLoss = NAN;
  r.valid = false;

  Serial.println();
  Serial.print("Collecting reading ");
  Serial.print(sampleNumber);
  Serial.print("/");
  Serial.println(EXPERIMENT_READINGS);

  bool rssiOK = measureRSSI(r.rssi, r.variance);

  bool pingOK = false;

  if (rssiOK && WiFi.status() == WL_CONNECTED) {
    pingOK = measureGatewayPing(r.latency, r.packetLoss);
  }

  if (rssiOK && pingOK) {
    r.valid = true;
    Serial.println("Reading collected.");
  } else {
    Serial.println("Invalid reading: not exported.");
  }
}

// =====================================
// PRINT CSV DATA
// =====================================

void printCSV(int totalReadings, float batchThroughput) {
  Serial.println();
  Serial.println("========== CSV DATA ==========");

  Serial.println(
    "spot,rssi,rssi_variance,latency_ms,packet_loss_pct,throughput_mbps"
  );

  int validRows = 0;

  for (int i = 0; i < totalReadings; i++) {
    Reading &r = readings[i];

    if (!r.valid) continue;

    Serial.print(currentSpot);
    Serial.print(",");

    Serial.print(r.rssi, 2);
    Serial.print(",");

    Serial.print(r.variance, 2);
    Serial.print(",");

    if (!isnan(r.latency)) {
      Serial.print(r.latency, 2);
    }

    Serial.print(",");

    Serial.print(r.packetLoss, 2);
    Serial.print(",");

    if (!isnan(batchThroughput)) {
      Serial.println(batchThroughput, 2);
    } else {
      Serial.println();
    }

    validRows++;
  }

  Serial.println("==============================");

  Serial.print("Valid readings exported: ");
  Serial.print(validRows);
  Serial.print("/");
  Serial.println(totalReadings);
}

// =====================================
// SETUP
// =====================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("==================================");
  Serial.println("TELEGUARDIAN DIAGNOSTIC PROBE");
  Serial.println("ESP32-WROOM-32U");
  Serial.println("Optimized measurement mode");
  Serial.println("Serial-only logging");
  Serial.println("==================================");

  if (
    String(WIFI_SSID) == "YOUR_WIFI_NAME" ||
    String(WIFI_PASSWORD) == "YOUR_WIFI_PASSWORD"
  ) {
    Serial.println("ERROR: Configure Wi-Fi credentials first.");

    while (true) delay(1000);
  }

  if (!connectWiFi()) {
    Serial.println("Restart after checking Wi-Fi.");

    while (true) delay(1000);
  }

  Serial.println();
  Serial.println("Probe ready.");
}

// =====================================
// MAIN LOOP
// =====================================

void loop() {
  currentSpot = readNonEmpty(
    "Enter room/spot name, then press Send:"
  );

  currentSpot.replace(",", "_");

  bool experimental = askYesNo(
    "Is this a labelled experiment? YES or NO:"
  );

  int totalReadings =
    experimental ? EXPERIMENT_READINGS : SURVEY_READINGS;

  Serial.println();
  Serial.print("Starting spot: ");
  Serial.println(currentSpot);

  Serial.print("Number of readings: ");
  Serial.println(totalReadings);

  uint32_t batchStartTime = millis();

  for (int i = 1; i <= totalReadings; i++) {
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("Wi-Fi disconnected. Reconnecting...");

      if (!connectWiFi()) {
        Serial.println("Spot stopped due to Wi-Fi failure.");
        break;
      }
    }

    runOneReading(i);
  }

  // One throughput measurement for the whole spot batch
  float batchThroughput = NAN;

  if (ENABLE_THROUGHPUT_TEST && WiFi.status() == WL_CONNECTED) {
    batchThroughput = measureThroughput();
  }

  printCSV(totalReadings, batchThroughput);

  uint32_t batchDuration = millis() - batchStartTime;

  Serial.println();
  Serial.println("========== BATCH SUMMARY ==========");

  Serial.print("Spot: ");
  Serial.println(currentSpot);

  Serial.print("Total batch time: ");
  Serial.print(batchDuration / 1000.0, 1);
  Serial.println(" seconds");

  Serial.print("Average time per requested reading: ");
  Serial.print(
    (float)batchDuration / totalReadings / 1000.0,
    1
  );
  Serial.println(" seconds");

  Serial.println("===================================");

  bool finished = askYesNo(
    "Done with analysis? YES to finish, NO for next spot:"
  );

  if (finished) {
    Serial.println("All diagnostics completed.");

    while (true) delay(1000);
  }

  Serial.println("Ready for next spot.");
}
