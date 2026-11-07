// Sokoban (เข็นกล่อง, "push the box") for the Pocket SDK. The list shows the
// levels in levels.tsv; arrows move the player (pushing a box ahead of it if
// there is one and the cell beyond is free); the level is complete once
// every box sits on a goal. Confirm on the complete screen opens the next
// level. Holding Confirm undoes the last move; once the undo stack is empty,
// holding Confirm instead restarts the level from scratch.
//
// render(), event() and init() each get a fixed gas budget on the device
// (wasm3 charges per instruction, heavily for loop-y code): init() only
// calls x4_rows and fetches level names lazily (one x4_read per row actually
// shown, like apps/sudoku); a move does O(boxes) work (there are at most a
// handful of boxes per level) to push/undo and, only when a push happens,
// to recheck completion; render() draws walls as run-length merged spans (at
// most one x4_fill per contiguous wall run per row) plus one shape per goal,
// box and the player, so a render stays well under 400 drawing calls even at
// the largest shipped board (11x8).
//
// levels.tsv: name<TAB>rows separated by '|', standard XSB characters (#
// wall, space floor, . goal, $ box, * box on goal, @ player, + player on
// goal); an optional 3rd TAB field "pushes=N" is solver-verified metadata
// that the app itself ignores (readRow cuts the grid field at the next TAB).
#include <string.h>

#include "x4.h"

#define FILE_NAME "levels.tsv"
#define MAX_COLS 14
#define MAX_ROWS 10
#define MAX_CELLS (MAX_ROWS * MAX_COLS)
#define MAX_BOXES 6
#define MAX_LEVELS 64
#define MAX_LINE 220
#define NAME_LEN 24
#define UNDO_CAP 300

enum { CELL_FLOOR = 0, CELL_WALL = 1, CELL_GOAL = 2 };
enum { DIR_UP = 0, DIR_DOWN = 1, DIR_LEFT = 2, DIR_RIGHT = 3 };

static const int DR[4] = {-1, 1, 0, 0};
static const int DC[4] = {0, 0, -1, 1};

// Saved across exit/power loss: which levels are solved, the level last
// played and (if still in progress) its box/player positions and counters.
// Opening a *different* level discards its predecessor's progress, same as
// apps/sudoku's entries[].
static struct {
  uint32_t solved[MAX_LEVELS / 32];
  uint16_t current;  // 0xFFFF for none
  uint16_t moves, pushes;
  uint8_t hasProgress;
  uint8_t playerRow, playerCol;
  uint8_t boxCount;
  uint8_t boxRow[MAX_BOXES], boxCol[MAX_BOXES];
} prog;
_Static_assert(sizeof(prog) == 32, "manifest.json \"save\" must match");

static uint32_t rowAt[MAX_LEVELS];  // byte offset of each level row
static char names[MAX_LEVELS][NAME_LEN];
static uint8_t named[MAX_LEVELS];  // names[i] fetched yet? (lazy: one x4_read each)
static int count;
static int dirty;

static int playing, sel, first;  // list: cursor and first visible row
static int rowsN, colsN;
static uint8_t board[MAX_CELLS];  // CELL_* per cell, static for the level
static int boxCount;
static uint8_t boxRow[MAX_BOXES], boxCol[MAX_BOXES];
static int playerRow, playerCol;
static int moves, pushes, solvedNow;

static uint8_t undoStack[UNDO_CAP];  // low 2 bits: direction; bit 2: pushed a box
static int undoHead, undoCount;

static int th(void) { return x4_lang() == 1; }
static int isSolved(int i) { return (prog.solved[i / 32] >> (i % 32)) & 1u; }

// Hand-rolled text building (no stdio/snprintf: see apps/blackjack's put/putU).
static char* put(char* p, const char* s) {
  while (*s) *p++ = *s++;
  return p;
}
static char* putU(char* p, unsigned v) {
  char d[10];
  int n = 0;
  do d[n++] = (char)('0' + v % 10); while ((v /= 10) > 0);
  while (n) *p++ = d[--n];
  return p;
}

