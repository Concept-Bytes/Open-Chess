#include "stockfish_client.h"

#include <Arduino.h>
#include "arduino_secrets.h"

#include <string.h>

#if defined(ESP32)
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  #include <atomic>
  #include <string>
  #include <freertos/FreeRTOS.h>
  #include <freertos/task.h>
  typedef WiFiClientSecure HttpsClient;
  #define STOCKFISH_ASYNC 1
#elif defined(ARDUINO_SAMD_MKRWIFI1010) || defined(ARDUINO_SAMD_NANO_33_IOT) || defined(ARDUINO_NANO_RP2040_CONNECT)
  #include <WiFiNINA.h>
  #include <WiFiSSLClient.h>
  typedef WiFiSSLClient HttpsClient;
  #define STOCKFISH_BLOCKING 1
#endif

namespace {

const size_t MAX_RESPONSE = 4096;

#if defined(STOCKFISH_ASYNC) || defined(STOCKFISH_BLOCKING)
// Performs one HTTPS GET and returns the raw response (headers + body).
// Returns false with a message in error on network failure.
bool httpsGet(const char* path, unsigned long timeoutMs, String& response, char* error, size_t errorSize,
              volatile bool* cancelled) {
    HttpsClient client;
    client.setInsecure();
    if (!client.connect(STOCKFISH_API_URL, STOCKFISH_API_PORT)) {
        snprintf(error, errorSize, "could not connect to %s", STOCKFISH_API_URL);
        return false;
    }
    client.print(String("GET ") + path + " HTTP/1.1\r\n" + "Host: " + STOCKFISH_API_URL + "\r\n" +
                 "User-Agent: OpenChess\r\n" + "Connection: close\r\n\r\n");

    unsigned long start = millis();
    while (millis() - start < timeoutMs) {
        if (cancelled && *cancelled) break;
        while (client.available() && response.length() < MAX_RESPONSE) response += (char)client.read();
        if (!client.connected() && !client.available()) break;  // Server closed: response complete
        delay(10);
    }
    client.stop();
    if (cancelled && *cancelled) {
        snprintf(error, errorSize, "cancelled");
        return false;
    }
    if (response.length() == 0) {
        snprintf(error, errorSize, millis() - start >= timeoutMs ? "timeout" : "empty response");
        return false;
    }
    return true;
}
#endif

}  // namespace

struct StockfishClient::Shared {
    State blockingState = State::Idle;  // Used without a request task
#ifdef STOCKFISH_ASYNC
    std::atomic<int> state{(int)State::Idle};
    volatile bool cancelled = false;
    volatile bool taskRunning = false;
    char path[256];
    unsigned long timeoutMs = 0;
    stockfish::Result result;
    char error[64];

    static void taskMain(void* arg) {
        Shared* self = static_cast<Shared*>(arg);
        String response;
        char error[64] = "";
        bool ok = httpsGet(self->path, self->timeoutMs, response, error, sizeof(error), &self->cancelled);
        if (ok && !stockfish::parseResponse(response.c_str(), self->result)) {
            snprintf(error, sizeof(error), "%s", self->result.error);
            ok = false;
        }
        if (!self->cancelled) {
            snprintf(self->error, sizeof(self->error), "%s", error);
            self->state = (int)(ok ? State::Done : State::Failed);
        }
        self->taskRunning = false;
        vTaskDelete(nullptr);
    }
#endif
};

StockfishClient::StockfishClient() : shared(new Shared()) { lastError[0] = '\0'; }

bool StockfishClient::isOnline() {
#if defined(ESP32) || defined(STOCKFISH_BLOCKING)
    return WiFi.status() == WL_CONNECTED;
#else
    return false;
#endif
}

bool StockfishClient::start(const char* fen, int depth, unsigned long timeoutMs) {
    lastError[0] = '\0';
#ifdef STOCKFISH_ASYNC
    if (shared->taskRunning) return false;  // A cancelled request is still winding down
    stockfish::buildRequestPath(STOCKFISH_API_PATH, fen, depth, shared->path, sizeof(shared->path));
    shared->timeoutMs = timeoutMs;
    shared->cancelled = false;
    shared->error[0] = '\0';
    shared->state = (int)State::Running;
    shared->taskRunning = true;
    // TLS needs a fair amount of stack.
    if (xTaskCreate(Shared::taskMain, "stockfish", 12288, shared, 1, nullptr) != pdPASS) {
        shared->taskRunning = false;
        shared->state = (int)State::Failed;
        snprintf(shared->error, sizeof(shared->error), "could not start request task");
    }
    return true;
#elif defined(STOCKFISH_BLOCKING)
    char path[256];
    stockfish::buildRequestPath(STOCKFISH_API_PATH, fen, depth, path, sizeof(path));
    String response;
    shared->blockingState = State::Failed;
    if (httpsGet(path, timeoutMs, response, lastError, sizeof(lastError), nullptr)) {
        if (stockfish::parseResponse(response.c_str(), lastResult)) shared->blockingState = State::Done;
        else snprintf(lastError, sizeof(lastError), "%s", lastResult.error);
    }
    return true;
#else
    snprintf(lastError, sizeof(lastError), "no WiFi support on this board");
    return true;
#endif
}

StockfishClient::State StockfishClient::poll() {
#ifdef STOCKFISH_ASYNC
    State s = (State)shared->state.load();
    if (s == State::Done || s == State::Failed) {
        lastResult = shared->result;
        snprintf(lastError, sizeof(lastError), "%s", shared->error);
        shared->state = (int)State::Idle;
    }
    return s;
#elif defined(STOCKFISH_BLOCKING)
    State s = shared->blockingState;
    shared->blockingState = State::Idle;
    return s;
#else
    return lastError[0] ? State::Failed : State::Idle;
#endif
}

void StockfishClient::cancel() {
#ifdef STOCKFISH_ASYNC
    if (shared->taskRunning) shared->cancelled = true;
    shared->state = (int)State::Idle;
#elif defined(STOCKFISH_BLOCKING)
    shared->blockingState = State::Idle;
#else
    lastError[0] = '\0';
#endif
}
