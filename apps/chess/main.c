// Chess for the Pocket SDK: a start menu (play as White/Black vs the
// computer at Easy/Medium/Hard, 2 players on one device, or resume a saved
// game), then a full board. Arrows move a square cursor; Confirm selects a
// piece (legal targets are marked) then a target square; an illegal pick
// shows a short message. Holding Confirm undoes the last full move (both
// plies against the computer, one ply in 2-player mode). The last move is
// framed; "Check" shows while the side to move is in check. Board
// orientation follows the human side (2-player keeps White at the bottom
// throughout, rather than flipping every turn, so the board never rotates
// mid-glance on the slow e-ink panel). Pieces are drawn from BMPs
// (apps/chess/pieces/, see scripts/make_chess_pieces.py) since real glyph
// shapes read far better than the old disc-and-letter placeholder.
//
// Gas: every call into the app gets a fixed wasm3 gas budget and the device
// has no timer callbacks, so the computer's reply is computed synchronously
// within the same event() call as the human's move (it is cheap: no tree
// search, just one legal-move generation plus a flat evaluation of each
// resulting position - see aiMove). A full recursive search was tried and
// rejected: a single legal-move generation call already costs thousands of
// wasm instructions in a busy position, so a multi-ply tree is not
// affordable within the ~100k-instruction margin this app targets.
#include <string.h>

#include "x4.h"

#define MAX_MOVES 128

// --- A small, allocation-free legal-move generator -------------------------
//
// Optionally instrumented (CHESS_PROFILE) so the host test can measure the
// real cost of a position, in lieu of trusting a hand guess at wasm gas.

#ifdef CHESS_PROFILE
long g_workIters;      // attacksSq() candidate squares examined
long g_boardScans;     // genPseudo() squares scanned (64 per call)
long g_genLegalCalls;  // genLegal() calls
long g_hasLegalCalls;  // hasLegalMove() calls
#define PROF_ITER() (++g_workIters)
#define PROF_SCAN() (++g_boardScans)
#define PROF_GENLEGAL() (++g_genLegalCalls)
#define PROF_HASLEGAL() (++g_hasLegalCalls)
#else
#define PROF_ITER() ((void)0)
#define PROF_SCAN() ((void)0)
#define PROF_GENLEGAL() ((void)0)
#define PROF_HASLEGAL() ((void)0)
#endif

typedef struct {
  int8_t from, to;
  char promo;  // 0, or lowercase 'q'/'r'/'b'/'n'
} Move;

typedef struct {
  char board[64];    // 'P'.. (white) / 'p'.. (black) / '.' empty; sq = rank*8+file
  int8_t turn;        // 1 white to move, 0 black
  int8_t castle;      // bit0 K, bit1 Q, bit2 k, bit3 q
  int8_t ep;          // en-passant target square, or -1
  uint8_t halfmove;   // plies since the last capture or pawn move (50-move rule)
} Pos;

static int sqOf(int file, int rank) { return rank * 8 + file; }
static int fileOf(int sq) { return sq % 8; }
static int rankOf(int sq) { return sq / 8; }
static int isWhitePiece(char c) { return c >= 'A' && c <= 'Z'; }
static int isBlackPiece(char c) { return c >= 'a' && c <= 'z'; }
static int sameSide(char c, int white) { return c != '.' && (white ? isWhitePiece(c) : isBlackPiece(c)); }
static int absi(int v) { return v < 0 ? -v : v; }

