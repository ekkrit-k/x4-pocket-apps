#include "stub.h"

#include "../apps/connect4/main.c"

static void playCol(int col) {
  cx = col;
  CHECK(event(X4_CONFIRM) == 1);
}

int main(void) {
  stub_app("connect4");

  // --- Gravity: a drop lands in the lowest open row ------------------------
  memset(board, EMPTY, sizeof(board));
  CHECK(dropMove(board, 3, P1) == 0);
  CHECK(dropMove(board, 3, P2) == 1);
  CHECK(dropMove(board, 3, P1) == 2);
  CHECK(board[idx(3, 0)] == P1 && board[idx(3, 1)] == P2 && board[idx(3, 2)] == P1);
  for (int i = 3; i < ROWS; ++i) CHECK(dropMove(board, 3, P1) == i);
  CHECK(colFull(board, 3));
  CHECK(dropMove(board, 3, P1) == -1);  // full column refuses

  // --- Wins: horizontal, vertical, both diagonals ---------------------------
  memset(board, EMPTY, sizeof(board));
  for (int col = 0; col < 4; ++col) board[idx(col, 0)] = P1;
  CHECK(winAt(board, 1, 0, P1) && winAt(board, 0, 0, P1));
  CHECK(!winAt(board, 1, 0, P2));

  memset(board, EMPTY, sizeof(board));
  for (int row = 0; row < 4; ++row) board[idx(2, row)] = P2;
  CHECK(winAt(board, 2, 3, P2));

  memset(board, EMPTY, sizeof(board));
  for (int i = 0; i < 4; ++i) board[idx(i, i)] = P1;  // rising diagonal
  CHECK(winAt(board, 2, 2, P1));

  memset(board, EMPTY, sizeof(board));
  for (int i = 0; i < 4; ++i) board[idx(i, 3 - i)] = P2;  // falling diagonal
  CHECK(winAt(board, 2, 1, P2));

  // --- Draw: a full board with no 4-in-a-row -------------------------------
  // (2*row + col) % 4, thresholded: breaks up every row, column and both
  // diagonals (a naive (row+col)%2 stripe looks right but is secretly a
  // solid run along one diagonal, since row+col is invariant on it).
  memset(board, EMPTY, sizeof(board));
  for (int col = 0; col < COLS; ++col)
    for (int row = 0; row < ROWS; ++row) board[idx(col, row)] = (uint8_t)(((2 * row + col) % 4) < 2 ? P1 : P2);
  CHECK(boardFull(board));
  int anyWin = 0;
  for (int col = 0; col < COLS; ++col)
    for (int row = 0; row < ROWS; ++row) anyWin |= winAt(board, col, row, board[idx(col, row)]);
  CHECK(!anyWin);

  // --- AI takes an immediate win when available -----------------------------
  memset(board, EMPTY, sizeof(board));
  for (int col = 0; col < 3; ++col) board[idx(col, 0)] = P1;
  for (int lvl = DIFF_EASY; lvl <= DIFF_HARD; ++lvl) CHECK(aiMove(board, P1, lvl) == 3);

  // --- AI blocks an immediate loss when it cannot win itself ----------------
  memset(board, EMPTY, sizeof(board));
  for (int col = 0; col < 3; ++col) board[idx(col, 0)] = P1;  // P1 threatens col 3
  board[idx(5, 0)] = P2;                                       // P2 has no win of its own available
  for (int lvl = DIFF_EASY; lvl <= DIFF_HARD; ++lvl) CHECK(aiMove(board, P2, lvl) == 3);

  // --- AI legality: never returns a full column -----------------------------
  memset(board, EMPTY, sizeof(board));
  for (int row = 0; row < ROWS; ++row) board[idx(0, row)] = (uint8_t)(row % 2 ? P1 : P2);  // column 0 full
  board[idx(1, 0)] = P1;
  for (int lvl = DIFF_EASY; lvl <= DIFF_HARD; ++lvl) {
    for (int side = P1; side <= P2; ++side) {
      const int col = aiMove(board, side, lvl);
      CHECK(col >= 0 && col != 0 && !colFull(board, col));
    }
  }

  // --- Iteration cap: maximum branching, worst case per event --------------
  // An empty board gives Hard's negamax the most columns to explore at
  // every node (7, versus fewer once discs start blocking columns or
  // alpha-beta finds early cutoffs), so it is the real worst case for
  // NODE_CAP, not a busy board. Measures the combined cost of a human drop
  // plus the computer's Hard reply, both inside the same event() call.
  memset(board, EMPTY, sizeof(board));
  screen = SCR_GAME;
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_HARD;
  turn = P1;
  gameOver = GAME_NONE;
  hasPrev = 0;
  hasLastMove = 0;
  msg = MSG_NONE;
  g_iters = 0;
  playCol(3);
  printf("  combined human drop + Hard AI reply (empty board, max branching): iters=%ld\n", g_iters);
  CHECK(g_iters < 3000);

  // --- Save/load round trip, undo (vs computer: both plies) ----------------
  stub_save_len = -1;
  init();
  CHECK(!hasSave && screen == SCR_MENU);
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_EASY;
  startNewGame();
  CHECK(screen == SCR_GAME && turn == P1);
  playCol(3);
  CHECK(hasPrev && hasLastMove);
  uint8_t beforeBoth[CELLS];
  memcpy(beforeBoth, prevBoard, CELLS);
  const int prevTurnBefore = prevTurn;
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(!hasPrev && memcmp(board, beforeBoth, CELLS) == 0 && turn == prevTurnBefore);

  exit_();
  memset(board, 0, sizeof(board));
  mode = -1;
  screen = SCR_MENU;
  init();
  CHECK(hasSave && mode == MODE_VS_COMPUTER && difficulty == DIFF_EASY);
  CHECK(board[idx(3, 0)] == EMPTY);  // the pre-undo (saved) position: column 3 never touched

  // --- 2-player undo: a single ply ------------------------------------------
  mode = MODE_TWO_PLAYER;
  startNewGame();
  playCol(3);
  CHECK(turn == P2 && hasLastMove);
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(turn == P1 && board[idx(3, 0)] == EMPTY);

  // --- A full column is rejected, not undone/dropped ------------------------
  for (int row = 0; row < ROWS; ++row) board[idx(2, row)] = (uint8_t)(row % 2 ? P1 : P2);
  cx = 2;
  CHECK(event(X4_CONFIRM) == 1 && msg == MSG_FULL);

  // --- stub_reads guard: this app reads no files ---------------------------
  stub_reads = 0;
  init();
  CHECK(stub_reads == 0);
  RENDER();
  CHECK(stub_reads == 0);

  // --- Input flow: menu -> difficulty -> one drop, with a full-column pick -
  stub_save_len = -1;
  init();
  CHECK(screen == SCR_MENU && menuCount() == 2);  // no save yet
  menuSel = 0;                                     // "vs Computer"
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_DIFF);
  diffSel = 2;  // Hard
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_GAME && mode == MODE_VS_COMPUTER && difficulty == DIFF_HARD);
  RENDER();
  CHECK(strcmp(stub_title, "Connect Four") == 0);
  CHECK(stub_draws > 0 && stub_draws < 400);
  for (int row = 0; row < ROWS; ++row) board[idx(0, row)] = (uint8_t)(row % 2 ? P1 : P2);  // fill column 0
  cx = 0;
  CHECK(event(X4_CONFIRM) == 1 && msg == MSG_FULL);
  RENDER();
  CHECK(stub_drew("Column full"));
  cx = 3;
  CHECK(event(X4_CONFIRM) == 1 && hasLastMove);  // a real drop; the computer replies in the same call
  RENDER();
  CHECK(stub_draws > 0 && stub_draws < 400);

  // --- Thai text --------------------------------------------------------------
  stub_lang = 1;
  screen = SCR_MENU;
  RENDER();
  CHECK(strcmp(stub_title, "เรียงสี่") == 0);
  stub_lang = 0;

  return stub_failures != 0;
}
