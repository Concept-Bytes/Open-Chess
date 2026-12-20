#include "board_driver.h"
#include "sensor_test.h"
#include "crash_logger.h"
#include "unified_chess_game.h"

// Uncomment the next line to enable WiFi features (requires compatible board)
#define ENABLE_WIFI  // Currently disabled - RP2040 boards use local mode only
#ifdef ENABLE_WIFI
  // Use different WiFi manager based on board type
  #if defined(ESP32) || defined(ESP8266)
    #include "wifi_manager_esp32.h"  // Full WiFi implementation for ESP32/ESP8266
    #define WiFiManager WiFiManagerESP32
  #elif defined(ARDUINO_SAMD_MKRWIFI1010) || defined(ARDUINO_SAMD_NANO_33_IOT) || defined(ARDUINO_NANO_RP2040_CONNECT)
    #include "wifi_manager.h"  // Full WiFi implementation for boards with WiFiNINA
  #else
    #include "wifi_manager_rp2040.h"  // Placeholder for RP2040 and other boards
    #define WiFiManager WiFiManagerRP2040
  #endif
#endif

// ---------------------------
// Game State and Configuration
// ---------------------------

// Game Mode Definitions
enum GameMode {
  MODE_SELECTION = 0,
  MODE_SENSOR_TEST = 4,
  MODE_UNIFIED_GAME = 6    // Unified game mode (supports any combination)
};

// Global instances
BoardDriver boardDriver;
SensorTest sensorTest(&boardDriver);
UnifiedChessGame unifiedGame(&boardDriver);

#ifdef ENABLE_WIFI
WiFiManager wifiManager;
#endif

// Crash logger
CrashLogger crashLogger;

// Current game state
GameMode currentMode = MODE_SELECTION;
bool modeInitialized = false;

// Game selection state
PlayerType selectedWhitePlayer = PLAYER_HUMAN;
PlayerType selectedBlackPlayer = PLAYER_HUMAN;
int selectedWhiteCol = -1;  // Track which column was selected for white
int selectedBlackCol = -1;  // Track which column was selected for black
bool whiteSelected = false;
bool blackSelected = false;

// ---------------------------
// Function Prototypes
// ---------------------------
void showGameSelection();
void handleGameSelection();
void initializeSelectedMode(GameMode mode);
void displayPauseModeComparison();

// ---------------------------
// SETUP
// ---------------------------
void setup() {
  // Initialize Serial with extended timeout
  Serial.begin(9600);
  
  // Wait for Serial to be ready (critical for RP2040)
  unsigned long startTime = millis();
  while (!Serial && (millis() - startTime < 10000)) {
    // Wait up to 10 seconds for Serial connection
    delay(100);
  }
  
  // Force a delay to ensure Serial is stable
  delay(2000);
  
  Serial.println();
  Serial.println("================================================");
  Serial.println("         OpenChess Starting Up");
  Serial.println("================================================");
  Serial.println("DEBUG: Serial communication established");
  Serial.print("DEBUG: Millis since boot: ");
  Serial.println(millis());
  
  // Initialize crash logger (checks for previous crashes)
  crashLogger.begin();
  
  // Set global instance for WiFi managers to access
  extern void setCrashLogger(CrashLogger* logger);
  setCrashLogger(&crashLogger);
  
  // Enable watchdog timer (8 second timeout)
  crashLogger.enableWatchdog(8);
  
  // Debug board type detection
  Serial.println("DEBUG: Board type detection:");
  #if defined(ESP32)
  Serial.println("  - Detected: ESP32");
  #elif defined(ESP8266)
  Serial.println("  - Detected: ESP8266");
  #elif defined(ARDUINO_SAMD_MKRWIFI1010)
  Serial.println("  - Detected: ARDUINO_SAMD_MKRWIFI1010");
  #elif defined(ARDUINO_SAMD_NANO_33_IOT)
  Serial.println("  - Detected: ARDUINO_SAMD_NANO_33_IOT");
  #elif defined(ARDUINO_NANO_RP2040_CONNECT)
  Serial.println("  - Detected: ARDUINO_NANO_RP2040_CONNECT");
  #else
  Serial.println("  - Detected: Unknown/Other board type");
  #endif
  
  // Check which mode is compiled
#ifdef ENABLE_WIFI
  Serial.println("DEBUG: Compiled with ENABLE_WIFI defined");
#else
  Serial.println("DEBUG: Compiled without ENABLE_WIFI (local mode only)");
#endif

  Serial.println("DEBUG: About to initialize board driver...");
  // Initialize board driver
  boardDriver.begin();
  Serial.println("DEBUG: Board driver initialized successfully");

#ifdef ENABLE_WIFI
  Serial.println();
  Serial.println("=== WiFi Mode Enabled ===");
  Serial.println("DEBUG: About to initialize WiFi Manager...");
  Serial.println("DEBUG: This will attempt to create Access Point");
  
  // Initialize WiFi Manager
  wifiManager.begin();
  
  Serial.println("DEBUG: WiFi Manager initialization completed");
  Serial.println("If WiFi AP was created successfully, you should see:");
  Serial.println("- Network name: OpenChessBoard");
  Serial.println("- Password: chess123");
  Serial.println("- Web interface: http://192.168.4.1");
  Serial.println("Or place a piece on the board for local selection");
#else
  Serial.println();
  Serial.println("=== Local Mode Only ===");
  Serial.println("WiFi features are disabled in this build");
  Serial.println("To enable WiFi: Uncomment #define ENABLE_WIFI and recompile");
#endif

  Serial.println();
  Serial.println("=== Game Selection Mode ===");
  Serial.println("DEBUG: About to show game selection LEDs...");

  // Show game selection interface
  showGameSelection();
  
  Serial.println("Choose players by placing a piece on a lit square:");
  Serial.println("  Rank 4 (white player) and rank 5 (black player), files h..e:");
  Serial.println("  white = Human, green = Easy AI, yellow = Medium AI, orange = Hard AI");
  Serial.println("  Red square on d5: Sensor Test");
  Serial.println("================================================");
  Serial.println("         Setup Complete - Entering Main Loop");
  Serial.println("================================================");
}