// Reads row i into buf and returns its grid (after the TAB), or 0. Cuts at
// the next TAB too, so the optional trailing "pushes=N" metadata field in
// levels.tsv never reaches parseLevel().
static char* readRow(int i, char* buf) {
  const int got = x4_read(FILE_NAME, (int)rowAt[i], buf, MAX_LINE);
  if (got <= 0) return 0;
  buf[got] = 0;
  char* nl = strchr(buf, '\n');
  if (nl) *nl = 0;
  const size_t n = strlen(buf);
  if (n && buf[n - 1] == '\r') buf[n - 1] = 0;
  char* tab = strchr(buf, '\t');
  if (!tab) return 0;
  *tab = 0;
  char* end = strchr(tab + 1, '\t');
  if (end) *end = 0;
  return tab + 1;
}

// The firmware scans the file for x4_rows, so indexing costs the app no gas;
// names are fetched lazily (one x4_read per row, only for rows actually
// shown) so init() stays cheap regardless of how many levels ship.
static void indexLevels(void) {
  count = x4_rows(FILE_NAME, rowAt, MAX_LEVELS);
  if (count < 0) count = 0;
  memset(named, 0, sizeof(named));
}

static void ensureName(int i) {
  if (i < 0 || i >= count || named[i]) return;
  named[i] = 1;
  static char row[MAX_LINE + 1];
  names[i][0] = 0;
  if (!readRow(i, row)) return;
  const size_t n = strlen(row);
  if (n < NAME_LEN) memcpy(names[i], row, n + 1);
}

static int cellAt(int r, int c) { return board[r * colsN + c]; }

static int boxAt(int r, int c) {
  for (int i = 0; i < boxCount; ++i)
    if (boxRow[i] == r && boxCol[i] == c) return i;
  return -1;
}

// Counts checkSolved()'s loop iterations when the host test asks for it (by
// #define-ing this before #include-ing main.c); a no-op, and thus free, on
// the device build. Mirrors apps/sudoku's SUDOKU_COUNT_ITERS.
#ifdef SOKOBAN_COUNT_ITERS
long sokoban_iters;
#define ITER() (++sokoban_iters)
#else
#define ITER()
#endif

// O(boxes) (at most MAX_BOXES, a handful): every box must sit on a goal.
// Called only after a push (a plain move can't change box positions).
static int checkSolved(void) {
  for (int i = 0; i < boxCount; ++i) {
    ITER();
    if (cellAt(boxRow[i], boxCol[i]) != CELL_GOAL) return 0;
  }
  return 1;
}

// Parses "rows separated by '|'" into board[]/boxRow[]/boxCol[]/boxCount and
// playerRow/playerCol, mutating text in place (like apps/sudoku's parse()).
// Ragged rows are padded with '#' (outside the level is a wall). Returns
// false (and may leave globals partially written, which is fine: the caller
// never starts play on a failed parse) if the text is not a valid level.
static int parseLevel(char* text) {
  char* segs[MAX_ROWS];
  int seglen[MAX_ROWS];
  int rows = 0;
  char* p = text;
  for (;;) {
    if (rows >= MAX_ROWS) return 0;
    segs[rows] = p;
    char* bar = strchr(p, '|');
    if (bar) *bar = 0;
    seglen[rows] = (int)strlen(segs[rows]);
    ++rows;
    if (!bar) break;
    p = bar + 1;
  }
  int cols = 0;
  for (int r = 0; r < rows; ++r)
    if (seglen[r] > cols) cols = seglen[r];
  if (cols == 0 || cols > MAX_COLS) return 0;

  boxCount = 0;
  int goalCount = 0, playerSeen = 0;
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < cols; ++c) {
      const char ch = c < seglen[r] ? segs[r][c] : '#';
      uint8_t cell;
      int hasBoxHere = 0, isPlayer = 0;
      switch (ch) {
        case '#': cell = CELL_WALL; break;
        case ' ': cell = CELL_FLOOR; break;
        case '.': cell = CELL_GOAL; break;
        case '$': cell = CELL_FLOOR; hasBoxHere = 1; break;
        case '*': cell = CELL_GOAL; hasBoxHere = 1; break;
        case '@': cell = CELL_FLOOR; isPlayer = 1; break;
        case '+': cell = CELL_GOAL; isPlayer = 1; break;
        default: return 0;
      }
      board[r * cols + c] = cell;
      if (cell == CELL_GOAL) ++goalCount;
      if (hasBoxHere) {
        if (boxCount >= MAX_BOXES) return 0;
        boxRow[boxCount] = (uint8_t)r;
        boxCol[boxCount] = (uint8_t)c;
        ++boxCount;
      }
      if (isPlayer) {
        if (playerSeen) return 0;  // two players
        playerSeen = 1;
        playerRow = r;
        playerCol = c;
      }
    }
  if (!playerSeen || boxCount == 0 || boxCount != goalCount) return 0;
  rowsN = rows;
  colsN = cols;
  return 1;
}

