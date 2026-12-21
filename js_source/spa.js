// OpenChess web interface: a small single page app without dependencies, so
// it also works on the board's own access point (no internet).
//
// The board is the single source of truth: every view renders from the
// latest /api/state, polled once a second. Actions POST to the board and
// then poll immediately, so all open pages show the same state.
'use strict';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

const PLAYER_NAMES = ['Human', 'Stockfish easy', 'Stockfish medium', 'Stockfish hard'];
const PLAYER_SHORT = ['Human', 'Easy', 'Medium', 'Hard'];
const START_FEN = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1';
const GLYPH = { k: '♚', q: '♛', r: '♜', b: '♝', n: '♞', p: '♟' };
// One character per square in state.hints (order of chess::Hint)
const HINT = { none: '.', present: 'P', origin: 'o', dest: 'd', capture: 'x', from: 'f', to: 't', remove: 'r', missing: 'm', extra: 'e' };

let state = null;          // Latest /api/state
let wifi = null;           // Latest /api/wifi
let flipped = localStorage.getItem('flipped') === '1';

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

function squareName(sq) { return 'abcdefgh'[sq % 8] + (Math.floor(sq / 8) + 1); }
function squareIndex(name) { return (name.charCodeAt(1) - 49) * 8 + (name.charCodeAt(0) - 97); }

// FEN placement -> array of 64 ('' or piece letter), index 0 = a1
function parsePlacement(fen) {
    const squares = new Array(64).fill('');
    const ranks = (fen || '').split(' ')[0].split('/');
    if (ranks.length !== 8) return null;
    for (let r = 0; r < 8; r++) {
        let file = 0;
        for (const ch of ranks[r]) {
            if (/[1-8]/.test(ch)) file += +ch;
            else if (/[pnbrqkPNBRQK]/.test(ch) && file < 8) squares[(7 - r) * 8 + file++] = ch;
            else return null;
        }
        if (file !== 8) return null;
    }
    return squares;
}

function placementToFen(squares) {
    const rows = [];
    for (let rank = 7; rank >= 0; rank--) {
        let row = '', empty = 0;
        for (let file = 0; file < 8; file++) {
            const p = squares[rank * 8 + file];
            if (!p) { empty++; continue; }
            if (empty) { row += empty; empty = 0; }
            row += p;
        }
        rows.push(row + (empty || ''));
    }
    return rows.join('/');
}

let toastTimer = null;
function toast(message, kind = '') {
    const el = $('#toast');
    el.textContent = message;
    el.className = 'toast ' + kind;
    el.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { el.hidden = true; }, 4000);
}

async function request(path, body, timeoutMs = 6000) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), timeoutMs);
    try {
        const res = await fetch(path, body === undefined ? { signal: controller.signal, cache: 'no-store' } : {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(body),
            signal: controller.signal,
        });
        const data = await res.json().catch(() => ({}));
        if (!res.ok && data.success === undefined) data.success = false;
        return data;
    } finally {
        clearTimeout(timer);
    }
}

// POST an action, show its message, refresh the state. Buttons are disabled
// while the request runs so double clicks cannot send it twice.
async function act(path, body, button, timeoutMs) {
    if (button) { button.disabled = true; button.classList.add('busy'); }
    try {
        const data = await request(path, body, timeoutMs);
        if (data.message) toast(data.message, data.success ? 'ok' : 'bad');
        await poll();
        return data;
    } catch (e) {
        toast('The board did not answer. Check the connection.', 'bad');
        return { success: false };
    } finally {
        if (button) { button.disabled = false; button.classList.remove('busy'); }
    }
}

async function copyText(text, what) {
    try {
        await navigator.clipboard.writeText(text);
    } catch (e) {
        // Clipboard API needs https; fall back to a temporary text area.
        const ta = document.createElement('textarea');
        ta.value = text;
        document.body.appendChild(ta);
        ta.select();
        document.execCommand('copy');
        ta.remove();
    }
    toast(what + ' copied', 'ok');
}

// ---------------------------------------------------------------------------
// Board component
// ---------------------------------------------------------------------------

