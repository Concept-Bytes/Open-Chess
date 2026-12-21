# OpenChess - Modular Smart Chess Board

OpenChess is a complete Arduino-based smart chessboard system featuring modular architecture, multiple game modes, and AI integration. Build your own intelligent chess board that can detect piece movements, provide visual feedback, and even play against you using Stockfish AI!

##  Features

- **Any combination of players**: Human or Stockfish (Easy/Medium/Hard) for each side
- **Full chess rules**: castling, en passant, promotion, check, checkmate, stalemate,
  fifty-move rule, threefold repetition and insufficient material
- **LED guidance**: legal moves when you lift a piece, the bot's move to carry out,
  pieces that must be put back, check, and the result at the end of the game
- **Web interface**: live board with evaluation and move list, new game, position
  editor, undo, PGN export and WiFi settings; works without internet on the board's
  own access point
- **Robust move detection**: debounced sensors, captures in any order, and the board
  always re-checks the physical position after edits, undo or pauses
- **Host tests**: chess rules (perft), move detection and whole games on simulated hardware

##  Project Structure

| File | Purpose |
| --- | --- |
| `OpenChess.ino` | Main loop: game selection, mode switching, web requests |
| `board_driver.*` | LEDs, sensor matrix and animations |
| `chess_position.*` | Board representation, legal moves, FEN |
| `chess_game_record.*` | Move history, undo, game status, SAN/PGN |
| `move_input.*` | Turns sensor readings into moves and LED hints |
| `unified_chess_game.*` | One game: players, bot, LEDs, edit mode, status JSON |
| `stockfish_api.*`, `stockfish_client.*` | Stockfish online API: request, parse, async client |
| `wifi_manager_esp32.*` | Access point, WiFi connection, web server and JSON API |
| `html_source/`, `js_source/` | Web interface sources (compiled into headers by `yarn build`) |
| `sensor_test.*` | Sensor and LED test mode |
| `test/` | Host tests (`make -C test`) |

##  Hardware Requirements

### Essential Components
- **Arduino Board**: Nano RP2040 Connect, Uno, or compatible
- **88 NeoPixel Matrix**: GRBW LEDs recommended
- **64 Hall Effect Sensors**: One per square (A3144 or similar)
- **74HC594 Shift Register**: For sensor matrix scanning
- **Chess Pieces with Magnets**: Neodymium magnets embedded in base

### Optional Components
- **WiFi Module**: For AI gameplay (built-in on RP2040 Connect)
- **Power Supply**: 5V for NeoPixels, adequate amperage for 64 LEDs

##  Software Dependencies

### Required Libraries
- **Adafruit NeoPixel v1.14**: Specific version for RP2040 compatibility
- **WiFiNINA**: For boards with WiFi capability
- **Standard Arduino Libraries**: SPI, Wire, etc.

### Installation
1. Open Arduino IDE
2. Go to **Sketch > Include Library > Manage Libraries**
3. Install **Adafruit NeoPixel version 1.14** (not latest!)
4. Install **WiFiNINA** if using WiFi features

##  Quick Start

### 1. Hardware Setup
1. Connect NeoPixel matrix to pin 17
2. Wire shift register: SERpin 2, SRCLKpin 3, RCLKpin 4  
3. Connect column sensors to pins 6-13
4. Embed magnets in chess piece bases

### 2. Software Configuration
1. Copy **arduino_secrets_template.h** to **arduino_secrets.h**
2. Edit **arduino_secrets.h** with your WiFi credentials
3. Generate the web UI headers: `yarn install && yarn build` (or `npm install && npm run build`)
4. Compile and upload **OpenChess.ino**

With arduino-cli (Arduino Nano ESP32):

```sh
arduino-cli compile --fqbn arduino:esp32:nano_nora .
arduino-cli upload --fqbn arduino:esp32:nano_nora -p /dev/ttyACM0 .
```

### Running the tests
The chess logic is tested on the host (no board needed):

```sh
make -C test                    # build and run all tests
make -C test run FILTER=castl   # run tests whose name contains "castl"
```

Tests live in `test/test_*.cpp` and use the tiny framework in `test/minitest.h`.
Firmware sources they need are listed in `FIRMWARE_SRCS` in `test/Makefile`;
`test/stubs/Arduino.h` stands in for the Arduino core. CI runs the tests and
compiles the firmware for every pull request.

### 3. Game Selection

#### On the board
After power-on the board shows the player choices (files h to e):

| Square | White player (rank 4) | Black player (rank 5) |
| --- | --- | --- |
| h | Human (white light) | Human |
| g | Stockfish easy (green) | Stockfish easy |
| f | Stockfish medium (yellow) | Stockfish medium |
| e | Stockfish hard (orange) | Stockfish hard |

Place a piece on one square in each rank; the game starts once both sides are chosen.
A piece on **d5** (red) starts the sensor test instead.