// ---------------------------
// MAIN LOOP
// ---------------------------
void loop() {
  static unsigned long lastDebugPrint = 0;
  static unsigned long lastWatchdogFeed = 0;
  static bool firstLoop = true;
  
  if (firstLoop) {
    Serial.println("DEBUG: Entered main loop - system is running");
    firstLoop = false;
  }
  
  // Feed watchdog timer regularly (every 2 seconds)
  if (millis() - lastWatchdogFeed > 2000) {
    crashLogger.feedWatchdog();
    lastWatchdogFeed = millis();
  }
  
  // Print periodic status every 10 seconds
  if (millis() - lastDebugPrint > 10000) {
    Serial.print("DEBUG: Loop running, uptime: ");
    Serial.print(millis() / 1000);
    Serial.println(" seconds");
    lastDebugPrint = millis();
  }

#ifdef ENABLE_WIFI
  // Handle WiFi clients
  wifiManager.handleClient();
  
  // Check for pending undo request from WiFi
  if (wifiManager.hasPendingUndoRequest()) {
    Serial.println("Processing undo request from WiFi interface...");
    
    bool undoSuccess = false;
    if (currentMode == MODE_UNIFIED_GAME && modeInitialized) {
      undoSuccess = unifiedGame.undoLastMove();
      Serial.println(undoSuccess ? "Move undone" : "No moves to undo");
    } else {
      Serial.println("Warning: Undo requested but not in a supported mode");
    }

    wifiManager.setUndoResult(undoSuccess);
    wifiManager.clearUndoRequest();
  }
  
  // Check for pending board edits from WiFi
  char editBoard[8][8];
  if (wifiManager.getPendingBoardEdit(editBoard)) {
    Serial.println("Applying board edit from WiFi interface...");
    
    if (currentMode == MODE_UNIFIED_GAME && modeInitialized) {
      unifiedGame.setBoardFromEditor(editBoard);
    } else {
      Serial.println("Warning: Board edit received but no active game mode");
    }

    wifiManager.clearPendingEdit();
  }
  
  // Update board state for WiFi display
  static unsigned long lastBoardUpdate = 0;
  if (millis() - lastBoardUpdate > 500) { // Update every 500ms
    char currentBoard[8][8];
    bool boardUpdated = false;
    
    float evaluation = 0.0;
    String pgn = "";
    String fen = "";
    if (currentMode == MODE_UNIFIED_GAME && modeInitialized) {
      unifiedGame.getBoardState(currentBoard);
      evaluation = unifiedGame.getEvaluation();
      pgn = unifiedGame.getPGN();
      fen = unifiedGame.getFEN();
      boardUpdated = true;
    }
    
    if (boardUpdated) {
      wifiManager.updateBoardState(currentBoard, evaluation, pgn, fen);
    }
    
    lastBoardUpdate = millis();
  }
  
  // Check for WiFi game selection (unified game mode)
  if (wifiManager.hasPlayerSelection()) {
    PlayerType wifiWhitePlayer = wifiManager.getSelectedWhitePlayer();
    PlayerType wifiBlackPlayer = wifiManager.getSelectedBlackPlayer();
    Serial.print("DEBUG: WiFi game selection detected - White: ");
    Serial.print(wifiWhitePlayer);
    Serial.print(", Black: ");
    Serial.println(wifiBlackPlayer);
    
    selectedWhitePlayer = wifiWhitePlayer;
    selectedBlackPlayer = wifiBlackPlayer;
    currentMode = MODE_UNIFIED_GAME;
    modeInitialized = false;
    boardDriver.clearAllLEDs();
    wifiManager.resetGameSelection();
    
    // Brief confirmation animation
    for (int i = 0; i < 3; i++) {
      boardDriver.setSquareLED(3, 3, 0, 255, 0, 0); // Green flash
      boardDriver.setSquareLED(3, 4, 0, 255, 0, 0);
      boardDriver.setSquareLED(4, 3, 0, 255, 0, 0);
      boardDriver.setSquareLED(4, 4, 0, 255, 0, 0);
      boardDriver.showLEDs();
      delay(200);
      boardDriver.clearAllLEDs();
      delay(200);
    }
  }
#endif

  if (currentMode == MODE_SELECTION) {
    handleGameSelection();
  } else {
    static bool modeChangeLogged = false;
    if (!modeChangeLogged) {
      Serial.print("DEBUG: Mode changed to: ");
      Serial.println(currentMode);
      modeChangeLogged = true;
    }
    // Initialize the selected mode if not already done
    if (!modeInitialized) {
      initializeSelectedMode(currentMode);
      modeInitialized = true;
    }
    
    // Run the current game mode (only if move detection is not paused)
    bool isPaused = false;
#ifdef ENABLE_WIFI
    isPaused = wifiManager.isMoveDetectionPaused();
#endif
    static bool wasPaused = false;
    if (wasPaused && !isPaused && currentMode == MODE_UNIFIED_GAME && modeInitialized) {
      // Pieces may have been moved while paused: wait for the board to match.
      unifiedGame.resyncBoard();
    }
    wasPaused = isPaused;
    if (!isPaused) {
      switch (currentMode) {
        case MODE_SENSOR_TEST:
          sensorTest.update();
          break;
        case MODE_UNIFIED_GAME:
          unifiedGame.update();
          // Check if we should return to game selection (e.g., both kings missing)
          if (unifiedGame.shouldReturnToGameSelection()) {
            Serial.println("Returning to game selection mode...");
            unifiedGame.clearReturnToSelectionFlag();
            unifiedGame.reset();
            currentMode = MODE_SELECTION;
            modeInitialized = false;
            showGameSelection();
          }
          break;
        default:
          currentMode = MODE_SELECTION;
          modeInitialized = false;
          showGameSelection();
          break;
      }
    } else {
      // When paused, display comparison between physical board and internal state
      if (modeInitialized) {
        displayPauseModeComparison();
      }
    }
  }
  
  delay(50); // Small delay to prevent overwhelming the system
}