function createBoard(container, onSquare) {
    const board = document.createElement('div');
    board.className = 'board';
    const cells = [];
    for (let i = 0; i < 64; i++) {
        const cell = document.createElement('div');
        cell.addEventListener('click', () => onSquare && onSquare(cell.dataset.sq | 0));
        board.appendChild(cell);
        cells.push(cell);
    }
    const svgNS = 'http://www.w3.org/2000/svg';
    const svg = document.createElementNS(svgNS, 'svg');
    svg.setAttribute('class', 'arrow');
    svg.setAttribute('viewBox', '0 0 8 8');
    svg.innerHTML = '<defs><marker id="ah-' + Math.random().toString(36).slice(2) + '" viewBox="0 0 10 10" refX="5" refY="5" markerWidth="3" markerHeight="3" orient="auto"><path d="M0,0 L10,5 L0,10 z" fill="rgba(74,158,255,0.9)"/></marker></defs><line stroke="rgba(74,158,255,0.85)" stroke-width="0.18" stroke-linecap="round"/>';
    const marker = svg.querySelector('marker');
    const line = svg.querySelector('line');
    line.setAttribute('marker-end', 'url(#' + marker.id + ')');
    board.appendChild(svg);
    container.innerHTML = '';
    container.appendChild(board);

    // view: { pieces[64], ghost[64] bool, marks[64] class string, arrow [from,to] | null, flipped }
    function render(view) {
        const flip = !!view.flipped;
        for (let i = 0; i < 64; i++) {
            const row = Math.floor(i / 8), col = i % 8;
            const rank = flip ? row : 7 - row;
            const file = flip ? 7 - col : col;
            const sq = rank * 8 + file;
            const cell = cells[i];
            cell.dataset.sq = sq;
            const dark = (rank + file) % 2 === 0;
            cell.className = 'sq ' + (dark ? 'dark' : 'light') + (onSquare ? ' clickable' : '') +
                (view.marks && view.marks[sq] ? ' ' + view.marks[sq] : '');
            let html = '';
            const piece = view.pieces ? view.pieces[sq] : '';
            if (piece) {
                const white = piece === piece.toUpperCase();
                html += '<span class="piece ' + (white ? 'w' : 'b') + (view.ghost && view.ghost[sq] ? ' ghost' : '') + '">' +
                    GLYPH[piece.toLowerCase()] + '\uFE0E</span>';
            }
            if (col === 0) html += '<span class="coord rank">' + (rank + 1) + '</span>';
            if (row === 7) html += '<span class="coord file">' + 'abcdefgh'[file] + '</span>';
            if (cell._html !== html) { cell.innerHTML = html; cell._html = html; }
        }
        if (view.arrow) {
            const pos = sq => {
                const rank = Math.floor(sq / 8), file = sq % 8;
                return flip ? [7 - file + 0.5, rank + 0.5] : [file + 0.5, 7 - rank + 0.5];
            };
            const [x1, y1] = pos(view.arrow[0]);
            let [x2, y2] = pos(view.arrow[1]);
            // Stop short so the arrow head sits inside the target square
            const len = Math.hypot(x2 - x1, y2 - y1);
            x2 -= (x2 - x1) / len * 0.3;
            y2 -= (y2 - y1) / len * 0.3;
            line.setAttribute('x1', x1); line.setAttribute('y1', y1);
            line.setAttribute('x2', x2); line.setAttribute('y2', y2);
            svg.style.display = '';
        } else {
            svg.style.display = 'none';
        }
    }
    return { render };
}

// ---------------------------------------------------------------------------
// Router
// ---------------------------------------------------------------------------

const ROUTES = { '/': 'play', '/new': 'new', '/edit': 'edit', '/settings': 'settings' };
const ALIASES = { '/board-view': '/', '/game': '/new', '/board-edit': '/edit', '/config': '/settings' };
let currentView = 'play';

function navigate(path, push = true) {
    path = ALIASES[path] || path;
    if (!ROUTES[path]) path = '/';
    currentView = ROUTES[path];
    for (const view of Object.values(ROUTES)) $('#view-' + view).hidden = view !== currentView;
    $$('.tabs a').forEach(a => a.classList.toggle('active', a.dataset.route === path));
    if (push && location.pathname !== path) history.pushState({}, '', path);
    if (currentView === 'settings') loadWifi();
    if (currentView === 'new') initNewGame();
    if (currentView === 'edit') editor.enter();
    renderAll();
}

