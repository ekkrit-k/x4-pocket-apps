// Sudoku (classic 9x9) for the Pocket SDK. The list shows the puzzles in
// puzzles.tsv; arrows move the board cursor (wrapping), Confirm cycles the
// digit in the current cell 1..9..blank, and holding Confirm clears it.
// Givens are drawn bold and cannot be edited. A cell that repeats its digit
// in its row, column or 3x3 box gets a dark frame. Confirm on a solved
// puzzle goes back to the list.
//
// render(), event() and init() each get a fixed gas budget on the device
// (wasm3 charges per instruction, heavily for loop-y code), so none of them
// may do O(cells^2) work: checkSolved() finds conflicts in O(cells) with
// per-row/column/box digit counts, called once per change (not from
// render()); render() draws the grid with a handful of x4_fill calls and
// one x4_text per cell (centered via X4_CENTER, so no per-cell x4_textw
// measuring call); init() only calls x4_rows and fetches puzzle names
// lazily, one x4_read per row actually shown.
//
// puzzles.tsv: name<TAB>81 chars, row-major, '0' for empty, '1'..'9' given.
#include <string.h>

#include "x4.h"

#define FILE_NAME "puzzles.tsv"
#define SIZE 9
#define CELLS 81
#define MAX_PUZZLES 64
#define MAX_LINE 128
#define NAME_LEN 32

static struct {
  uint32_t solved[MAX_PUZZLES / 32];
  uint16_t current;  // puzzle whose entries are saved, 0xFFFF for none
  uint8_t entries[CELLS];
} prog;
_Static_assert(sizeof(prog) == 92, "manifest.json \"save\" must match");

static uint32_t rowAt[MAX_PUZZLES];  // byte offset of each puzzle row
static char names[MAX_PUZZLES][NAME_LEN];
static uint8_t named[MAX_PUZZLES];  // names[i] fetched yet? (lazy: one x4_read each)
static int count;
static int dirty;

static int playing, sel, first;  // list: cursor and first visible row
static int cx, cy, solvedNow;
static uint8_t puzzle[CELLS];     // 0 = empty, else a fixed given
static uint8_t conflicts[CELLS];  // cached by checkSolved(); render() just reads it
static uint8_t* const entries = prog.entries;

static int th(void) { return x4_lang() == 1; }
static int isSolved(int i) { return (prog.solved[i / 32] >> (i % 32)) & 1u; }
static int given(int idx) { return puzzle[idx] != 0; }
static int value(int idx) { return given(idx) ? puzzle[idx] : entries[idx]; }

static void fmtInt(char* out, const char* label, int v) {
  char d[12];
  int n = 0;
  unsigned u = (unsigned)v;
  do d[n++] = (char)('0' + u % 10); while ((u /= 10) > 0);
  while (*label) *out++ = *label++;
  while (n) *out++ = d[--n];
  *out = 0;
}

// Reads row i into buf and returns its grid (after the TAB), or 0.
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
// shown) so init() stays cheap regardless of how many puzzles ship.
static void indexPuzzles(void) {
  count = x4_rows(FILE_NAME, rowAt, MAX_PUZZLES);
  if (count < 0) count = 0;
  memset(named, 0, sizeof(named));
}

static void ensureName(int i) {
  if (i < 0 || i >= count || named[i]) return;
  named[i] = 1;
  static char row[MAX_LINE + 1];
  names[i][0] = 0;
  // readRow cuts buf at the TAB, so row itself is left holding just the name.
  if (!readRow(i, row)) return;
  const size_t n = strlen(row);
  if (n < NAME_LEN) memcpy(names[i], row, n + 1);
}

// False unless grid is exactly 81 digits.
static int parse(const char* grid) {
  if (!grid) return 0;
  size_t n = strlen(grid);
  if (n != CELLS) return 0;
  for (int i = 0; i < CELLS; ++i) {
    const char c = grid[i];
    if (c < '0' || c > '9') return 0;
    puzzle[i] = (uint8_t)(c - '0');
  }
  return 1;
}