// ---------------------------
// GAME SELECTION FUNCTIONS
// ---------------------------

// Player options are on rank 4 (white) and rank 5 (black). Option i sits on
// physical column i of the sensor matrix, which is file h, g, f, e.
const int SELECTION_FILES[4] = {7, 6, 5, 4};
const int WHITE_SELECTION_RANK = 3;  // rank 4
const int BLACK_SELECTION_RANK = 4;  // rank 5
const int SENSOR_TEST_RANK = 4;      // d5
const int SENSOR_TEST_FILE = 3;
const PlayerType SELECTION_PLAYERS[4] = {PLAYER_HUMAN, PLAYER_BOT_EASY, PLAYER_BOT_MEDIUM, PLAYER_BOT_HARD};
const char* PLAYER_NAMES[4] = {"Human", "Easy AI", "Medium AI", "Hard AI"};

void setSelectionLED(int rank, int option) {
  int file = SELECTION_FILES[option];
  switch (option) {
    case 0: boardDriver.setSquareLED(rank, file, 0, 0, 0, 255); break;  // Human - white
    case 1: boardDriver.setSquareLED(rank, file, 0, 255, 0); break;     // Easy AI - green
    case 2: boardDriver.setSquareLED(rank, file, 255, 255, 0); break;   // Medium AI - yellow
    case 3: boardDriver.setSquareLED(rank, file, 255, 165, 0); break;   // Hard AI - orange
  }
}

// Draws the selection squares: all options for a side that has not chosen
// yet, only the chosen option otherwise. flashOption/flashRank blink green.
void drawGameSelection(int flashRank = -1, int flashOption = -1) {
  for (int row = 0; row < 8; row++)
    for (int col = 0; col < 8; col++)
      boardDriver.setSquareLED(row, col, 0, 0, 0, 0);
  for (int option = 0; option < 4; option++) {
    if (!whiteSelected || selectedWhiteCol == option) setSelectionLED(WHITE_SELECTION_RANK, option);
    if (!blackSelected || selectedBlackCol == option) setSelectionLED(BLACK_SELECTION_RANK, option);
  }
  if (!whiteSelected && !blackSelected) boardDriver.setSquareLED(SENSOR_TEST_RANK, SENSOR_TEST_FILE, 255, 0, 0);
  if (flashOption >= 0) boardDriver.setSquareLED(flashRank, SELECTION_FILES[flashOption], 0, 255, 0);
  boardDriver.showLEDs();
}