static void pushUndo(int dirCode, int pushed) {
  undoStack[undoHead] = (uint8_t)(dirCode | (pushed ? 4 : 0));
  undoHead = (undoHead + 1) % UNDO_CAP;
  if (undoCount < UNDO_CAP) ++undoCount;
}

// Moves the player one step in dirCode, pushing a box ahead of it if there
// is one and the cell beyond is free (not a wall, no other box there).
// Returns whether anything moved.
static int doMove(int dirCode) {
  const int dr = DR[dirCode], dc = DC[dirCode];
  const int nr = playerRow + dr, nc = playerCol + dc;
  if (nr < 0 || nr >= rowsN || nc < 0 || nc >= colsN) return 0;
  if (cellAt(nr, nc) == CELL_WALL) return 0;
  int pushed = 0;
  const int bi = boxAt(nr, nc);
  if (bi >= 0) {
    const int br = nr + dr, bc = nc + dc;
    if (br < 0 || br >= rowsN || bc < 0 || bc >= colsN) return 0;
    if (cellAt(br, bc) == CELL_WALL || boxAt(br, bc) >= 0) return 0;
    boxRow[bi] = (uint8_t)br;
    boxCol[bi] = (uint8_t)bc;
    pushed = 1;
    ++pushes;
  }
  playerRow = nr;
  playerCol = nc;
  ++moves;
  pushUndo(dirCode, pushed);
  if (pushed) {
    solvedNow = checkSolved();
    if (solvedNow) prog.solved[prog.current / 32] |= 1u << (prog.current % 32);
  }
  dirty = 1;
  return 1;
}

static int doUndo(void) {
  if (undoCount == 0) return 0;
  undoHead = (undoHead - 1 + UNDO_CAP) % UNDO_CAP;
  --undoCount;
  const uint8_t e = undoStack[undoHead];
  const int dirCode = e & 3, pushed = (e >> 2) & 1;
  const int dr = DR[dirCode], dc = DC[dirCode];
  const int curR = playerRow, curC = playerCol;
  if (pushed) {
    const int bi = boxAt(curR + dr, curC + dc);
    if (bi >= 0) {
      boxRow[bi] = (uint8_t)curR;
      boxCol[bi] = (uint8_t)curC;
    }
    if (pushes > 0) --pushes;
  }
  playerRow = curR - dr;
  playerCol = curC - dc;
  if (moves > 0) --moves;
  solvedNow = checkSolved();
  dirty = 1;
  return 1;
}

// Opens level i. If it's the level whose mid-play state was last saved,
// resumes it; otherwise (or when forceFresh, for "restart level") starts it
// from levels.tsv's own layout, same as apps/sudoku's openPuzzle().
static void openLevel(int i, int forceFresh) {
  static char row[MAX_LINE + 1];
  char* grid = readRow(i, row);
  if (!grid || !parseLevel(grid)) {
    x4_log("sokoban: unreadable level");
    return;
  }
  moves = 0;
  pushes = 0;
  undoHead = 0;
  undoCount = 0;
  if (!forceFresh && prog.current == i && prog.hasProgress && prog.boxCount == boxCount) {
    playerRow = prog.playerRow;
    playerCol = prog.playerCol;
    for (int k = 0; k < boxCount; ++k) {
      boxRow[k] = prog.boxRow[k];
      boxCol[k] = prog.boxCol[k];
    }
    moves = prog.moves;
    pushes = prog.pushes;
  }
  prog.current = (uint16_t)i;
  solvedNow = checkSolved();
  playing = 1;
  dirty = 1;
}

static void restartLevel(void) { openLevel(prog.current, 1); }

static int goToNextLevel(void) {
  const int next = prog.current + 1;
  if (next < count) {
    sel = next;
    openLevel(next, 0);
  } else {
    playing = 0;
    sel = prog.current;
  }
  return 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&prog, sizeof(prog)) != sizeof(prog)) {
    memset(&prog, 0, sizeof(prog));
    prog.current = 0xFFFF;
  }
  indexLevels();
  if (prog.current < (uint32_t)count) sel = prog.current;
}

