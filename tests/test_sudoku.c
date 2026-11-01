#include "stub.h"

#define SUDOKU_COUNT_ITERS  // exposes sudoku_iters: checkSolved()'s loop-iteration count
#include "../apps/sudoku/main.c"

// Brute-force solution counter (independent of main.c's own logic), capped at `limit`.
static int solveCount(uint8_t* grid, int pos, int limit) {
  if (pos == CELLS) return 1;
  if (grid[pos] != 0) return solveCount(grid, pos + 1, limit);
  const int r = pos / SIZE, c = pos % SIZE, br = (r / 3) * 3, bc = (c / 3) * 3;
  int found = 0;
  for (int v = 1; v <= 9 && found < limit; ++v) {
    int ok = 1;
    for (int i = 0; i < SIZE && ok; ++i)
      if (grid[r * SIZE + i] == v || grid[i * SIZE + c] == v) ok = 0;
    for (int i = 0; i < 3 && ok; ++i)
      for (int j = 0; j < 3; ++j)
        if (grid[(br + i) * SIZE + bc + j] == v) { ok = 0; break; }
    if (!ok) continue;
    grid[pos] = (uint8_t)v;
    found += solveCount(grid, pos + 1, limit - found);
    grid[pos] = 0;
  }
  return found;
}

// Fills every blank cell of grid with the (assumed unique) solution.
static int solveInto(uint8_t* grid, int pos) {
  if (pos == CELLS) return 1;
  if (grid[pos] != 0) return solveInto(grid, pos + 1);
  const int r = pos / SIZE, c = pos % SIZE, br = (r / 3) * 3, bc = (c / 3) * 3;
  for (int v = 1; v <= 9; ++v) {
    int ok = 1;
    for (int i = 0; i < SIZE && ok; ++i)
      if (grid[r * SIZE + i] == v || grid[i * SIZE + c] == v) ok = 0;
    for (int i = 0; i < 3 && ok; ++i)
      for (int j = 0; j < 3; ++j)
        if (grid[(br + i) * SIZE + bc + j] == v) { ok = 0; break; }
    if (!ok) continue;
    grid[pos] = (uint8_t)v;
    if (solveInto(grid, pos + 1)) return 1;
    grid[pos] = 0;
  }
  return 0;
}

// Scans the shipped puzzles.tsv directly (bypassing the app) and checks every
// row parses to an 81-digit grid with exactly one solution.
static void checkShippedPuzzles(void) {
  FILE* f = fopen("apps/sudoku/puzzles.tsv", "rb");
  CHECK(f != NULL);
  if (!f) return;
  char line[256];
  int n = 0;
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == '#' || line[0] == '\n') continue;
    char* tab = strchr(line, '\t');
    CHECK(tab != NULL);
    if (!tab) continue;
    char* nl = strpbrk(tab, "\r\n");
    if (nl) *nl = 0;
    CHECK(parse(tab + 1));
    uint8_t grid[CELLS];
    memcpy(grid, puzzle, sizeof(grid));
    CHECK(solveCount(grid, 0, 2) == 1);
    ++n;
  }
  fclose(f);
  CHECK(n >= 30);
}

static void fillWith(const uint8_t* solution) {
  for (int i = 0; i < CELLS; ++i)
    if (!given(i)) entries[i] = solution[i];
}

