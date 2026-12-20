#include "unified_chess_game.h"
#include <Arduino.h>
#include "arduino_secrets.h"

// WiFi includes - conditional based on board type
#if defined(ESP32) || defined(ESP8266)
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  typedef WiFiClientSecure StockfishClient;
  #define HAS_STOCKFISH_CLIENT 1
#elif defined(ARDUINO_SAMD_MKRWIFI1010) || defined(ARDUINO_SAMD_NANO_33_IOT) || defined(ARDUINO_NANO_RP2040_CONNECT)
  #include <WiFiNINA.h>
  #include <WiFiSSLClient.h>
  typedef WiFiSSLClient StockfishClient;
  #define HAS_STOCKFISH_CLIENT 1
#endif

using chess::GameStatus;
using chess::Hint;
using chess::Move;
using chess::MoveInput;
using chess::Position;

namespace {

// Hold both kings off the board this long to return to game selection.
const unsigned long KINGS_LIFTED_RESET_MS = 1500;
// Wait this long before asking Stockfish again after a failed request.
const unsigned long BOT_RETRY_DELAY_MS = 5000;
// LED refresh interval (blinking hints need periodic redraws).
const unsigned long LED_REFRESH_MS = 50;
const unsigned long BLINK_PERIOD_MS = 300;

struct Color {
    uint8_t r, g, b, w;
};

const Color OFF = {0, 0, 0, 0};
const Color WHITE = {0, 0, 0, 255};
const Color DIM_WHITE = {0, 0, 0, 40};
const Color ORIGIN_WHITE = {0, 0, 0, 100};
const Color BLUE = {0, 0, 255, 0};
const Color DIM_BLUE = {0, 0, 50, 0};
const Color RED = {255, 0, 0, 0};
const Color CAPTURE_RED = {255, 0, 0, 50};
const Color GREEN = {0, 255, 0, 0};
const Color YELLOW = {255, 200, 0, 0};
const Color CYAN = {0, 255, 255, 80};

// White pieces are shown in white, black pieces in blue, so the colours show
// which way round the board is during setup.
Color pieceColor(char piece, bool dim) {
    if (chess::isWhitePiece(piece)) return dim ? DIM_WHITE : WHITE;
    return dim ? DIM_BLUE : BLUE;
}

bool blinkOn() { return (millis() / BLINK_PERIOD_MS) % 2 == 0; }

void squareText(int square, char* out) { chess::squareName(square, out); }

}  // namespace

UnifiedChessGame::UnifiedChessGame(BoardDriver* boardDriver) {
    _boardDriver = boardDriver;
    whitePlayer = PLAYER_HUMAN;
    blackPlayer = PLAYER_HUMAN;
    gameStarted = false;
    setupComplete = false;
    shouldReturnToSelection = false;
    kingsLiftedSince = 0;
    drawnHintsVersion = 0;
    ledsNeedRedraw = true;
    gameOverShown = false;
    status = GameStatus::Ongoing;
    cachedPgnPlies = -1;
    cachedPgnValid = false;
    wifiConnected = false;
    currentEvaluation = 0.0;
    botState = BOT_IDLE;
    botRetryAt = 0;
    pendingStockfishResponse = "";
    pendingDifficulty = BOT_MEDIUM;
    stockfishRequestStartTime = 0;
    stockfishRequestInProgress = false;
    stockfishClient = nullptr;
}

UnifiedChessGame::~UnifiedChessGame() {
    stopStockfishClient();
}

void UnifiedChessGame::begin(PlayerType white, PlayerType black) {
    whitePlayer = white;
    blackPlayer = black;

    Serial.println("=== Starting Unified Chess Game ===");
    const char* names[] = {"Human", "Easy AI", "Medium AI", "Hard AI"};
    Serial.print("White: ");
    Serial.println(names[whitePlayer]);
    Serial.print("Black: ");
    Serial.println(names[blackPlayer]);

    _boardDriver->clearAllLEDs();

    // Connect to WiFi if any player is a bot
    if (whitePlayer != PLAYER_HUMAN || blackPlayer != PLAYER_HUMAN) {
        Serial.println("Connecting to WiFi...");
        showConnectionStatus();

        wifiConnected = connectToWiFi();
        Color flash = wifiConnected ? GREEN : RED;
        Serial.println(wifiConnected ? "WiFi connected! Bot mode ready."
                                     : "Failed to connect to WiFi. Bot mode unavailable.");
        for (int i = 0; i < (wifiConnected ? 3 : 5); i++) {
            _boardDriver->clearAllLEDs();
            delay(200);
            for (int row = 0; row < 8; row++)
                for (int col = 0; col < 8; col++)
                    _boardDriver->setSquareLED(row, col, flash.r, flash.g, flash.b, flash.w);
            _boardDriver->showLEDs();
            delay(200);
        }
        _boardDriver->clearAllLEDs();
    }

    reset();
    gameStarted = true;
    Serial.println("Set up the pieces in the starting position.");
    Serial.println("White squares: white pieces, blue squares: black pieces, red: remove this piece.");
}