X4_EXPORT(exit) void exit_(void) {
  if (!dirty) return;
  prog.hasProgress = (uint8_t)(playing && !solvedNow);
  if (prog.hasProgress) {
    prog.playerRow = (uint8_t)playerRow;
    prog.playerCol = (uint8_t)playerCol;
    prog.boxCount = (uint8_t)boxCount;
    for (int i = 0; i < boxCount; ++i) {
      prog.boxRow[i] = boxRow[i];
      prog.boxCol[i] = boxCol[i];
    }
    prog.moves = (uint16_t)moves;
    prog.pushes = (uint16_t)pushes;
  }
  x4_save(&prog, sizeof(prog));
}

static int listEvent(int ev) {
  if (count == 0) return 0;
  if (ev == X4_CONFIRM) {
    openLevel(sel, 0);
    return 1;
  }
  if (ev == X4_UP || ev == X4_LEFT) sel = (sel + count - 1) % count;
  else if (ev == X4_DOWN || ev == X4_RIGHT) sel = (sel + 1) % count;
  else return 0;
  return 1;
}

X4_EXPORT(event) int event(int ev) {
  if (!playing) return listEvent(ev);
  if (solvedNow) {
    if (ev != X4_CONFIRM) return 0;
    return goToNextLevel();
  }
  if (ev == X4_CONFIRM_HOLD) {
    if (undoCount > 0) return doUndo();
    restartLevel();
    return 1;
  }
  if (ev == X4_LEFT) return doMove(DIR_LEFT);
  if (ev == X4_RIGHT) return doMove(DIR_RIGHT);
  if (ev == X4_UP) return doMove(DIR_UP);
  if (ev == X4_DOWN) return doMove(DIR_DOWN);
  return 0;
}

// A data-file name ("animals1", "Easy 1") shown in the UI language: a known
// prefix becomes its English or Thai label, then a space and the number.
static const char* const LABELS[][3] = {
    {"Easy", "Easy", "ง่าย"},
    {"Medium", "Medium", "กลาง"},
    {"Hard", "Hard", "ยาก"},
    {"Expert", "Expert", "เซียน"},
};
static char labelBuf[48];
static const char* displayName(const char* name) {
  int k = 0;
  while (name[k]) ++k;
  int d = k;
  while (d > 0 && name[d - 1] >= '0' && name[d - 1] <= '9') --d;
  int e = d;
  while (e > 0 && name[e - 1] == ' ') --e;
  for (unsigned i = 0; i < sizeof(LABELS) / sizeof(LABELS[0]); ++i) {
    const char* key = LABELS[i][0];
    int n = 0;
    while (n < e && key[n] == name[n]) ++n;
    if (n != e || key[n]) continue;
    const char* label = LABELS[i][th() ? 2 : 1];
    int o = 0;
    while (*label && o < (int)sizeof(labelBuf) - 1) labelBuf[o++] = *label++;
    if (d < k && o < (int)sizeof(labelBuf) - 1) labelBuf[o++] = ' ';
    for (int j = d; j < k && o < (int)sizeof(labelBuf) - 1; ++j) labelBuf[o++] = name[j];
    labelBuf[o] = 0;
    return labelBuf;
  }
  return name;
}

static void renderList(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "เข็นกล่อง" : "Sokoban");
  if (count == 0) {
    x4_textbox(side, (x4_top() + x4_bottom()) / 2 - 40, wd - 2 * side, 4,
               t ? "ยังไม่มีด่าน คัดลอก levels.tsv ไปที่ /apps/sokoban"
                 : "No levels. Copy levels.tsv to /apps/sokoban",
               X4_UI12, X4_CENTER);
    x4_hints(0, 0, 0, 0);
    return;
  }
  const int rowH = 52, gap = 6, lh = x4_lineh(X4_UI12), top = x4_top() + 8;
  int visible = (x4_bottom() - top) / (rowH + gap);
  if (visible < 1) visible = 1;
  if (sel < first) first = sel;
  if (sel >= first + visible) first = sel - visible + 1;
  for (int i = first; i < count && i < first + visible; ++i) {
    const int y = top + (i - first) * (rowH + gap), on = i == sel, done = isSolved(i);
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    ensureName(i);
    x4_text(side + 16, y + (rowH - lh) / 2, names[i][0] ? displayName(names[i]) : "?", X4_UI12, flags);
    if (done) {
      const char* tick = t ? "ผ่านแล้ว" : "Solved";
      x4_text(wd - side - 16 - x4_textw(tick, X4_UI10, 0), y + (rowH - x4_lineh(X4_UI10)) / 2, tick, X4_UI10, flags);
    }
  }
  x4_hints(0, t ? "เล่น" : "Play", "<", ">");
}

