#include "unified_chess_game.h"
#include <Arduino.h>
#include "arduino_secrets.h"
#include "json_util.h"

#if defined(ESP32) || defined(ESP8266)
  #include <WiFi.h>
#elif defined(ARDUINO_SAMD_MKRWIFI1010) || defined(ARDUINO_SAMD_NANO_33_IOT) || defined(ARDUINO_NANO_RP2040_CONNECT)
  #include <WiFiNINA.h>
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
    editMode = false;
    status = GameStatus::Ongoing;
    cachedPgnPlies = -1;
    cachedPgnValid = false;
    engine = &defaultEngine;
    currentEvaluation = 0.0;
    currentMate = 0;
    botState = BOT_IDLE;
    botRetryAt = 0;
    botRequestStartedAt = 0;
    botRequestTimeoutMs = 0;
}

UnifiedChessGame::~UnifiedChessGame() {
    cancelBotMove();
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

        bool wifiConnected = connectToWiFi();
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
    editMode = false;
    setupComplete = false;
    shouldReturnToSelection = false;
    kingsLiftedSince = 0;
    cancelBotMove();
    currentEvaluation = 0.0;
    currentMate = 0;
    record.reset();
    afterPositionChange(true);
}

void UnifiedChessGame::afterPositionChange(bool requireSync) {
    cancelBotMove();  // Any pending engine answer is for the old position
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

bool UnifiedChessGame::replacePosition(const Position& position, const char** error) {
    const char* problem = nullptr;
    int whiteKings = 0, blackKings = 0;
    for (int sq = 0; sq < 64; sq++) {
        char piece = position.at(sq);
        if (piece == 'K') whiteKings++;
        if (piece == 'k') blackKings++;
        if ((piece == 'P' || piece == 'p') && (chess::rankOf(sq) == 0 || chess::rankOf(sq) == 7))
            problem = "Pawns cannot stand on the first or last rank";
    }
    if (whiteKings != 1 || blackKings != 1) problem = "Each side needs exactly one king";
    else if (position.isAttacked(position.kingSquare(!position.whiteToMove), position.whiteToMove))
        problem = "The side that just moved is in check";
    if (problem) {
        Serial.print("Board edit rejected: ");
        Serial.println(problem);
        if (error) *error = problem;
        return false;
    }

    char fen[100];
    position.toFEN(fen, sizeof(fen));
    Serial.print("Position set: ");
    Serial.println(fen);
    record.reset(position);
    currentEvaluation = 0;
    currentMate = 0;
    afterPositionChange(true);
    Serial.println("Arrange the pieces as shown by the LEDs.");
    return true;
}

bool UnifiedChessGame::loadFEN(const char* fen, const char** error) {
    Position position;
    if (!position.fromFEN(fen)) {
        if (error) *error = "Invalid FEN";
        return false;
    }
    return replacePosition(position, error);
}

bool UnifiedChessGame::setBoardFromEditor(char editBoard[8][8], const char** error) {
    // Build a FEN placement from the editor grid (row 0 = rank 8, col 0 = a-file).
    char fen[100];
    int n = 0;
    for (int row = 0; row < 8; row++) {
        int empty = 0;
        for (int file = 0; file < 8; file++) {
            char piece = editBoard[row][file];
            if (piece == '\0' || !strchr("PNBRQKpnbrqk", piece)) piece = ' ';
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
    return loadFEN(fen, error);
}

const char* UnifiedChessGame::phase() const {
    if (!gameStarted) return "idle";
    if (editMode) return "edit";
    if (!setupComplete) return "setup";
    if (status != GameStatus::Ongoing) return "game-over";
    if (input.mode() != MoveInput::Mode::Play) return "sync";
    if (isBotTurn()) {
        if (botState == BOT_WAITING_FOR_PLAYER) return "bot-move";
        if (botState == BOT_THINKING) return "bot-thinking";
        return engine->isOnline() ? "bot-thinking" : "waiting-wifi";
    }
    return "play";
}

void UnifiedChessGame::writeStatusJson(String& out) {
    const Position& pos = record.position();
    char buf[100];

    out += "{\"valid\":true,\"mode\":\"game\",\"phase\":\"";
    out += phase();
    out += "\",\"fen\":";
    pos.toFEN(buf, sizeof(buf));
    json::appendString(out, buf);
    out += ",\"pgn\":";
    json::appendString(out, getPGN().c_str());
    out += ",\"turn\":\"";
    out += pos.whiteToMove ? 'w' : 'b';
    out += "\",\"white\":";
    out += String((int)whitePlayer);
    out += ",\"black\":";
    out += String((int)blackPlayer);
    out += ",\"status\":\"";
    out += chess::gameStatusName(status);
    out += "\",\"result\":\"";
    out += record.result();
    out += "\",\"check\":";
    out += pos.inCheck() ? "true" : "false";
    out += ",\"evaluation\":";
    out += String((int)currentEvaluation);
    out += ",\"mate\":";
    out += String(currentMate);
    out += ",\"editMode\":";
    out += editMode ? "true" : "false";
    out += ",\"plies\":";
    out += String(record.plyCount());

    out += ",\"lastMove\":\"";
    if (const Move* last = record.lastMove()) {
        Position::moveToUci(*last, buf);
        out += buf;
    }
    out += "\",\"botMove\":\"";
    if (botState == BOT_WAITING_FOR_PLAYER) {
        Position::moveToUci(botMove, buf);
        out += buf;
        out += "\",\"botSan\":\"";
        chess::moveToSan(pos, botMove, buf);
        out += buf;
    } else {
        out += "\",\"botSan\":\"";
    }
    out += "\",\"online\":";
    out += engine->isOnline() ? "true" : "false";
    out += ",\"boardMatches\":";
    out += input.boardMatches() ? "true" : "false";

    // One character per square, a1..h8.
    static const char HINT_CODES[] = ".Podxftrme";  // Order of chess::Hint
    out += ",\"hints\":\"";
    for (int sq = 0; sq < 64; sq++) {
        int h = (int)input.hint(sq);
        out += (h >= 0 && h < (int)sizeof(HINT_CODES) - 1) ? HINT_CODES[h] : '.';
    }
    out += "\",\"occupancy\":\"";
    uint64_t occupancy = _boardDriver->getOccupancy();
    for (int sq = 0; sq < 64; sq++) out += (occupancy >> sq) & 1 ? '1' : '0';
    out += "\"}";
}

void UnifiedChessGame::setEditMode(bool on) {
    if (on == editMode) return;
    editMode = on;
    if (on) {
        cancelBotMove();
        Serial.println("Edit mode: move detection paused. White = ok, red = extra piece, dim = missing piece.");
    } else {
        // Pieces may have moved: start over from the recorded position.
        afterPositionChange(true);
        Serial.println("Edit mode off. Arrange the pieces as shown by the LEDs to continue.");
    }
    ledsNeedRedraw = true;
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
    if (editMode) {
        renderEditMode();
        return;
    }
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
    if (botState == BOT_THINKING || (isBotTurn() && botState == BOT_IDLE)) showBotThinking();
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

void UnifiedChessGame::renderEditMode() {
    static unsigned long lastRender = 0;
    if (!ledsNeedRedraw && millis() - lastRender < 100) return;
    lastRender = millis();
    ledsNeedRedraw = false;
    const Position& pos = record.position();
    uint64_t occupancy = _boardDriver->getOccupancy();
    for (int sq = 0; sq < 64; sq++) {
        bool sensed = occupancy & ((uint64_t)1 << sq);
        bool expected = pos.at(sq) != ' ';
        Color c = OFF;
        if (sensed && expected) c = pieceColor(pos.at(sq), false);
        else if (sensed) c = RED;
        else if (expected) c = pieceColor(pos.at(sq), true);
        _boardDriver->setSquareLED(chess::rankOf(sq), chess::fileOf(sq), c.r, c.g, c.b, c.w);
    }
    _boardDriver->showLEDs();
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
    if (botState == BOT_THINKING) engine->cancel();
    botState = BOT_IDLE;
    botRetryAt = 0;
}

void UnifiedChessGame::botRequestFailed(const char* reason) {
    Serial.print("Bot move failed: ");
    Serial.print(reason);
    Serial.println(" - retrying shortly");
    botState = BOT_IDLE;
    botRetryAt = millis() + BOT_RETRY_DELAY_MS;
}

void UnifiedChessGame::updateBotState() {
    switch (botState) {
        case BOT_IDLE:
            // Only ask once the physical board matches the position.
            if (input.mode() != MoveInput::Mode::Play || !input.boardMatches()) return;
            if (botRetryAt != 0 && (long)(millis() - botRetryAt) < 0) return;
            if (!engine->isOnline()) {
                static unsigned long lastWarning = 0;
                if (lastWarning == 0 || millis() - lastWarning > 30000) {
                    Serial.println("Bot is waiting for WiFi (configure it in the web interface or arduino_secrets.h)");
                    lastWarning = millis();
                }
                return;
            }
            startBotMove();
            return;
        case BOT_THINKING:
            switch (engine->poll()) {
                case StockfishClient::State::Running:
                    // The client has its own timeout; this is a safety net.
                    if (millis() - botRequestStartedAt > botRequestTimeoutMs + 10000) {
                        engine->cancel();
                        botRequestFailed("no answer");
                    }
                    return;
                case StockfishClient::State::Done:
                    handleBotResult(engine->result());
                    return;
                case StockfishClient::State::Failed:
                    botRequestFailed(engine->error());
                    return;
                case StockfishClient::State::Idle:
                    botRequestFailed("request lost");
                    return;
            }
            return;
        case BOT_WAITING_FOR_PLAYER:
            return;  // MoveInput guides the player through the move
    }
}

void UnifiedChessGame::startBotMove() {
    char fen[100];
    record.position().toFEN(fen, sizeof(fen));

    StockfishSettings settings;
    switch (currentBotDifficulty()) {
        case BOT_EASY: settings = StockfishSettings::easy(); break;
        case BOT_MEDIUM: settings = StockfishSettings::medium(); break;
        case BOT_HARD: settings = StockfishSettings::hard(); break;
        case BOT_EXPERT: settings = StockfishSettings::expert(); break;
    }
    if (!engine->start(fen, settings.depth, settings.timeoutMs)) return;  // Busy, try next loop

    Serial.print("Asking Stockfish (depth ");
    Serial.print(settings.depth);
    Serial.print(") for ");
    Serial.print(record.position().whiteToMove ? "white: " : "black: ");
    Serial.println(fen);
    botState = BOT_THINKING;
    botRequestStartedAt = millis();
    botRequestTimeoutMs = settings.timeoutMs;
    ledsNeedRedraw = true;
}

void UnifiedChessGame::handleBotResult(const stockfish::Result& result) {
    Move move;
    if (!record.position().parseUciMove(result.bestMove, move)) {
        Serial.print("Engine suggested an illegal move: ");
        Serial.println(result.bestMove);
        botRequestFailed("illegal move");
        return;
    }
    currentEvaluation = result.centipawns();
    currentMate = result.hasMate ? result.mate : 0;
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
    if (move.isPromotion()) {
        const char* names[] = {"queen", "rook", "bishop", "knight"};
        Serial.print("Then replace the pawn with a ");
        Serial.println(names[strchr("QRBN", move.promotion) - "QRBN"]);
    }
}

// ---------------------------------------------------------------------------
// Networking helpers
// ---------------------------------------------------------------------------

bool UnifiedChessGame::connectToWiFi() {
#if defined(ESP32) || defined(ESP8266)
    // The WiFi manager may already be connected (credentials from the web
    // interface or arduino_secrets.h).
    if (WiFi.status() == WL_CONNECTED) return true;
    // Keep the access point (web interface) running while connecting, and
    // reuse the credentials last used by the WiFi manager if there are any.
    WiFi.mode((WiFi.getMode() & WIFI_AP) ? WIFI_AP_STA : WIFI_STA);
    if (WiFi.SSID().length() > 0) WiFi.begin();
    else WiFi.begin(SECRET_SSID, SECRET_PASS);
    WiFi.setTxPower(WIFI_POWER_11dBm);  // See WiFiManagerESP32::begin()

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
    if (WiFi.status() == WL_CONNECTED) return true;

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
