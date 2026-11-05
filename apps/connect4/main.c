// Connect Four for the Pocket SDK: a start menu (vs the computer at
// Easy/Medium/Hard, 2 players on one device, or resume a saved game), then a
// 7x6 grid. Left/Right move the drop cursor one column; Confirm drops a
// disc under gravity into the lowest open row of that column; a full column
// shows a short message. Holding Confirm undoes the last human drop (and,
// against the computer, its reply too -- see maybeMoveAi()). Player 1's
// discs are drawn solid, Player 2's as a ring, since this 1-bit panel can't
// use colour; Player 1 always drops first.
//
// Gas: every call into the app gets a fixed wasm3 gas budget and the device
// has no timer callbacks, so the computer's reply must finish inside the
// same event() call as the human's drop. The AI checks for an immediate win
// or an immediate block first (cheap: at most 7 one-ply simulations each),
// then -- only if neither applies -- runs a negamax search with alpha-beta
// pruning that is hard-capped by a node budget (NODE_CAP): once g_iters
// reaches it, every further node is scored by the cheap static eval instead
// of being expanded, so the search degrades to a shallower/narrower one
// rather than ever exceeding the budget. Unlike apps/chess and apps/othello
// (whose profiling counters are test-only, #ifdef-guarded), g_iters here is
// a real, always-on part of the algorithm: negamax itself consults it.
#include <string.h>

#include "x4.h"

#define COLS 7
#define ROWS 6
#define CELLS (COLS * ROWS)

enum { EMPTY = 0, P1 = 1, P2 = 2 };

static int idx(int col, int row) { return row * COLS + col; }
static int opp(int side) { return side == P1 ? P2 : P1; }

static int colHeight(const uint8_t* b, int col) {
  int h = 0;
  for (int row = 0; row < ROWS; ++row) {
    if (b[idx(col, row)] == EMPTY) break;
    ++h;
  }
  return h;
}
static int colFull(const uint8_t* b, int col) { return colHeight(b, col) >= ROWS; }
static int boardFull(const uint8_t* b) {
  for (int col = 0; col < COLS; ++col)
    if (!colFull(b, col)) return 0;
  return 1;
}

// Drops `side` into `col`'s lowest open row; returns that row, or -1 if full.
static int dropMove(uint8_t* b, int col, int side) {
  const int h = colHeight(b, col);
  if (h >= ROWS) return -1;
  b[idx(col, h)] = (uint8_t)side;
  return h;
}

// long: this is a real, always-on part of the AI's hard cap (see the file
// header), not just a test-time measurement, so it is never #ifdef-guarded.
long g_iters;
#define ITER() (++g_iters)
#define NODE_CAP 2500  // leaves headroom under the brief's <3000/event for the win/block pre-checks and the human drop

static int countLine(const uint8_t* b, int col, int row, int dc, int dr, int side) {
  int n = 0;
  int c = col + dc, r = row + dr;
  while (c >= 0 && c < COLS && r >= 0 && r < ROWS && b[idx(c, r)] == side) {
    ITER();
    ++n;
    c += dc;
    r += dr;
  }
  return n;
}

