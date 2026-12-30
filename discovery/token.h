#pragma once

#include <Arduino.h>

// Synchronize ESP32 time for TLS verification.
bool synchronizeClock();

// Request an OAuth access token from FastAPI.
bool getAccessToken();

// Retrieve the stored token for authenticated requests.
String getStoredAccessToken();