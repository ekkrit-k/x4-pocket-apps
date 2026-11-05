// Othello/Reversi for the Pocket SDK: a start menu (play as Black/White vs
// the computer at Easy/Medium/Hard, 2 players on one device, or resume a
// saved game), then an 8x8 board. Arrows move a square cursor one cell at a
// time; Confirm places a disc on the cursor's square if it is a legal move
// (flips captured discs in every direction they run); an illegal square
// shows a short message. Holding Confirm undoes the last human placement
// (and, against the computer, everything that automatically followed it:
// the computer's reply and any forced passes -- see advance()). A side with
// no legal move passes automatically; the game ends when neither side can
// move, and discs are counted to decide the winner.
//
// Gas: every call into the app gets a fixed wasm3 gas budget and the device
// has no timer callbacks, so the computer's reply (and any chained passes)
// must finish inside the same event() call as the human's move. Medium and
// Hard bound their search breadth with small fixed caps (CAND_CAP/REPLY_CAP
// below) instead of exploring every legal move, so the work per call stays
// a small, constant multiple of one legal-move scan regardless of position
// -- the same approach apps/chess/main.c uses (see its file header).
#include <string.h>

#include "x4.h"

enum { EMPTY = 0, BLACK = 1, WHITE = 2 };
#define MAX_MOVES 40  // a generous bound on simultaneously-legal Othello moves (never close to 64)

// Optionally instrumented (OTHELLO_COUNT_ITERS) so the host test can measure
// the real per-call cost, in lieu of trusting a hand guess at wasm gas. A
// no-op (and thus free) on the device build, where nothing defines it.
#ifdef OTHELLO_COUNT_ITERS
long g_iters;
#define ITER() (++g_iters)
#else
#define ITER() ((void)0)
#endif

static int idxOf(int col, int row) { return row * 8 + col; }
static int colOf(int i) { return i % 8; }
static int rowOf(int i) { return i / 8; }
static int opp(int side) { return side == BLACK ? WHITE : BLACK; }

