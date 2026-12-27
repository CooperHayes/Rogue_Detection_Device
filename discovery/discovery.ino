#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <Arduino.h>
#include "Arp_discovery.h"
#include "backend_client.h"
#include "subnet_scanner.h"
#include "secrets.h"
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include "caddy_ca.h"
#include <WiFi.h>
#include <ArduinoJson.h>



DiscoveredDevice DiscoveredDevices[MAX_DISCOVERED_DEVICES];

int discoveredDevicesCount = 0;

QueueHandle_t arpResultQueue = nullptr;
QueueHandle_t arpLookupQueue = nullptr;

String accessToken = "";
unsigned long tokenReceivedAt = 0;
unsigned long tokenLifetimeMs = 0;
bool clockReady = false;


bool synchronizeClock() {

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Cannot sync time: WiFi disconnected.");
        return false;
    }

    // Configure NTP time synchronization in UTC.
    configTime(0, 0, "pool.ntp.org", "time.google.com");

    struct tm timeInfo;

    // Wait up to 10 seconds for a valid clock.
    if (!getLocalTime(&timeInfo, 10000)) {
        Serial.println("Clock synchronization failed.");
        return false;
    }

    // Check that the obtained time is plausible.
    if (timeInfo.tm_year + 1900 < 2025) {
        Serial.println("System clock is incorrect.");
        return false;
    }

    Serial.println("Clock synchronized successfully!");
    return true;
}

bool getAccessToken() {

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi not connected.");
        return false;
    }

    NetworkClientSecure client;
    client.setCACert(CADDY_ROOT_CA);

    HTTPClient https;

    if (!https.begin(
            client,
            "https://192.168.0.80/auth/token"
        )) {
        Serial.println("HTTPS initialization failed.");
        return false;
    }

    // Set the client credentials using HTTP Basic authentication.
    https.setAuthorization(
        OAUTH_CLIENT_ID,
        OAUTH_CLIENT_SECRET
    );

    // Send the token request.
    int responseCode = https.POST("");

    Serial.printf("Token response: %d\n", responseCode);

    if (responseCode != 200) {
        Serial.println("Failed to obtain access token.");
        https.end();
        return false;
    }

    // Read the JSON response.
    String response = https.getString();

    https.end();

    JsonDocument doc;

    DeserializationError error =
        deserializeJson(doc, response);

    if (error) {
        Serial.println("Failed to parse token JSON.");
        return false;
    }

    String newToken = doc["access_token"].as<String>();
    unsigned long expiresIn =
        doc["expires_in"].as<unsigned long>();

    if (newToken.isEmpty() || expiresIn <= 30) {
        Serial.println("Invalid token response.");
        return false;
    }

    // Store the access token and its usable lifetime.
    accessToken = newToken;
    tokenReceivedAt = millis();
    tokenLifetimeMs = (expiresIn - 30UL) * 1000UL;

    Serial.println("Access token obtained successfully!");

    return true;
}



void setup() {
    Serial.begin(115200);
    delay(10000);

    setupWiFi();
    
    if (WiFi.status() == WL_CONNECTED) {
        clockReady = synchronizeClock();

        if (clockReady) {
            if (getAccessToken()) {
                Serial.println("ESP32 OAuth authentication successful.");
            } 
            else{
                Serial.println("ESP32 OAuth authentication failed.");
            }
        }
    }
    
    else {
        Serial.println("WiFi connection failed.");
    }
    

    arpResultQueue = xQueueCreate(1 , sizeof(bool));
    if(arpResultQueue == nullptr){
        Serial.println("Failed to create ARP result queue");
        return;
    }

    arpLookupQueue = xQueueCreate(1 , sizeof(ArpLookupResult));
    if(arpLookupQueue == nullptr){
        Serial.println("Failed to create ARP lookup queue");
        return;
    }


    startSubnetScan();


}

void loop() {
    processArpResult();
    processLookupResult();
    processSubnetScan();
    processContinuousScan();
    delay(100);
}