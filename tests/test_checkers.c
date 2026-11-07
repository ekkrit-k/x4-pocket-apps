#include "stub.h"

#include "../apps/checkers/main.c"

// Sets cur.board from an 8-line, 8-char-per-line ASCII board, s[0] = rank 7
// (top, as drawn with White at the bottom) down to s[7] = rank 0 (bottom).
static void setBoard(const char* rows[8]) {
  memset(cur.board, '.', 64);
  for (int rr = 0; rr < 8; ++rr) {
    const int r = 7 - rr;
    for (int f = 0; f < 8; ++f) cur.board[sqOf(f, r)] = rows[rr][f];
  }
}

// Puts the on-screen cursor on a board square, matching the orientation
// render() uses (White is always drawn at the bottom, except in 2-player
// mode which always keeps White at the bottom too).
static void setCursor(int sq) {
  const int wb = whiteBottom();
  const int file = fileOf(sq), rank = rankOf(sq);
  cx = wb ? file : 7 - file;
  cy = wb ? 7 - rank : rank;
}

// Selects the piece on `from`'s square then targets `to`, as a player
// would (one hop; call again to continue a forced multi-jump).
static void playHop(int from, int to) {
  // A forced multi-jump continuation already has `from` selected (and
  // can't be re-clicked to "reselect" it -- see gameEvent); only a fresh
  // turn needs an explicit select click first.
  if (!(inChain && selSq == from)) {
    setCursor(from);
    CHECK(event(X4_CONFIRM) == 1);
  }
  setCursor(to);
  CHECK(event(X4_CONFIRM) == 1);
}