void UnifiedChessGame::reset() {
    gameStarted = false;
    setupComplete = false;
    shouldReturnToSelection = false;
    kingsLiftedSince = 0;
    cancelBotMove();
    currentEvaluation = 0.0;
    record.reset();
    afterPositionChange(true);
}

void UnifiedChessGame::afterPositionChange(bool requireSync) {
    input.begin(record.position(), requireSync);
    status = record.status();
    cachedPgnValid = false;
    gameOverShown = false;
    ledsNeedRedraw = true;
}

void UnifiedChessGame::getBoardState(char boardState[8][8]) {
    for (int rank = 0; rank < 8; rank++)
        for (int file = 0; file < 8; file++)
            boardState[rank][file] = record.position().at(chess::makeSquare(file, rank));
}

String UnifiedChessGame::getFEN() {
    char fen[100];
    record.position().toFEN(fen, sizeof(fen));
    return String(fen);
}

String UnifiedChessGame::getPGN() {
    if (!cachedPgnValid || cachedPgnPlies != record.plyCount()) {
        static char buffer[4096];
        record.writePgn(buffer, sizeof(buffer));
        cachedPgn = buffer;
        cachedPgnPlies = record.plyCount();
        cachedPgnValid = true;
    }
    return cachedPgn;
}

void UnifiedChessGame::setBoardFromEditor(char editBoard[8][8]) {
    // Build a FEN placement from the editor grid (row 0 = rank 8, col 0 = a-file).
    char fen[100];
    int n = 0;
    int whiteKings = 0, blackKings = 0;
    for (int row = 0; row < 8; row++) {
        int empty = 0;
        for (int file = 0; file < 8; file++) {
            char piece = editBoard[row][file];
            if (piece == '\0' || !strchr("PNBRQKpnbrqk", piece)) piece = ' ';
            if (piece == 'K') whiteKings++;
            if (piece == 'k') blackKings++;
            if (piece == ' ') {
                empty++;
                continue;
            }
            if (empty) fen[n++] = (char)('0' + empty);
            empty = 0;
            fen[n++] = piece;
        }
        if (empty) fen[n++] = (char)('0' + empty);
        if (row < 7) fen[n++] = '/';
    }
    fen[n] = '\0';

    if (whiteKings != 1 || blackKings != 1) {
        Serial.println("Board edit rejected: each side needs exactly one king");
        return;
    }

    // Keep side to move and castling rights; rights that no longer fit the
    // placement are dropped by the FEN parser.
    const Position& current = record.position();
    char castling[5];
    int c = 0;
    if (current.castling & chess::CASTLE_WHITE_KINGSIDE) castling[c++] = 'K';
    if (current.castling & chess::CASTLE_WHITE_QUEENSIDE) castling[c++] = 'Q';
    if (current.castling & chess::CASTLE_BLACK_KINGSIDE) castling[c++] = 'k';
    if (current.castling & chess::CASTLE_BLACK_QUEENSIDE) castling[c++] = 'q';
    if (c == 0) castling[c++] = '-';
    castling[c] = '\0';
    snprintf(fen + n, sizeof(fen) - n, " %c %s - 0 %d", current.whiteToMove ? 'w' : 'b', castling,
             current.fullmoveNumber);

    Position edited;
    if (!edited.fromFEN(fen)) {
        Serial.print("Board edit rejected, invalid position: ");
        Serial.println(fen);
        return;
    }
    Serial.print("Board edited: ");
    Serial.println(fen);
    cancelBotMove();
    record.reset(edited);
    afterPositionChange(true);
}