// False on a malformed FEN.
static int parseFEN(const char* fen, Pos* p) {
  memset(p->board, '.', sizeof(p->board));
  p->castle = 0;
  p->ep = -1;
  p->halfmove = 0;
  int file = 0, rank = 7;
  const char* s = fen;
  for (; *s && *s != ' '; ++s) {
    const char c = *s;
    if (c == '/') {
      if (file != 8) return 0;
      --rank;
      file = 0;
      continue;
    }
    if (c >= '1' && c <= '8') {
      file += c - '0';
      continue;
    }
    if (file > 7 || rank < 0) return 0;
    p->board[sqOf(file, rank)] = c;
    ++file;
  }
  if (rank != 0 || file != 8) return 0;
  if (*s == ' ') ++s;
  if (*s == 'w') p->turn = 1;
  else if (*s == 'b') p->turn = 0;
  else return 0;
  ++s;
  if (*s == ' ') ++s;
  for (; *s && *s != ' '; ++s) {
    if (*s == 'K') p->castle |= 1;
    else if (*s == 'Q') p->castle |= 2;
    else if (*s == 'k') p->castle |= 4;
    else if (*s == 'q') p->castle |= 8;
    else if (*s != '-') return 0;
  }
  if (*s == ' ') ++s;
  if (*s == '-') {
    ++s;
  } else {
    if (s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8') return 0;
    p->ep = (int8_t)sqOf(s[0] - 'a', s[1] - '1');
    s += 2;
  }
  return 1;
}

static int attacksSq(const Pos* p, int target, int byWhite) {
  if (target < 0) return 0;
  const int tf = fileOf(target), tr = rankOf(target);
  const int pr = byWhite ? tr - 1 : tr + 1;
  if (pr >= 0 && pr <= 7) {
    for (int df = -1; df <= 1; df += 2) {
      PROF_ITER();
      const int f = tf + df;
      if (f < 0 || f > 7) continue;
      const char c = p->board[sqOf(f, pr)];
      if (byWhite ? c == 'P' : c == 'p') return 1;
    }
  }
  static const int kd[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
  for (int i = 0; i < 8; ++i) {
    PROF_ITER();
    const int f = tf + kd[i][0], r = tr + kd[i][1];
    if (f < 0 || f > 7 || r < 0 || r > 7) continue;
    const char c = p->board[sqOf(f, r)];
    if (byWhite ? c == 'N' : c == 'n') return 1;
  }
  for (int df = -1; df <= 1; ++df)
    for (int dr = -1; dr <= 1; ++dr) {
      if (!df && !dr) continue;
      PROF_ITER();
      const int f = tf + df, r = tr + dr;
      if (f < 0 || f > 7 || r < 0 || r > 7) continue;
      const char c = p->board[sqOf(f, r)];
      if (byWhite ? c == 'K' : c == 'k') return 1;
    }
  static const int rd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (int i = 0; i < 4; ++i) {
    int f = tf + rd[i][0], r = tr + rd[i][1];
    while (f >= 0 && f <= 7 && r >= 0 && r <= 7) {
      PROF_ITER();
      const char c = p->board[sqOf(f, r)];
      if (c != '.') {
        if (byWhite ? (c == 'R' || c == 'Q') : (c == 'r' || c == 'q')) return 1;
        break;
      }
      f += rd[i][0];
      r += rd[i][1];
    }
  }
  static const int bd[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  for (int i = 0; i < 4; ++i) {
    int f = tf + bd[i][0], r = tr + bd[i][1];
    while (f >= 0 && f <= 7 && r >= 0 && r <= 7) {
      PROF_ITER();
      const char c = p->board[sqOf(f, r)];
      if (c != '.') {
        if (byWhite ? (c == 'B' || c == 'Q') : (c == 'b' || c == 'q')) return 1;
        break;
      }
      f += bd[i][0];
      r += bd[i][1];
    }
  }
  return 0;
}

static int kingSq(const Pos* p, int white) {
  const char k = white ? 'K' : 'k';
  for (int i = 0; i < 64; ++i)
    if (p->board[i] == k) return i;
  return -1;
}
static int inCheck(const Pos* p, int white) { return attacksSq(p, kingSq(p, white), !white); }

static void makeMove(Pos* p, Move m) {
  const char piece = p->board[m.from];
  const char captured = p->board[m.to];
  const int white = isWhitePiece(piece);
  const char u = (char)(piece >= 'a' ? piece - 32 : piece);
  const int oldEp = p->ep;
  const int wasEp = u == 'P' && m.to == oldEp && fileOf(m.to) != fileOf(m.from);
  p->ep = -1;

  if (wasEp) p->board[sqOf(fileOf(m.to), rankOf(m.from))] = '.';
  if (u == 'K' && absi(m.to - m.from) == 2) {
    const int rk = rankOf(m.from);
    if (m.to > m.from) {
      p->board[sqOf(5, rk)] = p->board[sqOf(7, rk)];
      p->board[sqOf(7, rk)] = '.';
    } else {
      p->board[sqOf(3, rk)] = p->board[sqOf(0, rk)];
      p->board[sqOf(0, rk)] = '.';
    }
  }
  if (u == 'P' && absi(rankOf(m.to) - rankOf(m.from)) == 2) {
    p->ep = (int8_t)sqOf(fileOf(m.from), (rankOf(m.from) + rankOf(m.to)) / 2);
  }
  char placed = piece;
  if (m.promo) placed = (char)(white ? m.promo - 32 : m.promo);
  p->board[m.to] = placed;
  p->board[m.from] = '.';

  if (p->castle & 1) if (m.from == sqOf(4, 0) || m.from == sqOf(7, 0) || m.to == sqOf(7, 0)) p->castle &= ~1;
  if (p->castle & 2) if (m.from == sqOf(4, 0) || m.from == sqOf(0, 0) || m.to == sqOf(0, 0)) p->castle &= ~2;
  if (p->castle & 4) if (m.from == sqOf(4, 7) || m.from == sqOf(7, 7) || m.to == sqOf(7, 7)) p->castle &= ~4;
  if (p->castle & 8) if (m.from == sqOf(4, 7) || m.from == sqOf(0, 7) || m.to == sqOf(0, 7)) p->castle &= ~8;

  if (u == 'P' || captured != '.' || wasEp) p->halfmove = 0;
  else if (p->halfmove < 255) ++p->halfmove;

  p->turn = (int8_t)!p->turn;
}

// Pseudo-legal moves (ignores whether the mover's own king ends up in check).
static int genPseudo(const Pos* p, Move* out) {
  int n = 0;
  const int white = p->turn;
  static const int kd[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
  static const int rd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  static const int bd[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  const char* promos = "qrbn";
  for (int sq = 0; sq < 64; ++sq) {
    PROF_SCAN();
    const char c = p->board[sq];
    if (!sameSide(c, white)) continue;
    const char u = (char)(c >= 'a' ? c - 32 : c);
    const int f = fileOf(sq), r = rankOf(sq);
    if (u == 'P') {
      const int dir = white ? 1 : -1;
      const int startRank = white ? 1 : 6;
      const int promoRank = white ? 7 : 0;
      const int r1 = r + dir;
      if (r1 >= 0 && r1 <= 7) {
        if (p->board[sqOf(f, r1)] == '.') {
          if (r1 == promoRank) {
            for (int i = 0; i < 4 && n < MAX_MOVES; ++i) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(f, r1), promos[i]};
          } else {
            if (n < MAX_MOVES) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(f, r1), 0};
            if (r == startRank) {
              const int r2 = r + 2 * dir;
              if (p->board[sqOf(f, r2)] == '.' && n < MAX_MOVES) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(f, r2), 0};
            }
          }
        }
        for (int df = -1; df <= 1; df += 2) {
          const int cf = f + df;
          if (cf < 0 || cf > 7) continue;
          const int tsq = sqOf(cf, r1);
          const char t = p->board[tsq];
          if ((t != '.' && !sameSide(t, white)) || tsq == p->ep) {
            if (r1 == promoRank) {
              for (int i = 0; i < 4 && n < MAX_MOVES; ++i) out[n++] = (Move){(int8_t)sq, (int8_t)tsq, promos[i]};
            } else if (n < MAX_MOVES) {
              out[n++] = (Move){(int8_t)sq, (int8_t)tsq, 0};
            }
          }
        }
      }
    } else if (u == 'N') {
      for (int i = 0; i < 8; ++i) {
        const int nf = f + kd[i][0], nr = r + kd[i][1];
        if (nf < 0 || nf > 7 || nr < 0 || nr > 7) continue;
        const char t = p->board[sqOf(nf, nr)];
        if ((t == '.' || !sameSide(t, white)) && n < MAX_MOVES) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(nf, nr), 0};
      }
    } else if (u == 'K') {
      for (int df = -1; df <= 1; ++df)
        for (int dr = -1; dr <= 1; ++dr) {
          if (!df && !dr) continue;
          const int nf = f + df, nr = r + dr;
          if (nf < 0 || nf > 7 || nr < 0 || nr > 7) continue;
          const char t = p->board[sqOf(nf, nr)];
          if ((t == '.' || !sameSide(t, white)) && n < MAX_MOVES) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(nf, nr), 0};
        }
      const int rank0 = white ? 0 : 7;
      if (r == rank0 && f == 4) {
        const int kRight = white ? 1 : 4, qRight = white ? 2 : 8;
        if ((p->castle & kRight) && p->board[sqOf(5, rank0)] == '.' && p->board[sqOf(6, rank0)] == '.' &&
            !attacksSq(p, sqOf(4, rank0), !white) && !attacksSq(p, sqOf(5, rank0), !white) &&
            !attacksSq(p, sqOf(6, rank0), !white) && n < MAX_MOVES)
          out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(6, rank0), 0};
        if ((p->castle & qRight) && p->board[sqOf(3, rank0)] == '.' && p->board[sqOf(2, rank0)] == '.' &&
            p->board[sqOf(1, rank0)] == '.' && !attacksSq(p, sqOf(4, rank0), !white) &&
            !attacksSq(p, sqOf(3, rank0), !white) && !attacksSq(p, sqOf(2, rank0), !white) && n < MAX_MOVES)
          out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(2, rank0), 0};
      }
    } else {
      const int diag = u == 'B', straight = u == 'R';
      for (int pass = 0; pass < 2; ++pass) {
        if (pass == 0 && !(diag || u == 'Q')) continue;
        if (pass == 1 && !(straight || u == 'Q')) continue;
        const int(*dirs)[2] = pass == 0 ? bd : rd;
        for (int i = 0; i < 4; ++i) {
          int f2 = f + dirs[i][0], r2 = r + dirs[i][1];
          while (f2 >= 0 && f2 <= 7 && r2 >= 0 && r2 <= 7) {
            const char t = p->board[sqOf(f2, r2)];
            if (t == '.') {
              if (n < MAX_MOVES) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(f2, r2), 0};
            } else {
              if (!sameSide(t, white) && n < MAX_MOVES) out[n++] = (Move){(int8_t)sq, (int8_t)sqOf(f2, r2), 0};
              break;
            }
            f2 += dirs[i][0];
            r2 += dirs[i][1];
          }
        }
      }
    }
  }
  return n;
}

