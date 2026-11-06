#include "stub.h"

#define SOKOBAN_COUNT_ITERS  // exposes sokoban_iters: checkSolved()'s loop-iteration count
#include "../apps/sokoban/main.c"

// --- A small, independent BFS solver (host-side only; none of this compiles into app.wasm,
// since it lives only in this test file) that verifies every shipped level is solvable and
// finds its optimal push count. States are (player-region representative, sorted box cells);
// normalizing by the player's reachable region (rather than its exact cell) collapses states
// that differ only by where the player stands within the same pocket, which keeps the state
// space small for these board sizes. -----------------------------------------------------------

#define SOLVE_HASH_CAP (1 << 17)
#define SOLVE_MAX_STATES 150000

typedef struct {
  uint8_t used;
  uint8_t rep;
  uint8_t box[MAX_BOXES];
} SolveSlot;
static SolveSlot solveTable[SOLVE_HASH_CAP];
static uint8_t solveOrderBox[SOLVE_MAX_STATES][MAX_BOXES];
static int solveOrderRep[SOLVE_MAX_STATES];
static int solveOrderDepth[SOLVE_MAX_STATES];

static void sortBytes(uint8_t* a, int n) {
  for (int i = 1; i < n; ++i) {
    const uint8_t v = a[i];
    int j = i - 1;
    while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; --j; }
    a[j + 1] = v;
  }
}

static unsigned solveHash(uint8_t rep, const uint8_t* box, int n) {
  unsigned h = 2166136261u;
  h = (h ^ rep) * 16777619u;
  for (int i = 0; i < n; ++i) h = (h ^ box[i]) * 16777619u;
  return h;
}

// Returns 1 if (rep, box) was newly inserted, 0 if already present.
static int solveFindOrInsert(uint8_t rep, const uint8_t* box, int n) {
  unsigned h = solveHash(rep, box, n) & (SOLVE_HASH_CAP - 1);
  for (;;) {
    SolveSlot* s = &solveTable[h];
    if (!s->used) {
      s->used = 1;
      s->rep = rep;
      memcpy(s->box, box, (size_t)n);
      return 1;
    }
    if (s->rep == rep && memcmp(s->box, box, (size_t)n) == 0) return 0;
    h = (h + 1) & (SOLVE_HASH_CAP - 1);
  }
}

// Flood-fills the player's reachable cells from `start` (blocked by walls and boxes), marking
// `seen` and returning the lowest cell index reached (the region's representative).
static int solveReachable(int start, const uint8_t* box, int n, uint8_t* seen) {
  static uint8_t boxFlag[MAX_CELLS];
  const int total = rowsN * colsN;
  memset(boxFlag, 0, (size_t)total);
  for (int i = 0; i < n; ++i) boxFlag[box[i]] = 1;
  memset(seen, 0, (size_t)total);
  static int stack[MAX_CELLS];
  int sp = 0;
  stack[sp++] = start;
  seen[start] = 1;
  int rep = start;
  while (sp > 0) {
    const int cell = stack[--sp];
    if (cell < rep) rep = cell;
    const int r = cell / colsN, c = cell % colsN;
    for (int d = 0; d < 4; ++d) {
      const int nr = r + DR[d], nc = c + DC[d];
      if (nr < 0 || nr >= rowsN || nc < 0 || nc >= colsN) continue;
      const int ncell = nr * colsN + nc;
      if (seen[ncell] || boxFlag[ncell] || board[ncell] == CELL_WALL) continue;
      seen[ncell] = 1;
      stack[sp++] = ncell;
    }
  }
  return rep;
}