int main(void) {
  stub_app("checkers");

  // --- Board setup: 8 men per side on their first two rows, dark squares -
  mode = MODE_TWO_PLAYER;  // so this check isn't disturbed by an AI reply
  startNewGame();
  int whiteCount = 0, blackCount = 0;
  for (int sq = 0; sq < 64; ++sq) {
    if (cur.board[sq] == 'w') ++whiteCount;
    if (cur.board[sq] == 'b') ++blackCount;
    if (cur.board[sq] != '.') CHECK(isDarkFR(fileOf(sq), rankOf(sq)));  // pieces only on dark squares
  }
  CHECK(whiteCount == 8 && blackCount == 8);
  CHECK(cur.turn == 1);  // White moves first

  // --- Plain move: one step diagonally forward only ----------------------
  {
    const char* rows[8] = {"........", "........", "........", "........", "........", "........", ".w......", "........"};
    setBoard(rows);
    cur.turn = 1;
    Hop out[8];
    const int n = manPlainHops(&cur, sqOf(1, 1), out, 8);
    CHECK(n == 2);  // both forward-diagonal steps (no backward step exists for a man)
    for (int i = 0; i < n; ++i) CHECK(rankOf(out[i].to) == 2);
  }

  // --- Forced capture: a capture elsewhere makes a non-capturing piece
  // unselectable, and only capturing moves are legal -------------------
  {
    const char* rows[8] = {"........", "........", "........", "........", "...b....", "..w.....", "........", "....w..."};
    setBoard(rows);
    cur.turn = 1;  // White to move: the c3 pawn can capture the d4 black man
    CHECK(sideHasCapture(&cur, 1));
    CHECK(!canSelectPiece(sqOf(4, 0)));  // the other White man has no capture: can't be picked
    CHECK(canSelectPiece(sqOf(2, 2)));
    Hop caps[4];
    const int cn = pieceCaptureHops(&cur, sqOf(2, 2), caps, 4);
    CHECK(cn == 1 && caps[0].to == sqOf(4, 4) && caps[0].capSq == sqOf(3, 3));
  }

  // --- Multi-jump: a chain continues with the same piece -----------------
  {
    // White man c3 (f2,r2) jumps a black man on d4 (f3,r3), landing e5
    // (f4,r4); from there it must continue and jump a second black man on
    // d6 (f3,r5), landing c7 (f2,r6).
    memset(cur.board, '.', 64);
    cur.board[sqOf(2, 2)] = 'w';
    cur.board[sqOf(3, 3)] = 'b';
    cur.board[sqOf(3, 5)] = 'b';
    cur.turn = 1;
    screen = SCR_GAME;
    mode = MODE_TWO_PLAYER;
    hasPrev = 0;
    hasLastMove = 0;
    selSq = -1;
    inChain = 0;
    gameOver = GAME_NONE;
    msg = MSG_NONE;
    playHop(sqOf(2, 2), sqOf(4, 4));
    CHECK(inChain == 1 && selSq == sqOf(4, 4) && cur.turn == 1);  // still White's turn: forced to continue
    CHECK(cur.board[sqOf(3, 3)] == '.');                          // d4 captured
    setCursor(sqOf(4, 4));
    CHECK(event(X4_CONFIRM) == 0);  // can't cancel a forced multi-jump by re-clicking it
    playHop(sqOf(4, 4), sqOf(2, 6));
    CHECK(!inChain && selSq == -1 && cur.turn == 0);  // chain finished, turn passed to Black
    CHECK(cur.board[sqOf(3, 5)] == '.');               // d6 captured too
    CHECK(cur.board[sqOf(2, 6)] == 'w');
  }

  // --- Promotion ends the move, even mid-chain ----------------------------
  {
    // A capture that lands short of the back row does not promote yet.
    memset(cur.board, '.', 64);
    cur.board[sqOf(4, 4)] = 'w';
    cur.board[sqOf(5, 5)] = 'b';
    cur.turn = 1;
    Hop caps[4];
    const int cn = pieceCaptureHops(&cur, sqOf(4, 4), caps, 4);
    CHECK(cn == 1 && caps[0].to == sqOf(6, 6));
    const int promoted = applyHop(&cur, caps[0]);
    CHECK(!promoted);  // rank 6 is not the promotion row yet

    // A capture landing exactly on the back row (rank 7) promotes, and ends
    // the turn even though another capture would otherwise be available.
    memset(cur.board, '.', 64);
    cur.board[sqOf(4, 5)] = 'w';  // e6
    cur.board[sqOf(5, 6)] = 'b';  // f7: captured, landing g8 (rank 7)
    cur.turn = 1;
    Hop caps2[4];
    const int cn2 = pieceCaptureHops(&cur, sqOf(4, 5), caps2, 4);
    CHECK(cn2 == 1 && caps2[0].to == sqOf(6, 7) && rankOf(caps2[0].to) == 7);
    // A further piece a newly-crowned king at g8 (6,7) could fly-capture
    // toward a1 (over the now-vacated e6 and f7 squares), if the move were
    // allowed to continue.
    cur.board[sqOf(3, 4)] = 'b';  // d5
    const int promoted2 = applyHop(&cur, caps2[0]);
    CHECK(promoted2 && cur.board[sqOf(6, 7)] == 'W');
    Hop wouldBeCont[4];
    CHECK(pieceCaptureHops(&cur, caps2[0].to, wouldBeCont, 4) > 0);  // a capture does exist from there...
    CHECK(!chainContinues(&cur, caps2[0], promoted2));  // ...but promotion still ends the turn
  }

  // --- ฮอส (king) flying move and the Thai landing-behind capture rule ----
  {
    const char* rows[8] = {"........", "........", "........", "........", "........", "........", "........", "........"};
    setBoard(rows);
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'W';  // a lone White king on a0
    cur.turn = 1;
    Hop plain[MAX_PIECE_HOPS];
    const int pn = kingPlainHops(&cur, sqOf(0, 0), plain, MAX_PIECE_HOPS);
    CHECK(pn == 7);  // flies the whole open diagonal to g7
    for (int i = 0; i < pn; ++i) CHECK(fileOf(plain[i].to) == rankOf(plain[i].to));  // stays on the a1-h8 diagonal

    // An enemy man three squares away, with the landing square right behind
    // it free: a legal flying capture that must land immediately behind it
    // (not further along the diagonal), per the Thai rule.
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'W';
    cur.board[sqOf(3, 3)] = 'b';
    Hop caps[4];
    int cn = kingCaptureHops(&cur, sqOf(0, 0), caps, 4);
    CHECK(cn == 1 && caps[0].capSq == sqOf(3, 3) && caps[0].to == sqOf(4, 4));

    // Same, but the square right behind the captured piece is occupied:
    // no legal capture in that direction at all (can't land further away).
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'W';
    cur.board[sqOf(3, 3)] = 'b';
    cur.board[sqOf(4, 4)] = 'b';
    cn = kingCaptureHops(&cur, sqOf(0, 0), caps, 4);
    CHECK(cn == 0);

    // A king's capture chain: capture one piece, then the king (now at its
    // landing square) has another capture available in a different
    // direction, and must continue.
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'W';
    cur.board[sqOf(3, 3)] = 'b';   // captured landing on d4 (file3,rank3 -> file4,rank4)
    cur.board[sqOf(5, 3)] = 'b';   // from d4/e5, capturable toward f2/g3 or similar
    cur.turn = 1;
    cn = kingCaptureHops(&cur, sqOf(0, 0), caps, 4);
    CHECK(cn == 1);
    const int promoted3 = applyHop(&cur, caps[0]);
    CHECK(!promoted3);
    Hop caps2[4];
    const int cn2 = pieceCaptureHops(&cur, caps[0].to, caps2, 4);
    CHECK(chainContinues(&cur, caps[0], promoted3) == (cn2 > 0));
  }

  // --- Game end: a side with no legal move loses --------------------------
  {
    // A lone White man in a corner it cannot move from (both forward
    // diagonals occupied by its own/enemy with no capture available).
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'w';
    cur.board[sqOf(1, 1)] = 'b';
    cur.board[sqOf(2, 2)] = 'b';  // blocks the landing square: no capture
    cur.turn = 1;
    CHECK(checkGameOver() == GAME_OVER);  // White (to move) has no legal move: Black wins
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'w';
    cur.turn = 0;  // Black has no pieces at all
    CHECK(checkGameOver() == GAME_OVER);
    memset(cur.board, '.', 64);
    cur.board[sqOf(0, 0)] = 'w';
    cur.board[sqOf(4, 4)] = 'b';
    cur.turn = 1;
    CHECK(checkGameOver() == GAME_NONE);
  }

  // --- The AI: always legal, at every level, from several positions ------
  startNewGame();
  const char* midgameRows[8] = {"........", "b.b.b.b.", "..b.b...", "...b....", "...w....", "..w.w...", "w.w.w.w.", "........"};
  for (int lvl = DIFF_EASY; lvl <= DIFF_HARD; ++lvl) {
    setBoard(midgameRows);
    cur.turn = 1;
    Hop firsts[MAX_HOPS];
    const int n = genFirstHops(&cur, firsts, MAX_HOPS);
    Hop chosen;
    CHECK(chooseAiMove(&cur, lvl, &chosen));
    int ok = 0;
    for (int k = 0; k < n; ++k)
      if (firsts[k].from == chosen.from && firsts[k].to == chosen.to) ok = 1;
    CHECK(ok);
  }

  // --- A worst-case-ish busy position: measure the AI's iteration cost ---
  // Several men each side, open centre -- more realistic than an endgame
  // full of flying kings, which the budget cap (not raw cheapness) handles.
  setBoard(midgameRows);
  cur.turn = 1;
  g_workIters = 0;
  Hop chosen;
  CHECK(chooseAiMove(&cur, DIFF_HARD, &chosen));
  printf("  Hard chooseAiMove(): g_workIters=%ld\n", g_workIters);
  CHECK(g_workIters < 3000);

  // A deliberately pathological position: many kings with wide-open flying
  // moves on both sides, to confirm the hard budget cap actually holds even
  // when a single side's move count is large.
  {
    const char* manyKings[8] = {"K.K.K.K.", "........", "........", "........", "........", "........", "........", "k.k.k.k."};
    setBoard(manyKings);
    // Uppercase isn't a valid king marker in this engine ('W'/'B'); fix up.
    for (int sq = 0; sq < 64; ++sq) {
      if (cur.board[sq] == 'K') cur.board[sq] = 'W';
      if (cur.board[sq] == 'k') cur.board[sq] = 'B';
    }
    cur.turn = 1;
    g_workIters = 0;
    CHECK(chooseAiMove(&cur, DIFF_HARD, &chosen));
    printf("  Hard chooseAiMove() with 4 kings/side open board: g_workIters=%ld\n", g_workIters);
    CHECK(g_workIters < 3000);
  }

  // The full combined event() cost: a human move immediately followed by
  // the computer's Hard reply, both within one event() call -- the actual
  // worst case that must fit the device's gas budget.
  setBoard(midgameRows);
  cur.turn = 1;
  screen = SCR_GAME;
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_HARD;
  humanWhite = 1;
  hasPrev = 0;
  hasLastMove = 0;
  selSq = -1;
  inChain = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  setCursor(sqOf(3, 3));
  CHECK(event(X4_CONFIRM) == 1);
  setCursor(sqOf(4, 4));
  CHECK(event(X4_CONFIRM) == 1);  // plays, and the computer replies in the same call
  printf("  combined human move + Hard AI reply: g_workIters=%ld\n", g_workIters);
  CHECK(g_workIters < 3000);

  // --- Save/load round trip, undo (both plies vs the computer) ---------
  stub_save_len = -1;
  init();
  CHECK(!hasSave && screen == SCR_MENU);
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_EASY;
  humanWhite = 1;
  startNewGame();
  CHECK(screen == SCR_GAME && cur.turn == 1);  // White (human) to move; no capture is forced yet
  playHop(sqOf(0, 1), sqOf(1, 2));              // a plain White move; Black (computer) replies automatically
  CHECK(cur.turn == 1);                         // back to the human after the computer's reply
  CHECK(hasPrev && hasLastMove);
  const Pos beforeBoth = prevPos;
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(!hasPrev && memcmp(cur.board, beforeBoth.board, 64) == 0 && cur.turn == beforeBoth.turn);

  exit_();
  memset(&cur, 0, sizeof(cur));
  mode = -1;
  screen = SCR_MENU;
  init();
  CHECK(hasSave && mode == MODE_VS_COMPUTER && difficulty == DIFF_EASY && humanWhite == 1);
  CHECK(cur.board[sqOf(0, 1)] == 'w');  // the pre-undo (saved) position: the man never moved

  // --- 2-player undo: a single ply ---------------------------------------
  mode = MODE_TWO_PLAYER;
  startNewGame();
  playHop(sqOf(0, 1), sqOf(1, 2));  // White only (no auto-reply in 2-player mode)
  CHECK(cur.turn == 0 && hasLastMove);
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(cur.turn == 1 && cur.board[sqOf(0, 1)] == 'w');

  // --- Input flow: menu -> difficulty -> one move, with an illegal pick -
  stub_save_len = -1;
  init();
  CHECK(screen == SCR_MENU && menuCount() == 3);  // no save yet
  menuSel = 0;                                     // "Play as White"
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_DIFF);
  diffSel = 2;  // Hard
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_GAME && mode == MODE_VS_COMPUTER && difficulty == DIFF_HARD &&
        humanWhite == 1);
  RENDER();
  CHECK(strcmp(stub_title, "Checkers") == 0);
  // An illegal pick (trying to move a man to an occupied square) is rejected.
  setCursor(sqOf(0, 1));
  CHECK(event(X4_CONFIRM) == 1 && selSq == sqOf(0, 1));
  setCursor(sqOf(0, 0));  // own man already there: not a legal target
  CHECK(event(X4_CONFIRM) == 1 && selSq == -1 && msg == MSG_ILLEGAL);
  RENDER();
  CHECK(stub_drew("Illegal move"));
  // A real move plays and the computer replies in the same event() call.
  playHop(sqOf(0, 1), sqOf(1, 2));
  CHECK(cur.turn == 1 && hasLastMove);
  RENDER();
  CHECK(stub_draws > 0);

  // --- Thai text -----------------------------------------------------
  stub_lang = 1;
  screen = SCR_MENU;
  RENDER();
  CHECK(strcmp(stub_title, "หมากฮอส") == 0);
  stub_lang = 0;

  // --- Gas-budget guards: init() does no reads; a render stays cheap -----
  stub_reads = 0;
  init();
  CHECK(stub_reads == 0);
  RENDER();
  CHECK(stub_draws < 400);

  return stub_failures != 0;
}
