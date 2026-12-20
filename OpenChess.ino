#include "board_driver.h"
#include "sensor_test.h"
#include "crash_logger.h"
#include "unified_chess_game.h"

// The web interface needs an ESP32 (e.g. Arduino Nano ESP32). Other boards
// run in local mode: game selection on the board, no bot.
#if defined(ESP32)
  #define ENABLE_WIFI
  #include "wifi_manager_esp32.h"
  #define WiFiManager WiFiManagerESP32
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
void returnToGameSelection();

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
  wifiManager.attach(&unifiedGame, &boardDriver);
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
  // Web requests are handled here, between game updates, so the game state
  // never changes in the middle of an update.
  wifiManager.setMode(currentMode == MODE_SENSOR_TEST ? "sensor-test"
                      : currentMode == MODE_UNIFIED_GAME ? "game" : "selection",
                      currentMode == MODE_UNIFIED_GAME && modeInitialized);
  wifiManager.handleClient();

  PlayerType webWhite, webBlack;
  switch (wifiManager.takeRequest(webWhite, webBlack)) {
    case WiFiManager::Request::NewGame:
      Serial.println("New game requested from the web interface");
      unifiedGame.reset();
      selectedWhitePlayer = webWhite;
      selectedBlackPlayer = webBlack;
      whiteSelected = blackSelected = false;
      currentMode = MODE_UNIFIED_GAME;
      modeInitialized = false;
      boardDriver.clearAllLEDs();
      break;
    case WiFiManager::Request::SensorTest:
      Serial.println("Sensor test requested from the web interface");
      unifiedGame.reset();
      currentMode = MODE_SENSOR_TEST;
      modeInitialized = false;
      boardDriver.clearAllLEDs();
      break;
    case WiFiManager::Request::Menu:
      returnToGameSelection();
      break;
    case WiFiManager::Request::None:
      break;
  }
#endif

  if (currentMode == MODE_SELECTION) {
    handleGameSelection();
  } else {
    // Initialize the selected mode if not already done
    if (!modeInitialized) {
      initializeSelectedMode(currentMode);
      modeInitialized = true;
    }

    switch (currentMode) {
      case MODE_SENSOR_TEST:
        sensorTest.update();
        if (sensorTest.wantsExit()) returnToGameSelection();
        break;
      case MODE_UNIFIED_GAME:
        unifiedGame.update();
        // Both kings lifted: back to game selection
        if (unifiedGame.shouldReturnToGameSelection()) returnToGameSelection();
        break;
      default:
        returnToGameSelection();
        break;
    }
  }

  delay(20); // Small delay to prevent overwhelming the system
}

void returnToGameSelection() {
  Serial.println("Returning to game selection mode...");
  unifiedGame.clearReturnToSelectionFlag();
  unifiedGame.reset();
  currentMode = MODE_SELECTION;
  modeInitialized = false;
  whiteSelected = blackSelected = false;
  selectedWhiteCol = selectedBlackCol = -1;
  showGameSelection();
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