document.addEventListener('click', e => {
    const link = e.target.closest('[data-route]');
    if (link && !e.ctrlKey && !e.metaKey) {
        e.preventDefault();
        navigate(link.dataset.route);
    }
});
window.addEventListener('popstate', () => navigate(location.pathname, false));

// ---------------------------------------------------------------------------
// Polling
// ---------------------------------------------------------------------------

let polling = false, failures = 0, pollTimer = null;

async function poll() {
    if (polling) return;
    polling = true;
    try {
        state = await request('/api/state', undefined, 4000);
        failures = 0;
        setLink(true);
    } catch (e) {
        if (++failures >= 2) setLink(false);
    } finally {
        polling = false;
    }
    renderAll();
}

function schedulePoll() {
    clearTimeout(pollTimer);
    pollTimer = setTimeout(async () => {
        if (!document.hidden) await poll();
        schedulePoll();
    }, 1000);
}
document.addEventListener('visibilitychange', () => { if (!document.hidden) poll(); });

function setLink(ok) {
    const link = $('#link');
    link.className = 'link ' + (ok ? 'ok' : 'bad');
    $('#link-text').textContent = ok ? 'Board connected' : 'Board not reachable';
}

function renderAll() {
    const editMode = !!(state && state.valid && state.editMode);
    $('#edit-banner').hidden = !editMode;
    if (currentView === 'play') renderPlay();
    if (currentView === 'edit') editor.render();
    if (currentView === 'new') renderNewGame();
}

// ---------------------------------------------------------------------------
// Play view
// ---------------------------------------------------------------------------

const playBoard = createBoard($('#play-board'));
const sensorBoard = createBoard($('#sensor-board'));

function describe(s) {
    const side = s.turn === 'w' ? 'White' : 'Black';
    const player = s.turn === 'w' ? s.white : s.black;
    const hints = s.hints || '';
    const count = c => hints.split(c).length - 1;
    switch (s.phase) {
        case 'setup': {
            const missing = count(HINT.missing), extra = count(HINT.extra);
            const parts = [];
            if (missing) parts.push(missing + ' to place');
            if (extra) parts.push(extra + ' to remove');
            return ['warn', 'Set up the pieces', parts.join(', ') || 'Almost there…'];
        }
        case 'sync': {
            const missing = count(HINT.missing), extra = count(HINT.extra);
            return ['warn', 'Put the pieces as shown', [missing && missing + ' missing', extra && extra + ' misplaced'].filter(Boolean).join(', ') ||
                'Waiting for the board to settle'];
        }
        case 'edit': return ['warn', 'Edit mode', 'Move detection is paused'];
        case 'play': return ['ok', (s.check ? 'Check! ' : '') + side + ' to move', player === 0 ? 'Make your move on the board' : ''];
        case 'bot-thinking': return ['info', PLAYER_NAMES[player] + ' is thinking…', (s.check ? 'Check. ' : '') + side + ' to move'];
        case 'waiting-wifi': return ['bad', 'Stockfish needs WiFi', 'Connect the board to the internet under Settings'];
        case 'bot-move': {
            const from = s.botMove.slice(0, 2), to = s.botMove.slice(2, 4);
            const promo = s.botMove.length > 4 ? ' and promote to a ' + { q: 'queen', r: 'rook', b: 'bishop', n: 'knight' }[s.botMove[4]] : '';
            return ['info', 'Stockfish plays ' + s.botSan, 'Move the piece ' + from + ' → ' + to + promo];
        }
        case 'game-over': {
            const winner = s.result === '1-0' ? 'White wins' : s.result === '0-1' ? 'Black wins' : 'Draw';
            const why = s.status.charAt(0).toUpperCase() + s.status.slice(1);
            return ['ok', winner + ' · ' + s.result, why + '. Lift both kings to go back to the menu.'];
        }
        default: return ['', 'Starting…', ''];
    }
}