// Solves the level currently parsed into board[]/boxRow[]/boxCol[]/boxCount/playerRow/playerCol
// (left there by parseLevel() or openLevel()); returns the optimal push count, or -1 if no
// solution was found within SOLVE_MAX_STATES states (never happens for the shipped levels).
static int solveLevel(void) {
  memset(solveTable, 0, sizeof(solveTable));
  uint8_t box0[MAX_BOXES];
  for (int i = 0; i < boxCount; ++i) box0[i] = (uint8_t)(boxRow[i] * colsN + boxCol[i]);
  sortBytes(box0, boxCount);
  uint8_t seen[MAX_CELLS];
  const int rep0 = solveReachable(playerRow * colsN + playerCol, box0, boxCount, seen);
  solveFindOrInsert((uint8_t)rep0, box0, boxCount);
  solveOrderRep[0] = rep0;
  memcpy(solveOrderBox[0], box0, (size_t)boxCount);
  solveOrderDepth[0] = 0;
  int qHead = 0, qTail = 1;
  while (qHead < qTail) {
    const int rep = solveOrderRep[qHead];
    uint8_t curBox[MAX_BOXES];
    memcpy(curBox, solveOrderBox[qHead], (size_t)boxCount);
    const int depth = solveOrderDepth[qHead];
    ++qHead;

    int allOnGoal = 1;
    for (int i = 0; i < boxCount; ++i)
      if (board[curBox[i]] != CELL_GOAL) { allOnGoal = 0; break; }
    if (allOnGoal) return depth;

    uint8_t region[MAX_CELLS];
    solveReachable(rep, curBox, boxCount, region);
    for (int bi = 0; bi < boxCount; ++bi) {
      const int bcell = curBox[bi], br = bcell / colsN, bc = bcell % colsN;
      for (int d = 0; d < 4; ++d) {
        const int pr = br - DR[d], pc = bc - DC[d];  // where the player must stand to push dir d
        if (pr < 0 || pr >= rowsN || pc < 0 || pc >= colsN) continue;
        if (!region[pr * colsN + pc]) continue;
        const int lr = br + DR[d], lc = bc + DC[d];  // where the box would land
        if (lr < 0 || lr >= rowsN || lc < 0 || lc >= colsN) continue;
        const int lcell = lr * colsN + lc;
        if (board[lcell] == CELL_WALL) continue;
        int occupied = 0;
        for (int k = 0; k < boxCount; ++k)
          if (k != bi && curBox[k] == lcell) { occupied = 1; break; }
        if (occupied) continue;
        uint8_t newBox[MAX_BOXES];
        memcpy(newBox, curBox, (size_t)boxCount);
        newBox[bi] = (uint8_t)lcell;
        sortBytes(newBox, boxCount);
        uint8_t seen2[MAX_CELLS];
        const int rep2 = solveReachable(bcell, newBox, boxCount, seen2);
        if (solveFindOrInsert((uint8_t)rep2, newBox, boxCount)) {
          if (qTail >= SOLVE_MAX_STATES) return -1;
          solveOrderRep[qTail] = rep2;
          memcpy(solveOrderBox[qTail], newBox, (size_t)boxCount);
          solveOrderDepth[qTail] = depth + 1;
          ++qTail;
        }
      }
    }
  }
  return -1;
}

// Scans the shipped levels.tsv directly (bypassing the app's own TSV reading) and checks every
// level parses, and is solvable with the push count the generator recorded in the optional 3rd
// TAB field (solver-verified when the levels were written; this independent solver must agree).
static void checkShippedLevels(void) {
  FILE* f = fopen("apps/sokoban/levels.tsv", "rb");
  CHECK(f != NULL);
  if (!f) return;
  char line[1024];
  int n = 0;
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == '#' || line[0] == '\n') continue;
    char* nl = strpbrk(line, "\r\n");
    if (nl) *nl = 0;
    char* tab1 = strchr(line, '\t');
    CHECK(tab1 != NULL);
    if (!tab1) continue;
    *tab1 = 0;
    char* grid = tab1 + 1;
    char* tab2 = strchr(grid, '\t');
    int expectedPushes = -1;
    if (tab2) {
      *tab2 = 0;
      const char* eq = strchr(tab2 + 1, '=');
      if (eq) expectedPushes = atoi(eq + 1);
    }
    CHECK(parseLevel(grid));
    const int got = solveLevel();
    CHECK(got >= 0);
    if (expectedPushes >= 0) CHECK(got == expectedPushes);
    ++n;
  }
  fclose(f);
  CHECK(n >= 40);
}