void UnifiedChessGame::resyncBoard() {
    bool hadBotMove = botState == BOT_WAITING_FOR_PLAYER;
    input.begin(record.position(), true);
    if (hadBotMove) input.setRequiredMove(botMove);
    ledsNeedRedraw = true;
}

bool UnifiedChessGame::undoLastMove() {
    if (!record.undo()) return false;
    cancelBotMove();
    // Against a bot, also take back the bot's reply so it is the human's turn
    // again (otherwise the bot would immediately play the same move).
    bool anyHuman = whitePlayer == PLAYER_HUMAN || blackPlayer == PLAYER_HUMAN;
    if (anyHuman && isBotTurn() && record.plyCount() > 0) record.undo();
    afterPositionChange(true);
    Serial.println("Move undone. Put the pieces back as shown by the LEDs.");
    return true;
}

bool UnifiedChessGame::canUndo() {
    return record.plyCount() > 0;
}

bool UnifiedChessGame::isBotTurn() const {
    PlayerType current = record.position().whiteToMove ? whitePlayer : blackPlayer;
    return current != PLAYER_HUMAN;
}

void UnifiedChessGame::update() {
    if (!gameStarted) return;

    _boardDriver->readSensors();
    Move move;
    bool completed = input.update(_boardDriver->getOccupancy(), millis(), move);

    if (!setupComplete) {
        if (input.mode() != MoveInput::Mode::Play) {
            render();
            return;
        }
        setupComplete = true;
        Serial.println("Board setup complete! All pieces are in place.");
        _boardDriver->fireworkAnimation();
        announceStatus();
        ledsNeedRedraw = true;
    }

    checkForBothKingsMissing();
    if (shouldReturnToSelection) return;

    if (completed) {
        if (status == GameStatus::Ongoing) {
            onMoveCompleted(move);
        } else {
            afterPositionChange(true);  // Game over: no more moves
        }
    }

    // Only the human to move may move pieces; the bot's move is entered
    // through a required move once the engine has answered.
    bool acceptMoves = status == GameStatus::Ongoing && (!isBotTurn() || botState == BOT_WAITING_FOR_PLAYER);
    if (!acceptMoves && !input.isLocked() && input.mode() == MoveInput::Mode::Play) input.lock();

    if (status == GameStatus::Ongoing && isBotTurn()) updateBotState();

    render();
}

void UnifiedChessGame::onMoveCompleted(const Move& move) {
    char san[12];
    chess::moveToSan(record.position(), move, san);
    bool wasBotMove = botState == BOT_WAITING_FOR_PLAYER;

    if (!record.play(move)) {
        Serial.println("ERROR: could not record move (history full?)");
        afterPositionChange(true);
        return;
    }
    if (wasBotMove) botState = BOT_IDLE;
    afterPositionChange(false);

    Serial.print(record.position().whiteToMove ? "Black played " : "White played ");
    Serial.println(san);
    if (move.isPromotion()) {
        Serial.println("Promotion: replace the pawn with a queen.");
        _boardDriver->promotionAnimation(chess::fileOf(move.to));
    } else if (move.isCapture()) {
        _boardDriver->captureAnimation();
    }
    announceStatus();
}

void UnifiedChessGame::announceStatus() {
    if (status != GameStatus::Ongoing) {
        Serial.print("Game over: ");
        Serial.print(chess::gameStatusName(status));
        Serial.print(" ");
        Serial.println(record.result());
        Serial.println("Lift both kings to return to game selection.");
        return;
    }
    if (record.position().inCheck()) Serial.println("Check!");
    Serial.print(record.position().whiteToMove ? "White" : "Black");
    Serial.println(isBotTurn() ? " (bot) to move" : " to move");
}

