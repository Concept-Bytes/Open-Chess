#ifndef UNIFIED_CHESS_GAME_H
#define UNIFIED_CHESS_GAME_H

#include "board_driver.h"
#include "chess_game_record.h"
#include "move_input.h"
#include "stockfish_client.h"
#include "stockfish_settings.h"

// Player type for each side
enum PlayerType {
    PLAYER_HUMAN = 0,
    PLAYER_BOT_EASY = 1,
    PLAYER_BOT_MEDIUM = 2,
    PLAYER_BOT_HARD = 3
};

// One game between any combination of humans and Stockfish bots.
//
// update() never blocks for a move: it reads the sensors, feeds them to the
// MoveInput, and redraws the LEDs from its hints. The game history lives in a
// chess::GameRecord, which is the single source of truth for the position.
class UnifiedChessGame {
private:
    BoardDriver* _boardDriver;
    chess::GameRecord record;
    chess::MoveInput input;

    PlayerType whitePlayer;
    PlayerType blackPlayer;
    bool gameStarted;        // begin() was called
    bool setupComplete;      // Board matched the start position once
    bool shouldReturnToSelection;
    unsigned long kingsLiftedSince;
    uint32_t drawnHintsVersion;
    bool ledsNeedRedraw;
    bool gameOverShown;
    bool editMode;           // Move detection off while pieces are rearranged
    chess::GameStatus status;  // Status of the current position (cached)

    // PGN is rebuilt only when the move list changes
    String cachedPgn;
    int cachedPgnPlies;
    bool cachedPgnValid;

    // Bot-related
    StockfishClient defaultEngine;
    StockfishClient* engine;
    float currentEvaluation;      // Centipawns, white's point of view
    int currentMate;              // Moves to mate (+ white mates, - black mates), 0 = none

    enum BotState {
        BOT_IDLE = 0,
        BOT_THINKING = 1,
        BOT_WAITING_FOR_PLAYER = 2  // Player is carrying out the bot's move on the board
    };
    BotState botState;
    chess::Move botMove;          // Move the player is carrying out for the bot
    unsigned long botRetryAt;     // Don't start a new request before this time
    unsigned long botRequestStartedAt;
    unsigned long botRequestTimeoutMs;

    bool connectToWiFi();
    void cancelBotMove();

    bool isBotTurn() const;
    BotDifficulty currentBotDifficulty() const;
    void startBotMove();
    void updateBotState();
    void handleBotResult(const stockfish::Result& result);
    void botRequestFailed(const char* reason);

    void afterPositionChange(bool requireSync);
    bool replacePosition(const chess::Position& position, const char** error);
    const char* phase() const;
    void onMoveCompleted(const chess::Move& move);
    void announceStatus();
    void checkForBothKingsMissing();

    void render();
    void renderHints();
    void renderGameOver();
    void renderEditMode();
    void showBotThinking();
    void showConnectionStatus();

public:
    UnifiedChessGame(BoardDriver* boardDriver);
    ~UnifiedChessGame();

    void begin(PlayerType white, PlayerType black);
    void update();
    void reset();

    // Current position as [rank][file] (rank 0 = rank 1, file 0 = a-file)
    void getBoardState(char boardState[8][8]);

    // Get current FEN string
    String getFEN();

    // Replace the position after a board edit. editBoard comes from the web
    // editor: editBoard[0] is rank 8 and editBoard[r][0] is the a-file.
    // Side to move and castling rights are kept. On failure the game is
    // unchanged and *error (if given) says why.
    bool setBoardFromEditor(char editBoard[8][8], const char** error = nullptr);

    // Replace the position with a FEN (starts a new move history).
    bool loadFEN(const char* fen, const char** error = nullptr);

    // Game state for the web interface, as a JSON object.
    void writeStatusJson(String& out);

    // Edit mode: move detection and the bot are off, the LEDs compare the
    // sensors with the position (white = ok, red = extra piece, dim piece
    // colour = missing). Leaving edit mode always waits for the physical
    // board to match the position before moves are detected again.
    void setEditMode(bool on);
    bool inEditMode() const { return editMode; }

    // Require the physical board to match again before detecting moves.
    void resyncBoard();

    // PGN and undo functionality
    String getPGN();
    bool undoLastMove();
    bool canUndo();

    // Evaluation
    float getEvaluation() { return currentEvaluation; }

    // Player type getters
    PlayerType getWhitePlayer() { return whitePlayer; }
    PlayerType getBlackPlayer() { return blackPlayer; }

    bool isGameOver() const { return record.isOver(); }

    // Replaces the Stockfish client (tests use a fake engine).
    void useEngine(StockfishClient* replacement) { engine = replacement; }

    // Check if should return to game selection
    bool shouldReturnToGameSelection() { return shouldReturnToSelection; }
    void clearReturnToSelectionFlag() { shouldReturnToSelection = false; }
};

#endif // UNIFIED_CHESS_GAME_H
