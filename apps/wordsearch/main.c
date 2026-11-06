// Word Search for the Pocket SDK. The list shows the themed puzzles in
// puzzles.tsv; in a puzzle the arrows move the grid cursor, Confirm marks the
// start of a selection and a second Confirm its end (a straight line, any of
// the 8 directions, either way round); a correct selection strikes the word
// off the list under the grid. Holding Confirm reveals the first letter of a
// word not yet found. Confirm on a finished puzzle opens the next one.
//
// Puzzles are pre-generated and stored whole (not built on the device): a
// tiny on-device search for word placements, or for the hint, would be the
// kind of loop that blows a wasm3 gas budget (see the SDK header), so this
// file never searches the grid at all. Every word's exact position ships
// with the puzzle.
//
// puzzles.tsv: name<TAB>100 chars (10x10, row-major, A-Z)<TAB>
// WORD=thai=row,col,dir;WORD=thai=row,col,dir;... -- row,col is the word's
// first letter, dir is 0..7 (0 E, 1 SE, 2 S, 3 SW, 4 W, 5 NW, 6 N, 7 NE).
#include <string.h>

#include "x4.h"

#define FILE_NAME "puzzles.tsv"
#define GRID 10
#define CELLS 100
#define MAX_PUZZLES 32
#define MAX_WORDS 8
#define MAX_LINE 400
#define NAME_LEN 24
#define WORD_LEN 12
#define THAI_LEN 40

static const int8_t DX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int8_t DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};

typedef struct {
  char word[WORD_LEN];
  char thai[THAI_LEN];
  uint8_t row, col, dir, len;
} Word;

static struct {
  uint32_t solved[MAX_PUZZLES / 32];  // puzzle i fully found
  uint8_t current;                    // puzzle whose found-bits are saved, 0xFF for none
  uint8_t found;                       // bitmask of words found in `current`
} prog;
_Static_assert(sizeof(prog) == 8, "manifest.json \"save\" must match");

static uint32_t rowAt[MAX_PUZZLES];  // byte offset of each puzzle row
static char names[MAX_PUZZLES][NAME_LEN];
static uint8_t named[MAX_PUZZLES];
static int count;
static int dirty;

static int playing, sel, first;  // list: cursor and first visible row
static char grid[CELLS];         // current puzzle's letters
static Word words_[MAX_WORDS];
static int wordCount;
static int cx, cy;     // grid cursor
static int selecting;  // 0: picking the start cell, 1: picking the end cell
static int sx, sy;     // stored start cell while selecting
static int hintWord;   // index into words_[] to highlight, -1 for none

static int th(void) { return x4_lang() == 1; }
static int isSolved(int i) { return (prog.solved[i / 32] >> (i % 32)) & 1u; }
static uint32_t wordMask(void) { return wordCount >= 32 ? 0xFFFFFFFFu : (1u << wordCount) - 1u; }
static int allFound(void) { return wordCount > 0 && (prog.found & wordMask()) == wordMask(); }

// Reads row i into buf (trimmed of \n and \r) and returns it, or 0.
static char* readRow(int i, char* buf) {
  const int got = x4_read(FILE_NAME, (int)rowAt[i], buf, MAX_LINE);
  if (got <= 0) return 0;
  buf[got] = 0;
  char* nl = strchr(buf, '\n');
  if (nl) *nl = 0;
  const size_t n = strlen(buf);
  if (n && buf[n - 1] == '\r') buf[n - 1] = 0;
  return buf;
}

// The firmware scans the file for x4_rows, so indexing costs the app no gas;
// names are fetched lazily (one x4_read per row, only for rows actually
// shown), same pattern as apps/sudoku and apps/nonogram.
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
  char* line = readRow(i, row);
  if (!line) return;
  char* tab = strchr(line, '\t');
  if (!tab) return;
  size_t n = (size_t)(tab - line);
  if (n >= NAME_LEN) n = NAME_LEN - 1;
  memcpy(names[i], line, n);
  names[i][n] = 0;
}

// Advances past a run of digits, filling *out; stops at the first non-digit.
static const char* parseUint(const char* s, int* out) {
  int v = 0;
  while (*s >= '0' && *s <= '9') {
    v = v * 10 + (*s - '0');
    ++s;
  }
  *out = v;
  return s;
}