void UnifiedChessGame::checkForBothKingsMissing() {
    const Position& pos = record.position();
    int whiteKing = pos.kingSquare(true);
    int blackKing = pos.kingSquare(false);
    if (whiteKing == chess::NO_SQUARE || blackKing == chess::NO_SQUARE) return;

    uint64_t occupancy = input.stableOccupancy();
    bool bothMissing = !(occupancy & ((uint64_t)1 << whiteKing)) && !(occupancy & ((uint64_t)1 << blackKing));
    if (!bothMissing) {
        kingsLiftedSince = 0;
        return;
    }
    if (kingsLiftedSince == 0) {
        kingsLiftedSince = millis();
        return;
    }
    if (millis() - kingsLiftedSince < KINGS_LIFTED_RESET_MS) return;

    Serial.println("Both kings are removed from the board. Returning to game selection...");
    shouldReturnToSelection = true;
    cancelBotMove();
    for (int i = 0; i < 3; i++) {
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++) _boardDriver->setSquareLED(row, col, 255, 0, 0);
        _boardDriver->showLEDs();
        delay(300);
        _boardDriver->clearAllLEDs();
        delay(300);
    }
}

// ---------------------------------------------------------------------------
// LEDs
// ---------------------------------------------------------------------------

void UnifiedChessGame::render() {
    static unsigned long lastRender = 0;
    unsigned long now = millis();
    if (!ledsNeedRedraw && drawnHintsVersion == input.hintsVersion() && now - lastRender < LED_REFRESH_MS) return;
    lastRender = now;
    ledsNeedRedraw = false;
    drawnHintsVersion = input.hintsVersion();

    if (setupComplete && status != GameStatus::Ongoing) {
        renderGameOver();
    } else {
        renderHints();
    }
    _boardDriver->showLEDs();
}

void UnifiedChessGame::renderHints() {
    const Position& pos = record.position();
    bool syncing = input.mode() == MoveInput::Mode::Sync;
    bool blink = blinkOn();
    bool anyHint = false;

    for (int sq = 0; sq < 64; sq++) {
        Color c = OFF;
        switch (input.hint(sq)) {
            case Hint::None: break;
            case Hint::Present: c = pieceColor(pos.at(sq), false); break;
            case Hint::Missing:
                // During setup: dim colour of the piece that belongs here.
                // During play: blink to ask for the piece to be put back.
                c = syncing ? pieceColor(pos.at(sq), true) : (blink ? pieceColor(pos.at(sq), false) : OFF);
                break;
            case Hint::Misplaced: c = (syncing || blink) ? RED : OFF; break;
            case Hint::Origin: c = ORIGIN_WHITE; break;
            case Hint::Destination: c = DIM_WHITE; break;
            case Hint::Capture: c = CAPTURE_RED; break;
            case Hint::MoveFrom: c = blink ? WHITE : OFF; break;
            case Hint::MoveTo: c = WHITE; break;
            case Hint::RemovePiece: c = blink ? RED : OFF; break;
        }
        if (input.hint(sq) != Hint::None) anyHint = true;
        _boardDriver->setSquareLED(chess::rankOf(sq), chess::fileOf(sq), c.r, c.g, c.b, c.w);
    }
    if (syncing || anyHint) return;

    // Board matches the position: show check and the bot thinking.
    if (pos.inCheck()) {
        int king = pos.kingSquare(pos.whiteToMove);
        if (blink) _boardDriver->setSquareLED(chess::rankOf(king), chess::fileOf(king), YELLOW.r, YELLOW.g, YELLOW.b, YELLOW.w);
    }
    if (botState == BOT_THINKING || (isBotTurn() && !wifiConnected)) showBotThinking();
}

void UnifiedChessGame::renderGameOver() {
    const Position& pos = record.position();
    for (int row = 0; row < 8; row++)
        for (int col = 0; col < 8; col++) _boardDriver->setSquareLED(row, col, 0, 0, 0, 0);
    int whiteKing = pos.kingSquare(true);
    int blackKing = pos.kingSquare(false);
    Color whiteColor = YELLOW, blackColor = YELLOW;  // Draw
    if (status == GameStatus::Checkmate) {
        bool whiteLost = pos.whiteToMove;
        whiteColor = whiteLost ? RED : GREEN;
        blackColor = whiteLost ? GREEN : RED;
    }
    if (whiteKing != chess::NO_SQUARE)
        _boardDriver->setSquareLED(chess::rankOf(whiteKing), chess::fileOf(whiteKing), whiteColor.r, whiteColor.g, whiteColor.b, whiteColor.w);
    if (blackKing != chess::NO_SQUARE)
        _boardDriver->setSquareLED(chess::rankOf(blackKing), chess::fileOf(blackKing), blackColor.r, blackColor.g, blackColor.b, blackColor.w);
}