int main(void) {
  stub_app("sokoban");

  // --- parseLevel(): shape and character validation -------------------------------------------
  {
    char ok[] = "#####|#@$.#|#####";  // 1 box, 1 goal, 1 player: valid
    CHECK(parseLevel(ok) && rowsN == 3 && colsN == 5 && boxCount == 1);
    CHECK(playerRow == 1 && playerCol == 1);
    CHECK(boxRow[0] == 1 && boxCol[0] == 2);
    CHECK(board[1 * 5 + 3] == CELL_GOAL);

    char ragged[] = "#####|#@$.|#####";  // row 1 is short: padded with '#' (an implicit wall)
    CHECK(parseLevel(ragged) && board[1 * 5 + 3] == CELL_GOAL && board[1 * 5 + 4] == CELL_WALL);

    char badChar[] = "#####|#@$x#|#####";  // 'x' is not a valid XSB character
    CHECK(!parseLevel(badChar));

    char noPlayer[] = "#####|# $.#|#####";
    CHECK(!parseLevel(noPlayer));

    char twoPlayers[] = "#####|#@$@#|#####";  // '@' twice
    CHECK(!parseLevel(twoPlayers));

    char mismatch[] = "#####|#@$ #|#####";  // a box with no goal
    CHECK(!parseLevel(mismatch));

    char empty[] = "";
    CHECK(!parseLevel(empty));
  }

  // --- Move/push rules, using a small hand-built level with two boxes --------------------------
  // ######
  // #    #
  // # $$.#
  // # @  #
  // #.   #
  // ######
  char twoBox[] = "######|#    #|# $$.#|# @  #|#.   #|######";
  CHECK(parseLevel(twoBox) && boxCount == 2);
  CHECK(playerRow == 3 && playerCol == 2);

  // Moving into a wall does nothing.
  playerRow = 1;
  playerCol = 1;
  CHECK(doMove(DIR_UP) == 0 && playerRow == 1 && playerCol == 1);

  // A plain move (no box ahead) just steps the player and counts as a move, not a push.
  moves = pushes = 0;
  CHECK(doMove(DIR_DOWN) == 1 && playerRow == 2 && moves == 1 && pushes == 0);

  // Pushing a box into another box is blocked (box at (2,2) pushed right into box at (2,3)).
  playerRow = 2;
  playerCol = 1;
  const int bx0r = boxRow[0], bx0c = boxCol[0];
  CHECK(doMove(DIR_RIGHT) == 0 && boxRow[0] == bx0r && boxCol[0] == bx0c);

  // Pushing a box into a wall is blocked: move box 1 to be flush against the top wall, then try
  // to push it further up.
  boxRow[1] = 1;
  boxCol[1] = 3;
  playerRow = 2;
  playerCol = 3;
  CHECK(doMove(DIR_UP) == 0 && boxRow[1] == 1 && boxCol[1] == 3);
  boxRow[1] = 2;
  boxCol[1] = 3;  // restore

  // A valid push moves the box one cell further and counts as both a move and a push.
  playerRow = 2;
  playerCol = 1;
  moves = pushes = 0;
  CHECK(doMove(DIR_RIGHT) == 0);  // box 1 (now back at (2,3)) still blocks box 0's landing cell
  boxRow[1] = 1;
  boxCol[1] = 1;  // move it out of the way for the rest of this test
  CHECK(doMove(DIR_RIGHT) == 1 && boxRow[0] == 2 && boxCol[0] == 3 && playerRow == 2 &&
        playerCol == 2 && moves == 1 && pushes == 1);

  // --- Undo: exactly reverses the last move, including a push -----------------------------------
  CHECK(undoCount == 2);  // the plain move above plus this push
  CHECK(doUndo() == 1 && boxRow[0] == 2 && boxCol[0] == 2 && playerRow == 2 && playerCol == 1 &&
        moves == 0 && pushes == 0);
  CHECK(undoCount == 1);
  CHECK(doUndo() == 1 && undoCount == 0);
  CHECK(doUndo() == 0);  // empty stack: nothing to undo

  // --- checkSolved() iteration count stays tiny (there is no per-event search to speak of; this
  // mirrors apps/sudoku's own guard for the heaviest per-move recheck). ---------------------------
  sokoban_iters = 0;
  (void)checkSolved();
  CHECK(sokoban_iters > 0 && sokoban_iters < 3000);

  // --- Every shipped level parses and is solvable (host-side BFS; never runs on the device) -----
  checkShippedLevels();

  // --- Through the app: init() does no reads; the list reads only visible rows -------------------
  stub_dir = "apps/sokoban";
  stub_save_len = -1;
  stub_reads = 0;
  init();
  CHECK(count >= 40);
  CHECK(stub_reads == 0);
  RENDER();
  CHECK(strcmp(stub_title, "Sokoban") == 0 && stub_hint[0] != 0 && names[0][0] != 0);
  CHECK(stub_reads > 0 && stub_reads < count);

  // Opening level 0 through the list, then playing it to completion via event(): "Easy 1" is
  // ######
  // #   ##
  // # $ .#
  // #  # #
  // # @  #
  // ######
  // one box at (2,2), one goal at (2,4), player at (4,2): the solver-verified optimal is 2 pushes.
  CHECK(event(X4_CONFIRM) && playing);
  RENDER();
  CHECK(stub_draws > 0 && stub_draws < 400);
  CHECK(strcmp(names[0], "Easy 1") == 0);
  CHECK(rowsN == 6 && colsN == 6 && boxCount == 1);
  CHECK(playerRow == 4 && playerCol == 2 && boxRow[0] == 2 && boxCol[0] == 2);

  CHECK(event(X4_LEFT) && playerRow == 4 && playerCol == 1);
  CHECK(event(X4_UP) && playerRow == 3 && playerCol == 1);
  CHECK(event(X4_UP) && playerRow == 2 && playerCol == 1);
  CHECK(event(X4_RIGHT) && playerRow == 2 && playerCol == 2 && boxRow[0] == 2 && boxCol[0] == 3);
  CHECK(!solvedNow);
  CHECK(event(X4_RIGHT) && playerRow == 2 && playerCol == 3 && boxRow[0] == 2 && boxCol[0] == 4);
  CHECK(solvedNow && moves == 5 && pushes == 2 && isSolved(0));
  RENDER();
  CHECK(stub_drew("Level complete!") && stub_refresh == X4_HALF);
  CHECK(stub_draws > 0 && stub_draws < 400);

  // A solved level does not keep its mid-play state: saving on the complete screen clears
  // hasProgress, so reopening the level later re-starts it from its own layout (the solved tick
  // itself still persists, via prog.solved[]).
  exit_();
  CHECK(stub_save_len == (int)sizeof(prog));
  CHECK(prog.hasProgress == 0);
  memset(&prog, 0, sizeof(prog));
  playing = 0;
  sel = 0;
  init();
  CHECK(isSolved(0) && prog.current == 0 && sel == 0);
  CHECK(event(X4_CONFIRM) && playing && !solvedNow && moves == 0 && pushes == 0);
  CHECK(playerRow == 4 && playerCol == 2 && boxRow[0] == 2 && boxCol[0] == 2);

  // Move straight to level 1 (bypassing having to re-solve level 0) for the remaining tests.
  openLevel(1, 0);
  CHECK(playing && prog.current == 1 && moves == 0 && pushes == 0);

  // --- Restart: once the undo stack is empty, holding Confirm restarts the level ------------------
  const int startPr = playerRow, startPc = playerCol;
  const int startBr = boxRow[0], startBc = boxCol[0];
  CHECK(event(X4_LEFT) || event(X4_RIGHT) || event(X4_UP) || event(X4_DOWN));  // make some progress
  CHECK(undoCount > 0);
  while (undoCount > 0) CHECK(event(X4_CONFIRM_HOLD));  // undo back to the start
  CHECK(playerRow == startPr && playerCol == startPc && moves == 0);
  // Perturb the state directly (as if more moves had happened) then restart via hold-Confirm.
  playerRow = startPr == 0 ? 1 : 0;
  moves = 7;
  CHECK(event(X4_CONFIRM_HOLD));  // undo stack is empty: this restarts the level
  CHECK(playerRow == startPr && playerCol == startPc && moves == 0 && pushes == 0 &&
        boxRow[0] == startBr && boxCol[0] == startBc && !solvedNow);

  // --- Save/load round trip: mid-level progress and solved ticks survive a reload -----------------
  CHECK(event(X4_UP) || event(X4_DOWN) || event(X4_LEFT) || event(X4_RIGHT));
  const int savedMoves = moves;
  exit_();
  CHECK(stub_save_len == (int)sizeof(prog));
  memset(&prog, 0, sizeof(prog));
  playing = 0;
  sel = 0;
  init();
  CHECK(isSolved(0) && !isSolved(1) && prog.current == 1 && sel == 1);
  CHECK(event(X4_CONFIRM));  // reopen level 1: in-progress state resumed
  CHECK(prog.current == 1 && moves == savedMoves);
  // Opening a different level starts it fresh.
  playing = 0;
  sel = 2;
  CHECK(event(X4_CONFIRM) && moves == 0 && pushes == 0);

  // --- Thai text ------------------------------------------------------------------------------
  stub_lang = 1;
  playing = 0;
  RENDER();
  CHECK(strcmp(stub_title, "เข็นกล่อง") == 0);
  stub_lang = 0;

  // --- No levels: a message and no level opens -------------------------------------------------
  stub_dir = "build/tests/none";
  stub_save_len = -1;
  playing = 0;
  init();
  CHECK(count == 0 && event(X4_CONFIRM) == 0);
  RENDER();
  CHECK(stub_drew("No levels. Copy levels.tsv to /apps/sokoban"));

  return stub_failures != 0;
}
