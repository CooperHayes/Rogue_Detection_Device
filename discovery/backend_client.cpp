#include "backend_client.h"
#include "Arp_discovery.h"
#include "secrets.h"

#include <Arduino.h>
#include <WiFi.h>

#include "token.h"
#include "caddy_ca.h"

#include <NetworkClientSecure.h>
#include <HTTPClient.h>

void sendTestScanToBackend() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi disconnected.");
        return;
    }
    if (!ensureAccessToken()) {
        Serial.println("Cannot submit scan: no valid OAuth token.");
        return;
    }   

 
    String payload = "{\"devices\":[";
    // Loop through all discovered devices in one subnet scan and construct a JSON payload
    for (int i = 0; i < discoveredDevicesCount; i++) {

        const DiscoveredDevice& device = DiscoveredDevices[i];

        // Convert IP address to text.
        String ip = device.ipAddress.toString();

        // Convert MAC bytes to formatted text.
        char macString[18];

        snprintf(
            macString,
            sizeof(macString),
            "%02X:%02X:%02X:%02X:%02X:%02X",
            device.macAddress[0],
            device.macAddress[1],
            device.macAddress[2],
            device.macAddress[3],
            device.macAddress[4],
            device.macAddress[5]
        );

        // Separate objects with commas.
        if (i > 0) {
            payload += ",";
        }

        // Append one discovered device.
        payload += "{\"ip\":\"";
        payload += ip;
        payload += "\",\"mac\":\"";
        payload += macString;
        payload += "\"}";
    }

    // Finish construction of the JSON payload
    payload += "]}";

    // Set up a HTTPS connection by trusting the Caddy certificate
    NetworkClientSecure client;
    client.setCACert(CADDY_ROOT_CA);

    HTTPClient http;

    String serverURL =
        String("https://") + LINUX_VM_IP + "/scan";

    if (!http.begin(client, serverURL)) {
        Serial.println("Failed to initialize HTTP request.");
        return;
    }

    http.setTimeout(5000);
    // Add headers to request
    http.addHeader("Content-Type", "application/json");
    http.addHeader(
        "Authorization",
        "Bearer " + getStoredAccessToken()
    );

    Serial.println("Sending JSON:");
    Serial.println(payload);

    int httpCode = http.POST(payload);

    if (httpCode > 0) {
        Serial.printf("HTTP status: %d\n", httpCode);
        Serial.println(http.getString());
    } else {
        Serial.printf(
            "HTTP error: %s\n",
            http.errorToString(httpCode).c_str()
        );
    }

    http.end();
}