#### In the browser
Connect to the board's own network **OpenChessBoard** (password `chess123`) and open
<http://192.168.4.1>, or open the address the board prints on the serial monitor when it
is on your WiFi. Choose **New game**, pick the players and press **Start game**.

##  How to Play

### Setting up
The LEDs show where pieces belong: white light for white pieces, blue for black.
Red means a piece is on a square that should be empty. The game starts when the board
matches the position (a firework animation plays).

### Moving
- Lift a piece: its square lights up and the legal destinations are shown, captures in red.
- Put it down on a legal square to make the move. Putting it back where it came from
  is not a move.
- Captures: take the captured piece off and put yours in its place, in either order.
- Castling: move the king two squares, then the rook.
- En passant: the LEDs show which pawn to remove.
- Promotion becomes a queen; swap the pawn for a queen.
- If a piece is knocked over or moved by mistake, the LEDs blink where pieces must be
  put back; nothing is recorded until the board matches again.

### Playing against Stockfish
The bot needs the board to be on a WiFi network with internet (Settings page).
While Stockfish thinks, the four corners pulse. Then the piece to move blinks and its
destination lights up; carry out the move on the board. The web page shows the move
(e.g. "Stockfish plays Nf6") with an arrow. Underpromotions are shown there too.

### Editing the position and undo
- **Undo** (Play page) takes back the last move; against a bot it also takes back the
  bot's reply. Put the pieces back as the LEDs show.
- **Edit pieces** pauses move detection so you can rearrange pieces freely. The LEDs then
  compare the board with the position: piece colour = correct, dim = missing, red = extra.
  **Resume play** (on any page) turns detection back on; play continues once the board
  matches the position again.
- The **Edit** page sets up any position (pieces, side to move, castling, or a FEN).
  The board then shows where the pieces must go.

### Ending a game
Lift both kings off the board for a moment to return to the game selection, or start a
new game from the web page. At the end of a game the kings light up: green for the
winner, red for the loser, yellow for both in a draw.

### Sensor test
Every square with a detected piece lights up, on the board and on the web page. Cover
d4, e4, d5 and e5 for two seconds (or use the web page) to leave.

##  Configuration

### WiFi
Either enter your network on the web page (**Settings**; saved on the board), or put it
in `arduino_secrets.h` (copy `arduino_secrets_template.h`). The board always keeps its
own access point **OpenChessBoard** as well.

### Bot strength

| Level | Search depth | Timeout |
| --- | --- | --- |
| Easy | 2 | 15 s |
| Medium | 7 | 20 s |
| Hard | 12 | 30 s |

Depths are in `stockfish_settings.h` (the online API accepts at most 15).

### Hardware Pins
Modify pin assignments in **board_driver.h** if needed.

##  Web API

All endpoints return JSON. POST bodies are JSON.

| Endpoint | Description |
| --- | --- |
| `GET /api/state` | Game state: `phase`, `fen`, `pgn`, `turn`, players, `status`, `result`, `evaluation` (centipawns), `mate`, `lastMove`, `botMove`, `hints` and `occupancy` (64 characters, a1..h8) |
| `POST /api/game` | `{"white":0-3,"black":0-3}` new game, `{"mode":"sensor-test"}`, `{"mode":"menu"}` |
| `POST /api/edit-mode` | `{"on":true}` pauses move detection, `{"on":false}` resumes |
| `POST /api/position` | `{"fen":"..."}` sets a position |
| `POST /api/undo` | Takes back the last move |
| `GET/POST /api/wifi` | WiFi status; `{"ssid":"...","password":"..."}` connects and saves |

Player types: 0 human, 1 easy, 2 medium, 3 hard.

##  Troubleshooting

1. **Board does not react to moves**: check the web page banner. The board waits until
   the pieces match the position (blinking squares), or edit mode is on.
2. **Bot does not move**: the board needs internet; see Settings. Failed requests are
   retried every few seconds.
3. **Sensors not responding**: run the sensor test.
4. **Debug output**: Serial Monitor at 9600 baud.

### Web interface development
Edit `html_source/spa.html`, `html_source/spa.css` and `js_source/spa.js`, then run
`yarn build` to regenerate the headers that are compiled into the firmware.

##  Contributing

Contributions welcome! Areas for enhancement:
- Additional game variants (Chess960, King of the Hill, etc.)
- Bluetooth connectivity
- Mobile app integration
- Tournament mode with time controls
- Opening book integration
- Improved PGN export

##  License

MIT License - See LICENSE file for details.

##  Acknowledgments

- **Stockfish Team**: For the incredible chess engine API
- **Adafruit**: For the excellent NeoPixel library
- **Arduino Community**: For the development platform
- **Chess.com**: For inspiration on digital chess interfaces

---

**Build your own intelligent chess board and experience the future of tabletop gaming!** 

For questions, issues, or contributions, please visit: [GitHub Repository](https://github.com/Concept-Bytes/Open-Chess)
