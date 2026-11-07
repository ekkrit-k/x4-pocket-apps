// Thai checkers (หมากฮอส, "dama") for the Pocket SDK: a start menu (play as
// White/Black vs the computer at Easy/Medium/Hard, 2 players, or resume a
// saved game), then an 8x8 board. Arrows move a square cursor; Confirm
// selects a piece (legal targets are marked) then a target square. During a
// forced multi-jump the piece stays selected and only its forced
// continuation targets are shown (Confirm cannot cancel it). Holding
// Confirm undoes the last full move (both plies vs the computer, one ply in
// 2-player mode). Pieces are drawn as vector shapes (solid/outlined discs,
// a crown mark for a ฮอส), not glyphs: the device fonts have none.
//
// --- Rules implemented here (the Thai variant, distinct from international
// draughts in two places called out below) ------------------------------
//  * 8x8 board, pieces only on the dark squares; 8 men per side on their
//    first two rows (4 dark squares per row).
//  * A man moves one step diagonally FORWARD (toward the far row) onto an
//    empty square.
//  * A man CAPTURES forward only: it jumps over an adjacent enemy piece in
//    one of its two forward-diagonal directions and lands on the empty
//    square immediately beyond it. (International draughts lets a man
//    capture backward too; Thai rules do not.)
//  * Capturing is compulsory: if any of the mover's pieces has a legal
//    capture, only capturing moves are legal this turn, for any of the
//    pieces that have one (the player chooses which piece/direction).
//  * A capture chains: if the piece that just captured has a further
//    capture available from its new square, the SAME piece must keep
//    jumping (the turn does not pass) until no further capture is
//    available from its current square, or until it promotes (next point).
//  * A man that reaches the farthest row becomes a ฮอส (king) immediately.
//    If that happens in the middle of a capturing chain, the move ends
//    right there even if the new king could capture again -- promotion
//    always ends the turn. (A common, simplifying rule shared with many
//    real-world checkers variants.)
//  * A ฮอส moves any distance diagonally, in all four diagonal directions,
//    through empty squares (a "flying" king, like a bishop).
//  * A ฮอส CAPTURES by flying over empty squares, then an adjacent enemy
//    piece, but -- the Thai rule that differs from international flying
//    kings -- it must land on the square DIRECTLY BEHIND the captured
//    piece, never further away. If that landing square is occupied or off
//    the board, that direction has no capture. A ฮอส can continue
//    capturing (in any direction) the same way the chain rule above works
//    for a man.
//  * The game ends the moment the side to move has no legal move at all
//    (no pieces, or every piece is stuck): that side loses. There is no
//    draw condition in this implementation (Thai checkers has none that
//    this brief calls for).
//
// Gas: every call into the app gets a fixed wasm3 gas budget and the device
// has no timer callback, so the computer's whole reply (which may itself be
// a multi-jump chain) must finish inside the same event() call as the
// human's move. g_workIters below counts every potentially unbounded unit
// of work (a board square scanned, a sliding step, a full position
// evaluation) and is reset at the top of every event() call; the AI checks
// it before doing more search and falls back to a cheaner (but still legal)
// choice once the budget is spent, so the counter is load-bearing for
// correctness/performance, not just a test diagnostic (contrast
// apps/chess's CHESS_PROFILE, which is diagnostic-only).
#include <string.h>

#include "x4.h"

enum { DIFF_EASY, DIFF_MEDIUM, DIFF_HARD };

static long g_workIters;
#define ITER() (++g_workIters)

// --- Board basics -----------------------------------------------------------
//
// sq = rank*8 + file, rank 0..7 bottom to top as drawn with White at the
// bottom. '.' empty; 'w'/'W' White man/king; 'b'/'B' Black man/king. White
// moves first and promotes on rank 7; Black promotes on rank 0 (same
// orientation convention as apps/chess).

typedef struct {
  char board[64];
  int8_t turn;  // 1 White to move, 0 Black
} Pos;

// A single hop: one step or one jump. capSq is the captured piece's square,
// or -1 for a non-capturing step. A full turn may be a chain of several
// Hops played one at a time (see the file header).
typedef struct {
  int8_t from, to, capSq;
} Hop;