static void renderLevel(void) {
  const int t = th(), pageW = x4_width(), side = 12;
  ensureName(prog.current);
  if (names[prog.current][0]) {
    x4_title(displayName(names[prog.current]));
  } else {
    char title[40];
    *putU(put(title, t ? "ด่าน #" : "Level #"), (unsigned)(prog.current + 1)) = 0;
    x4_title(title);
  }

  const int top = x4_top(), bottom = x4_bottom() - 48;
  const int availW = pageW - 2 * side, availH = bottom - top;
  int cell = availW / colsN;
  if (availH / rowsN < cell) cell = availH / rowsN;
  if (cell > 40) cell = 40;
  if (cell < 6) cell = 6;
  const int gridW = cell * colsN, gridH = cell * rowsN;
  const int gx = (pageW - gridW) / 2, gy = top + (availH - gridH) / 2;

  // Walls: at most one x4_fill per contiguous run per row. Goal dots: one
  // small disc per empty goal (boxes drawn separately below cover the rest).
  for (int r = 0; r < rowsN; ++r) {
    int c = 0;
    while (c < colsN) {
      if (cellAt(r, c) == CELL_WALL) {
        int c2 = c + 1;
        while (c2 < colsN && cellAt(r, c2) == CELL_WALL) ++c2;
        x4_fill(gx + c * cell, gy + r * cell, (c2 - c) * cell, cell, X4_BLACK);
        c = c2;
      } else {
        if (cellAt(r, c) == CELL_GOAL && boxAt(r, c) < 0) {
          const int d = cell / 4 > 3 ? cell / 4 : 3;
          x4_rfill(gx + c * cell + (cell - d) / 2, gy + r * cell + (cell - d) / 2, d, d, d / 2, X4_BLACK);
        }
        ++c;
      }
    }
  }
  // Boxes: a framed square, or a solid (inverted) square once on a goal.
  const int pad = cell / 7 > 2 ? cell / 7 : 2;
  for (int i = 0; i < boxCount; ++i) {
    const int bx = gx + boxCol[i] * cell + pad, by = gy + boxRow[i] * cell + pad, bs = cell - 2 * pad;
    if (cellAt(boxRow[i], boxCol[i]) == CELL_GOAL) x4_fill(bx, by, bs, bs, X4_BLACK);
    else x4_frame(bx, by, bs, bs, pad > 2 ? pad : 2, X4_BLACK);
  }
  // Player: a solid disc, drawn last so it is always visible.
  {
    const int d = cell * 2 / 3 > 4 ? cell * 2 / 3 : 4;
    x4_rfill(gx + playerCol * cell + (cell - d) / 2, gy + playerRow * cell + (cell - d) / 2, d, d, d / 2, X4_BLACK);
  }

  char line[48];
  char* p = put(line, t ? "เดิน " : "Moves ");
  p = putU(p, (unsigned)moves);
  p = put(p, t ? "  ดัน " : "  Pushes ");
  p = putU(p, (unsigned)pushes);
  *p = 0;
  const int line1Y = bottom + 4, line2Y = line1Y + x4_lineh(X4_UI10) + 2;
  x4_text(pageW / 2, line1Y, line, X4_UI10, X4_CENTER);

  if (solvedNow) {
    x4_text(pageW / 2, line2Y, t ? "ผ่านด่าน!" : "Level complete!", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
    x4_hints(0, t ? "ด่านต่อไป" : "Next", 0, 0);
  } else {
    const char* holdMsg = undoCount > 0 ? (t ? "กด Confirm ค้างเพื่อย้อน" : "Hold Confirm: undo")
                                         : (t ? "กด Confirm ค้างเพื่อเริ่มใหม่" : "Hold Confirm: restart");
    x4_text(pageW / 2, line2Y, holdMsg, X4_UI10, X4_CENTER);
    x4_hints(0, 0, 0, 0);
  }
}

X4_EXPORT(render) void render(void) {
  if (playing) renderLevel();
  else renderList();
}