function renderPlay() {
    const s = state;
    const inGame = s && s.valid;
    $('#game').hidden = !inGame;
    $('#no-game').hidden = !!inGame;
    if (!s) return;

    if (!inGame) {
        const sensor = s.mode === 'sensor-test';
        $('#no-game-title').textContent = sensor ? 'Sensor test' : 'No game running';
        $('#no-game-text').textContent = sensor
            ? 'Squares with a detected piece light up here and on the board.'
            : 'Start a game here, or choose players on the board itself.';
        $('#sensor-board').hidden = !sensor;
        $('#exit-sensor-test').hidden = !sensor;
        if (sensor && s.occupancy) {
            const marks = Array.from(s.occupancy, c => (c === '1' ? 'sensed' : ''));
            sensorBoard.render({ marks, flipped });
        }
        return;
    }

    const [kind, title, text] = describe(s);
    $('#banner').className = 'banner ' + kind;
    $('#banner-title').textContent = title;
    $('#banner-text').textContent = text;

    // Board: pieces of the position; during setup/sync the missing ones are
    // ghosts and the hints show what to do.
    const pieces = parsePlacement(s.fen) || new Array(64).fill('');
    const ghost = new Array(64).fill(false);
    const marks = new Array(64).fill('');
    const add = (sq, cls) => { marks[sq] = (marks[sq] ? marks[sq] + ' ' : '') + cls; };
    if (s.lastMove && (s.phase === 'play' || s.phase === 'bot-thinking' || s.phase === 'game-over')) {
        add(squareIndex(s.lastMove.slice(0, 2)), 'last');
        add(squareIndex(s.lastMove.slice(2, 4)), 'last');
    }
    for (let sq = 0; sq < 64; sq++) {
        switch (s.hints[sq]) {
            case HINT.missing: ghost[sq] = true; if (s.phase !== 'setup') add(sq, 'ring'); break;
            case HINT.extra: add(sq, 'bad'); break;
            case HINT.origin: add(sq, 'hl'); break;
            case HINT.dest: add(sq, 'dot'); break;
            case HINT.capture: add(sq, 'capture'); break;
            case HINT.from: case HINT.to: add(sq, 'hl'); break;
            case HINT.remove: add(sq, 'bad'); break;
        }
    }
    if (s.phase === 'edit' && s.occupancy) {
        // Compare what the sensors see with the position, like the LEDs do
        for (let sq = 0; sq < 64; sq++) {
            const sensed = s.occupancy[sq] === '1';
            if (pieces[sq] && !sensed) { ghost[sq] = true; add(sq, 'ring'); }
            if (!pieces[sq] && sensed) add(sq, 'bad');
        }
    }
    if (s.check) {
        const king = pieces.indexOf(s.turn === 'w' ? 'K' : 'k');
        if (king >= 0) add(king, 'check');
    }
    let arrow = null;
    if (s.botMove) arrow = [squareIndex(s.botMove.slice(0, 2)), squareIndex(s.botMove.slice(2, 4))];
    playBoard.render({ pieces, ghost, marks, arrow, flipped });

    renderEval(s);
    renderPlayers(s);
    renderMoves(s);

    $('[data-action="undo"]').disabled = s.plies === 0;
    const toggle = $('#edit-toggle');
    toggle.dataset.action = s.editMode ? 'edit-off' : 'edit-on';
    toggle.textContent = s.editMode ? '▶ Resume play' : '✋ Edit pieces';
    $('#analyse').href = 'https://lichess.org/analysis/' + s.fen.replace(/ /g, '_');
}

function renderEval(s) {
    const evalEl = $('#eval');
    let share, text;
    if (s.mate) {
        share = s.mate > 0 ? 1 : 0;
        text = 'M' + Math.abs(s.mate);
    } else {
        const cp = s.evaluation || 0;
        share = 1 / (1 + Math.exp(-cp / 250));  // Smooth, saturates around ±10
        text = (Math.abs(cp) / 100).toFixed(1);
    }
    $('#eval-fill').style.height = (share * 100).toFixed(1) + '%';
    $('#eval-text').textContent = text;
    evalEl.classList.toggle('black-better', share < 0.5);
    evalEl.classList.toggle('flipped-eval', flipped);
    const bots = s.white !== 0 || s.black !== 0;
    evalEl.style.visibility = bots ? 'visible' : 'hidden';
}