// Parses a full puzzle line (as read from the TSV) into grid[]/words_[].
// Independent of any one row's byte length beyond MAX_LINE, since the field
// lengths are bounded (grid is exactly CELLS, each word/thai copy is capped).
static int parsePuzzle(const char* line) {
  const char* tab1 = strchr(line, '\t');
  if (!tab1) return 0;
  const char* tab2 = strchr(tab1 + 1, '\t');
  if (!tab2 || (size_t)(tab2 - (tab1 + 1)) != CELLS) return 0;
  memcpy(grid, tab1 + 1, CELLS);
  const char* p = tab2 + 1;
  wordCount = 0;
  while (*p && wordCount < MAX_WORDS) {
    const char* eq1 = strchr(p, '=');
    if (!eq1) break;
    const char* eq2 = strchr(eq1 + 1, '=');
    if (!eq2) break;
    Word* w = &words_[wordCount];
    size_t wl = (size_t)(eq1 - p);
    if (wl >= WORD_LEN) wl = WORD_LEN - 1;
    memcpy(w->word, p, wl);
    w->word[wl] = 0;
    w->len = (uint8_t)wl;
    size_t tl = (size_t)(eq2 - (eq1 + 1));
    if (tl >= THAI_LEN) tl = THAI_LEN - 1;
    memcpy(w->thai, eq1 + 1, tl);
    w->thai[tl] = 0;
    const char* q = eq2 + 1;
    int row, col, dir;
    q = parseUint(q, &row);
    if (*q != ',') break;
    q = parseUint(q + 1, &col);
    if (*q != ',') break;
    q = parseUint(q + 1, &dir);
    w->row = (uint8_t)row;
    w->col = (uint8_t)col;
    w->dir = (uint8_t)(dir & 7);
    ++wordCount;
    const char* semi = strchr(q, ';');
    p = semi ? semi + 1 : q + strlen(q);
  }
  return wordCount > 0;
}