void UnifiedChessGame::showBotThinking() {
    // Pulse the four corners while waiting for the engine (or WiFi).
    uint8_t brightness = (sin(millis() / 500.0 * 0.6) + 1) * 127;
    _boardDriver->setSquareLED(0, 0, 0, 0, brightness);
    _boardDriver->setSquareLED(0, 7, 0, 0, brightness);
    _boardDriver->setSquareLED(7, 0, 0, 0, brightness);
    _boardDriver->setSquareLED(7, 7, 0, 0, brightness);
}

void UnifiedChessGame::showConnectionStatus() {
    for (int i = 0; i < 8; i++) {
        _boardDriver->setSquareLED(3, i, 0, 0, 255);
        _boardDriver->showLEDs();
        delay(200);
    }
}

// ---------------------------------------------------------------------------
// Bot
// ---------------------------------------------------------------------------

BotDifficulty UnifiedChessGame::currentBotDifficulty() const {
    PlayerType player = record.position().whiteToMove ? whitePlayer : blackPlayer;
    switch (player) {
        case PLAYER_BOT_EASY: return BOT_EASY;
        case PLAYER_BOT_MEDIUM: return BOT_MEDIUM;
        default: return BOT_HARD;
    }
}

void UnifiedChessGame::cancelBotMove() {
    stopStockfishClient();
    stockfishRequestInProgress = false;
    botState = BOT_IDLE;
    botRetryAt = 0;
}

void UnifiedChessGame::stopStockfishClient() {
#ifdef HAS_STOCKFISH_CLIENT
    if (stockfishClient != nullptr) {
        StockfishClient* client = (StockfishClient*)stockfishClient;
        client->stop();
        delete client;
    }
#endif
    stockfishClient = nullptr;
}

void UnifiedChessGame::botRequestFailed(const char* reason) {
    Serial.print("Bot move failed: ");
    Serial.print(reason);
    Serial.println(" - retrying shortly");
    stopStockfishClient();
    stockfishRequestInProgress = false;
    botState = BOT_IDLE;
    botRetryAt = millis() + BOT_RETRY_DELAY_MS;
}

void UnifiedChessGame::updateBotState() {
    switch (botState) {
        case BOT_IDLE:
            if (!wifiConnected) return;
            // Only ask once the physical board matches the position.
            if (input.mode() != MoveInput::Mode::Play || !input.boardMatches()) return;
            if (botRetryAt != 0 && (long)(millis() - botRetryAt) < 0) return;
            startBotMove();
            break;
        case BOT_THINKING:
            break;
        case BOT_WAITING_FOR_PLAYER:
            return;  // MoveInput guides the player through the move
    }
    if (botState != BOT_THINKING) return;

#ifdef HAS_STOCKFISH_CLIENT
    StockfishClient* client = (StockfishClient*)stockfishClient;
    if (client == nullptr) return;
    if (client->available()) {
        String response = client->readString();
        stopStockfishClient();
        stockfishRequestInProgress = false;
        handleBotResponse(response);
    } else if (!client->connected()) {
        botRequestFailed("connection closed without a response");
    } else {
        StockfishSettings settings;
        switch (pendingDifficulty) {
            case BOT_EASY: settings = StockfishSettings::easy(); break;
            case BOT_MEDIUM: settings = StockfishSettings::medium(); break;
            case BOT_HARD: settings = StockfishSettings::hard(); break;
            case BOT_EXPERT: settings = StockfishSettings::expert(); break;
        }
        if (millis() - stockfishRequestStartTime > (unsigned long)settings.timeoutMs) botRequestFailed("timeout");
    }
#endif
}

