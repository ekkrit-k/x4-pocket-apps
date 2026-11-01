#include "stub.h"

#include "../apps/chess/main.c"

// Puts the on-screen cursor on a board square, matching the orientation
// render() uses (the side to move is always drawn at the bottom).
static void setCursor(int sq) {
  const int white = cur.turn;
  const int file = fileOf(sq), rank = rankOf(sq);
  cx = white ? file : 7 - file;
  cy = white ? 7 - rank : rank;
}

// Selects the piece on `from`'s square then targets `to`, as a player would.
static void playMove(int from, int to) {
  setCursor(from);
  CHECK(event(X4_CONFIRM) == 1);
  setCursor(to);
  CHECK(event(X4_CONFIRM) == 1);
}

static long perft(Pos p, int depth) {
  Move m[MAX_MOVES];
  const int n = genLegal(&p, m, MAX_MOVES);
  if (depth <= 1) return n;
  long total = 0;
  for (int i = 0; i < n; ++i) {
    Pos next = p;
    makeMove(&next, m[i]);
    total += perft(next, depth - 1);
  }
  return total;
}

static int findPuzzle(const char* name) {
  for (int i = 0; i < count; ++i) {
    ensureRow(i);  // the device loads this lazily; the test may as well look at it all
    if (strcmp(names[i], name) == 0) return i;
  }
  return -1;
}