function renderPlayers(s) {
    for (const side of ['white', 'black']) {
        const el = $('#player-' + side);
        $('.name', el).textContent = PLAYER_NAMES[s[side]] || '?';
        el.classList.toggle('to-move', s.phase !== 'game-over' && (s.turn === 'w') === (side === 'white'));
    }
    // Player at the bottom of the board is shown last
    const players = $('.players');
    const bottom = flipped ? 'black' : 'white';
    if (players.lastElementChild.id !== 'player-' + bottom) players.appendChild($('#player-' + bottom));
}

let renderedPgn = null;
function renderMoves(s) {
    $('#result').textContent = s.result !== '*' ? s.result : '';
    if (s.pgn === renderedPgn) return;
    renderedPgn = s.pgn;
    const list = $('#moves');
    list.innerHTML = '';
    const rows = [];
    let num = 1, black = false;
    for (const token of s.pgn.split(/\s+/).filter(Boolean)) {
        let m = token.match(/^(\d+)\.(\.\.)?$/);
        if (m) { num = +m[1]; black = !!m[2]; continue; }
        if (/^(1-0|0-1|1\/2-1\/2|\*)$/.test(token)) continue;
        let row = rows[rows.length - 1];
        if (!row || row.num !== num) { row = { num, white: '', black: '' }; rows.push(row); }
        if (black) { row.black = token; num++; black = false; } else { row.white = token || '…'; black = true; }
    }
    if (!rows.length) {
        list.innerHTML = '<li class="empty-hint">No moves yet</li>';
        return;
    }
    rows.forEach((row, i) => {
        const li = document.createElement('li');
        const last = i === rows.length - 1;
        const lastIsBlack = last && row.black;
        li.innerHTML = '<span class="num">' + row.num + '.</span><span class="' + (last && !lastIsBlack ? 'cur' : '') + '">' +
            (row.white || '…') + '</span><span class="' + (lastIsBlack ? 'cur' : '') + '">' + row.black + '</span>';
        list.appendChild(li);
    });
    list.scrollTop = list.scrollHeight;
}

// ---------------------------------------------------------------------------
// Actions (buttons with data-action, on any view)
// ---------------------------------------------------------------------------

const ACTIONS = {
    'undo': btn => act('/api/undo', {}, btn),
    'edit-on': btn => act('/api/edit-mode', { on: true }, btn),
    'edit-off': btn => act('/api/edit-mode', { on: false }, btn),
    'flip': () => {
        flipped = !flipped;
        localStorage.setItem('flipped', flipped ? '1' : '0');
        renderAll();
    },
    'copy-pgn': () => state && copyText(pgnDocument(), 'PGN'),
    'copy-fen': () => state && copyText(state.fen, 'FEN'),
    'download-pgn': () => {
        if (!state) return;
        const a = document.createElement('a');
        a.href = URL.createObjectURL(new Blob([pgnDocument()], { type: 'application/x-chess-pgn' }));
        a.download = 'openchess-' + new Date().toISOString().slice(0, 10) + '.pgn';
        a.click();
        setTimeout(() => URL.revokeObjectURL(a.href), 1000);
    },
    'sensor-test': btn => confirmEndGame() && act('/api/game', { mode: 'sensor-test' }, btn),
    'menu': btn => confirmEndGame() && act('/api/game', { mode: 'menu' }, btn),
    'edit-start': () => editor.load(START_FEN),
    'edit-clear': () => editor.load('8/8/8/8/8/8/8/8 ' + editor.side + ' - - 0 1'),
    'edit-current': () => state && state.valid && editor.load(state.fen),
    'edit-apply': btn => editor.apply(btn),
};

document.addEventListener('click', e => {
    const btn = e.target.closest('[data-action]');
    if (!btn || btn.disabled) return;
    const handler = ACTIONS[btn.dataset.action];
    if (handler) {
        e.preventDefault();
        handler(btn);
    }
});

