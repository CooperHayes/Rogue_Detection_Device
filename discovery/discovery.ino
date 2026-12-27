#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <Arduino.h>
#include "Arp_discovery.h"
#include "backend_client.h"
#include "subnet_scanner.h"

#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include "caddy_ca.h"



DiscoveredDevice DiscoveredDevices[MAX_DISCOVERED_DEVICES];

int discoveredDevicesCount = 0;

QueueHandle_t arpResultQueue = nullptr;
QueueHandle_t arpLookupQueue = nullptr;


bool testCaddyHttps() {

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi not connected.");
        return false;
    }

    // Synchronize the ESP32's clock.
    configTime(0, 0, "pool.ntp.org");

    int attempts = 0;

    while (time(nullptr) < 1700000000 && attempts < 20) {
        delay(500);
        attempts++;
    }

    if (time(nullptr) < 1700000000) {
        Serial.println("Time synchronization failed.");
        return false;
    }

    NetworkClientSecure client;
    client.setCACert(CADDY_ROOT_CA);

    HTTPClient https;

   
    if (!https.begin(client, "https://192.168.0.80/devices")) {
        Serial.println("HTTPS initialization failed.");
        return false;
    }

    int responseCode = https.GET();

    Serial.printf("HTTPS response: %d\n", responseCode);

    if (responseCode < 0) {
        Serial.println(https.errorToString(responseCode));
    }

    https.end();

    return responseCode == 200;
}




void setup() {
    Serial.begin(115200);
    delay(10000);

    setupWiFi();
    if (WiFi.status() == WL_CONNECTED) {
        if (testCaddyHttps()) {
            Serial.println("Caddy HTTPS connection successful!");
        } 
        else {
            Serial.println("Caddy HTTPS connection failed.");
        }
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