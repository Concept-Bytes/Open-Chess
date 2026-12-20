// Asynchronous client for the stockfish.online API.
//
// On ESP32 the HTTPS request runs in its own FreeRTOS task, so the TLS
// handshake and the wait for the engine never block the main loop (board
// scanning, LEDs and the web server keep running). Other boards fall back to
// a blocking request inside start().
//
// The methods are virtual so tests can substitute a fake engine.
#ifndef STOCKFISH_CLIENT_H
#define STOCKFISH_CLIENT_H

#include "stockfish_api.h"

class StockfishClient {
   public:
    enum class State : int { Idle, Running, Done, Failed };

    StockfishClient();
    virtual ~StockfishClient() {}

    // True when the network needed for requests is available.
    virtual bool isOnline();

    // Starts a request. Returns false if a previous (cancelled) request is
    // still finishing; try again later.
    virtual bool start(const char* fen, int depth, unsigned long timeoutMs);

    virtual State poll();
    // Valid when poll() returned Done.
    virtual const stockfish::Result& result() const { return lastResult; }
    // Reason for the last failure.
    virtual const char* error() const { return lastError; }

    // Drops the running request; its result will be ignored.
    virtual void cancel();

   protected:
    stockfish::Result lastResult;
    char lastError[64];

   private:
    struct Shared;
    Shared* shared;
};

#endif  // STOCKFISH_CLIENT_H
