#ifndef WIFI_MANAGER_ESP32_H
#define WIFI_MANAGER_ESP32_H

#if !defined(ESP32) && !defined(ESP8266)
  #error "wifi_manager_esp32.h is only for ESP32/ESP8266 boards"
#endif

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "board_driver.h"
#include "unified_chess_game.h"

// ---------------------------
// WiFi Configuration
// ---------------------------
#define AP_SSID "OpenChessBoard"
#define AP_PASSWORD "chess123"
#define AP_PORT 80

// Web interface and JSON API.
//
// The board always runs its own access point; it also joins a WiFi network
// (credentials saved from the web page, or arduino_secrets.h) so the bot can
// reach Stockfish. Request handlers run inside loop() (handleClient), so
// they call the game directly and return real results.
class WiFiManagerESP32 {
public:
    // What the web page asked the main loop to do.
    enum class Request { None, NewGame, SensorTest, Menu };

    WiFiManagerESP32();
    void begin();
    void handleClient();

    // The game and board shown on the web page.
    void attach(UnifiedChessGame* game, BoardDriver* board);
    // Current top-level mode ("selection", "sensor-test" or "game").
    void setMode(const char* name, bool gameActive);

    // Takes the pending request; white/black are set for NewGame.
    Request takeRequest(PlayerType& white, PlayerType& black);

    bool isConnectedToWiFi();

private:
    WebServer server;
    UnifiedChessGame* game;
    BoardDriver* board;
    const char* modeName;
    bool gameActive;

    Request pendingRequest;
    PlayerType requestedWhite;
    PlayerType requestedBlack;

    String savedSSID;
    String savedPassword;

    bool connectToWiFi(const String& ssid, const String& password);
    void loadCredentials();
    void saveCredentials();

    String body();
    void sendJson(int code, const String& json);
    void sendResult(bool success, const char* message);

    void handleState();
    void handleEditMode();
    void handlePosition();
    void handleUndo();
    void handleGame();
    void handleGetWiFi();
    void handleSetWiFi();
    void handleCrashLogs();
};

#endif // WIFI_MANAGER_ESP32_H