// Fills pinned[64] (1 = that square's piece is pinned to its own king along
// the line it sits on) and returns whether the king is currently in check.
// One scan of the 8 rays from the king, instead of a fresh board-wide attack
// search for every candidate move (see moveIsLegal): a pseudo-legal move by
// a piece that is not the king, not pinned, and not an en-passant capture
// can never expose the king (standard chess-engine pin shortcut), so most
// moves need no further check at all when the king isn't already in check.
static int computePinsAndCheck(const Pos* p, int white, uint8_t* pinned) {
  memset(pinned, 0, 64);
  const int ksq = kingSq(p, white);
  const int kf = fileOf(ksq), kr = rankOf(ksq);
  static const int dirs[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  for (int d = 0; d < 8; ++d) {
    const int df = dirs[d][0], dr = dirs[d][1];
    const int diag = df && dr;
    int f = kf + df, r = kr + dr, ownSq = -1;
    while (f >= 0 && f <= 7 && r >= 0 && r <= 7) {
      PROF_ITER();
      const char c = p->board[sqOf(f, r)];
      if (c != '.') {
        if (sameSide(c, white)) {
          if (ownSq == -1) {
            ownSq = sqOf(f, r);
            f += df;
            r += dr;
            continue;
          }
          break;  // a second blocker: no pin on this ray
        }
        const char u = (char)(c >= 'a' ? c - 32 : c);
        const int isSlider = diag ? (u == 'B' || u == 'Q') : (u == 'R' || u == 'Q');
        if (ownSq != -1 && isSlider) pinned[ownSq] = 1;
        break;
      }
      f += df;
      r += dr;
    }
  }
  return attacksSq(p, ksq, !white);
}

// Is this specific pseudo-legal move actually legal? check/pinned are
// computePinsAndCheck's result for the position, computed once per call to
// genLegal/hasLegalMove rather than once per candidate move.
static int moveIsLegal(const Pos* p, Move mv, int white, int check, const uint8_t* pinned) {
  const char piece = p->board[mv.from];
  const char u = (char)(piece >= 'a' ? piece - 32 : piece);
  if (!check && u != 'K' && !pinned[mv.from] && !(u == 'P' && mv.to == p->ep)) return 1;
  Pos copy = *p;
  makeMove(&copy, mv);
  return !attacksSq(&copy, kingSq(&copy, white), !white);
}

// Fully legal moves: pseudo-legal moves that do not leave the mover's own
// king in check.
static int genLegal(const Pos* p, Move* out, int max) {
  PROF_GENLEGAL();
  Move pseudo[MAX_MOVES];
  const int pn = genPseudo(p, pseudo);
  const int white = p->turn;
  uint8_t pinned[64];
  const int check = computePinsAndCheck(p, white, pinned);
  int n = 0;
  for (int i = 0; i < pn && n < max; ++i)
    if (moveIsLegal(p, pseudo[i], white, check, pinned)) out[n++] = pseudo[i];
  return n;
}

// Cheap "is there at least one legal move": stops at the first one found,
// instead of enumerating all of them (genLegal). Used for check/stalemate
// detection, which only needs a yes/no answer.
static int hasLegalMove(const Pos* p) {
  PROF_HASLEGAL();
  Move pseudo[MAX_MOVES];
  const int pn = genPseudo(p, pseudo);
  const int white = p->turn;
  uint8_t pinned[64];
  const int check = computePinsAndCheck(p, white, pinned);
  for (int i = 0; i < pn; ++i)
    if (moveIsLegal(p, pseudo[i], white, check, pinned)) return 1;
  return 0;
}

static int isCheckmate(const Pos* p) { return inCheck(p, p->turn) && !hasLegalMove(p); }

// Neither side has enough material to force mate: no pawns/rooks/queens on
// the board and at most one minor piece in total. A simple, cheap subset of
// the real rule (it will not flag same-coloured-bishop or N+N draws, but
// those need a human agreement to claim anyway).
static int insufficientMaterial(const Pos* p) {
  int minors = 0;
  for (int i = 0; i < 64; ++i) {
    const char c = p->board[i];
    if (c == '.') continue;
    const char u = (char)(c >= 'a' ? c - 32 : c);
    if (u == 'P' || u == 'R' || u == 'Q') return 0;
    if (u == 'B' || u == 'N') ++minors;
  }
  return minors <= 1;
}

// s like "e2e4" or "e7e8q"; false on a malformed string.
static int parseUCI(const char* s, Move* m) {
  if (s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8' || s[2] < 'a' || s[2] > 'h' || s[3] < '1' || s[3] > '8')
    return 0;
  m->from = (int8_t)sqOf(s[0] - 'a', s[1] - '1');
  m->to = (int8_t)sqOf(s[2] - 'a', s[3] - '1');
  m->promo = s[4] ? s[4] : 0;
  return 1;
}

// --- Evaluation: material + piece-square tables (White's perspective) -----

static int pieceValue(char c) {
  switch (c >= 'a' ? c - 32 : c) {
    case 'P': return 100;
    case 'N': return 320;
    case 'B': return 330;
    case 'R': return 500;
    case 'Q': return 900;
    default: return 0;
  }
}

// clang-format off
static const int8_t PAWN_PST[64] = {
   0,  0,  0,  0,  0,  0,  0,  0,
   5, 10, 10,-20,-20, 10, 10,  5,
   5, -5,-10,  0,  0,-10, -5,  5,
   0,  0,  0, 20, 20,  0,  0,  0,
   5,  5, 10, 25, 25, 10,  5,  5,
  10, 10, 20, 30, 30, 20, 10, 10,
  50, 50, 50, 50, 50, 50, 50, 50,
   0,  0,  0,  0,  0,  0,  0,  0,
};
static const int8_t KNIGHT_PST[64] = {
  -50,-40,-30,-30,-30,-30,-40,-50,
  -40,-20,  0,  0,  0,  0,-20,-40,
  -30,  0, 10, 15, 15, 10,  0,-30,
  -30,  5, 15, 20, 20, 15,  5,-30,
  -30,  0, 15, 20, 20, 15,  0,-30,
  -30,  5, 10, 15, 15, 10,  5,-30,
  -40,-20,  0,  5,  5,  0,-20,-40,
  -50,-40,-30,-30,-30,-30,-40,-50,
};
static const int8_t BISHOP_PST[64] = {
  -20,-10,-10,-10,-10,-10,-10,-20,
  -10,  0,  0,  0,  0,  0,  0,-10,
  -10,  0,  5, 10, 10,  5,  0,-10,
  -10,  5,  5, 10, 10,  5,  5,-10,
  -10,  0, 10, 10, 10, 10,  0,-10,
  -10, 10, 10, 10, 10, 10, 10,-10,
  -10,  5,  0,  0,  0,  0,  5,-10,
  -20,-10,-10,-10,-10,-10,-10,-20,
};
static const int8_t ROOK_PST[64] = {
   0,  0,  0,  5,  5,  0,  0,  0,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
   5, 10, 10, 10, 10, 10, 10,  5,
   0,  0,  0,  0,  0,  0,  0,  0,
};
static const int8_t QUEEN_PST[64] = {
  -20,-10,-10, -5, -5,-10,-10,-20,
  -10,  0,  0,  0,  0,  0,  0,-10,
  -10,  0,  5,  5,  5,  5,  0,-10,
   -5,  0,  5,  5,  5,  5,  0, -5,
    0,  0,  5,  5,  5,  5,  0, -5,
  -10,  5,  5,  5,  5,  5,  0,-10,
  -10,  0,  5,  0,  0,  0,  0,-10,
  -20,-10,-10, -5, -5,-10,-10,-20,
};
static const int8_t KING_PST[64] = {
   20, 30, 10,  0,  0, 10, 30, 20,
   20, 20,  0,  0,  0,  0, 20, 20,
  -10,-20,-20,-20,-20,-20,-20,-10,
  -20,-30,-30,-40,-40,-30,-30,-20,
  -30,-40,-40,-50,-50,-40,-40,-30,
  -30,-40,-40,-50,-50,-40,-40,-30,
  -30,-40,-40,-50,-50,-40,-40,-30,
  -30,-40,-40,-50,-50,-40,-40,-30,
};
// clang-format on

static int pst(char u, int sqForWhite) {
  switch (u) {
    case 'P': return PAWN_PST[sqForWhite];
    case 'N': return KNIGHT_PST[sqForWhite];
    case 'B': return BISHOP_PST[sqForWhite];
    case 'R': return ROOK_PST[sqForWhite];
    case 'Q': return QUEEN_PST[sqForWhite];
    default: return KING_PST[sqForWhite];
  }
}

// White-positive material + position score.
static int evaluate(const Pos* p) {
  int score = 0;
  for (int sq = 0; sq < 64; ++sq) {
    const char c = p->board[sq];
    if (c == '.') continue;
    const int white = isWhitePiece(c);
    const char u = (char)(white ? c : c - 32);
    const int sqForWhite = white ? sq : sqOf(fileOf(sq), 7 - rankOf(sq));
    const int v = pieceValue(c) + pst(u, sqForWhite);
    score += white ? v : -v;
  }
  return score;
}

// --- A cheap, single-ply "AI": no tree search (see the file header) -------
//
// Easy: material/PST only, randomised among near-best moves.
// Medium/Hard: also penalises moving a piece onto a square the opponent
// already attacked and the mover doesn't already defend (a one-ply
// static-exchange stand-in, judged from the *pre-move* attack maps -- an
// approximation, but a fresh board-wide attack scan per candidate move was
// the single largest cost in the first cut of this AI) and, for a bounded
// number of directly-checking candidates, confirms an actual mate-in-1 so
// it is never missed when available. Hard narrows the random margin to
// (effectively) none.

enum { DIFF_EASY, DIFF_MEDIUM, DIFF_HARD };

#define MATE_BONUS 100000

// Returns the evaluation of `next` (the position after a move from `mover`'s
// perspective: positive is good for whoever moved).
static int scoreFor(int moverWhite, const Pos* next) {
  const int e = evaluate(next);
  return moverWhite ? e : -e;
}

// Marks out[64] with 1 on every square `white` attacks: one pass over the
// pieces (like genPseudo, but only marking squares, not building a move
// list), used once per aiMove() call instead of calling attacksSq() for
// every candidate move's destination.
static void buildAttackMap(const Pos* p, int white, uint8_t* out) {
  memset(out, 0, 64);
  static const int kd[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
  static const int rd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  static const int bd[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  for (int sq = 0; sq < 64; ++sq) {
    PROF_SCAN();
    const char c = p->board[sq];
    if (!sameSide(c, white)) continue;
    const char u = (char)(c >= 'a' ? c - 32 : c);
    const int f = fileOf(sq), r = rankOf(sq);
    if (u == 'P') {
      const int dir = white ? 1 : -1, nr = r + dir;
      if (nr >= 0 && nr <= 7)
        for (int df = -1; df <= 1; df += 2) {
          const int nf = f + df;
          if (nf >= 0 && nf <= 7) out[sqOf(nf, nr)] = 1;
        }
    } else if (u == 'N') {
      for (int i = 0; i < 8; ++i) {
        const int nf = f + kd[i][0], nr = r + kd[i][1];
        if (nf >= 0 && nf <= 7 && nr >= 0 && nr <= 7) out[sqOf(nf, nr)] = 1;
      }
    } else if (u == 'K') {
      for (int df = -1; df <= 1; ++df)
        for (int dr = -1; dr <= 1; ++dr) {
          if (!df && !dr) continue;
          const int nf = f + df, nr = r + dr;
          if (nf >= 0 && nf <= 7 && nr >= 0 && nr <= 7) out[sqOf(nf, nr)] = 1;
        }
    } else {
      for (int pass = 0; pass < 2; ++pass) {
        if (pass == 0 && !(u == 'B' || u == 'Q')) continue;
        if (pass == 1 && !(u == 'R' || u == 'Q')) continue;
        const int(*dirs)[2] = pass == 0 ? bd : rd;
        for (int i = 0; i < 4; ++i) {
          int f2 = f + dirs[i][0], r2 = r + dirs[i][1];
          while (f2 >= 0 && f2 <= 7 && r2 >= 0 && r2 <= 7) {
            PROF_ITER();
            out[sqOf(f2, r2)] = 1;
            if (p->board[sqOf(f2, r2)] != '.') break;
            f2 += dirs[i][0];
            r2 += dirs[i][1];
          }
        }
      }
    }
  }
}

// Does the piece that just landed on `to` attack `king` directly, from
// there? (Not a discovered check: that needs a board-wide scan, which this
// AI skips to stay cheap -- see the file header.)
static int pieceGivesCheck(const Pos* next, int to, int king) {
  if (king < 0) return 0;
  const char c = next->board[to];
  const char u = (char)(c >= 'a' ? c - 32 : c);
  const int tf = fileOf(to), tr = rankOf(to), kf = fileOf(king), kr = rankOf(king);
  const int df = kf - tf, dr = kr - tr;
  if (!df && !dr) return 0;
  if (u == 'N') return (absi(df) == 1 && absi(dr) == 2) || (absi(df) == 2 && absi(dr) == 1);
  if (u == 'K') return absi(df) <= 1 && absi(dr) <= 1;
  if (u == 'P') return dr == (isWhitePiece(c) ? 1 : -1) && absi(df) == 1;
  const int sameRank = dr == 0, sameFile = df == 0, sameDiag = absi(df) == absi(dr);
  int stepF, stepR;
  if ((u == 'R' || u == 'Q') && (sameRank || sameFile)) {
    stepF = df > 0 ? 1 : (df < 0 ? -1 : 0);
    stepR = dr > 0 ? 1 : (dr < 0 ? -1 : 0);
  } else if ((u == 'B' || u == 'Q') && sameDiag) {
    stepF = df > 0 ? 1 : -1;
    stepR = dr > 0 ? 1 : -1;
  } else {
    return 0;
  }
  int f = tf + stepF, r = tr + stepR;
  while (f != kf || r != kr) {
    PROF_ITER();
    if (next->board[sqOf(f, r)] != '.') return 0;
    f += stepF;
    r += stepR;
  }
  return 1;
}

static Move aiMove(const Pos* p, int difficulty) {
  Move legal[MAX_MOVES];
  const int n = genLegal(p, legal, MAX_MOVES);
  if (n == 0) return (Move){0, 0, 0};
  int scores[MAX_MOVES];
  int best = -2000000;
  const int cap = 2;  // bounds the expensive mate-confirm (hasLegalMove) calls
  int mateChecks = 0;
  uint8_t atkMover[64], atkOther[64];  // "before the move" attack maps (an approximation, see above)
  const int enemyKing = kingSq(p, !p->turn);
  if (difficulty != DIFF_EASY) {
    buildAttackMap(p, p->turn, atkMover);
    buildAttackMap(p, !p->turn, atkOther);
  }
  for (int i = 0; i < n; ++i) {
    Pos next = *p;
    const char movedPiece = p->board[legal[i].from];
    makeMove(&next, legal[i]);
    int score = scoreFor(p->turn, &next);
    if (difficulty != DIFF_EASY) {
      if (atkOther[legal[i].to] && !atkMover[legal[i].to]) {
        score -= pieceValue(movedPiece);  // hangs the piece for nothing next move
      }
      if (mateChecks < cap && pieceGivesCheck(&next, legal[i].to, enemyKing)) {
        ++mateChecks;
        if (!hasLegalMove(&next)) score = MATE_BONUS;
      }
    }
    scores[i] = score;
    if (score > best) best = score;
  }
  const int margin = difficulty == DIFF_EASY ? 50 : difficulty == DIFF_MEDIUM ? 15 : 0;
  int cand[MAX_MOVES], cn = 0;
  for (int i = 0; i < n; ++i)
    if (scores[i] >= best - margin) cand[cn++] = i;
  const int pick = margin > 0 ? (int)(x4_rnd() % (uint32_t)cn) : 0;
  return legal[cand[pick]];
}

// --- The app -----------------------------------------------------------

enum { SCR_MENU, SCR_DIFF, SCR_GAME };
enum { MODE_VS_COMPUTER, MODE_TWO_PLAYER };
enum { GAME_NONE, GAME_CHECKMATE, GAME_STALEMATE, GAME_INSUFFICIENT, GAME_FIFTY };
enum { MSG_NONE, MSG_ILLEGAL };

typedef struct {
  uint8_t valid;
  uint8_t mode;
  uint8_t difficulty;
  uint8_t humanWhite;
  char board[64];
  int8_t turn, castle, ep;
  uint8_t halfmove;
} SaveGame;
#define SAVE_SIZE 72
_Static_assert(sizeof(SaveGame) == SAVE_SIZE, "manifest.json \"save\" must match");

static const char START_FEN[] = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

static int screen, menuSel, diffSel;
static int mode, difficulty, humanWhite, hasSave;
static int pendingHumanWhite;
static Pos cur, prevPos;
static int hasPrev;
static Move lastMove;
static int hasLastMove;
static int gameOver;
static int cx, cy;  // cursor, in screen coordinates (orientation-independent)
static int selSq;   // selected piece's square, or -1
static int msg;
static int dirty;

static int th(void) { return x4_lang() == 1; }
// White is drawn at the bottom except in 2-player mode, which always keeps
// White at the bottom (see the file header for why).
static int whiteBottom(void) { return mode == MODE_TWO_PLAYER ? 1 : humanWhite; }

static int cursorSq(void) {
  const int wb = whiteBottom();
  const int file = wb ? cx : 7 - cx;
  const int rank = wb ? 7 - cy : cy;
  return sqOf(file, rank);
}

static int checkGameOver(void) {
  if (!hasLegalMove(&cur)) return inCheck(&cur, cur.turn) ? GAME_CHECKMATE : GAME_STALEMATE;
  if (insufficientMaterial(&cur)) return GAME_INSUFFICIENT;
  if (cur.halfmove >= 100) return GAME_FIFTY;
  return GAME_NONE;
}

// If it is the computer's move, plays it right away (see the file header:
// the AI is cheap enough to run inside the same event() call).
static void maybeMoveAi(void) {
  if (gameOver || mode == MODE_TWO_PLAYER || cur.turn == humanWhite) return;
  const Move m = aiMove(&cur, difficulty);
  makeMove(&cur, m);
  lastMove = m;
  hasLastMove = 1;
  gameOver = checkGameOver();
  dirty = 1;
}

static void startNewGame(void) {
  parseFEN(START_FEN, &cur);
  hasPrev = 0;
  hasLastMove = 0;
  selSq = -1;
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
    cur.castle = sg.castle;
    cur.ep = sg.ep;
    cur.halfmove = sg.halfmove;
  }
  screen = SCR_MENU;
  menuSel = diffSel = 0;
  selSq = -1;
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
  sg.castle = cur.castle;
  sg.ep = cur.ep;
  sg.halfmove = cur.halfmove;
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
      selSq = -1;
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
      hasLastMove = 0;
      selSq = -1;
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
    if (c != '.' && sameSide(c, cur.turn)) {
      selSq = sq;
      msg = MSG_NONE;
      return 1;
    }
    return 0;
  }
  if (sq == selSq) {
    selSq = -1;
    return 1;
  }
  Move legal[MAX_MOVES];
  const int ln = genLegal(&cur, legal, MAX_MOVES);
  int found = -1;
  for (int i = 0; i < ln; ++i) {
    if (legal[i].from == selSq && legal[i].to == sq) {
      found = i;
      if (!legal[i].promo || legal[i].promo == 'q') break;
    }
  }
  selSq = -1;
  if (found < 0) {
    msg = MSG_ILLEGAL;
    return 1;
  }
  Move mv = legal[found];
  if (mv.promo) mv.promo = 'q';  // no promotion-choice UI: always queen
  prevPos = cur;  // snapshot before the human's move only, so undo vs the
  hasPrev = 1;    // computer reverts the whole human+computer pair
  makeMove(&cur, mv);
  lastMove = mv;
  hasLastMove = 1;
  msg = MSG_NONE;
  dirty = 1;
  gameOver = checkGameOver();
  maybeMoveAi();
  return 1;
}

X4_EXPORT(event) int event(int ev) {
  if (screen == SCR_MENU) return menuEvent(ev);
  if (screen == SCR_DIFF) return diffEvent(ev);
  return gameEvent(ev);
}

// --- Rendering -----------------------------------------------------------

static void pieceImagePath(char path[14], char c) {
  memcpy(path, "pieces/wK.bmp", 14);
  path[7] = isWhitePiece(c) ? 'w' : 'b';
  path[8] = (char)(c >= 'a' ? c - 32 : c);
}

static void renderMenu(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "หมากรุก" : "Chess");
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
  x4_title(t ? "ระดับความยาก" : "Difficulty");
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
  x4_title(t ? "หมากรุก" : "Chess");
  const int wb = whiteBottom();
  const int avail = bottom - top - 56;
  int boardSize = wd - 32;
  if (avail < boardSize) boardSize = avail;
  const int cell = boardSize / 8;
  const int gx = (wd - cell * 8) / 2, gy = top + 8;

  Move legalForSel[MAX_MOVES];
  int lsn = 0;
  if (selSq >= 0) {
    Move all[MAX_MOVES];
    const int an = genLegal(&cur, all, MAX_MOVES);
    for (int i = 0; i < an; ++i)
      if (all[i].from == selSq) legalForSel[lsn++] = all[i];
  }

  char path[14];
  for (int row = 0; row < 8; ++row)
    for (int col = 0; col < 8; ++col) {
      const int file = wb ? col : 7 - col;
      const int rank = wb ? 7 - row : row;
      const int sq = sqOf(file, rank);
      const int px = gx + col * cell, py = gy + row * cell;
      const int dark = (file + rank) % 2 == 0;
      const char c = cur.board[sq];
      // A piece's BMP draws its white pixels opaquely (the firmware does not
      // treat white as transparent for 1-bit BMPs), so a dithered dark square
      // would show a visible box around the piece; squares with a piece are
      // filled plain white instead; empty squares keep the checkerboard.
      x4_fill(px, py, cell, cell, (dark && c == '.') ? X4_LIGHT : X4_WHITE);
      if (c != '.') {
        pieceImagePath(path, c);
        x4_image2(path, px, py, cell, cell, 0);
      }
      if (hasLastMove && (sq == lastMove.from || sq == lastMove.to)) x4_frame(px + 1, py + 1, cell - 2, cell - 2, 2, X4_DARK);
      if (sq == selSq) x4_frame(px + 2, py + 2, cell - 4, cell - 4, 4, X4_BLACK);
      for (int i = 0; i < lsn; ++i)
        if (legalForSel[i].to == sq) {
          x4_frame(px + 7, py + 7, cell - 14, cell - 14, 2, X4_BLACK);
          break;
        }
      if (col == cx && row == cy) x4_frame(px, py, cell, cell, 3, X4_BLACK);
    }

  const int msgY = gy + cell * 8 + 10;
  if (gameOver == GAME_CHECKMATE) {
    const int whiteWon = !cur.turn;
    x4_text(wd / 2, msgY,
            whiteWon ? (t ? "ฝ่ายขาวชนะ (รุกฆาต)" : "White wins (checkmate)")
                     : (t ? "ฝ่ายดำชนะ (รุกฆาต)" : "Black wins (checkmate)"),
            X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_STALEMATE) {
    x4_text(wd / 2, msgY, t ? "เสมอ (อับ)" : "Draw (stalemate)", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_INSUFFICIENT) {
    x4_text(wd / 2, msgY, t ? "เสมอ (หมากไม่พอรุกฆาต)" : "Draw (insufficient material)", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (gameOver == GAME_FIFTY) {
    x4_text(wd / 2, msgY, t ? "เสมอ (กฎ 50 ตา)" : "Draw (50-move rule)", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (msg == MSG_ILLEGAL) {
    x4_text(wd / 2, msgY, t ? "เดินไม่ได้" : "Illegal move", X4_UI10, X4_CENTER);
  } else if (inCheck(&cur, cur.turn)) {
    x4_text(wd / 2, msgY, t ? "รุก!" : "Check!", X4_UI10, X4_BOLD | X4_CENTER);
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
