#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "iot_common.h"
#include "iot_display.h"
#include "iot_network.h"

// Activity 5: client-server classroom poll over HTTP.
//
// Your ESP32 is the CLIENT. The instructor's laptop runs the SERVER.
//   1. GET  SERVER_BASE_URL/api/question            -> the current question (plain text)
//   2. POST SERVER_BASE_URL/api/answer  (JSON body)  -> {"team":"T07","value":42}
// The server answers with an HTTP status code: 200 OK, 400 Bad Request, 404 Not Found...
//
// Every layer of the TCP/IP model is at work here:
//   Application: HTTP (HTTPClient)    Transport: TCP (port 8080)
//   Internet:    IP (192.168.x.x)     Link: Wi-Fi (802.11)

bool wifiOk = false;
String question = "(no question yet)";

// Read the potentiometer and return 0..100 (percent).
int readPercent() {
  // TODO 3: Read IoTPins::POT_ADC with analogRead() (0..4095), convert it to 0..100
  //         with map(), and keep it inside 0..100 with constrain().
  int raw = analogRead(IoTPins::POT_ADC);
  int percent = map(raw, 0, 4095, 0, 100);
  percent = constrain(percent, 0, 100);

  return percent;
}

// Ask the server for the current question. Returns the HTTP status code.
int fetchQuestion() {
  HTTPClient http;
  String url = String(SERVER_BASE_URL) + "/api/question";
  http.begin(url);
  int code = http.GET();
  if (code == HTTP_CODE_OK) {
    question = http.getString();
  }
  http.end();
  return code;
}

// Send our answer to the server. Returns the HTTP status code (negative = no connection).
int submitAnswer(int percent) {
  HTTPClient http;
  String url = String(SERVER_BASE_URL) + "/api/answer";
  String body = String("{\"team\":\"") + TEAM_ID + "\",\"value\":" + String(percent) + "}";

  // TODO 4: Open the connection to url with http.begin(), and tell the server the body is JSON:
  //         http.addHeader("Content-Type", "application/json");
  http.begin(url);
  http.addHeader("Content-Type", "application/json");

  // TODO 5: Send the request with http.POST(body) and keep the status code it returns.
  int code = http.POST(body);

  Serial.print("POST "); Serial.print(url); Serial.print("  "); Serial.println(body);
  if (code > 0) {
    Serial.print("Server replied: "); Serial.println(http.getString());
  }
  http.end();
  return code;
}

void setup() {
  iotStartSerial("Activity 5: Client-server poll over HTTP");
  iotInitSPI();
  iotInitDisplay();

  // TODO 1: Configure the potentiometer (IoTPins::POT_ADC) as INPUT and
  //         Button 1 (IoTPins::BUTTON_1) as INPUT_PULLUP.
  pinMode(IoTPins::POT_ADC, INPUT);
  pinMode(IoTPins::BUTTON_1, INPUT_PULLUP);

  iotDisplayLines("Activity 5", "Joining WiFi...", WIFI_SSID);

  // TODO 2: Connect to Wi-Fi with iotConnectWiFi() and store the result in wifiOk.
  //         The Serial Monitor prints the IP address the network gave you.
  wifiOk = iotConnectWiFi();

  if (wifiOk) {
    int qcode = fetchQuestion();
    Serial.print("GET /api/question -> "); Serial.println(qcode);
    Serial.print("Question: "); Serial.println(question);
  }
}

void loop() {
  static uint32_t lastDraw = 0;
  static bool lastButton = HIGH;
  static String status = "Press BTN1 to send";

  int percent = readPercent();

  // Button 1 reads LOW when pressed (INPUT_PULLUP). Act on the press, not the hold.
  bool button = digitalRead(IoTPins::BUTTON_1);
  if (lastButton == HIGH && button == LOW) {
    if (!wifiOk) {
      status = "No WiFi: check secrets";
    } else {
      int code = submitAnswer(percent);

      // TODO 6: Check the status code.
      //   200 (HTTP_CODE_OK): print "Submission successful." and set status = "Sent " + String(percent) + "% OK"
      //   anything else:      print "Submission failed. HTTP status code: <code>"
      //                       and set status = "Failed: " + String(code)
      //   (A negative code means the ESP32 never reached the server: Wi-Fi, address or port.)
      if (code == HTTP_CODE_OK) {
        Serial.println("Submission successful.");
        status = "Sent " + String(percent) + "% OK";
      } else {
        Serial.print("Submission failed. HTTP status code: ");
        Serial.println(code);
        status = "Failed: " + String(code);
      }

    }
    delay(30);  // crude debounce
  }
  lastButton = button;

  if (iotEvery(150, lastDraw)) {
    iotDisplayLines(question.substring(0, 21),
                    "Answer: " + String(percent) + "%",
                    "Team " + String(TEAM_ID) + (wifiOk ? "  WiFi OK" : "  no WiFi"),
                    status);
  }

  // EXTENSION (optional): measure the round-trip time of each request.
  // Record millis() just before http.POST() and right after it, print the difference,
  // and submit several times. How much does it vary, and why?
}