function pgnDocument() {
    const s = state;
    const date = new Date().toISOString().slice(0, 10).replace(/-/g, '.');
    const headers = [
        ['Event', 'OpenChess game'], ['Site', 'OpenChess board'], ['Date', date],
        ['White', PLAYER_NAMES[s.white]], ['Black', PLAYER_NAMES[s.black]], ['Result', s.result],
    ];
    const body = s.pgn + (s.result === '*' ? ' *' : '');
    return headers.map(([k, v]) => '[' + k + ' "' + v + '"]').join('\n') + '\n\n' + body.trim() + '\n';
}

function confirmEndGame() {
    if (state && state.valid && state.plies > 0 && state.phase !== 'game-over')
        return confirm('This ends the current game. Continue?');
    return true;
}

// ---------------------------------------------------------------------------
// New game view
// ---------------------------------------------------------------------------

const choice = { white: 0, black: 0 };

(function buildPickers() {
    for (const seg of $$('#view-new .segmented')) {
        PLAYER_SHORT.forEach((name, i) => {
            const b = document.createElement('button');
            b.type = 'button';
            b.textContent = name;
            b.addEventListener('click', () => { choice[seg.dataset.side] = i; renderNewGame(); });
            seg.appendChild(b);
        });
    }
    for (const preset of $$('.preset')) {
        preset.addEventListener('click', () => {
            choice.white = +preset.dataset.white;
            choice.black = +preset.dataset.black;
            startGame(preset);
        });
    }
    $('#start-game').addEventListener('click', e => startGame(e.currentTarget));
})();

function initNewGame() {
    if (state && state.valid) {
        choice.white = state.white;
        choice.black = state.black;
    }
    loadWifi();
}

function renderNewGame() {
    for (const seg of $$('#view-new .segmented')) {
        $$('button', seg).forEach((b, i) => b.classList.toggle('active', choice[seg.dataset.side] === i));
    }
    const bots = choice.white !== 0 || choice.black !== 0;
    $('#bot-warning').hidden = !(bots && wifi && !wifi.connected);
}

async function startGame(button) {
    if (!confirmEndGame()) return;
    const data = await act('/api/game', { white: choice.white, black: choice.black }, button);
    if (data.success) navigate('/');
}

// ---------------------------------------------------------------------------
// Edit view
// ---------------------------------------------------------------------------