void showGameSelection() {
  drawGameSelection();
}

void flashSelection(int rank, int option) {
  for (int i = 0; i < 3; i++) {
    drawGameSelection(rank, option);
    delay(200);
    drawGameSelection();
    delay(200);
  }
}

void handleGameSelection() {
  boardDriver.readSensors();

  for (int option = 0; option < 4 && !whiteSelected; option++) {
    if (boardDriver.getSensorState(WHITE_SELECTION_RANK, SELECTION_FILES[option])) {
      selectedWhitePlayer = SELECTION_PLAYERS[option];
      selectedWhiteCol = option;
      whiteSelected = true;
      Serial.print("White player selected: ");
      Serial.println(PLAYER_NAMES[option]);
      flashSelection(WHITE_SELECTION_RANK, option);
    }
  }

  for (int option = 0; option < 4 && !blackSelected; option++) {
    if (boardDriver.getSensorState(BLACK_SELECTION_RANK, SELECTION_FILES[option])) {
      selectedBlackPlayer = SELECTION_PLAYERS[option];
      selectedBlackCol = option;
      blackSelected = true;
      Serial.print("Black player selected: ");
      Serial.println(PLAYER_NAMES[option]);
      flashSelection(BLACK_SELECTION_RANK, option);
    }
  }

  if (!whiteSelected && !blackSelected && boardDriver.getSensorState(SENSOR_TEST_RANK, SENSOR_TEST_FILE)) {
    Serial.println("Sensor Test mode selected!");
    currentMode = MODE_SENSOR_TEST;
    modeInitialized = false;
    boardDriver.clearAllLEDs();
    delay(500);
    return;
  }

  if (whiteSelected && blackSelected) {
    Serial.println("Both players selected! Starting unified chess game...");
    currentMode = MODE_UNIFIED_GAME;
    modeInitialized = false;
    whiteSelected = false;
    blackSelected = false;
    selectedWhiteCol = -1;
    selectedBlackCol = -1;
    boardDriver.clearAllLEDs();
    delay(500);
  }

  delay(50);
}

void initializeSelectedMode(GameMode mode) {
  switch (mode) {
    case MODE_SENSOR_TEST:
      Serial.println("Starting Sensor Test...");
      sensorTest.begin();
      break;
    case MODE_UNIFIED_GAME:
      Serial.println("Starting Unified Chess Game...");
      unifiedGame.begin(selectedWhitePlayer, selectedBlackPlayer);
      break;
    default:
      currentMode = MODE_SELECTION;
      modeInitialized = false;
      showGameSelection();
      break;
  }
}

// Display comparison between physical board sensors and internal board state when paused
void displayPauseModeComparison() {
  // Read current sensor state
  boardDriver.readSensors();
  
  // Get current board state from active game mode
  char boardState[8][8];
  bool hasBoardState = false;
  
  switch (currentMode) {
    case MODE_UNIFIED_GAME:
      unifiedGame.getBoardState(boardState);
      hasBoardState = true;
      break;
    default:
      // No board state available for this mode
      break;
  }
  
  if (!hasBoardState) {
    // If no board state, just clear LEDs
    boardDriver.clearAllLEDs();
    return;
  }
  
  // Compare sensors with board state and set LEDs
  for (int row = 0; row < 8; row++) {
    for (int col = 0; col < 8; col++) {
      bool sensorHasPiece = boardDriver.getSensorState(row, col);
      bool boardHasPiece = (boardState[row][col] != ' ');
      
      if (sensorHasPiece && boardHasPiece) {
        // White light: piece present AND board state has piece (match)
        boardDriver.setSquareLED(row, col, 0, 0, 0, 255); // White using W channel
      } else if (sensorHasPiece && !boardHasPiece) {
        // Red light: piece present BUT board state is empty (extra piece)
        boardDriver.setSquareLED(row, col, 255, 0, 0); // Red
      } else if (!sensorHasPiece && boardHasPiece) {
        // Blue light: board state has piece BUT no piece present (missing piece)
        boardDriver.setSquareLED(row, col, 0, 0, 255); // Blue
      } else {
        // Both empty: turn off LED
        boardDriver.setSquareLED(row, col, 0, 0, 0, 0);
      }
    }
  }
  
  boardDriver.showLEDs();
}