void UnifiedChessGame::startBotMove() {
    String fen = getFEN();
    Serial.print("Asking Stockfish for ");
    Serial.print(record.position().whiteToMove ? "white" : "black");
    Serial.print(": ");
    Serial.println(fen);

    pendingDifficulty = currentBotDifficulty();
    pendingStockfishResponse = "";
    stockfishRequestStartTime = millis();

    StockfishSettings settings;
    switch (pendingDifficulty) {
        case BOT_EASY: settings = StockfishSettings::easy(); break;
        case BOT_MEDIUM: settings = StockfishSettings::medium(); break;
        case BOT_HARD: settings = StockfishSettings::hard(); break;
        case BOT_EXPERT: settings = StockfishSettings::expert(); break;
    }
    String url = String(STOCKFISH_API_PATH) + "?fen=" + urlEncode(fen) + "&depth=" + String(settings.depth);

#ifdef HAS_STOCKFISH_CLIENT
    StockfishClient* client = new StockfishClient();
    client->setInsecure();
    stockfishClient = (void*)client;
    if (!client->connect(STOCKFISH_API_URL, STOCKFISH_API_PORT)) {
        botRequestFailed("could not connect to the Stockfish API");
        return;
    }
    client->println("GET " + url + " HTTP/1.1");
    client->println("Host: " + String(STOCKFISH_API_URL));
    client->println("Connection: close");
    client->println();
    stockfishRequestInProgress = true;
    botState = BOT_THINKING;
    ledsNeedRedraw = true;
#else
    botRequestFailed("no WiFi support on this board");
#endif
}

void UnifiedChessGame::handleBotResponse(const String& response) {
    String bestMove;
    float evaluation = 0.0;
    if (response.length() == 0 || !parseStockfishResponse(response, bestMove, evaluation)) {
        botRequestFailed("could not parse the response");
        return;
    }
    Move move;
    if (!record.position().parseUciMove(bestMove.c_str(), move)) {
        Serial.print("Engine suggested an illegal move: ");
        Serial.println(bestMove);
        botRequestFailed("illegal move");
        return;
    }
    currentEvaluation = evaluation;
    botMove = move;
    botState = BOT_WAITING_FOR_PLAYER;
    input.setRequiredMove(move);
    ledsNeedRedraw = true;

    char san[12], from[3], to[3];
    chess::moveToSan(record.position(), move, san);
    squareText(move.from, from);
    squareText(move.to, to);
    Serial.print("Bot plays ");
    Serial.print(san);
    Serial.print(" - move the piece from ");
    Serial.print(from);
    Serial.print(" to ");
    Serial.println(to);
}

// ---------------------------------------------------------------------------
// Networking helpers
// ---------------------------------------------------------------------------

bool UnifiedChessGame::connectToWiFi() {
#if defined(ESP32) || defined(ESP8266)
    WiFi.mode(WIFI_STA);
    WiFi.begin(SECRET_SSID, SECRET_PASS);

    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
        delay(500);
        attempts++;
    }

    return WiFi.status() == WL_CONNECTED;
#elif defined(ARDUINO_SAMD_MKRWIFI1010) || defined(ARDUINO_SAMD_NANO_33_IOT) || defined(ARDUINO_NANO_RP2040_CONNECT)
    if (WiFi.status() == WL_NO_MODULE) {
        return false;
    }

    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 10) {
        WiFi.begin(SECRET_SSID, SECRET_PASS);
        delay(5000);
        attempts++;
    }

    return WiFi.status() == WL_CONNECTED;
#else
    return false;
#endif
}