const editor = (() => {
    let squares = parsePlacement(START_FEN);
    let side = 'w';
    let tool = 'P';
    const board = createBoard($('#edit-board'), sq => {
        squares[sq] = squares[sq] === tool ? '' : tool;
        if (tool && tool.toLowerCase() === 'k') {
            // Only one king per side: moving it removes the old one
            for (let i = 0; i < 64; i++) if (i !== sq && squares[i] === tool) squares[i] = '';
        }
        syncCastling();
        draw();
    });

    // Palette
    const palette = $('#palette');
    for (const p of ['K', 'Q', 'R', 'B', 'N', 'P', '', 'k', 'q', 'r', 'b', 'n', 'p']) {
        const b = document.createElement('button');
        b.type = 'button';
        if (p) {
            b.innerHTML = '<span class="piece ' + (p === p.toUpperCase() ? 'w' : 'b') + '" style="font-size:inherit">' + GLYPH[p.toLowerCase()] + '\uFE0E</span>';
            b.title = p;
        } else {
            b.textContent = '✕';
            b.className = 'eraser';
            b.title = 'Erase';
        }
        b.dataset.tool = p;
        b.addEventListener('click', () => { tool = p; draw(); });
        palette.appendChild(b);
    }
    // Eraser on its own: put it last in the first row for symmetry
    palette.appendChild(palette.querySelector('.eraser'));

    for (const b of $$('#edit-side button')) {
        b.addEventListener('click', () => { side = b.dataset.side; draw(); });
    }
    for (const box of $$('#edit-castling input')) box.addEventListener('change', draw);

    $('#edit-fen').addEventListener('change', e => {
        if (!load(e.target.value.trim())) toast('That is not a valid FEN', 'bad');
    });

    // Castling only makes sense with king and rook on their home squares
    function castlingPossible(flag) {
        const need = { K: ['e1', 'K', 'h1', 'R'], Q: ['e1', 'K', 'a1', 'R'], k: ['e8', 'k', 'h8', 'r'], q: ['e8', 'k', 'a8', 'r'] }[flag];
        return squares[squareIndex(need[0])] === need[1] && squares[squareIndex(need[2])] === need[3];
    }
    function syncCastling() {
        for (const box of $$('#edit-castling input')) {
            const possible = castlingPossible(box.value);
            box.disabled = !possible;
            if (!possible) box.checked = false;
        }
    }

    function fen() {
        const rights = $$('#edit-castling input').filter(b => b.checked).map(b => b.value).join('') || '-';
        return placementToFen(squares) + ' ' + side + ' ' + rights + ' - 0 1';
    }

    function load(text) {
        const placement = parsePlacement(text);
        if (!placement) return false;
        squares = placement;
        const parts = text.split(/\s+/);
        side = parts[1] === 'b' ? 'b' : 'w';
        const rights = parts[2] || '-';
        for (const box of $$('#edit-castling input')) box.checked = rights.includes(box.value);
        syncCastling();
        draw();
        return true;
    }

    function draw() {
        board.render({ pieces: squares, flipped });
        $$('#palette button').forEach(b => b.classList.toggle('active', b.dataset.tool === tool));
        $$('#edit-side button').forEach(b => b.classList.toggle('active', b.dataset.side === side));
        const input = $('#edit-fen');
        if (document.activeElement !== input) input.value = fen();
    }

    let loadedOnce = false;
    return {
        get side() { return side; },
        load,
        // Called when the view opens: start from the game's position
        enter() {
            if (state && state.valid) {
                load(state.fen);
                loadedOnce = true;
            }
            draw();
        },
        render() {
            const inGame = !!(state && state.valid);
            $('#edit').hidden = !inGame;
            $('#edit-no-game').hidden = inGame;
            if (inGame && !loadedOnce) { load(state.fen); loadedOnce = true; }
            const btn = $('#edit-mode-btn');
            const on = inGame && state.editMode;
            btn.dataset.action = on ? 'edit-off' : 'edit-on';
            btn.textContent = on ? '▶ Resume play' : '✋ Pause (edit mode)';
        },
        async apply(button) {
            const kings = squares.filter(p => p === 'K').length + '' + squares.filter(p => p === 'k').length;
            if (kings !== '11') return toast('Each side needs exactly one king', 'bad');
            const data = await act('/api/position', { fen: fen() }, button);
            if (data.success) navigate('/');
        },
    };
})();

// ---------------------------------------------------------------------------
// Settings view
// ---------------------------------------------------------------------------

async function loadWifi() {
    try {
        wifi = await request('/api/wifi');
    } catch (e) {
        return;
    }
    const rows = [
        ['Internet', wifi.connected ? 'Connected to ' + wifi.ssid : 'Not connected'],
        ['Address', wifi.connected ? wifi.ip : '–'],
        ['Signal', wifi.connected ? wifi.rssi + ' dBm' : '–'],
        ['Own network', wifi.apSsid + ' at ' + wifi.apIp],
    ];
    const list = document.createElement('dl');
    list.className = 'status-list';
    for (const [k, v] of rows) {
        const dt = document.createElement('dt'); dt.textContent = k;
        const dd = document.createElement('dd'); dd.textContent = v;
        list.append(dt, dd);
    }
    $('#wifi-status').replaceWith(list);
    list.id = 'wifi-status';
    const ssid = $('#wifi-ssid');
    if (!ssid.value && wifi.ssid) ssid.value = wifi.ssid;
    renderNewGame();
}

$('#wifi-form').addEventListener('submit', async e => {
    e.preventDefault();
    const button = $('button[type=submit]', e.target);
    toast('Connecting… this takes up to 10 seconds');
    const data = await act('/api/wifi', { ssid: $('#wifi-ssid').value, password: $('#wifi-pass').value }, button, 20000);
    if (data.success) $('#wifi-pass').value = '';
    loadWifi();
});

// ---------------------------------------------------------------------------
// Start
// ---------------------------------------------------------------------------

navigate(location.pathname, false);
poll();
schedulePoll();
