#define OTHELLO_COUNT_ITERS 1
#include "stub.h"

#include "../apps/othello/main.c"

static void setCursor(int sq) {
  cx = colOf(sq);
  cy = rowOf(sq);
}

static void playMove(int sq) {
  setCursor(sq);
  CHECK(event(X4_CONFIRM) == 1);
}

int main(void) {
  stub_app("othello");

  // --- Starting position: the four centre discs, Black to move -----------
  mode = MODE_TWO_PLAYER;
  startNewGame();
  CHECK(board[idxOf(3, 3)] == WHITE && board[idxOf(4, 4)] == WHITE);
  CHECK(board[idxOf(4, 3)] == BLACK && board[idxOf(3, 4)] == BLACK);
  CHECK(turn == BLACK);
  {
    int8_t moves[MAX_MOVES];
    const int n = genLegalMoves(board, BLACK, moves, MAX_MOVES);
    CHECK(n == 4);  // the standard four opening moves
    // Every opening move flips exactly one disc.
    for (int i = 0; i < n; ++i) CHECK(totalFlips(board, colOf(moves[i]), rowOf(moves[i]), BLACK) == 1);
  }

  // --- Flips in all 8 directions --------------------------------------------
  memset(board, EMPTY, sizeof(board));
  for (int d = 0; d < 8; ++d) {
    board[idxOf(4 + DIRS[d][0], 4 + DIRS[d][1])] = WHITE;
    board[idxOf(4 + 2 * DIRS[d][0], 4 + 2 * DIRS[d][1])] = BLACK;
  }
  CHECK(isLegal(board, 4, 4, BLACK));
  CHECK(totalFlips(board, 4, 4, BLACK) == 8);
  CHECK(applyMove(board, 4, 4, BLACK) == 8);
  for (int d = 0; d < 8; ++d) CHECK(board[idxOf(4 + DIRS[d][0], 4 + DIRS[d][1])] == BLACK);
  CHECK(board[idxOf(4, 4)] == BLACK);

  // --- Pass: White has no legal move anywhere, Black does -----------------
  memset(board, EMPTY, sizeof(board));
  board[idxOf(0, 0)] = BLACK;
  board[idxOf(1, 0)] = WHITE;
  board[idxOf(2, 0)] = WHITE;
  CHECK(hasLegalMove(board, BLACK));   // (3,0): W,W then B
  CHECK(!hasLegalMove(board, WHITE));  // no empty cell captures a Black-then-White run
  mode = MODE_TWO_PLAYER;
  turn = WHITE;
  gameOver = GAME_NONE;
  passSide = 0;
  advance();
  CHECK(passSide == WHITE && turn == BLACK && !gameOver);

  // --- Game over: a full board leaves no legal move for either side ------
  for (int i = 0; i < 40; ++i) board[i] = BLACK;
  for (int i = 40; i < 64; ++i) board[i] = WHITE;
  CHECK(!hasLegalMove(board, BLACK) && !hasLegalMove(board, WHITE));
  turn = BLACK;
  gameOver = GAME_NONE;
  advance();
  CHECK(gameOver != GAME_NONE);
  {
    int bk, wh;
    countDiscs(board, &bk, &wh);
    CHECK(bk == 40 && wh == 24);
    CHECK(gameOver == GAME_BLACK_WINS);  // 40 Black discs vs 24 White
  }

  // --- AI legality at every level, from several positions -----------------
  {
    uint8_t positions[3][64];
    memset(positions[0], EMPTY, 64);
    positions[0][idxOf(3, 3)] = WHITE;
    positions[0][idxOf(4, 3)] = BLACK;
    positions[0][idxOf(3, 4)] = BLACK;
    positions[0][idxOf(4, 4)] = WHITE;
    memcpy(positions[1], positions[0], 64);
    applyMove(positions[1], 2, 3, BLACK);  // one opening move played
    memcpy(positions[2], positions[1], 64);
    applyMove(positions[2], 2, 2, WHITE);
    for (int lvl = DIFF_EASY; lvl <= DIFF_HARD; ++lvl) {
      for (int side = BLACK; side <= WHITE; ++side) {
        for (int pi = 0; pi < 3; ++pi) {
          if (!hasLegalMove(positions[pi], side)) continue;
          const int sq = aiMove(positions[pi], side, lvl);
          CHECK(sq >= 0 && isLegal(positions[pi], colOf(sq), rowOf(sq), side));
        }
      }
    }
  }

  // --- Hard prefers an available corner over an equally-cheap non-corner --
  memset(board, EMPTY, sizeof(board));
  board[idxOf(1, 0)] = WHITE;
  board[idxOf(2, 0)] = BLACK;  // makes (0,0) legal for Black, flipping 1 disc
  board[idxOf(5, 4)] = WHITE;
  board[idxOf(6, 4)] = BLACK;  // makes (4,4) legal for Black too, also flipping 1 disc
  {
    const int sq = aiMoveHard(board, BLACK);
    CHECK(sq == idxOf(0, 0));
  }

  // --- Iteration cap: a busy-ish midgame position, worst case per event ---
  memset(board, EMPTY, sizeof(board));
  board[idxOf(3, 3)] = WHITE;
  board[idxOf(4, 3)] = BLACK;
  board[idxOf(3, 4)] = BLACK;
  board[idxOf(4, 4)] = WHITE;
  turn = BLACK;
  static const int SCRIPT[][2] = {{2, 3}, {2, 2}, {2, 4}, {4, 2}, {1, 2}, {5, 2},
                                   {2, 5}, {1, 5}, {5, 4}, {2, 1}, {4, 5}, {5, 5}};
  for (size_t i = 0; i < sizeof(SCRIPT) / sizeof(SCRIPT[0]); ++i) {
    const int col = SCRIPT[i][0], row = SCRIPT[i][1];
    if (!isLegal(board, col, row, turn)) continue;  // scripted moves are a plausible game, not guaranteed legal
    applyMove(board, col, row, turn);
    turn = opp(turn);
    if (!hasLegalMove(board, turn)) turn = opp(turn);
  }
  g_iters = 0;
  const int hardSq = aiMoveHard(board, turn);
  printf("  Hard aiMoveHard() alone: iters=%ld\n", g_iters);
  CHECK(hardSq < 0 || isLegal(board, colOf(hardSq), rowOf(hardSq), turn));

  // The realistic worst case: a human move (legality check + apply) followed
  // immediately by the computer's Hard reply, both inside one event() call.
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_HARD;
  humanColor = turn;
  gameOver = GAME_NONE;
  hasPrev = 0;
  hasLastMove = 0;
  msg = MSG_NONE;
  passSide = 0;
  {
    int8_t moves[MAX_MOVES];
    const int n = genLegalMoves(board, turn, moves, MAX_MOVES);
    CHECK(n > 0);
    g_iters = 0;
    playMove(moves[0]);
    printf("  combined human move + Hard AI reply (busy midgame): iters=%ld\n", g_iters);
    CHECK(g_iters < 3000);
  }

  // --- Save/load round trip, undo (vs computer: both plies) ---------------
  stub_save_len = -1;
  init();
  CHECK(!hasSave && screen == SCR_MENU);
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_EASY;
  humanColor = BLACK;
  startNewGame();
  CHECK(screen == SCR_GAME && turn == BLACK);  // Black (human) to move, nothing to reply to yet
  playMove(idxOf(2, 3));
  CHECK(hasPrev && hasLastMove);
  const int blackDiscsBefore = board[idxOf(2, 3)];
  (void)blackDiscsBefore;
  uint8_t beforeBoth[64];
  memcpy(beforeBoth, prevBoard, 64);
  const int prevTurnBefore = prevTurn;
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(!hasPrev && memcmp(board, beforeBoth, 64) == 0 && turn == prevTurnBefore);

  exit_();
  memset(board, 0, sizeof(board));
  mode = -1;
  screen = SCR_MENU;
  init();
  CHECK(hasSave && mode == MODE_VS_COMPUTER && difficulty == DIFF_EASY && humanColor == BLACK);
  CHECK(board[idxOf(3, 3)] == WHITE);  // the pre-undo (saved) position: centre discs untouched

  // --- 2-player undo: a single ply ----------------------------------------
  mode = MODE_TWO_PLAYER;
  startNewGame();
  playMove(idxOf(2, 3));
  CHECK(turn == WHITE && hasLastMove);
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(turn == BLACK && board[idxOf(2, 3)] == EMPTY);

  // --- stub_reads guard: this app reads no files -------------------------
  stub_reads = 0;
  init();
  CHECK(stub_reads == 0);
  RENDER();
  CHECK(stub_reads == 0);

  // --- Input flow: menu -> difficulty -> one move, with an illegal pick --
  stub_save_len = -1;
  init();
  CHECK(screen == SCR_MENU && menuCount() == 3);  // no save yet
  menuSel = 0;                                     // "Play as Black"
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_DIFF);
  diffSel = 2;  // Hard
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_GAME && mode == MODE_VS_COMPUTER && difficulty == DIFF_HARD &&
        humanColor == BLACK);
  RENDER();
  CHECK(strcmp(stub_title, "Othello") == 0);
  CHECK(stub_draws < 400);
  // An illegal pick (an occupied square) is rejected.
  setCursor(idxOf(3, 3));
  CHECK(event(X4_CONFIRM) == 1 && msg == MSG_ILLEGAL);
  RENDER();
  CHECK(stub_drew("Illegal move"));
  // A real move plays and the computer replies in the same event() call.
  playMove(idxOf(2, 3));
  CHECK(hasLastMove);
  RENDER();
  CHECK(stub_draws > 0 && stub_draws < 400);

  // --- Thai text ------------------------------------------------------------
  stub_lang = 1;
  screen = SCR_MENU;
  RENDER();
  CHECK(strcmp(stub_title, "โอเทลโล") == 0);
  stub_lang = 0;

  return stub_failures != 0;
}