#define MAX_HOPS 64       // generous bound on one side's first-hop options
#define MAX_PIECE_HOPS 28  // one piece's hops: a king flying 4 ways x 7 steps

static int sqOf(int file, int rank) { return rank * 8 + file; }
static int fileOf(int sq) { return sq % 8; }
static int rankOf(int sq) { return sq / 8; }
static int inBounds(int f, int r) { return f >= 0 && f <= 7 && r >= 0 && r <= 7; }
static int isDarkFR(int f, int r) { return (f + r) % 2 == 1; }
static int isWhitePiece(char c) { return c == 'w' || c == 'W'; }
static int isBlackPiece(char c) { return c == 'b' || c == 'B'; }
static int isKing(char c) { return c == 'W' || c == 'B'; }
static int sameSide(char c, int white) { return c != '.' && (white ? isWhitePiece(c) : isBlackPiece(c)); }

static const int8_t DIAG[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

// --- Single-piece hop generation --------------------------------------------

static int manPlainHops(const Pos* p, int sq, Hop* out, int max) {
  const int white = isWhitePiece(p->board[sq]);
  const int f = fileOf(sq), r = rankOf(sq), dir = white ? 1 : -1;
  int n = 0;
  for (int df = -1; df <= 1 && n < max; df += 2) {
    ITER();
    const int nf = f + df, nr = r + dir;
    if (!inBounds(nf, nr)) continue;
    if (p->board[sqOf(nf, nr)] == '.') out[n++] = (Hop){(int8_t)sq, (int8_t)sqOf(nf, nr), -1};
  }
  return n;
}

// Forward-only: the Thai rule (see file header); international draughts
// would also check the two backward diagonals here.
static int manCaptureHops(const Pos* p, int sq, Hop* out, int max) {
  const int white = isWhitePiece(p->board[sq]);
  const int f = fileOf(sq), r = rankOf(sq), dir = white ? 1 : -1;
  int n = 0;
  for (int df = -1; df <= 1 && n < max; df += 2) {
    ITER();
    const int mf = f + df, mr = r + dir, lf = f + 2 * df, lr = r + 2 * dir;
    if (!inBounds(mf, mr) || !inBounds(lf, lr)) continue;
    const int msq = sqOf(mf, mr), lsq = sqOf(lf, lr);
    const char mc = p->board[msq];
    if (mc != '.' && !sameSide(mc, white) && p->board[lsq] == '.')
      out[n++] = (Hop){(int8_t)sq, (int8_t)lsq, (int8_t)msq};
  }
  return n;
}

static int kingPlainHops(const Pos* p, int sq, Hop* out, int max) {
  const int f = fileOf(sq), r = rankOf(sq);
  int n = 0;
  for (int d = 0; d < 4; ++d) {
    int nf = f + DIAG[d][0], nr = r + DIAG[d][1];
    while (inBounds(nf, nr) && n < max) {
      ITER();
      const int tsq = sqOf(nf, nr);
      if (p->board[tsq] != '.') break;  // a man/king, either side, blocks sliding further
      out[n++] = (Hop){(int8_t)sq, (int8_t)tsq, -1};
      nf += DIAG[d][0];
      nr += DIAG[d][1];
    }
  }
  return n;
}

// Flies over empty squares to the first occupied one; an enemy piece there
// is capturable only by landing on the very next square beyond it (the Thai
// rule -- see file header). An own piece, or a blocked/occupied/off-board
// landing square, means no capture in that direction.
static int kingCaptureHops(const Pos* p, int sq, Hop* out, int max) {
  const int white = isWhitePiece(p->board[sq]);
  const int f = fileOf(sq), r = rankOf(sq);
  int n = 0;
  for (int d = 0; d < 4 && n < max; ++d) {
    int nf = f + DIAG[d][0], nr = r + DIAG[d][1];
    while (inBounds(nf, nr)) {
      ITER();
      const int tsq = sqOf(nf, nr);
      const char c = p->board[tsq];
      if (c == '.') {
        nf += DIAG[d][0];
        nr += DIAG[d][1];
        continue;
      }
      if (!sameSide(c, white)) {
        const int lf = nf + DIAG[d][0], lr = nr + DIAG[d][1];
        if (inBounds(lf, lr) && p->board[sqOf(lf, lr)] == '.')
          out[n++] = (Hop){(int8_t)sq, (int8_t)sqOf(lf, lr), (int8_t)tsq};
      }
      break;  // the first occupied square ends this direction either way
    }
  }
  return n;
}

static int pieceCaptureHops(const Pos* p, int sq, Hop* out, int max) {
  return isKing(p->board[sq]) ? kingCaptureHops(p, sq, out, max) : manCaptureHops(p, sq, out, max);
}
static int piecePlainHops(const Pos* p, int sq, Hop* out, int max) {
  return isKing(p->board[sq]) ? kingPlainHops(p, sq, out, max) : manPlainHops(p, sq, out, max);
}

// --- Whole-side queries ------------------------------------------------------

static int sideHasCapture(const Pos* p, int white) {
  Hop tmp[4];
  for (int sq = 0; sq < 64; ++sq) {
    ITER();
    if (!sameSide(p->board[sq], white)) continue;
    if (pieceCaptureHops(p, sq, tmp, 4) > 0) return 1;
  }
  return 0;
}

static int sideHasAnyLegalMove(const Pos* p) {
  const int white = p->turn;
  const int mustCap = sideHasCapture(p, white);
  Hop tmp[4];
  for (int sq = 0; sq < 64; ++sq) {
    ITER();
    if (!sameSide(p->board[sq], white)) continue;
    const int n = mustCap ? pieceCaptureHops(p, sq, tmp, 4) : piecePlainHops(p, sq, tmp, 4);
    if (n > 0) return 1;
  }
  return 0;
}

// All of this side's legal first hops of a fresh turn: captures only when
// any piece has one (compulsory capture), otherwise every piece's plain
// steps.
static int genFirstHops(const Pos* p, Hop* out, int max) {
  const int white = p->turn;
  const int mustCap = sideHasCapture(p, white);
  int n = 0;
  for (int sq = 0; sq < 64 && n < max; ++sq) {
    ITER();
    if (!sameSide(p->board[sq], white)) continue;
    Hop tmp[MAX_PIECE_HOPS];
    const int tn = mustCap ? pieceCaptureHops(p, sq, tmp, MAX_PIECE_HOPS) : piecePlainHops(p, sq, tmp, MAX_PIECE_HOPS);
    for (int i = 0; i < tn && n < max; ++i) out[n++] = tmp[i];
  }
  return n;
}

// Applies one hop (moves the piece, clears a captured square, promotes a
// man that reaches the far row); returns whether it promoted.
static int applyHop(Pos* p, Hop h) {
  const char piece = p->board[h.from];
  p->board[h.to] = piece;
  p->board[h.from] = '.';
  if (h.capSq >= 0) p->board[(int)h.capSq] = '.';
  if (isKing(piece)) return 0;
  const int white = isWhitePiece(piece);
  if (rankOf(h.to) != (white ? 7 : 0)) return 0;
  p->board[h.to] = (char)(white ? 'W' : 'B');
  return 1;
}

// Does the chain continue after this hop (same piece, forced)? Only a
// capture that did not just promote can continue -- see the file header.
static int chainContinues(const Pos* p, Hop h, int promoted) {
  if (h.capSq < 0 || promoted) return 0;
  Hop tmp[4];
  return pieceCaptureHops(p, h.to, tmp, 4) > 0;
}

// Plays `first` and then greedily auto-completes any forced continuation
// (picking the hop that captures the most valuable piece, first found on a
// tie): used by the computer, which must finish its whole turn -- possibly
// several jumps -- inside one event() call. A human player instead confirms
// each hop of a chain individually (see gameEvent). Reports the final
// landing square in *finalTo when non-NULL, and leaves the turn flipped to
// the other side.
static Pos playOutChain(Pos p, Hop first, int* finalTo) {
  Hop h = first;
  for (;;) {
    const int promoted = applyHop(&p, h);
    if (finalTo) *finalTo = h.to;
    if (h.capSq < 0 || promoted) break;
    Hop cont[4];
    const int cn = pieceCaptureHops(&p, h.to, cont, 4);
    if (cn == 0) break;
    int bestI = 0;
    for (int i = 1; i < cn; ++i) {
      ITER();
      const int v0 = isKing(p.board[(int)cont[bestI].capSq]), v1 = isKing(p.board[(int)cont[i].capSq]);
      if (v1 && !v0) bestI = i;
    }
    h = cont[bestI];
  }
  p.turn = (int8_t)!p.turn;
  return p;
}

// --- Evaluation: material + advancement/king value (White-positive) --------

#define MAN_VALUE 100
#define KING_VALUE 300
#define ADV_WEIGHT 3

static int evaluate(const Pos* p) {
  int score = 0;
  for (int sq = 0; sq < 64; ++sq) {
    ITER();
    const char c = p->board[sq];
    if (c == '.') continue;
    const int white = isWhitePiece(c);
    int v = isKing(c) ? KING_VALUE : MAN_VALUE;
    if (!isKing(c)) {
      const int r = rankOf(sq);
      v += (white ? r : 7 - r) * ADV_WEIGHT;  // reward pushing toward the king row
    }
    score += white ? v : -v;
  }
  return score;
}

static int scoreFor(int moverWhite, const Pos* p) {
  const int e = evaluate(p);
  return moverWhite ? e : -e;
}

// --- A cheap, budget-capped "AI": material/advancement eval, Medium/Hard --
// also look one reply ahead (a 2-ply minimax: the opponent is assumed to
// reply with whatever is worst for the mover, among the opponent's own
// first-hop options). Easy skips the lookahead and randomises among
// near-best moves; Medium keeps a small random margin; Hard takes the best
// found. g_workIters (shared with move validation elsewhere this same
// event() call) gates every loop here: once the budget is spent, remaining
// candidates fall back to the cheap immediate eval instead of a full reply
// search, and the final move is always one of the legal candidates already
// generated -- so the AI is always legal, never unbounded.
#define AI_BUDGET 1600
#define WIN_SCORE 100000

// The opponent's best reply to `after` (whose turn it already is), scored
// from `aiWhite`'s perspective: the opponent picks whatever is worst for
// aiWhite, so this is a MIN over the opponent's own first-hop options.
static int bestReplyScore(const Pos* after, int aiWhite) {
  Hop firsts[MAX_HOPS];
  const int n = genFirstHops(after, firsts, MAX_HOPS);
  if (n == 0) return WIN_SCORE;  // the opponent has no legal move: aiWhite wins
  int worst = WIN_SCORE + 1;      // sentinel: "nothing scored yet"
  for (int i = 0; i < n; ++i) {
    if (g_workIters >= AI_BUDGET) break;
    const Pos result = playOutChain(*after, firsts[i], 0);
    const int sc = scoreFor(aiWhite, &result);
    if (sc < worst) worst = sc;
  }
  if (worst > WIN_SCORE) worst = scoreFor(aiWhite, after);  // budget spent before scoring any reply
  return worst;
}

// Chooses a full move (a first hop; the caller completes its chain with
// playOutChain) for `p`'s side to move. Returns 0 if there is no legal
// move.
static int chooseAiMove(const Pos* p, int difficulty, Hop* outHop) {
  Hop firsts[MAX_HOPS];
  const int n = genFirstHops(p, firsts, MAX_HOPS);
  if (n == 0) return 0;
  const int aiWhite = p->turn;
  const int lookahead = difficulty != DIFF_EASY;
  int scores[MAX_HOPS];
  int scored = 0, best = -1000000;
  for (int i = 0; i < n; ++i) {
    if (g_workIters >= AI_BUDGET) break;
    const Pos after = playOutChain(*p, firsts[i], 0);
    const int sc = (lookahead && g_workIters < AI_BUDGET) ? bestReplyScore(&after, aiWhite) : scoreFor(aiWhite, &after);
    scores[scored++] = sc;
    if (sc > best) best = sc;
  }
  if (scored == 0) {
    *outHop = firsts[0];  // budget spent before scoring even one: any legal hop will do
    return 1;
  }
  const int margin = difficulty == DIFF_EASY ? 60 : difficulty == DIFF_MEDIUM ? 20 : 0;
  int cand[MAX_HOPS], cn = 0;
  for (int i = 0; i < scored; ++i)
    if (scores[i] >= best - margin) cand[cn++] = i;
  const int pick = margin > 0 && cn > 1 ? (int)(x4_rnd() % (uint32_t)cn) : 0;
  *outHop = firsts[cand[pick]];
  return 1;
}

// --- The app -----------------------------------------------------------

enum { SCR_MENU, SCR_DIFF, SCR_GAME };
enum { MODE_VS_COMPUTER, MODE_TWO_PLAYER };
enum { GAME_NONE, GAME_OVER };
enum { MSG_NONE, MSG_ILLEGAL };

typedef struct {
  uint8_t valid;
  uint8_t mode;
  uint8_t difficulty;
  uint8_t humanWhite;
  char board[64];
  int8_t turn;
  int8_t selSq;
  uint8_t inChain;
} SaveGame;
#define SAVE_SIZE 71
_Static_assert(sizeof(SaveGame) == SAVE_SIZE, "manifest.json \"save\" must match");

static int screen, menuSel, diffSel;
static int mode, difficulty, humanWhite, hasSave;
static int pendingHumanWhite;
static Pos cur, prevPos;
static int hasPrev;
static Hop lastMove;
static int hasLastMove;
static int gameOver;
static int cx, cy;       // cursor, in screen coordinates (orientation-independent)
static int selSq;        // selected piece's square, or -1
static int inChain;      // mid forced-multi-jump: selSq must keep capturing
static int msg;
static int dirty;

static int th(void) { return x4_lang() == 1; }
// White is drawn at the bottom except in 2-player mode, which always keeps
// White at the bottom (same reasoning as apps/chess: never rotate the board
// mid-glance on the slow e-ink panel).
static int whiteBottom(void) { return mode == MODE_TWO_PLAYER ? 1 : humanWhite; }

static int cursorSq(void) {
  const int wb = whiteBottom();
  const int file = wb ? cx : 7 - cx;
  const int rank = wb ? 7 - cy : cy;
  return sqOf(file, rank);
}

static int checkGameOver(void) { return sideHasAnyLegalMove(&cur) ? GAME_NONE : GAME_OVER; }

static int canSelectPiece(int sq) {
  const int mustCap = sideHasCapture(&cur, cur.turn);
  Hop tmp[MAX_PIECE_HOPS];
  return (mustCap ? pieceCaptureHops(&cur, sq, tmp, MAX_PIECE_HOPS) : piecePlainHops(&cur, sq, tmp, MAX_PIECE_HOPS)) > 0;
}

// The legal target squares for the currently selected piece: its forced
// continuation captures mid-chain, else its captures if any piece can
// capture (compulsory), else its plain steps.
static int legalTargetsForSelected(Hop* out, int max) {
  if (selSq < 0) return 0;
  if (inChain) return pieceCaptureHops(&cur, selSq, out, max);
  const int mustCap = sideHasCapture(&cur, cur.turn);
  return mustCap ? pieceCaptureHops(&cur, selSq, out, max) : piecePlainHops(&cur, selSq, out, max);
}

// If it is the computer's move, plays its whole turn (including any
// multi-jump chain) right away -- see the file header on why this must
// finish inside this one event() call.
static void maybeMoveAi(void) {
  if (gameOver || mode == MODE_TWO_PLAYER || cur.turn == humanWhite) return;
  Hop h;
  if (!chooseAiMove(&cur, difficulty, &h)) return;
  int toSq = h.to;
  cur = playOutChain(cur, h, &toSq);
  lastMove.from = h.from;
  lastMove.to = (int8_t)toSq;
  hasLastMove = 1;
  gameOver = checkGameOver();
  dirty = 1;
}

static void setupBoard(Pos* p) {
  memset(p->board, '.', 64);
  for (int r = 0; r < 2; ++r)
    for (int f = 0; f < 8; ++f)
      if (isDarkFR(f, r)) p->board[sqOf(f, r)] = 'w';
  for (int r = 6; r < 8; ++r)
    for (int f = 0; f < 8; ++f)
      if (isDarkFR(f, r)) p->board[sqOf(f, r)] = 'b';
  p->turn = 1;
}

static void startNewGame(void) {
  setupBoard(&cur);
  hasPrev = 0;
  hasLastMove = 0;
  selSq = -1;
  inChain = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
  cx = 4;
  cy = 6;
  screen = SCR_GAME;
  dirty = 1;
  maybeMoveAi();
}

X4_EXPORT(init) void init(void) {
  SaveGame sg;
  hasSave = x4_load(&sg, sizeof(sg)) == sizeof(sg) && sg.valid;
  if (hasSave) {
    mode = sg.mode;
    difficulty = sg.difficulty;
    humanWhite = sg.humanWhite;
    memcpy(cur.board, sg.board, 64);
    cur.turn = sg.turn;
    selSq = sg.selSq;
    inChain = sg.inChain;
  } else {
    selSq = -1;
    inChain = 0;
  }
  screen = SCR_MENU;
  menuSel = diffSel = 0;
  hasPrev = 0;
  hasLastMove = 0;
  gameOver = GAME_NONE;
  msg = MSG_NONE;
}

X4_EXPORT(exit) void exit_(void) {
  if (!dirty) return;
  SaveGame sg;
  memset(&sg, 0, sizeof(sg));
  sg.valid = screen == SCR_GAME;
  sg.mode = (uint8_t)mode;
  sg.difficulty = (uint8_t)difficulty;
  sg.humanWhite = (uint8_t)humanWhite;
  memcpy(sg.board, cur.board, 64);
  sg.turn = cur.turn;
  sg.selSq = (int8_t)selSq;
  sg.inChain = (uint8_t)inChain;
  x4_save(&sg, sizeof(sg));
}

static int menuCount(void) { return hasSave ? 4 : 3; }

static int menuEvent(int ev) {
  const int n = menuCount();
  if (ev == X4_UP || ev == X4_LEFT) {
    menuSel = (menuSel + n - 1) % n;
    return 1;
  }
  if (ev == X4_DOWN || ev == X4_RIGHT) {
    menuSel = (menuSel + 1) % n;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  int idx = menuSel;
  if (hasSave) {
    if (idx == 0) {
      screen = SCR_GAME;
      hasPrev = 0;
      hasLastMove = 0;
      msg = MSG_NONE;
      gameOver = checkGameOver();
      return 1;
    }
    --idx;
  }
  if (idx == 0 || idx == 1) {
    pendingHumanWhite = idx == 0;
    diffSel = 1;  // default Medium
    screen = SCR_DIFF;
    return 1;
  }
  mode = MODE_TWO_PLAYER;
  startNewGame();
  return 1;
}

static int diffEvent(int ev) {
  if (ev == X4_UP || ev == X4_LEFT) {
    diffSel = (diffSel + 2) % 3;
    return 1;
  }
  if (ev == X4_DOWN || ev == X4_RIGHT) {
    diffSel = (diffSel + 1) % 3;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  mode = MODE_VS_COMPUTER;
  difficulty = diffSel;
  humanWhite = pendingHumanWhite;
  startNewGame();
  return 1;
}

static int gameEvent(int ev) {
  if (gameOver) {
    if (ev == X4_CONFIRM) {
      screen = SCR_MENU;
      return 1;
    }
    if (ev == X4_CONFIRM_HOLD && hasPrev) {
      cur = prevPos;
      hasPrev = 0;
      hasLastMove = 0;
      selSq = -1;
      inChain = 0;
      gameOver = GAME_NONE;
      msg = MSG_NONE;
      dirty = 1;
      return 1;
    }
    return 0;
  }
  if (ev == X4_CONFIRM_HOLD) {
    if (hasPrev) {
      cur = prevPos;
      hasPrev = 0;
      selSq = -1;
      inChain = 0;
      hasLastMove = 0;
      msg = MSG_NONE;
      dirty = 1;
    }
    return 1;
  }
  if (ev >= X4_LEFT && ev <= X4_DOWN) {
    const int dx = ev == X4_LEFT ? -1 : ev == X4_RIGHT ? 1 : 0;
    const int dy = ev == X4_UP ? -1 : ev == X4_DOWN ? 1 : 0;
    cx = (cx + dx + 8) % 8;
    cy = (cy + dy + 8) % 8;
    msg = MSG_NONE;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  const int sq = cursorSq();
  if (selSq < 0) {
    const char c = cur.board[sq];
    if (c == '.' || !sameSide(c, cur.turn)) return 0;
    if (!canSelectPiece(sq)) {
      msg = MSG_ILLEGAL;  // this piece can't move while another must capture
      return 1;
    }
    selSq = sq;
    msg = MSG_NONE;
    return 1;
  }
  if (sq == selSq) {
    if (inChain) return 0;  // can't cancel a forced multi-jump
    selSq = -1;
    return 1;
  }
  Hop targets[MAX_PIECE_HOPS];
  const int tn = legalTargetsForSelected(targets, MAX_PIECE_HOPS);
  int found = -1;
  for (int i = 0; i < tn; ++i)
    if (targets[i].to == sq) {
      found = i;
      break;
    }
  if (found < 0) {
    if (!inChain) selSq = -1;
    msg = MSG_ILLEGAL;
    return 1;
  }
  const Hop h = targets[found];
  if (!inChain) {
    prevPos = cur;  // snapshot before the human's whole turn only, so undo vs
    hasPrev = 1;    // the computer reverts the whole human+computer pair
    lastMove.from = (int8_t)selSq;
  }
  const int promoted = applyHop(&cur, h);
  lastMove.to = h.to;
  hasLastMove = 1;
  msg = MSG_NONE;
  dirty = 1;
  if (chainContinues(&cur, h, promoted)) {
    selSq = h.to;
    inChain = 1;
    return 1;  // same player's turn continues
  }
  selSq = -1;
  inChain = 0;
  cur.turn = (int8_t)!cur.turn;
  gameOver = checkGameOver();
  maybeMoveAi();
  return 1;
}

X4_EXPORT(event) int event(int ev) {
  g_workIters = 0;
  if (screen == SCR_MENU) return menuEvent(ev);
  if (screen == SCR_DIFF) return diffEvent(ev);
  return gameEvent(ev);
}

// --- Rendering -----------------------------------------------------------

// A filled disc approximated by a maximally-rounded square (x4_rfill's
// "rounded rectangle with radius = half the side", the same technique
// apps/solitaire and apps/blackjack use for card pips). White pieces are
// outlined (a ring: a black disc with a smaller background-coloured disc
// knocked out of its middle); Black pieces are solid.
static void drawDisc(int cx_, int cy_, int d, int outline, int bg) {
  if (d < 2) d = 2;
  x4_rfill(cx_ - d / 2, cy_ - d / 2, d, d, d / 2, X4_BLACK);
  if (outline) {
    const int inner = d - 6 > 0 ? d - 6 : 1;
    x4_rfill(cx_ - inner / 2, cy_ - inner / 2, inner, inner, inner / 2, bg);
  }
}

// A ฮอส's crown: a short band with three teeth, in `color` (chosen by the
// caller for contrast against the disc it sits on).
static void drawCrown(int cx_, int cy_, int d, int color) {
  const int bw = d * 3 / 5 > 2 ? d * 3 / 5 : 2;
  const int bh = d / 4 > 1 ? d / 4 : 1;
  const int toothW = bw / 4 > 1 ? bw / 4 : 1;
  const int toothH = bh;
  x4_fill(cx_ - bw / 2, cy_ - bh / 2, bw, bh, color);
  x4_fill(cx_ - bw / 2, cy_ - bh / 2 - toothH, toothW, toothH, color);
  x4_fill(cx_ - toothW / 2, cy_ - bh / 2 - toothH, toothW, toothH, color);
  x4_fill(cx_ + bw / 2 - toothW, cy_ - bh / 2 - toothH, toothW, toothH, color);
}

static void drawPiece(int px, int py, int cell, char c) {
  const int white = isWhitePiece(c), king = isKing(c);
  const int d = cell * 7 / 10;
  const int cx_ = px + cell / 2, cy_ = py + cell / 2;
  drawDisc(cx_, cy_, d, white, X4_WHITE);
  if (king) drawCrown(cx_, cy_, d, white ? X4_BLACK : X4_WHITE);
}

static void renderMenu(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "หมากฮอส" : "Checkers");
  static const char* EN[] = {"Resume", "Play as White", "Play as Black", "2 players"};
  static const char* TH[] = {"เล่นต่อ", "เล่นเป็นฝ่ายขาว", "เล่นเป็นฝ่ายดำ", "สองผู้เล่น"};
  const int base = hasSave ? 0 : 1;
  const int n = menuCount();
  const int lh = x4_lineh(X4_UI12), rowH = lh + 24, gap = 8, top = x4_top() + 24;
  for (int i = 0; i < n; ++i) {
    const int y = top + i * (rowH + gap), on = i == menuSel;
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    x4_text(side + 16, y + (rowH - lh) / 2, t ? TH[i + base] : EN[i + base], X4_UI12, flags);
  }
  x4_hints(0, t ? "เลือก" : "Select", "<", ">");
}

static void renderDiff(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "หมากฮอส" : "Checkers");
  static const char* EN[] = {"Easy", "Medium", "Hard"};
  static const char* TH[] = {"ง่าย", "ปานกลาง", "ยาก"};
  const int lh = x4_lineh(X4_UI12), rowH = lh + 24, gap = 8, top = x4_top() + 24;
  for (int i = 0; i < 3; ++i) {
    const int y = top + i * (rowH + gap), on = i == diffSel;
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    x4_text(side + 16, y + (rowH - lh) / 2, t ? TH[i] : EN[i], X4_UI12, flags);
  }
  x4_hints(0, t ? "เลือก" : "Select", "<", ">");
}

static void renderGame(void) {
  const int t = th(), wd = x4_width(), top = x4_top(), bottom = x4_bottom();
  x4_title(t ? "หมากฮอส" : "Checkers");
  const int wb = whiteBottom();
  const int avail = bottom - top - 56;
  int boardSize = wd - 32;
  if (avail < boardSize) boardSize = avail;
  const int cell = boardSize / 8;
  const int gx = (wd - cell * 8) / 2, gy = top + 8;

  Hop targets[MAX_PIECE_HOPS];
  const int tn = selSq >= 0 ? legalTargetsForSelected(targets, MAX_PIECE_HOPS) : 0;

  for (int row = 0; row < 8; ++row)
    for (int col = 0; col < 8; ++col) {
      const int file = wb ? col : 7 - col;
      const int rank = wb ? 7 - row : row;
      const int sq = sqOf(file, rank);
      const int px = gx + col * cell, py = gy + row * cell;
      const int dark = isDarkFR(file, rank);
      const char c = cur.board[sq];
      // Occupied squares are filled plain white (not dithered) so a piece's
      // disc edge reads cleanly, matching apps/chess's reasoning for pieces.
      x4_fill(px, py, cell, cell, (dark && c == '.') ? X4_LIGHT : X4_WHITE);
      if (c != '.') drawPiece(px, py, cell, c);
      if (hasLastMove && (sq == lastMove.from || sq == lastMove.to)) x4_frame(px + 1, py + 1, cell - 2, cell - 2, 2, X4_DARK);
      if (sq == selSq) x4_frame(px + 2, py + 2, cell - 4, cell - 4, 4, X4_BLACK);
      for (int i = 0; i < tn; ++i)
        if (targets[i].to == sq) {
          x4_frame(px + 7, py + 7, cell - 14, cell - 14, 2, X4_BLACK);
          break;
        }
      if (col == cx && row == cy) x4_frame(px, py, cell, cell, 3, X4_BLACK);
    }

  const int msgY = gy + cell * 8 + 10;
  if (gameOver == GAME_OVER) {
    const int whiteWon = !cur.turn;
    x4_text(wd / 2, msgY,
            whiteWon ? (t ? "ฝ่ายขาวชนะ (ไม่มีตาเดิน)" : "White wins (no legal move)")
                     : (t ? "ฝ่ายดำชนะ (ไม่มีตาเดิน)" : "Black wins (no legal move)"),
            X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (msg == MSG_ILLEGAL) {
    x4_text(wd / 2, msgY, t ? "เดินไม่ได้ (ต้องกินถ้ากินได้)" : "Illegal move", X4_UI10, X4_CENTER);
  } else if (inChain) {
    x4_text(wd / 2, msgY, t ? "กินต่อ" : "Capture again", X4_UI10, X4_BOLD | X4_CENTER);
  } else {
    x4_text(wd / 2, msgY, t ? "กด Confirm ค้างเพื่อย้อนกลับ" : "Hold Confirm to undo", X4_UI10, X4_CENTER);
  }
  x4_hints(0, t ? "เลือก" : "Select", "<", ">");
}

X4_EXPORT(render) void render(void) {
  if (screen == SCR_MENU) renderMenu();
  else if (screen == SCR_DIFF) renderDiff();
  else renderGame();
}