bool UnifiedChessGame::parseStockfishResponse(String response, String &bestMove, float &evaluation) {
    // Initialize evaluation to 0 (neutral)
    evaluation = 0.0;

    // Find JSON content
    int jsonStart = response.indexOf("{");
    if (jsonStart == -1) {
        Serial.println("No JSON found in response");
        Serial.print("Response was: ");
        if (response.length() < 500) {
            Serial.println(response);
        } else {
            Serial.println(response.substring(0, 500) + "... (truncated)");
        }
        return false;
    }

    String json = response.substring(jsonStart);
    Serial.print("Extracted JSON: ");
    Serial.println(json);

    // Check if request was successful (some APIs use "success":true, others just return the move)
    bool hasSuccess = json.indexOf("\"success\"") >= 0;
    if (hasSuccess && json.indexOf("\"success\":true") == -1) {
        Serial.println("API request was not successful");
        return false;
    }

    // Parse evaluation - try different possible field names
    // Format 1: "evaluation": 0.5 (in pawns)
    // Format 2: "evaluation": 50 (in centipawns)
    // Format 3: "score": 0.5
    // Format 4: "cp": 50 (centipawns)
    int evalStart = json.indexOf("\"evaluation\":");
    if (evalStart == -1) {
        evalStart = json.indexOf("\"score\":");
        if (evalStart == -1) {
            evalStart = json.indexOf("\"cp\":");
            if (evalStart >= 0) {
                evalStart += 5; // Skip "cp":
            }
        } else {
            evalStart += 8; // Skip "score":
        }
    } else {
        evalStart += 14; // Skip "evaluation":
    }

    if (evalStart >= 0) {
        // Find the number value
        String evalStr = json.substring(evalStart);
        evalStr.trim();
        // Remove any leading whitespace or quotes
        while (evalStr.length() > 0 && (evalStr[0] == ' ' || evalStr[0] == '"' || evalStr[0] == '\'')) {
            evalStr = evalStr.substring(1);
        }
        // Find the end of the number (comma, }, or whitespace)
        int evalEnd = evalStr.length();
        for (int i = 0; i < evalStr.length(); i++) {
            char c = evalStr[i];
            if (c == ',' || c == '}' || c == ' ' || c == '\n' || c == '\r') {
                evalEnd = i;
                break;
            }
        }
        evalStr = evalStr.substring(0, evalEnd);
        evalStr.trim();

        if (evalStr.length() > 0) {
            evaluation = evalStr.toFloat();
            // If evaluation is small (< 10), assume it's in pawns, convert to centipawns
            // If evaluation is large (> 10), assume it's already in centipawns
            if (evaluation > -10 && evaluation < 10) {
                evaluation = evaluation * 100.0; // Convert pawns to centipawns
            }
            Serial.print("Parsed evaluation: ");
            Serial.print(evaluation);
            Serial.println(" centipawns");
        }
    } else {
        Serial.println("No evaluation field found in response");
    }

    // Parse bestmove field - try different possible formats
    // Format 1: "bestmove":"e2e4"
    // Format 2: "bestmove":"bestmove e2e4 ponder e7e5"
    // Format 3: {"move":"e2e4"}

    int bestmoveStart = json.indexOf("\"bestmove\":\"");
    if (bestmoveStart == -1) {
        // Try alternative format with just "move"
        bestmoveStart = json.indexOf("\"move\":\"");
        if (bestmoveStart == -1) {
            Serial.println("No bestmove or move field found in response");
            return false;
        }
        bestmoveStart += 8; // Skip "move":"
    } else {
        bestmoveStart += 12; // Skip "bestmove":"
    }

    int bestmoveEnd = json.indexOf("\"", bestmoveStart);
    if (bestmoveEnd == -1) {
        Serial.println("Invalid bestmove format - no closing quote");
        return false;
    }

    String fullMove = json.substring(bestmoveStart, bestmoveEnd);
    Serial.print("Full move string: ");
    Serial.println(fullMove);

    // Check if the move string contains "bestmove " prefix (some APIs include it)
    int moveStart = fullMove.indexOf("bestmove ");
    if (moveStart >= 0) {
        moveStart += 9; // Skip "bestmove "
        int moveEnd = fullMove.indexOf(" ", moveStart);
        if (moveEnd == -1) {
            // No ponder part, take rest of string
            bestMove = fullMove.substring(moveStart);
        } else {
            bestMove = fullMove.substring(moveStart, moveEnd);
        }
    } else {
        // Move is directly in the field value
        bestMove = fullMove;
    }

    // Clean up the move - remove any whitespace
    bestMove.trim();

    Serial.print("Parsed move: ");
    Serial.println(bestMove);

    // Validate move format (should be 4-5 characters like "e2e4" or "e7e8q")
    if (bestMove.length() < 4 || bestMove.length() > 5) {
        Serial.print("Invalid move length: ");
        Serial.println(bestMove.length());
        return false;
    }

    return true;
}

String UnifiedChessGame::urlEncode(String str) {
    String encoded = "";
    for (int i = 0; i < str.length(); i++) {
        char c = str.charAt(i);
        if (c == ' ') {
            encoded += "%20";
        } else if (c == '/') {
            encoded += "%2F";
        } else if (isalnum(c)) {
            encoded += c;
        } else {
            char code1 = (c & 0xf) + '0';
            if ((c & 0xf) > 9) {
                code1 = (c & 0xf) - 10 + 'A';
            }
            char code0 = ((c >> 4) & 0xf) + '0';
            if (((c >> 4) & 0xf) > 9) {
                code0 = ((c >> 4) & 0xf) - 10 + 'A';
            }
            encoded += '%';
            encoded += code0;
            encoded += code1;
        }
    }
    return encoded;
}
