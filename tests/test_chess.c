#define CHESS_PROFILE 1
#include "stub.h"

#include "../apps/chess/main.c"

// Puts the on-screen cursor on a board square, matching the orientation
// render() uses (the human's side is always drawn at the bottom, except in
// 2-player mode which always keeps White at the bottom).
static void setCursor(int sq) {
  const int wb = whiteBottom();
  const int file = fileOf(sq), rank = rankOf(sq);
  cx = wb ? file : 7 - file;
  cy = wb ? 7 - rank : rank;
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

static int legalCount(const Pos* p) {
  Move m[MAX_MOVES];
  return genLegal(p, m, MAX_MOVES);
}

int main(void) {
  stub_app("chess");
  stub_dir = "apps/chess";  // so x4_image2("pieces/wK.bmp", ...) resolves

  // --- FEN parsing ---------------------------------------------------
  Pos p;
  CHECK(parseFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", &p));
  CHECK(p.board[sqOf(4, 0)] == 'K' && p.board[sqOf(4, 7)] == 'k' && p.board[sqOf(0, 1)] == 'P' &&
        p.board[sqOf(0, 6)] == 'p' && p.turn == 1 && p.castle == 0xF && p.ep == -1);
  CHECK(parseFEN("8/8/8/3pP3/8/8/8/4k2K w - d6 0 1", &p));
  CHECK(p.ep == sqOf(3, 5));
  CHECK(!parseFEN("not a fen", &p));
  CHECK(!parseFEN("8/8/8/8/8/8/8 w - - 0 1", &p));  // only 7 ranks

  // --- Move generation sanity: perft(3) from the start position --------
  CHECK(parseFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", &p));
  CHECK(perft(p, 1) == 20);
  CHECK(perft(p, 2) == 400);
  CHECK(perft(p, 3) == 8902);

  // --- Castling, en passant, promotion, check/pin (unchanged engine) ---
  CHECK(parseFEN("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", &p));
  Move legal[MAX_MOVES], mv;
  int n = genLegal(&p, legal, MAX_MOVES), found;
  found = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(4, 0) && legal[i].to == sqOf(6, 0)) found = 1;
  CHECK(found);
  CHECK(parseUCI("e1g1", &mv));
  makeMove(&p, mv);
  CHECK(p.board[sqOf(6, 0)] == 'K' && p.board[sqOf(5, 0)] == 'R' && !(p.castle & 1) && !(p.castle & 2));
  CHECK(parseFEN("4k3/8/8/4Pp2/8/8/8/4K3 w - f6 0 1", &p));
  CHECK(parseUCI("e5f6", &mv));
  makeMove(&p, mv);
  CHECK(p.board[sqOf(5, 5)] == 'P' && p.board[sqOf(5, 4)] == '.' && p.halfmove == 0);
  CHECK(parseFEN("4k3/P7/8/8/8/8/8/4K3 w - - 0 1", &p));
  n = genLegal(&p, legal, MAX_MOVES);
  int promoCount = 0;
  for (int i = 0; i < n; ++i)
    if (legal[i].from == sqOf(0, 6) && legal[i].to == sqOf(0, 7)) ++promoCount;
  CHECK(promoCount == 4);
  CHECK(parseFEN("4r3/8/8/8/8/8/4R3/4K3 w - - 0 1", &p));
  n = genLegal(&p, legal, MAX_MOVES);
  for (int i = 0; i < n; ++i) CHECK(!(legal[i].from == sqOf(4, 1) && legal[i].to == sqOf(3, 1)));  // pinned

  // --- 50-move clock -----------------------------------------------------
  CHECK(parseFEN("4k3/8/8/8/8/8/8/R3K3 w - - 0 1", &p));
  CHECK(p.halfmove == 0);
  CHECK(parseUCI("a1a2", &mv));
  makeMove(&p, mv);  // a quiet rook move: halfmove increments
  CHECK(p.halfmove == 1);

  // --- Game-over detection -------------------------------------------
  CHECK(parseFEN("6k1/5ppp/8/8/8/8/8/R6K w - - 0 1", &cur));
  CHECK(parseUCI("a1a8", &mv));
  makeMove(&cur, mv);
  CHECK(checkGameOver() == GAME_CHECKMATE);
  CHECK(parseFEN("7k/5Q2/5K2/8/8/8/8/8 b - - 0 1", &cur));  // Black has no legal move, not in check
  CHECK(checkGameOver() == GAME_STALEMATE);
  CHECK(parseFEN("8/8/8/4k3/8/4K3/8/8 w - - 0 1", &cur));  // bare kings
  CHECK(checkGameOver() == GAME_INSUFFICIENT);
  CHECK(parseFEN("8/8/8/4k3/8/4KB2/8/8 w - - 0 1", &cur));  // king + bishop vs king
  CHECK(checkGameOver() == GAME_INSUFFICIENT);
  CHECK(parseFEN("4k3/8/8/8/8/8/8/4K2R w - - 99 1", &cur));
  cur.halfmove = 99;
  CHECK(parseUCI("h1h2", &mv));
  makeMove(&cur, mv);
  CHECK(cur.halfmove == 100 && checkGameOver() == GAME_FIFTY);

  // --- The AI: legal at every level, from several positions ------------
  const char* positions[] = {
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
      "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
      "8/8/8/8/K5Q1/8/1k6/8 w - - 0 1",
      "r2q1rk1/ppp2ppp/2np1n2/2b1p3/2B1P1b1/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 6 8",
  };
  for (int lvl = DIFF_EASY; lvl <= DIFF_HARD; ++lvl) {
    for (size_t i = 0; i < sizeof(positions) / sizeof(positions[0]); ++i) {
      CHECK(parseFEN(positions[i], &p));
      Move all[MAX_MOVES];
      const int ln = genLegal(&p, all, MAX_MOVES);
      const Move m = aiMove(&p, lvl);
      int ok = 0;
      for (int k = 0; k < ln; ++k)
        if (all[k].from == m.from && all[k].to == m.to) ok = 1;
      if (!ok) printf("  level %d position %zu: aiMove returned an illegal move\n", lvl, i);
      CHECK(ok);
    }
  }

  // --- Finds a mate-in-1 when available, at Medium and Hard ------------
  CHECK(parseFEN("6k1/5ppp/8/8/8/8/8/R6K w - - 0 1", &p));
  for (int lvl = DIFF_MEDIUM; lvl <= DIFF_HARD; ++lvl) {
    const Move m = aiMove(&p, lvl);
    Pos next = p;
    makeMove(&next, m);
    if (!isCheckmate(&next)) printf("  level %d did not find the mate-in-1\n", lvl);
    CHECK(isCheckmate(&next));
  }

  // --- Measured worst-case per-call work (no device gas meter on host) --
  // A reasonably busy, legal middlegame position (4 minor pieces developed
  // each side, open centre): a stand-in for "worst case" since real games
  // rarely exceed this much mobility.
  CHECK(parseFEN("r2q1rk1/ppp2ppp/2np1n2/2b1p3/2B1P1b1/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 6 8", &p));
  g_workIters = g_boardScans = g_genLegalCalls = g_hasLegalCalls = 0;
  const Move hardMove = aiMove(&p, DIFF_HARD);
  (void)hardMove;
  printf("  Hard aiMove(): workIters=%ld boardScans=%ld genLegalCalls=%ld hasLegalCalls=%ld\n", g_workIters,
         g_boardScans, g_genLegalCalls, g_hasLegalCalls);
  // One genLegal() in this position is the single most expensive operation a
  // human move or a render already pays on the device; aiMove() bounds the
  // number of such calls to a small constant (genLegal at the root plus at
  // most `cap` hasLegalMove mate-confirmations), so its total work is a
  // small multiple of that one already-proven-cheap call, not a search tree.
  CHECK(g_genLegalCalls <= 2 && g_hasLegalCalls <= 6);
  CHECK(g_workIters < 20000);  // generous multiple of one position's attacksSq cost

  // Per human move / per render: one selected-piece legal-move generation,
  // and one checkGameOver() (hasLegalMove, early-exit) after the move.
  g_workIters = g_boardScans = g_genLegalCalls = g_hasLegalCalls = 0;
  (void)legalCount(&p);
  cur = p;
  const int go = checkGameOver();
  (void)go;
  printf("  one human move (genLegal + checkGameOver): workIters=%ld boardScans=%ld genLegalCalls=%ld hasLegalCalls=%ld\n",
         g_workIters, g_boardScans, g_genLegalCalls, g_hasLegalCalls);
  CHECK(g_genLegalCalls == 1 && g_hasLegalCalls == 1);

  // The actual worst case: a human move (selected-piece generation and the
  // click-to-click validation genLegal() inside gameEvent) immediately
  // followed by the computer's Hard reply, both within one event() call, in
  // the busy position above -- this is what must fit the device's gas
  // budget in a single call.
  CHECK(parseFEN("r2q1rk1/ppp2ppp/2np1n2/2b1p3/2B1P1b1/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 6 8", &cur));
  screen = SCR_GAME;
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_HARD;
  humanWhite = 1;
  hasPrev = 0;
  hasLastMove = 0;
  selSq = -1;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  g_workIters = g_boardScans = g_genLegalCalls = g_hasLegalCalls = 0;
  playMove(sqOf(2, 2), sqOf(3, 4));  // Nc3-d5, a plain legal developing move
  printf(
      "  combined human move + Hard AI reply (busy middlegame): workIters=%ld boardScans=%ld genLegalCalls=%ld "
      "hasLegalCalls=%ld\n",
      g_workIters, g_boardScans, g_genLegalCalls, g_hasLegalCalls);
  CHECK(g_workIters <= 800);

  // --- Save/load round trip, undo (both plies vs the computer) ---------
  stub_save_len = -1;
  init();
  CHECK(!hasSave && screen == SCR_MENU);
  mode = MODE_VS_COMPUTER;
  difficulty = DIFF_EASY;
  humanWhite = 1;
  startNewGame();
  CHECK(screen == SCR_GAME && cur.turn == 1);  // White (human) to move; Easy didn't need to reply yet
  playMove(sqOf(4, 1), sqOf(4, 3));             // e2-e4; Black (computer) replies automatically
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
  CHECK(cur.board[sqOf(4, 1)] == 'P');  // the pre-undo (saved) position: e2 pawn never moved

  // --- 2-player undo: a single ply ---------------------------------------
  mode = MODE_TWO_PLAYER;
  startNewGame();
  playMove(sqOf(4, 1), sqOf(4, 3));  // e2-e4, White only (no auto-reply in 2-player mode)
  CHECK(cur.turn == 0 && hasLastMove);
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(cur.turn == 1 && cur.board[sqOf(4, 1)] == 'P');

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
  CHECK(strcmp(stub_title, "Chess") == 0);
  // An illegal pick (own king onto its own pawn's square) is rejected.
  setCursor(sqOf(4, 0));
  CHECK(event(X4_CONFIRM) == 1 && selSq == sqOf(4, 0));
  setCursor(sqOf(3, 0));
  CHECK(event(X4_CONFIRM) == 1 && selSq == -1 && msg == MSG_ILLEGAL);
  RENDER();
  CHECK(stub_drew("Illegal move"));
  // A real move plays and the computer replies in the same event() call.
  playMove(sqOf(4, 1), sqOf(4, 3));
  CHECK(cur.turn == 1 && hasLastMove);
  RENDER();
  CHECK(stub_images > 0);  // piece BMPs were drawn

  // --- Thai text -----------------------------------------------------
  stub_lang = 1;
  screen = SCR_MENU;
  RENDER();
  CHECK(strcmp(stub_title, "หมากรุก") == 0);
  stub_lang = 0;

  return stub_failures != 0;
}