static const int DIRS[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

// Counts the opponent discs that a `side` disc placed at (col,row) would
// capture by stepping (dc,dr): a run of one-or-more opposite-color discs
// immediately followed by a `side` disc before the edge. 0 otherwise. Never
// mutates the board (used for both legality checks and scoring).
static int countFlipDir(const uint8_t* b, int col, int row, int dc, int dr, int side) {
  const int other = opp(side);
  int c = col + dc, r = row + dr, n = 0;
  while (c >= 0 && c < 8 && r >= 0 && r < 8) {
    ITER();
    const int v = b[idxOf(c, r)];
    if (v == other) {
      ++n;
      c += dc;
      r += dr;
      continue;
    }
    if (v == side && n > 0) return n;
    break;
  }
  return 0;
}

static int isLegal(const uint8_t* b, int col, int row, int side) {
  if (b[idxOf(col, row)] != EMPTY) return 0;
  for (int d = 0; d < 8; ++d)
    if (countFlipDir(b, col, row, DIRS[d][0], DIRS[d][1], side) > 0) return 1;
  return 0;
}

static int totalFlips(const uint8_t* b, int col, int row, int side) {
  int total = 0;
  for (int d = 0; d < 8; ++d) total += countFlipDir(b, col, row, DIRS[d][0], DIRS[d][1], side);
  return total;
}

// Places `side` at (col,row) and flips every captured run. Returns the
// number of discs flipped (0 would mean an illegal move -- callers check
// isLegal first).
static int applyMove(uint8_t* b, int col, int row, int side) {
  b[idxOf(col, row)] = (uint8_t)side;
  int total = 0;
  for (int d = 0; d < 8; ++d) {
    const int dc = DIRS[d][0], dr = DIRS[d][1];
    const int n = countFlipDir(b, col, row, dc, dr, side);
    if (n <= 0) continue;
    int c = col + dc, r = row + dr;
    for (int i = 0; i < n; ++i) {
      b[idxOf(c, r)] = (uint8_t)side;
      c += dc;
      r += dr;
    }
    total += n;
  }
  return total;
}

static int genLegalMoves(const uint8_t* b, int side, int8_t* out, int cap) {
  int n = 0;
  for (int row = 0; row < 8; ++row)
    for (int col = 0; col < 8; ++col) {
      ITER();
      if (n < cap && isLegal(b, col, row, side)) out[n++] = (int8_t)idxOf(col, row);
    }
  return n;
}

static int hasLegalMove(const uint8_t* b, int side) {
  for (int row = 0; row < 8; ++row)
    for (int col = 0; col < 8; ++col) {
      ITER();
      if (isLegal(b, col, row, side)) return 1;
    }
  return 0;
}

static void countDiscs(const uint8_t* b, int* black, int* white) {
  int bk = 0, wh = 0;
  for (int i = 0; i < 64; ++i) {
    if (b[i] == BLACK) ++bk;
    else if (b[i] == WHITE) ++wh;
  }
  *black = bk;
  *white = wh;
}

// --- Evaluation: a classic static corner/edge weight table --------------
// (the de-facto standard Othello positional table; corners strongly good,
// the squares next to them -- which hand the opponent a corner -- strongly
// bad). Score is positive when good for `forSide`.
// clang-format off
static const int8_t WEIGHT[64] = {
  20, -3, 11,  8,  8, 11, -3, 20,
  -3, -7, -4,  1,  1, -4, -7, -3,
  11, -4,  2,  2,  2,  2, -4, 11,
   8,  1,  2, -3, -3,  2,  1,  8,
   8,  1,  2, -3, -3,  2,  1,  8,
  11, -4,  2,  2,  2,  2, -4, 11,
  -3, -7, -4,  1,  1, -4, -7, -3,
  20, -3, 11,  8,  8, 11, -3, 20,
};
// clang-format on

static int evaluate(const uint8_t* b, int forSide) {
  int score = 0;
  for (int i = 0; i < 64; ++i) {
    if (b[i] == EMPTY) continue;
    score += b[i] == forSide ? WEIGHT[i] : -WEIGHT[i];
  }
  return score;
}

// --- AI -------------------------------------------------------------------
//
// Easy: picks by immediate flip count (greedy), randomised among near-best.
// Medium: one ply -- applies each candidate move and scores the resulting
// position with the weight table, randomised among near-best.
// Hard: two plies -- for each candidate move, assumes the opponent replies
// with whichever of *their* candidates leaves us worst off (a minimax), and
// picks the move that maximises that worst case. Candidate breadth at both
// plies is capped (CAND_CAP/REPLY_CAP) by buildCandidates, below, which
// always includes an available corner first: giving one up is usually the
// single worst mistake in Othello, so it must never be the move that gets
// dropped when a position happens to have many legal moves.

enum { DIFF_EASY, DIFF_MEDIUM, DIFF_HARD };
#define CAND_CAP 6
#define REPLY_CAP 3

// Up to `cap` legal squares for `side`: the four corners first (if legal),
// then the rest in board order. Bounded at a fixed small constant
// regardless of how many moves are actually legal, so Medium/Hard's search
// cost never depends on position -- only on CAND_CAP/REPLY_CAP themselves.
static int buildCandidates(const uint8_t* b, int side, int8_t* out, int cap) {
  static const int CORNERS[4] = {0, 7, 56, 63};
  uint8_t used[64];
  memset(used, 0, sizeof(used));
  int n = 0;
  for (int i = 0; i < 4 && n < cap; ++i) {
    const int sq = CORNERS[i];
    if (isLegal(b, colOf(sq), rowOf(sq), side)) {
      out[n++] = (int8_t)sq;
      used[sq] = 1;
    }
  }
  for (int row = 0; row < 8 && n < cap; ++row)
    for (int col = 0; col < 8 && n < cap; ++col) {
      ITER();
      const int sq = idxOf(col, row);
      if (!used[sq] && isLegal(b, col, row, side)) out[n++] = (int8_t)sq;
    }
  return n;
}

static int aiMoveEasy(const uint8_t* b, int side) {
  int8_t moves[MAX_MOVES];
  const int n = genLegalMoves(b, side, moves, MAX_MOVES);
  if (n == 0) return -1;
  int scores[MAX_MOVES], best = -1;
  for (int i = 0; i < n; ++i) {
    scores[i] = totalFlips(b, colOf(moves[i]), rowOf(moves[i]), side);
    if (scores[i] > best) best = scores[i];
  }
  int cand[MAX_MOVES], cn = 0;
  const int margin = 2;
  for (int i = 0; i < n; ++i)
    if (scores[i] >= best - margin) cand[cn++] = i;
  return moves[cand[x4_rnd() % (uint32_t)cn]];
}

static int aiMoveMedium(const uint8_t* b, int side) {
  int8_t cand[CAND_CAP];
  const int n = buildCandidates(b, side, cand, CAND_CAP);
  if (n == 0) return -1;
  int scores[CAND_CAP], best = -2000000;
  for (int i = 0; i < n; ++i) {
    uint8_t next[64];
    memcpy(next, b, 64);
    applyMove(next, colOf(cand[i]), rowOf(cand[i]), side);
    scores[i] = evaluate(next, side);
    if (scores[i] > best) best = scores[i];
  }
  int pick[CAND_CAP], pn = 0;
  const int margin = 15;
  for (int i = 0; i < n; ++i)
    if (scores[i] >= best - margin) pick[pn++] = i;
  return cand[pick[x4_rnd() % (uint32_t)pn]];
}

static int aiMoveHard(const uint8_t* b, int side) {
  int8_t cand[CAND_CAP];
  const int n = buildCandidates(b, side, cand, CAND_CAP);
  if (n == 0) return -1;
  const int other = opp(side);
  int scores[CAND_CAP], best = -2000000;
  for (int i = 0; i < n; ++i) {
    uint8_t after[64];
    memcpy(after, b, 64);
    applyMove(after, colOf(cand[i]), rowOf(cand[i]), side);
    int8_t reply[REPLY_CAP];
    const int rn = buildCandidates(after, other, reply, REPLY_CAP);
    int worst;
    if (rn == 0) {
      worst = evaluate(after, side);  // the opponent would have to pass: good for us as-is
    } else {
      worst = 2000000;
      for (int j = 0; j < rn; ++j) {
        uint8_t leaf[64];
        memcpy(leaf, after, 64);
        applyMove(leaf, colOf(reply[j]), rowOf(reply[j]), other);
        const int s = evaluate(leaf, side);
        if (s < worst) worst = s;
      }
    }
    scores[i] = worst;
    if (worst > best) best = worst;
  }
  // Hard: no randomisation among ties -- take the first best found (corners,
  // being checked first by buildCandidates, win any tie against themselves).
  for (int i = 0; i < n; ++i)
    if (scores[i] == best) return cand[i];
  return cand[0];
}

static int aiMove(const uint8_t* b, int side, int difficulty) {
  if (difficulty == DIFF_EASY) return aiMoveEasy(b, side);
  if (difficulty == DIFF_MEDIUM) return aiMoveMedium(b, side);
  return aiMoveHard(b, side);
}

// --- The app ---------------------------------------------------------------

enum { SCR_MENU, SCR_DIFF, SCR_GAME };
enum { MODE_VS_COMPUTER, MODE_TWO_PLAYER };
enum { GAME_NONE, GAME_BLACK_WINS, GAME_WHITE_WINS, GAME_DRAW };
enum { MSG_NONE, MSG_ILLEGAL };

typedef struct {
  uint8_t valid;
  uint8_t mode, difficulty, humanColor;
  uint8_t board[64];
  uint8_t turn;
} SaveGame;
#define SAVE_SIZE 69
_Static_assert(sizeof(SaveGame) == SAVE_SIZE, "manifest.json \"save\" must match");

static int screen, menuSel, diffSel;
static int mode, difficulty, humanColor, hasSave;
static int pendingHumanColor;
static uint8_t board[64], prevBoard[64];
static int turn, prevTurn;
static int hasPrev;
static int lastMoveSq, hasLastMove;
static int gameOver;
static int cx, cy;
static int msg;
static int passSide;  // the side that most recently had to pass, or 0
static int dirty;

static int th(void) { return x4_lang() == 1; }

static int computeResult(void) {
  int bk, wh;
  countDiscs(board, &bk, &wh);
  if (bk > wh) return GAME_BLACK_WINS;
  if (wh > bk) return GAME_WHITE_WINS;
  return GAME_DRAW;
}

// Resolves consecutive passes and, in vs-computer mode, consecutive AI
// replies, after any move. Each iteration either places a disc or ends the
// game, so this is naturally bounded (and a pass/AI-move chain can only
// happen when few empty squares remain, which also makes aiMove cheaper).
static void advance(void) {
  for (;;) {
    if (gameOver) return;
    if (!hasLegalMove(board, turn)) {
      const int other = opp(turn);
      if (!hasLegalMove(board, other)) {
        gameOver = computeResult();
        return;
      }
      passSide = turn;
      turn = other;
      continue;
    }
    if (mode == MODE_VS_COMPUTER && turn != humanColor) {
      const int sq = aiMove(board, turn, difficulty);
      if (sq < 0) {
        gameOver = computeResult();
        return;
      }
      applyMove(board, colOf(sq), rowOf(sq), turn);
      lastMoveSq = sq;
      hasLastMove = 1;
      passSide = 0;
      turn = opp(turn);
      dirty = 1;
      continue;
    }
    return;  // a human's turn, with a legal move: wait for input
  }
}

static void startNewGame(void) {
  memset(board, EMPTY, sizeof(board));
  board[idxOf(3, 3)] = WHITE;
  board[idxOf(4, 3)] = BLACK;
  board[idxOf(3, 4)] = BLACK;
  board[idxOf(4, 4)] = WHITE;
  turn = BLACK;  // Black always moves first, whichever color the human picked
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  passSide = 0;
  cx = 2;
  cy = 2;
  screen = SCR_GAME;
  dirty = 1;
  advance();
}

X4_EXPORT(init) void init(void) {
  SaveGame sg;
  hasSave = x4_load(&sg, sizeof(sg)) == sizeof(sg) && sg.valid;
  if (hasSave) {
    mode = sg.mode;
    difficulty = sg.difficulty;
    humanColor = sg.humanColor;
    memcpy(board, sg.board, 64);
    turn = sg.turn;
  }
  screen = SCR_MENU;
  menuSel = diffSel = 0;
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  passSide = 0;
}

X4_EXPORT(exit) void exit_(void) {
  if (!dirty) return;
  SaveGame sg;
  memset(&sg, 0, sizeof(sg));
  sg.valid = screen == SCR_GAME;
  sg.mode = (uint8_t)mode;
  sg.difficulty = (uint8_t)difficulty;
  sg.humanColor = (uint8_t)humanColor;
  memcpy(sg.board, board, 64);
  sg.turn = (uint8_t)turn;
  x4_save(&sg, sizeof(sg));
}

static int menuCount(void) { return hasSave ? 4 : 3; }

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
  int idx = menuSel;
  if (hasSave) {
    if (idx == 0) {
      screen = SCR_GAME;
      hasPrev = 0;
      hasLastMove = 0;
      msg = MSG_NONE;
      passSide = 0;
      const int stuck = !hasLegalMove(board, BLACK) && !hasLegalMove(board, WHITE);
      gameOver = stuck ? computeResult() : GAME_NONE;
      return 1;
    }
    --idx;
  }
  if (idx == 0 || idx == 1) {
    pendingHumanColor = idx == 0 ? BLACK : WHITE;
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
  humanColor = pendingHumanColor;
  startNewGame();
  return 1;
}

static void undo(void) {
  memcpy(board, prevBoard, 64);
  turn = prevTurn;
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  passSide = 0;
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
  if (ev >= X4_LEFT && ev <= X4_DOWN) {
    const int dx = ev == X4_LEFT ? -1 : ev == X4_RIGHT ? 1 : 0;
    const int dy = ev == X4_UP ? -1 : ev == X4_DOWN ? 1 : 0;
    cx = (cx + dx + 8) % 8;
    cy = (cy + dy + 8) % 8;
    msg = MSG_NONE;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  if (!isLegal(board, cx, cy, turn)) {
    msg = MSG_ILLEGAL;
    return 1;
  }
  memcpy(prevBoard, board, 64);
  prevTurn = turn;
  hasPrev = 1;
  const int sq = idxOf(cx, cy);
  applyMove(board, cx, cy, turn);
  lastMoveSq = sq;
  hasLastMove = 1;
  passSide = 0;
  turn = opp(turn);
  msg = MSG_NONE;
  dirty = 1;
  advance();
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
  x4_title(t ? "โอเทลโล" : "Othello");
  static const char* EN[] = {"Resume", "Play as Black", "Play as White", "2 players"};
  static const char* TH[] = {"เล่นต่อ", "เล่นเป็นฝ่ายดำ", "เล่นเป็นฝ่ายขาว", "สองผู้เล่น"};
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

// A disc drawn as a filled circle (Black: solid; White: a ring, so the two
// read apart on this 1-bit panel without relying on grey dithering).
static void drawDisc(int x, int y, int size, int color) {
  x4_rfill(x, y, size, size, size / 2, X4_BLACK);
  if (color == WHITE) {
    const int t = size / 6 > 2 ? size / 6 : 2;
    x4_rfill(x + t, y + t, size - 2 * t, size - 2 * t, (size - 2 * t) / 2, X4_WHITE);
  }
}

static void putU(char* p, uint32_t v) {
  char d[10];
  int n = 0;
  do d[n++] = (char)('0' + v % 10); while ((v /= 10) > 0);
  int i = 0;
  for (; n > 0; ++i) p[i] = d[--n];
  p[i] = 0;
}

static void renderGame(void) {
  const int t = th(), wd = x4_width(), top = x4_top(), bottom = x4_bottom();
  x4_title(t ? "โอเทลโล" : "Othello");

  int bk, wh;
  countDiscs(board, &bk, &wh);
  char buf[16];
  putU(buf, (uint32_t)bk);
  x4_text(24, top + 4, buf, X4_UI12, X4_BOLD);
  drawDisc(24 + x4_textw(buf, X4_UI12, X4_BOLD) + 6, top + 4, 16, BLACK);
  putU(buf, (uint32_t)wh);
  const int wW = x4_textw(buf, X4_UI12, X4_BOLD);
  x4_text(wd - 24 - wW, top + 4, buf, X4_UI12, X4_BOLD);
  drawDisc(wd - 24 - wW - 22, top + 4, 16, WHITE);

  const int avail = bottom - top - 64;
  int boardSize = wd - 32;
  if (avail < boardSize) boardSize = avail;
  const int cell = boardSize / 8;
  const int gx = (wd - cell * 8) / 2, gy = top + 28;

  int8_t legal[MAX_MOVES];
  const int ln = gameOver ? 0 : genLegalMoves(board, turn, legal, MAX_MOVES);

  for (int row = 0; row < 8; ++row)
    for (int col = 0; col < 8; ++col) {
      const int sq = idxOf(col, row);
      const int px = gx + col * cell, py = gy + row * cell;
      x4_fill(px, py, cell, cell, X4_WHITE);
      x4_frame(px, py, cell, cell, 1, X4_DARK);
      const int v = board[sq];
      if (v != EMPTY) {
        const int m = cell / 8;
        drawDisc(px + m, py + m, cell - 2 * m, v);
      } else {
        for (int i = 0; i < ln; ++i)
          if (legal[i] == sq) {
            const int d = cell / 5;
            x4_rfill(px + (cell - d) / 2, py + (cell - d) / 2, d, d, d / 2, X4_DARK);
            break;
          }
      }
      if (hasLastMove && sq == lastMoveSq) x4_frame(px + 1, py + 1, cell - 2, cell - 2, 2, X4_BLACK);
      if (col == cx && row == cy) x4_frame(px, py, cell, cell, 3, X4_BLACK);
    }

  const int msgY = gy + cell * 8 + 12;
  if (gameOver == GAME_BLACK_WINS) {
    x4_text(wd / 2, msgY, t ? "ฝ่ายดำชนะ" : "Black wins", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_WHITE_WINS) {
    x4_text(wd / 2, msgY, t ? "ฝ่ายขาวชนะ" : "White wins", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_DRAW) {
    x4_text(wd / 2, msgY, t ? "เสมอ" : "Draw", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (msg == MSG_ILLEGAL) {
    x4_text(wd / 2, msgY, t ? "เดินไม่ได้" : "Illegal move", X4_UI10, X4_CENTER);
  } else if (passSide != 0) {
    x4_text(wd / 2, msgY,
            passSide == BLACK ? (t ? "ฝ่ายดำผ่าน" : "Black passes") : (t ? "ฝ่ายขาวผ่าน" : "White passes"), X4_UI10,
            X4_BOLD | X4_CENTER);
  } else {
    x4_text(wd / 2, msgY,
            turn == BLACK ? (t ? "ตาฝ่ายดำ" : "Black's turn") : (t ? "ตาฝ่ายขาว" : "White's turn"), X4_UI10,
            X4_CENTER);
  }
  x4_hints(0, t ? "วาง" : "Place", "<", ">");
}

X4_EXPORT(render) void render(void) {
  if (screen == SCR_MENU) renderMenu();
  else if (screen == SCR_DIFF) renderDiff();
  else renderGame();
}