// Kept only for the host test (an independent, deliberately slow check of
// the fast path below); dead code on the device since nothing in this file
// calls them, so -Os drops them from the shipped wasm.
static int sameBox(int a, int b) {
  const int ar = a / SIZE, ac = a % SIZE, br = b / SIZE, bc = b % SIZE;
  return ar / 3 == br / 3 && ac / 3 == bc / 3;
}
static int conflict(int idx) {
  const int v = value(idx);
  if (!v) return 0;
  const int r = idx / SIZE, c = idx % SIZE;
  for (int i = 0; i < CELLS; ++i) {
    if (i == idx) continue;
    if (value(i) != v) continue;
    if (i / SIZE == r || i % SIZE == c || sameBox(idx, i)) return 1;
  }
  return 0;
}

static int boxOf(int r, int c) { return (r / 3) * 3 + c / 3; }

// Counts checkSolved()'s loop iterations when the host test asks for it (by
// #define-ing this before #include-ing main.c); a no-op, and thus free, on
// the device build, where nothing defines it.
#ifdef SUDOKU_COUNT_ITERS
long sudoku_iters;
#define ITER() (++sudoku_iters)
#else
#define ITER()
#endif

// Refreshes the conflicts[] cache in O(cells) (three digit-count tables,
// one pass to tally them and one to read conflicts back off), not
// O(cells^2): wasm3's gas charges heavily per loop iteration (branches,
// local/memory access), so nesting a per-cell scan inside the 81-cell loop
// is the kind of thing that blows a call's budget. Call this once per
// change (from event() and openPuzzle()), never from inside render().
static int checkSolved(void) {
  uint8_t rowCount[SIZE][10] = {0}, colCount[SIZE][10] = {0}, boxCount[SIZE][10] = {0};
  for (int i = 0; i < CELLS; ++i) {
    ITER();
    const int v = value(i);
    if (!v) continue;
    const int r = i / SIZE, c = i % SIZE;
    ++rowCount[r][v];
    ++colCount[c][v];
    ++boxCount[boxOf(r, c)][v];
  }
  int solved = 1;
  for (int i = 0; i < CELLS; ++i) {
    ITER();
    const int v = value(i);
    if (!v) {
      conflicts[i] = 0;
      solved = 0;
      continue;
    }
    const int r = i / SIZE, c = i % SIZE;
    conflicts[i] = (uint8_t)(rowCount[r][v] > 1 || colCount[c][v] > 1 || boxCount[boxOf(r, c)][v] > 1);
    if (conflicts[i]) solved = 0;
  }
  return solved;
}

static void openPuzzle(int i) {
  static char row[MAX_LINE + 1];
  const char* grid = readRow(i, row);
  if (!grid || !parse(grid)) {
    x4_log("sudoku: unreadable puzzle");
    return;
  }
  if (prog.current != i) memset(prog.entries, 0, sizeof(prog.entries));
  prog.current = (uint16_t)i;
  cx = cy = 0;
  solvedNow = checkSolved();  // also refreshes conflicts[] for the opened puzzle
  playing = 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&prog, sizeof(prog)) != sizeof(prog)) {
    memset(&prog, 0, sizeof(prog));
    prog.current = 0xFFFF;
  }
  indexPuzzles();
  if (prog.current < (uint32_t)count) sel = prog.current;
}

X4_EXPORT(exit) void exit_(void) {
  if (dirty) x4_save(&prog, sizeof(prog));
}

static int listEvent(int ev) {
  if (count == 0) return 0;
  if (ev == X4_CONFIRM) {
    openPuzzle(sel);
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
    playing = 0;
    return 1;
  }
  const int idx = cy * SIZE + cx;
  if (ev == X4_CONFIRM) {
    if (given(idx)) return 0;
    entries[idx] = (uint8_t)((entries[idx] + 1) % 10);
  } else if (ev == X4_CONFIRM_HOLD) {
    if (given(idx) || entries[idx] == 0) return 0;
    entries[idx] = 0;
  } else if (ev >= X4_LEFT && ev <= X4_DOWN) {
    const int dx = ev == X4_LEFT ? -1 : ev == X4_RIGHT ? 1 : 0;
    const int dy = ev == X4_UP ? -1 : ev == X4_DOWN ? 1 : 0;
    cx = (cx + dx + SIZE) % SIZE;
    cy = (cy + dy + SIZE) % SIZE;
    return 1;
  } else {
    return 0;
  }
  dirty = 1;
  solvedNow = checkSolved();
  if (solvedNow) prog.solved[prog.current / 32] |= 1u << (prog.current % 32);
  return 1;
}