int main(void) {
  stub_app("sudoku");

  // parse(): exactly 81 digits, nothing else.
  char grid81[CELLS + 1];
  memset(grid81, '0', CELLS);
  grid81[CELLS] = 0;
  grid81[0] = '5';
  CHECK(parse(grid81) && puzzle[0] == 5 && puzzle[1] == 0);
  CHECK(!parse("") && !parse("123") && !parse(0));
  char tooLong[CELLS + 2];
  memset(tooLong, '1', CELLS + 1);
  tooLong[CELLS + 1] = 0;
  CHECK(!parse(tooLong));
  char badChar[CELLS + 1];
  memset(badChar, '0', CELLS);
  badChar[CELLS] = 0;
  badChar[3] = 'x';
  CHECK(!parse(badChar));

  // Every shipped puzzle: parses, 81 cells, exactly one solution.
  checkShippedPuzzles();

  // The shipped set, through the app. init() must stay gas-cheap on a real
  // device (crosspoint-x4 gives each call a fixed gas budget): it indexes
  // rows via x4_rows (answered by the firmware's own scan, no app-side
  // reads) and must not read, parse or solve every puzzle up front.
  stub_dir = "apps/sudoku";
  stub_save_len = -1;
  stub_reads = 0;
  init();
  CHECK(count >= 30);
  CHECK(stub_reads == 0);
  RENDER();
  CHECK(strcmp(stub_title, "Sudoku") == 0 && stub_hint[0] != 0 && names[0][0] != 0);
  CHECK(stub_reads > 0 && stub_reads < count);  // only the visible rows' names were fetched
  CHECK(event(X4_CONFIRM) && playing);
  RENDER();
  CHECK(strncmp(stub_title, "Sudoku #", 8) == 0);
  // render() must also stay cheap: a few long grid-line fills plus one
  // x4_text per cell, no per-cell x4_textw (centered via X4_CENTER) and no
  // per-cell conflict rescan (that only happens once, in checkSolved()).
  CHECK(stub_draws > 0 && stub_draws < 400);

  // Cursor wraps.
  cx = cy = 0;
  event(X4_LEFT);
  CHECK(cx == SIZE - 1 && cy == 0);
  event(X4_RIGHT);
  CHECK(cx == 0);
  event(X4_UP);
  CHECK(cy == SIZE - 1);
  event(X4_DOWN);
  CHECK(cy == 0);

  // Find a given cell and a blank cell to test entry rules.
  int givenIdx = -1, blankIdx = -1;
  for (int i = 0; i < CELLS; ++i) {
    if (given(i) && givenIdx < 0) givenIdx = i;
    if (!given(i) && blankIdx < 0) blankIdx = i;
  }
  CHECK(givenIdx >= 0 && blankIdx >= 0);

  // Givens are locked: Confirm and hold do nothing.
  cx = givenIdx % SIZE;
  cy = givenIdx / SIZE;
  const int givenVal = puzzle[givenIdx];
  CHECK(event(X4_CONFIRM) == 0 && value(givenIdx) == givenVal);
  CHECK(event(X4_CONFIRM_HOLD) == 0 && value(givenIdx) == givenVal);

  // Confirm cycles 1..9..blank on a blank cell; hold clears it.
  cx = blankIdx % SIZE;
  cy = blankIdx / SIZE;
  CHECK(entries[blankIdx] == 0);
  for (int v = 1; v <= 9; ++v) {
    event(X4_CONFIRM);
    CHECK(entries[blankIdx] == v);
  }
  event(X4_CONFIRM);
  CHECK(entries[blankIdx] == 0);  // wraps back to blank
  entries[blankIdx] = 7;
  dirty = 0;
  CHECK(event(X4_CONFIRM_HOLD) && entries[blankIdx] == 0 && dirty);
  CHECK(event(X4_CONFIRM_HOLD) == 0);  // already blank: no-op

  // Every entry/clear calls checkSolved() once, which must stay O(cells),
  // not O(cells^2) (wasm3 charges heavily per loop iteration on the
  // device); a rough proxy here, since gas isn't metered on the host.
  sudoku_iters = 0;
  event(X4_CONFIRM);       // one more digit-cycle step; recomputes conflicts once
  CHECK(sudoku_iters > 0 && sudoku_iters < 5000);
  event(X4_CONFIRM_HOLD);  // back to blank, so the section below is unaffected

  // Conflict detection: two equal digits in the same row.
  int a = -1, b = -1;
  for (int i = 0; i < SIZE && b < 0; ++i) {
    const int idx = 0 * SIZE + i;
    if (!given(idx)) { if (a < 0) a = idx; else b = idx; }
  }
  CHECK(a >= 0 && b >= 0);
  entries[a] = entries[b] = 0;
  CHECK(!conflict(a));
  // Pick a digit no given shares with a's or b's row/column/box, so the only
  // conflict the test creates is the one it means to (a vs b).
  int pick = 0;
  for (int v = 1; v <= 9 && !pick; ++v) {
    int clash = 0;
    for (int i = 0; i < CELLS && !clash; ++i)
      if (given(i) && puzzle[i] == v &&
          (i / SIZE == a / SIZE || i % SIZE == a % SIZE || sameBox(a, i) || i % SIZE == b % SIZE || sameBox(b, i)))
        clash = 1;
    if (!clash) pick = v;
  }
  CHECK(pick != 0);
  entries[a] = (uint8_t)pick;
  entries[b] = (uint8_t)pick;
  CHECK(conflict(a) && conflict(b));
  entries[b] = 0;
  CHECK(!conflict(a));
  entries[a] = 0;

  // Solved detection: fill in the unique solution via the brute solver.
  uint8_t solution[CELLS];
  memcpy(solution, puzzle, sizeof(solution));
  CHECK(solveInto(solution, 0));
  fillWith(solution);
  CHECK(checkSolved());
  entries[blankIdx] = entries[blankIdx] % 9 + 1;  // perturb one cell, if it's not a given
  if (!given(blankIdx)) {
    CHECK(!checkSolved());
    // A full-but-wrong board is render()'s heaviest case (every cell drawn,
    // at least one conflict frame): still cheap.
    RENDER();
    CHECK(stub_draws > 0 && stub_draws < 400);
  }
  fillWith(solution);
  cx = cy = 0;
  dirty = 0;
  // Drive the last cell through event() so solvedNow gets set the normal way.
  int lastBlank = -1;
  for (int i = CELLS - 1; i >= 0; --i)
    if (!given(i)) { lastBlank = i; break; }
  CHECK(lastBlank >= 0);
  entries[lastBlank] = 0;
  cx = lastBlank % SIZE;
  cy = lastBlank / SIZE;
  const int want = solution[lastBlank];
  for (int v = 0; v < want; ++v) event(X4_CONFIRM);
  CHECK(solvedNow && isSolved(prog.current));
  RENDER();
  CHECK(stub_drew("You win!") && stub_refresh == X4_HALF);
  CHECK(stub_draws > 0 && stub_draws < 400);
  CHECK(event(X4_LEFT) == 0);
  CHECK(event(X4_CONFIRM) && !playing);
  RENDER();
  CHECK(stub_drew("Solved"));

  // Save/load round trip: entries and the solved tick survive a reload; the
  // list reopens on the last puzzle played.
  event(X4_DOWN);
  event(X4_CONFIRM);  // open puzzle 1, blank
  int freeIdx = -1;
  for (int i = 0; i < CELLS; ++i)
    if (!given(i)) { freeIdx = i; break; }
  CHECK(freeIdx >= 0);
  entries[freeIdx] = 3;
  exit_();
  CHECK(stub_save_len == (int)sizeof(prog));
  memset(&prog, 0, sizeof(prog));
  sel = 0;
  playing = 0;
  init();
  CHECK(isSolved(0) && !isSolved(1) && prog.current == 1 && sel == 1 && entries[freeIdx] == 3);
  event(X4_CONFIRM);  // reopen puzzle 1: entries kept
  CHECK(prog.current == 1 && entries[freeIdx] == 3);
  // Opening a different puzzle starts it blank.
  playing = 0;
  sel = 2;
  event(X4_CONFIRM);
  CHECK(prog.current == 2 && entries[freeIdx] == 0);

  // Thai text.
  stub_lang = 1;
  playing = 0;
  RENDER();
  CHECK(strcmp(stub_title, "ซูโดกุ") == 0);
  stub_lang = 0;

  // No puzzles: a message and no puzzle opens.
  stub_dir = "build/tests/none";
  stub_save_len = -1;
  playing = 0;
  init();
  CHECK(count == 0 && event(X4_CONFIRM) == 0);
  RENDER();
  CHECK(stub_drew("No puzzles. Copy puzzles.tsv to /apps/sudoku"));
  return stub_failures != 0;
}
