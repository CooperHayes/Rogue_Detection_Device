#pragma once

#include <Arduino.h>

// Synchronize ESP32 time for TLS verification.
bool synchronizeClock();

// Request an OAuth access token from FastAPI.
bool getAccessToken();

// Retrieve the stored token for authenticated requests.
String getStoredAccessToken();

// Check if an access token has expired
bool isAccessTokenValid();

// Retrieve a new access token if a token is empty or expired
bool ensureAccessToken();