// Is there a 4-in-a-row of `side` running through (col,row) (the square that
// was just dropped into)? Checks each of the 4 line orientations both ways.
static int winAt(const uint8_t* b, int col, int row, int side) {
  static const int LINES[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
  for (int i = 0; i < 4; ++i) {
    const int dc = LINES[i][0], dr = LINES[i][1];
    const int total = 1 + countLine(b, col, row, dc, dr, side) + countLine(b, col, row, -dc, -dr, side);
    if (total >= 4) return 1;
  }
  return 0;
}

// --- AI ---------------------------------------------------------------
//
// findImmediateWin: the first column where dropping `side` wins right away,
// or -1. Used both for "can I win now" and (with the other side) "must I
// block now".

static int findImmediateWin(const uint8_t* b, int side) {
  for (int col = 0; col < COLS; ++col) {
    if (colFull(b, col)) continue;
    uint8_t tmp[CELLS];
    memcpy(tmp, b, CELLS);
    const int row = dropMove(tmp, col, side);
    if (winAt(tmp, col, row, side)) return col;
  }
  return -1;
}

// Cheap static evaluation: each column's disc-count difference, weighted
// toward the centre (centre columns take part in more possible 4-in-a-rows).
static int evalBoard(const uint8_t* b, int forSide) {
  static const int W[COLS] = {1, 2, 3, 4, 3, 2, 1};
  int score = 0;
  for (int col = 0; col < COLS; ++col) {
    int mine = 0, theirs = 0;
    for (int row = 0; row < ROWS; ++row) {
      ITER();
      const int v = b[idx(col, row)];
      if (v == forSide) ++mine;
      else if (v != EMPTY) ++theirs;
    }
    score += W[col] * (mine - theirs);
  }
  return score;
}

#define WIN_SCORE 1000000
static const int COL_ORDER[COLS] = {3, 2, 4, 1, 5, 0, 6};  // centre-first: better alpha-beta cuts

// Negamax with alpha-beta, hard-capped by g_iters/NODE_CAP (see file header).
static int negamax(uint8_t* b, int side, int depth, int alpha, int beta) {
  ITER();
  if (depth <= 0 || g_iters >= NODE_CAP) return evalBoard(b, side);
  int best = -WIN_SCORE - 1;
  int any = 0;
  for (int k = 0; k < COLS; ++k) {
    const int col = COL_ORDER[k];
    if (colFull(b, col)) continue;
    any = 1;
    uint8_t tmp[CELLS];
    memcpy(tmp, b, CELLS);
    const int row = dropMove(tmp, col, side);
    const int score = winAt(tmp, col, row, side) ? WIN_SCORE : -negamax(tmp, opp(side), depth - 1, -beta, -alpha);
    if (score > best) best = score;
    if (best > alpha) alpha = best;
    if (alpha >= beta || g_iters >= NODE_CAP) break;
  }
  return any ? best : 0;  // a full board (no column to try) is a draw
}

enum { DIFF_EASY, DIFF_MEDIUM, DIFF_HARD };

// Easy's fallback once no immediate win/block applies: centre-weighted and
// randomised, no search (see apps/chess and apps/othello's Easy for the same
// greedy-with-randomness idea).
static int aiMoveEasy(const uint8_t* b) {
  static const int W[COLS] = {1, 2, 3, 4, 3, 2, 1};
  int open[COLS], n = 0;
  for (int col = 0; col < COLS; ++col)
    if (!colFull(b, col)) open[n++] = col;
  if (n == 0) return -1;
  int best = -1;
  for (int i = 0; i < n; ++i)
    if (W[open[i]] > best) best = W[open[i]];
  int cand[COLS], cn = 0;
  for (int i = 0; i < n; ++i)
    if (W[open[i]] >= best - 1) cand[cn++] = open[i];
  return cand[x4_rnd() % (uint32_t)cn];
}

static int aiMoveSearch(const uint8_t* b, int side, int depth) {
  int bestCol = -1, best = -WIN_SCORE - 1;
  for (int k = 0; k < COLS; ++k) {
    const int col = COL_ORDER[k];
    if (colFull(b, col)) continue;
    uint8_t tmp[CELLS];
    memcpy(tmp, b, CELLS);
    const int row = dropMove(tmp, col, side);
    const int score =
        winAt(tmp, col, row, side) ? WIN_SCORE : -negamax(tmp, opp(side), depth - 1, -WIN_SCORE - 1, WIN_SCORE + 1);
    if (bestCol < 0 || score > best) {
      best = score;
      bestCol = col;
    }
    if (g_iters >= NODE_CAP) break;  // the budget is gone: stop opening more root columns too
  }
  return bestCol;
}

static int aiMove(const uint8_t* b, int side, int difficulty) {
  const int win = findImmediateWin(b, side);
  if (win >= 0) return win;
  const int block = findImmediateWin(b, opp(side));
  if (block >= 0) return block;
  if (difficulty == DIFF_EASY) return aiMoveEasy(b);
  return aiMoveSearch(b, side, difficulty == DIFF_MEDIUM ? 3 : 5);
}

// --- The app ---------------------------------------------------------------

enum { SCR_MENU, SCR_DIFF, SCR_GAME };
enum { MODE_VS_COMPUTER, MODE_TWO_PLAYER };
enum { GAME_NONE, GAME_P1_WINS, GAME_P2_WINS, GAME_DRAW };
enum { MSG_NONE, MSG_FULL };

typedef struct {
  uint8_t valid;
  uint8_t mode, difficulty;
  uint8_t board[CELLS];
  uint8_t turn;
} SaveGame;
#define SAVE_SIZE 46
_Static_assert(sizeof(SaveGame) == SAVE_SIZE, "manifest.json \"save\" must match");

static int screen, menuSel, diffSel;
static int mode, difficulty, hasSave;
static uint8_t board[CELLS], prevBoard[CELLS];
static int turn, prevTurn;
static int hasPrev;
static int lastCol, lastRow, hasLastMove;
static int gameOver;
static int cx;
static int msg;
static int dirty;

static int th(void) { return x4_lang() == 1; }

static int checkGameOverAfter(int col, int row, int side) {
  if (winAt(board, col, row, side)) return side == P1 ? GAME_P1_WINS : GAME_P2_WINS;
  if (boardFull(board)) return GAME_DRAW;
  return GAME_NONE;
}

// If it is the computer's move, plays it right away (see the file header:
// the search is budget-capped to finish inside this same event() call).
static void maybeMoveAi(void) {
  if (gameOver || mode == MODE_TWO_PLAYER || turn == P1) return;
  const int col = aiMove(board, turn, difficulty);
  if (col < 0) {
    gameOver = GAME_DRAW;
    dirty = 1;
    return;
  }
  const int row = dropMove(board, col, turn);
  lastCol = col;
  lastRow = row;
  hasLastMove = 1;
  gameOver = checkGameOverAfter(col, row, turn);
  if (!gameOver) turn = opp(turn);
  dirty = 1;
}

static void startNewGame(void) {
  memset(board, EMPTY, sizeof(board));
  turn = P1;  // Player 1 (human, in vs-computer mode) always drops first
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  cx = COLS / 2;
  screen = SCR_GAME;
  dirty = 1;
}

X4_EXPORT(init) void init(void) {
  SaveGame sg;
  hasSave = x4_load(&sg, sizeof(sg)) == sizeof(sg) && sg.valid;
  if (hasSave) {
    mode = sg.mode;
    difficulty = sg.difficulty;
    memcpy(board, sg.board, CELLS);
    turn = sg.turn;
  }
  screen = SCR_MENU;
  menuSel = diffSel = 0;
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
}

X4_EXPORT(exit) void exit_(void) {
  if (!dirty) return;
  SaveGame sg;
  memset(&sg, 0, sizeof(sg));
  sg.valid = screen == SCR_GAME;
  sg.mode = (uint8_t)mode;
  sg.difficulty = (uint8_t)difficulty;
  memcpy(sg.board, board, CELLS);
  sg.turn = (uint8_t)turn;
  x4_save(&sg, sizeof(sg));
}

static int menuCount(void) { return hasSave ? 3 : 2; }

static int menuEvent(int ev) {
  const int n = menuCount();
  if (ev == X4_UP || ev == X4_LEFT) {
    menuSel = (menuSel + n - 1) % n;
    return 1;
  }
  if (ev == X4_DOWN || ev == X4_RIGHT) {
    menuSel = (menuSel + 1) % n;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  int idx2 = menuSel;
  if (hasSave) {
    if (idx2 == 0) {
      screen = SCR_GAME;
      hasPrev = 0;
      hasLastMove = 0;
      msg = MSG_NONE;
      return 1;
    }
    --idx2;
  }
  if (idx2 == 0) {
    diffSel = 1;  // default Medium
    screen = SCR_DIFF;
    return 1;
  }
  mode = MODE_TWO_PLAYER;
  startNewGame();
  return 1;
}

static int diffEvent(int ev) {
  if (ev == X4_UP || ev == X4_LEFT) {
    diffSel = (diffSel + 2) % 3;
    return 1;
  }
  if (ev == X4_DOWN || ev == X4_RIGHT) {
    diffSel = (diffSel + 1) % 3;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  mode = MODE_VS_COMPUTER;
  difficulty = diffSel;
  startNewGame();
  return 1;
}

static void undo(void) {
  memcpy(board, prevBoard, CELLS);
  turn = prevTurn;
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  dirty = 1;
}

static int gameEvent(int ev) {
  if (gameOver) {
    if (ev == X4_CONFIRM) {
      screen = SCR_MENU;
      return 1;
    }
    if (ev == X4_CONFIRM_HOLD && hasPrev) {
      undo();
      return 1;
    }
    return 0;
  }
  if (ev == X4_CONFIRM_HOLD) {
    if (hasPrev) undo();
    return 1;
  }
  if (ev == X4_LEFT) {
    cx = (cx + COLS - 1) % COLS;
    msg = MSG_NONE;
    return 1;
  }
  if (ev == X4_RIGHT) {
    cx = (cx + 1) % COLS;
    msg = MSG_NONE;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  if (colFull(board, cx)) {
    msg = MSG_FULL;
    return 1;
  }
  memcpy(prevBoard, board, CELLS);
  prevTurn = turn;
  hasPrev = 1;
  const int row = dropMove(board, cx, turn);
  lastCol = cx;
  lastRow = row;
  hasLastMove = 1;
  msg = MSG_NONE;
  gameOver = checkGameOverAfter(cx, row, turn);
  dirty = 1;
  if (!gameOver) {
    turn = opp(turn);
    maybeMoveAi();
  }
  return 1;
}

X4_EXPORT(event) int event(int ev) {
  if (screen == SCR_MENU) return menuEvent(ev);
  if (screen == SCR_DIFF) return diffEvent(ev);
  return gameEvent(ev);
}

// --- Rendering -------------------------------------------------------------

static void renderMenu(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "เรียงสี่" : "Connect Four");
  static const char* EN[] = {"Resume", "vs Computer", "2 players"};
  static const char* TH[] = {"เล่นต่อ", "เล่นกับเครื่อง", "สองผู้เล่น"};
  const int base = hasSave ? 0 : 1;
  const int n = menuCount();
  const int lh = x4_lineh(X4_UI12), rowH = lh + 24, gap = 8, top = x4_top() + 24;
  for (int i = 0; i < n; ++i) {
    const int y = top + i * (rowH + gap), on = i == menuSel;
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    x4_text(side + 16, y + (rowH - lh) / 2, t ? TH[i + base] : EN[i + base], X4_UI12, flags);
  }
  x4_hints(0, t ? "เลือก" : "Select", "<", ">");
}

static void renderDiff(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "ระดับความยาก" : "Difficulty");
  static const char* EN[] = {"Easy", "Medium", "Hard"};
  static const char* TH[] = {"ง่าย", "ปานกลาง", "ยาก"};
  const int lh = x4_lineh(X4_UI12), rowH = lh + 24, gap = 8, top = x4_top() + 24;
  for (int i = 0; i < 3; ++i) {
    const int y = top + i * (rowH + gap), on = i == diffSel;
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    x4_text(side + 16, y + (rowH - lh) / 2, t ? TH[i] : EN[i], X4_UI12, flags);
  }
  x4_hints(0, t ? "เลือก" : "Select", "<", ">");
}

// A disc drawn as a filled circle (Player 1: solid; Player 2: a ring), the
// same solid-vs-outline convention apps/othello uses for its two colours.
static void drawDisc(int x, int y, int size, int side) {
  x4_rfill(x, y, size, size, size / 2, X4_BLACK);
  if (side == P2) {
    const int t = size / 6 > 2 ? size / 6 : 2;
    x4_rfill(x + t, y + t, size - 2 * t, size - 2 * t, (size - 2 * t) / 2, X4_WHITE);
  }
}

static void renderGame(void) {
  const int t = th(), wd = x4_width(), top = x4_top(), bottom = x4_bottom();
  x4_title(t ? "เรียงสี่" : "Connect Four");

  x4_text(24, top + 4, turn == P1 ? (t ? "ตาผู้เล่น 1" : "Player 1's turn") : (t ? "ตาผู้เล่น 2" : "Player 2's turn"),
          X4_UI10, 0);
  drawDisc(wd - 24 - 16, top + 2, 16, turn);

  const int avail = bottom - top - 64;
  int boardW = wd - 32;
  int cell = boardW / COLS;
  if (cell * ROWS > avail) cell = avail / ROWS;
  const int gx = (wd - cell * COLS) / 2, gy = top + 34;

  // A downward-pointing marker above the selected column.
  {
    const int ax = gx + cx * cell + cell / 2, ay = gy - 14;
    x4_fill(ax - 2, ay, 4, 8, X4_BLACK);
    x4_fill(ax - 6, ay + 6, 12, 2, X4_BLACK);
    x4_fill(ax - 4, ay + 8, 8, 2, X4_BLACK);
    x4_fill(ax - 2, ay + 10, 4, 2, X4_BLACK);
  }

  for (int screenRow = 0; screenRow < ROWS; ++screenRow) {
    const int row = ROWS - 1 - screenRow;  // row 0 (gravity's bottom) draws at the screen bottom
    for (int col = 0; col < COLS; ++col) {
      const int px = gx + col * cell, py = gy + screenRow * cell;
      x4_fill(px, py, cell, cell, X4_WHITE);
      x4_frame(px, py, cell, cell, 1, X4_DARK);
      const int v = board[idx(col, row)];
      if (v != EMPTY) {
        const int m = cell / 8;
        drawDisc(px + m, py + m, cell - 2 * m, v);
      }
      if (hasLastMove && col == lastCol && row == lastRow) x4_frame(px + 1, py + 1, cell - 2, cell - 2, 2, X4_BLACK);
    }
  }

  const int msgY = gy + cell * ROWS + 14;
  if (gameOver == GAME_P1_WINS) {
    x4_text(wd / 2, msgY, t ? "ผู้เล่น 1 ชนะ" : "Player 1 wins", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_P2_WINS) {
    x4_text(wd / 2, msgY, t ? "ผู้เล่น 2 ชนะ" : "Player 2 wins", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_DRAW) {
    x4_text(wd / 2, msgY, t ? "เสมอ" : "Draw", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (msg == MSG_FULL) {
    x4_text(wd / 2, msgY, t ? "ช่องนี้เต็ม" : "Column full", X4_UI10, X4_CENTER);
  } else {
    x4_text(wd / 2, msgY, t ? "กด Confirm ค้างเพื่อย้อนกลับ" : "Hold Confirm to undo", X4_UI10, X4_CENTER);
  }
  x4_hints(0, t ? "หยอด" : "Drop", "<", ">");
}

X4_EXPORT(render) void render(void) {
  if (screen == SCR_MENU) renderMenu();
  else if (screen == SCR_DIFF) renderDiff();
  else renderGame();
}