int main(void) {
  stub_app("chess");

  // --- FEN parsing ---------------------------------------------------
  Pos p;
  CHECK(parseFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", &p));
  CHECK(p.board[sqOf(4, 0)] == 'K' && p.board[sqOf(4, 7)] == 'k' && p.board[sqOf(0, 1)] == 'P' &&
        p.board[sqOf(0, 6)] == 'p' && p.turn == 1 && p.castle == 0xF && p.ep == -1);
  CHECK(parseFEN("8/8/8/3pP3/8/8/8/4k2K w - d6 0 1", &p));
  CHECK(p.ep == sqOf(3, 5));
  CHECK(!parseFEN("not a fen", &p));
  CHECK(!parseFEN("8/8/8/8/8/8/8 w - - 0 1", &p));  // only 7 ranks

  // --- Move generation sanity: perft(3) from the start position -------
  CHECK(parseFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", &p));
  CHECK(perft(p, 1) == 20);
  CHECK(perft(p, 2) == 400);
  CHECK(perft(p, 3) == 8902);

  // --- Castling, including the king-cannot-pass-through-check rule ----
  CHECK(parseFEN("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", &p));
  Move legal[MAX_MOVES], mv;
  int n = genLegal(&p, legal, MAX_MOVES), found;
  found = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(4, 0) && legal[i].to == sqOf(6, 0)) found = 1;
  CHECK(found);
  CHECK(parseUCI("e1g1", &mv));
  makeMove(&p, mv);
  CHECK(p.board[sqOf(6, 0)] == 'K' && p.board[sqOf(5, 0)] == 'R' && p.board[sqOf(4, 0)] == '.' &&
        p.board[sqOf(7, 0)] == '.' && !(p.castle & 1) && !(p.castle & 2));
  // A rook attacking f1 forbids castling kingside (passes through check).
  CHECK(parseFEN("4k3/8/8/8/8/8/5r2/4K2R w K - 0 1", &p));
  n = genLegal(&p, legal, MAX_MOVES);
  found = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(4, 0) && legal[i].to == sqOf(6, 0)) found = 1;
  CHECK(!found);

  // --- En passant -------------------------------------------------------
  CHECK(parseFEN("4k3/8/8/4Pp2/8/8/8/4K3 w - f6 0 1", &p));
  n = genLegal(&p, legal, MAX_MOVES);
  found = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(4, 4) && legal[i].to == sqOf(5, 5)) found = 1;
  CHECK(found);
  CHECK(parseUCI("e5f6", &mv));
  makeMove(&p, mv);
  CHECK(p.board[sqOf(5, 5)] == 'P' && p.board[sqOf(4, 4)] == '.' && p.board[sqOf(5, 4)] == '.');

  // --- Promotion: all four pieces generated, queen applied -------------
  CHECK(parseFEN("4k3/P7/8/8/8/8/8/4K3 w - - 0 1", &p));
  n = genLegal(&p, legal, MAX_MOVES);
  int promoCount = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(0, 6) && legal[i].to == sqOf(0, 7)) ++promoCount;
  CHECK(promoCount == 4);
  CHECK(parseUCI("a7a8q", &mv));
  makeMove(&p, mv);
  CHECK(p.board[sqOf(0, 7)] == 'Q');

  // --- Check detection and pinned-piece filtering -----------------------
  CHECK(parseFEN("4r3/8/8/8/8/8/4R3/4K3 w - - 0 1", &p));
  CHECK(!inCheck(&p, 1));
  n = genLegal(&p, legal, MAX_MOVES);
  found = 0;
  for (int i = 0; i < n; ++i) {
    if (legal[i].from == sqOf(4, 1) && legal[i].to == sqOf(3, 1)) found = 1;  // Re2-d2 exposes the king
    CHECK(!(legal[i].from == sqOf(4, 1) && legal[i].to == sqOf(3, 1)));
  }
  found = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(4, 1) && legal[i].to == sqOf(4, 2)) found = 1;  // Re2-e3 stays on the file
  CHECK(found);
  CHECK(parseFEN("6k1/5ppp/8/8/8/8/8/R6K w - - 0 1", &p));
  CHECK(parseUCI("a1a8", &mv));
  makeMove(&p, mv);
  CHECK(inCheck(&p, 0) && isCheckmate(&p));

  // --- The shipped puzzles: every solution is legal and ends in mate ---
  stub_dir = "apps/chess";
  stub_save_len = -1;
  init();
  CHECK(count >= 40);
  int m1 = 0, m2 = 0, m3 = 0;
  for (int i = 0; i < count; ++i) {
    openPuzzle(i);
    ensureRow(i);  // names[] is loaded lazily on the device; load it here too, for the messages below
    CHECK(solCount >= 1);
    for (int j = 0; j < solCount; ++j) {
      Move all[MAX_MOVES];
      const int ln = genLegal(&cur, all, MAX_MOVES);
      int ok = 0;
      for (int k = 0; k < ln; ++k)
        if (all[k].from == sol[j].from && all[k].to == sol[j].to) ok = 1;
      if (!ok) printf("  puzzle %d (%s) move %d is not legal\n", i, names[i], j);
      CHECK(ok);
      makeMove(&cur, sol[j]);
    }
    if (!isCheckmate(&cur)) printf("  puzzle %d (%s) final position is not checkmate\n", i, names[i]);
    CHECK(isCheckmate(&cur));
    if (mateOf[i] == 1) ++m1;
    else if (mateOf[i] == 2) ++m2;
    else if (mateOf[i] == 3) ++m3;
  }
  CHECK(m1 >= 15 && m2 >= 10 && m3 >= 3);

  // --- Any legal mating move is accepted on the final ply, not just the
  // listed one.
  int altPuzzle = -1;
  Move altMove = {0, 0, 0};
  for (int i = 0; i < count && altPuzzle < 0; ++i) {
    openPuzzle(i);
    for (int j = 0; j < solCount - 1; ++j) makeMove(&cur, sol[j]);
    Move all[MAX_MOVES];
    const int ln = genLegal(&cur, all, MAX_MOVES);
    const Move want = sol[solCount - 1];
    for (int k = 0; k < ln; ++k) {
      if (all[k].from == want.from && all[k].to == want.to) continue;
      Pos next = cur;
      makeMove(&next, all[k]);
      if (isCheckmate(&next)) {
        altPuzzle = i;
        altMove = all[k];
        break;
      }
    }
  }
  CHECK(altPuzzle >= 0);
  openPuzzle(altPuzzle);
  for (int j = 0; j < solCount - 1; ++j) playMove(sol[j].from, sol[j].to);
  CHECK(moveIndex == solCount - 1);
  playMove(altMove.from, altMove.to);
  CHECK(solvedNow && isSolved(altPuzzle));

  // --- Full input flow on one puzzle: illegal move, wrong move, correct
  // move with an automatic reply, a hint, and the mating move. ---------
  const int idx = findPuzzle("Castle into mate");
  CHECK(idx >= 0);
  sel = idx;
  playing = 0;
  CHECK(event(X4_CONFIRM) && playing);
  RENDER();
  CHECK(strcmp(stub_hint, "Select") == 0);
  const int e1 = sqOf(4, 0), d1 = sqOf(3, 0), f1 = sqOf(5, 0), g1 = sqOf(6, 0), d8 = sqOf(3, 7);
  // Selecting the king, then its own queen's square: illegal (occupied by
  // a friendly piece).
  setCursor(e1);
  CHECK(event(X4_CONFIRM) == 1 && selSq == e1);
  setCursor(d1);
  CHECK(event(X4_CONFIRM) == 1 && selSq == -1 && msg == MSG_ILLEGAL);
  RENDER();
  CHECK(stub_drew("Illegal move"));
  // A legal king step that is not the recorded move: rejected, undone.
  setCursor(e1);
  event(X4_CONFIRM);
  setCursor(f1);
  CHECK(event(X4_CONFIRM) == 1 && msg == MSG_WRONG);
  RENDER();
  CHECK(stub_drew("Wrong, try again"));
  CHECK(cur.board[e1] == 'K');  // the attempted move was not applied
  // The recorded move (castling) is accepted and the reply plays at once.
  playMove(e1, g1);
  CHECK(cur.board[g1] == 'K' && cur.board[f1] == 'R' && cur.board[e1] == '.' && cur.board[sqOf(7, 0)] == '.');
  CHECK(cur.board[sqOf(6, 7)] == 'k');  // Black's reply, h8-g8, already played
  CHECK(moveIndex == 2);
  // Holding Confirm hints the piece that should move next; any other input
  // clears it.
  CHECK(event(X4_CONFIRM_HOLD) == 1 && hintOn);
  CHECK(sol[moveIndex].from == d1);
  event(X4_LEFT);
  CHECK(!hintOn);
  // The mating move.
  playMove(d1, d8);
  CHECK(solvedNow && isSolved(idx));
  RENDER();
  CHECK(stub_drew("Checkmate!") && stub_refresh == X4_HALF);
  CHECK(event(X4_LEFT) == 0);
  CHECK(event(X4_CONFIRM) == 1 && !playing);
  RENDER();
  CHECK(stub_drew("Solved"));

  // --- Save/load round trip --------------------------------------------
  exit_();
  memset(&prog, 0, sizeof(prog));
  sel = 0;
  playing = 0;
  init();
  CHECK(isSolved(idx) && prog.current == idx && sel == idx);

  // --- Thai text ---------------------------------------------------------
  stub_lang = 1;
  RENDER();
  CHECK(strcmp(stub_title, "โจทย์หมากรุก") == 0 && stub_drew("เสร็จแล้ว"));
  stub_lang = 0;

  // --- No puzzles: a message, and no puzzle opens ------------------------
  stub_dir = "build/tests/none";
  stub_save_len = -1;
  playing = 0;
  init();
  CHECK(count == 0 && event(X4_CONFIRM) == 0);
  RENDER();
  CHECK(stub_drew("No puzzles. Copy puzzles.tsv to /apps/chess"));

  return stub_failures != 0;
}