static void openPuzzle(int i) {
  static char row[MAX_LINE + 1];
  char* line = readRow(i, row);
  if (!line || !parsePuzzle(line)) {
    x4_log("wordsearch: unreadable puzzle");
    return;
  }
  if (prog.current != (uint8_t)i) prog.found = 0;
  prog.current = (uint8_t)i;
  cx = cy = 0;
  selecting = 0;
  hintWord = -1;
  playing = 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&prog, sizeof(prog)) != sizeof(prog)) {
    memset(&prog, 0, sizeof(prog));
    prog.current = 0xFF;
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

// Tries to match the just-picked line (start sx,sy to end cx,cy) against
// every word not yet found, either reading direction. O(GRID) to read the
// line plus O(MAX_WORDS * WORD_LEN) to compare -- a few dozen steps at
// most, nowhere near a gas-budget concern.
static void trySelection(void) {
  const int ddx = cx - sx, ddy = cy - sy;
  const int adx = ddx < 0 ? -ddx : ddx, ady = ddy < 0 ? -ddy : ddy;
  if (ddx == 0 && ddy == 0) return;                // start == end: cancelled
  if (!(ddx == 0 || ddy == 0 || adx == ady)) return;  // not a straight line
  const int stepx = ddx > 0 ? 1 : ddx < 0 ? -1 : 0;
  const int stepy = ddy > 0 ? 1 : ddy < 0 ? -1 : 0;
  const int len = (adx > ady ? adx : ady) + 1;
  if (len >= WORD_LEN) return;
  char sel[WORD_LEN];
  for (int k = 0; k < len; ++k) sel[k] = grid[(sy + k * stepy) * GRID + (sx + k * stepx)];
  sel[len] = 0;
  for (int i = 0; i < wordCount; ++i) {
    if (prog.found & (1u << i)) continue;
    if (words_[i].len != (uint8_t)len) continue;
    int fwd = 1, rev = 1;
    for (int k = 0; k < len; ++k) {
      if (words_[i].word[k] != sel[k]) fwd = 0;
      if (words_[i].word[k] != sel[len - 1 - k]) rev = 0;
    }
    if (fwd || rev) {
      prog.found |= (uint8_t)(1u << i);
      if (hintWord == i) hintWord = -1;
      dirty = 1;
      if (allFound()) prog.solved[prog.current / 32] |= 1u << (prog.current % 32);
      return;
    }
  }
}

X4_EXPORT(event) int event(int ev) {
  if (!playing) return listEvent(ev);
  if (allFound()) {
    if (ev != X4_CONFIRM) return 0;
    openPuzzle((int)((prog.current + 1) % (uint32_t)count));
    return 1;
  }
  if (ev == X4_LEFT || ev == X4_RIGHT || ev == X4_UP || ev == X4_DOWN) {
    const int dx = ev == X4_LEFT ? -1 : ev == X4_RIGHT ? 1 : 0;
    const int dy = ev == X4_UP ? -1 : ev == X4_DOWN ? 1 : 0;
    cx = (cx + dx + GRID) % GRID;
    cy = (cy + dy + GRID) % GRID;
    return 1;
  }
  if (ev == X4_CONFIRM) {
    if (!selecting) {
      sx = cx;
      sy = cy;
      selecting = 1;
    } else {
      selecting = 0;
      trySelection();
    }
    return 1;
  }
  if (ev == X4_CONFIRM_HOLD) {
    for (int i = 0; i < wordCount; ++i) {
      if (!(prog.found & (1u << i))) {
        hintWord = i;
        return 1;
      }
    }
    return 0;
  }
  return 0;
}

// A data-file name ("animals1", "Easy 1") shown in the UI language: a known
// prefix becomes its English or Thai label, then a space and the number.
static const char* const LABELS[][3] = {
    {"animals", "Animals", "สัตว์"},
    {"fruits", "Fruits", "ผลไม้"},
    {"countries", "Countries", "ประเทศ"},
    {"colors", "Colors", "สี"},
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
  x4_title(t ? "ค้นหาคำ" : "Word Search");
  if (count == 0) {
    x4_textbox(side, (x4_top() + x4_bottom()) / 2 - 40, wd - 2 * side, 4,
               t ? "ยังไม่มีโจทย์ คัดลอก puzzles.tsv ไปที่ /apps/wordsearch"
                 : "No puzzles. Copy puzzles.tsv to /apps/wordsearch",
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
      const char* tick = t ? "เสร็จแล้ว" : "Done";
      x4_text(wd - side - 16 - x4_textw(tick, X4_UI10, 0), y + (rowH - x4_lineh(X4_UI10)) / 2, tick, X4_UI10, flags);
    }
  }
  x4_hints(0, t ? "เล่น" : "Play", "<", ">");
}

static char* put(char* p, const char* s) {
  while (*s) *p++ = *s++;
  return p;
}

static void renderPuzzle(void) {
  const int t = th(), pageW = x4_width(), side = 16;
  ensureName(prog.current);
  x4_title(names[prog.current][0] ? displayName(names[prog.current]) : (t ? "ค้นหาคำ" : "Word Search"));

  const int top = x4_top(), bottom = x4_bottom();
  // The word list below needs ~4 rows at 26px plus a little margin; whatever
  // is left over bounds the grid cell, same safety sudoku applies to its 9x9.
  const int listH = 4 * 26 + 36;
  int cell = (pageW - 2 * side) / GRID;
  if ((bottom - top - listH - 8) / GRID < cell) cell = (bottom - top - listH - 8) / GRID;
  if (cell < 12) cell = 12;
  const int gridW = cell * GRID, gx = (pageW - gridW) / 2, gy = top + 4;
  const int font = cell >= 36 ? X4_SANS18 : X4_UI12, lh = x4_lineh(font);

  // Hint highlight first, so the letter drawn on top of it stays legible.
  if (hintWord >= 0 && hintWord < wordCount) {
    const Word* w = &words_[hintWord];
    x4_rfill(gx + w->col * cell + 3, gy + w->row * cell + 3, cell - 6, cell - 6, 4, X4_LIGHT);
  }
  // One x4_text per cell (X4_CENTER centers it, so no per-cell x4_textw call).
  char letter[2] = {0, 0};
  for (int y = 0; y < GRID; ++y)
    for (int x = 0; x < GRID; ++x) {
      letter[0] = grid[y * GRID + x];
      x4_text(gx + x * cell + cell / 2, gy + y * cell + (cell - lh) / 2, letter, font, X4_CENTER);
    }
  // A short highlighter line over each found word's cells.
  for (int i = 0; i < wordCount; ++i) {
    if (!(prog.found & (1u << i))) continue;
    const Word* w = &words_[i];
    const int ex = w->col + (w->len - 1) * DX[w->dir], ey = w->row + (w->len - 1) * DY[w->dir];
    x4_line(gx + w->col * cell + cell / 2, gy + w->row * cell + cell / 2, gx + ex * cell + cell / 2,
            gy + ey * cell + cell / 2, 3, X4_BLACK);
  }
  // 4 px clear of the cells: centred glyphs sit a little right of centre.
  x4_frame(gx - 4, gy - 4, gridW + 8, gridW + 8, 2, X4_BLACK);
  if (selecting) x4_frame(gx + sx * cell + 5, gy + sy * cell + 5, cell - 10, cell - 10, 2, X4_BLACK);
  // The live cursor is drawn last, so it stays visible over any highlight.
  x4_frame(gx + cx * cell + 2, gy + cy * cell + 2, cell - 4, cell - 4, 3, X4_BLACK);

  const int done = allFound();
  const int listTop = gy + gridW + 14, colW = (pageW - 2 * side) / 2, rowH = 26;
  for (int i = 0; i < wordCount; ++i) {
    const int col = i / 4, row = i % 4;
    const int x = side + col * colW, y = listTop + row * rowH;
    char line[WORD_LEN + THAI_LEN + 2];
    char* p = put(line, words_[i].word);
    p = put(p, " ");
    p = put(p, words_[i].thai);
    *p = 0;
    x4_text(x, y, line, X4_UI10, 0);
    if (prog.found & (1u << i)) {
      const int w = x4_textw(line, X4_UI10, 0);
      x4_line(x, y + x4_lineh(X4_UI10) / 2, x + w, y + x4_lineh(X4_UI10) / 2, 2, X4_BLACK);
    }
  }
  if (done) {
    x4_text(pageW / 2, listTop + 4 * rowH + 6, t ? "ครบแล้ว!" : "All found!", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
    x4_hints(0, t ? "ถัดไป" : "Next", "<", ">");
  } else {
    x4_hints(0, selecting ? (t ? "จบคำ" : "End word") : (t ? "เริ่มคำ" : "Start word"), "<", ">");
  }
}

X4_EXPORT(render) void render(void) {
  if (playing) {
    renderPuzzle();
  } else {
    renderList();
  }
}