static void renderList(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "ซูโดกุ" : "Sudoku");
  if (count == 0) {
    x4_textbox(side, (x4_top() + x4_bottom()) / 2 - 40, wd - 2 * side, 4,
               t ? "ยังไม่มีโจทย์ คัดลอก puzzles.tsv ไปที่ /apps/sudoku" : "No puzzles. Copy puzzles.tsv to /apps/sudoku",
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
    x4_text(side + 16, y + (rowH - lh) / 2, names[i][0] ? names[i] : "?", X4_UI12, flags);
    if (done) {
      const char* tick = t ? "เสร็จแล้ว" : "Solved";
      x4_text(wd - side - 16 - x4_textw(tick, X4_UI10, 0), y + (rowH - x4_lineh(X4_UI10)) / 2, tick, X4_UI10, flags);
    }
  }
  x4_hints(0, t ? "เล่น" : "Play", "<", ">");
}

static void renderPuzzle(void) {
  const int t = th(), pageW = x4_width(), side = 16;
  char title[64];
  if (solvedNow) ensureName(prog.current);
  if (solvedNow && names[prog.current][0]) {
    x4_title(names[prog.current]);
  } else {
    fmtInt(title, t ? "ซูโดกุ #" : "Sudoku #", prog.current + 1);
    x4_title(title);
  }
  const int top = x4_top(), bottom = x4_bottom() - 28;
  int cell = (pageW - 2 * side) / SIZE;
  if ((bottom - top) / SIZE < cell) cell = (bottom - top) / SIZE;
  const int gridW = cell * SIZE, gx = (pageW - gridW) / 2, gy = top;
  const int font = cell >= 36 ? X4_SANS18 : X4_UI12, lh = x4_lineh(font);

  // One x4_text per cell (X4_CENTER centers it, so no per-cell x4_textw
  // call), plus a frame for the cursor and for any cached conflict; no
  // per-cell background fill. At most SIZE*SIZE+2 drawing calls here.
  char num[2] = {0, 0};
  for (int y = 0; y < SIZE; ++y)
    for (int x = 0; x < SIZE; ++x) {
      const int idx = y * SIZE + x, px = gx + x * cell, py = gy + y * cell, v = value(idx);
      if (v) {
        num[0] = (char)('0' + v);
        const int style = (given(idx) ? X4_BOLD : 0) | X4_CENTER;
        x4_text(px + cell / 2, py + (cell - lh) / 2, num, font, style);
      }
      if (!solvedNow && conflicts[idx]) x4_frame(px + 2, py + 2, cell - 4, cell - 4, 2, X4_BLACK);
      // Always black: cells are never filled dark, so a white cursor frame
      // (right for a nonogram-style black-filled cell) would be invisible.
      if (x == cx && y == cy && !solvedNow) x4_frame(px + 3, py + 3, cell - 6, cell - 6, 3, X4_BLACK);
    }
  for (int x = 0; x <= SIZE; ++x) x4_fill(gx + x * cell - (x % 3 == 0), gy, x % 3 == 0 ? 3 : 1, cell * SIZE, X4_BLACK);
  for (int y = 0; y <= SIZE; ++y) x4_fill(gx, gy + y * cell - (y % 3 == 0), gridW, y % 3 == 0 ? 3 : 1, X4_BLACK);
  if (solvedNow) {
    x4_text(pageW / 2, gy + cell * SIZE + 14, t ? "ชนะแล้ว!" : "You win!", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else {
    x4_text(pageW / 2, gy + cell * SIZE + 14, t ? "กด Confirm ค้างเพื่อลบ" : "Hold Confirm to clear", X4_UI10,
            X4_CENTER);
  }
  x4_hints(0, solvedNow ? (t ? "เสร็จ" : "Done") : (t ? "เลข" : "Digit"), "<", ">");
}

X4_EXPORT(render) void render(void) {
  if (playing) {
    renderPuzzle();
  } else {
    renderList();
  }
}
