// Chess puzzles (mate-in-N) for the Pocket SDK. Arrows move a square cursor;
// Confirm selects a piece (legal targets are marked) then a target square;
// an illegal pick shows a short message, a legal-but-wrong move is undone
// with "try again". The opponent's reply plays automatically. Holding
// Confirm highlights the piece that should move (a hint). The board is
// oriented with the side to move at the bottom; pieces are drawn as a
// disc (ring for White, solid for Black) with a letter, since Unicode
// chess glyphs cannot be assumed on the firmware's font.
//
// puzzles.tsv: name<TAB>FEN<TAB>solution moves in UCI, player and opponent
// moves alternating. Any legal move that mates is accepted on the final ply.
#include <string.h>

#include "x4.h"

#define FILE_NAME "puzzles.tsv"
#define MAX_PUZZLES 64
#define MAX_LINE 200
#define NAME_LEN 32
#define MAX_SOL 9    // mate-in-5 would need 9; our puzzles go up to mate-in-3 (5)
#define MAX_MOVES 128
#define SAVE_SIZE 12

// --- A small, allocation-free legal-move generator -------------------------

typedef struct {
  int8_t from, to;
  char promo;  // 0, or lowercase 'q'/'r'/'b'/'n'
} Move;

typedef struct {
  char board[64];  // 'P'.. (white) / 'p'.. (black) / '.' empty; sq = rank*8+file
  int8_t turn;      // 1 white to move, 0 black
  int8_t castle;    // bit0 K, bit1 Q, bit2 k, bit3 q
  int8_t ep;        // en-passant target square, or -1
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
      const int f = tf + df;
      if (f < 0 || f > 7) continue;
      const char c = p->board[sqOf(f, pr)];
      if (byWhite ? c == 'P' : c == 'p') return 1;
    }
  }
  static const int kd[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
  for (int i = 0; i < 8; ++i) {
    const int f = tf + kd[i][0], r = tr + kd[i][1];
    if (f < 0 || f > 7 || r < 0 || r > 7) continue;
    const char c = p->board[sqOf(f, r)];
    if (byWhite ? c == 'N' : c == 'n') return 1;
  }
  for (int df = -1; df <= 1; ++df)
    for (int dr = -1; dr <= 1; ++dr) {
      if (!df && !dr) continue;
      const int f = tf + df, r = tr + dr;
      if (f < 0 || f > 7 || r < 0 || r > 7) continue;
      const char c = p->board[sqOf(f, r)];
      if (byWhite ? c == 'K' : c == 'k') return 1;
    }
  static const int rd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (int i = 0; i < 4; ++i) {
    int f = tf + rd[i][0], r = tr + rd[i][1];
    while (f >= 0 && f <= 7 && r >= 0 && r <= 7) {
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
  const int white = isWhitePiece(piece);
  const char u = (char)(piece >= 'a' ? piece - 32 : piece);
  const int oldEp = p->ep;
  p->ep = -1;

  if (u == 'P' && m.to == oldEp && fileOf(m.to) != fileOf(m.from)) {
    p->board[sqOf(fileOf(m.to), rankOf(m.from))] = '.';
  }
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

// Fully legal moves: pseudo-legal moves that do not leave the mover's own
// king in check.
static int genLegal(const Pos* p, Move* out, int max) {
  Move pseudo[MAX_MOVES];
  const int pn = genPseudo(p, pseudo);
  int n = 0;
  const int white = p->turn;
  for (int i = 0; i < pn && n < max; ++i) {
    Pos copy = *p;
    makeMove(&copy, pseudo[i]);
    if (!attacksSq(&copy, kingSq(&copy, white), !white)) out[n++] = pseudo[i];
  }
  return n;
}

static int isCheckmate(const Pos* p) {
  Move tmp[MAX_MOVES];
  return inCheck(p, p->turn) && genLegal(p, tmp, MAX_MOVES) == 0;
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

// --- The app -----------------------------------------------------------

static struct {
  uint32_t solved[MAX_PUZZLES / 32];
  uint16_t current;  // last puzzle opened, 0xFFFF for none
} prog;
_Static_assert(sizeof(prog) == SAVE_SIZE, "manifest.json \"save\" must match");

static uint32_t rowAt[MAX_PUZZLES];
static char names[MAX_PUZZLES][NAME_LEN];
static uint8_t mateOf[MAX_PUZZLES];
static int count;
static int dirty;

static int playing, sel, first;  // list: cursor and first visible row
static Pos cur;
static Move sol[MAX_SOL];
static int solCount, moveIndex;
static int cx, cy;    // cursor, in screen coordinates (board flips with turn)
static int selSq;     // selected piece's square, or -1
static int solvedNow;
static int hintOn;
enum { MSG_NONE, MSG_ILLEGAL, MSG_WRONG };
static int msg;

static int th(void) { return x4_lang() == 1; }
static int isSolved(int i) { return (prog.solved[i / 32] >> (i % 32)) & 1u; }

static void fmtInt(char* out, const char* label, int v) {
  char d[12];
  int n = 0;
  unsigned u = (unsigned)v;
  do d[n++] = (char)('0' + u % 10); while ((u /= 10) > 0);
  while (*label) *out++ = *label++;
  while (n) *out++ = d[--n];
  *out = 0;
}

static char rowBuf[MAX_LINE + 1];
// Splits puzzle i's row into name/FEN/moves, all pointing into rowBuf. False
// if the row could not be read or is malformed.
static int splitRow(int i, char** name, char** fen, char** moves) {
  const int got = x4_read(FILE_NAME, (int)rowAt[i], rowBuf, MAX_LINE);
  if (got <= 0) return 0;
  rowBuf[got] = 0;
  char* nl = strchr(rowBuf, '\n');
  if (nl) *nl = 0;
  const size_t n = strlen(rowBuf);
  if (n && rowBuf[n - 1] == '\r') rowBuf[n - 1] = 0;
  char* t1 = strchr(rowBuf, '\t');
  if (!t1) return 0;
  *t1 = 0;
  char* t2 = strchr(t1 + 1, '\t');
  if (!t2) return 0;
  *t2 = 0;
  *name = rowBuf;
  *fen = t1 + 1;
  *moves = t2 + 1;
  return 1;
}

// x4_rows() is a firmware-side scan and costs the app no gas; x4_read() is a
// real SD read and is not cheap, so init() must not call it for every row.
// Only the row offsets are indexed eagerly; a row's name and mate-length are
// loaded lazily (see ensureRow), just for the puzzles actually shown.
static void indexPuzzles(void) {
  count = x4_rows(FILE_NAME, rowAt, MAX_PUZZLES);
  if (count < 0) count = 0;
  for (int i = 0; i < count; ++i) {
    names[i][0] = 0;
    mateOf[i] = 0;
  }
}

// Loads puzzle i's name and mate-length (one x4_read) if not already cached.
static void ensureRow(int i) {
  if (names[i][0]) return;
  char *name, *fen, *moves;
  if (!splitRow(i, &name, &fen, &moves)) return;
  const size_t ln = strlen(name);
  if (ln < NAME_LEN) memcpy(names[i], name, ln + 1);
  int nmoves = 0, inTok = 0;
  for (char* c = moves; *c; ++c) {
    if (*c == ' ') {
      inTok = 0;
    } else {
      if (!inTok) ++nmoves;
      inTok = 1;
    }
  }
  mateOf[i] = (uint8_t)((nmoves + 1) / 2);
}

static void openPuzzle(int i) {
  char *name, *fen, *moves;
  if (!splitRow(i, &name, &fen, &moves) || !parseFEN(fen, &cur)) {
    x4_log("chess: unreadable puzzle");
    return;
  }
  solCount = 0;
  char* tok = moves;
  while (*tok && solCount < MAX_SOL) {
    while (*tok == ' ') ++tok;
    if (!*tok) break;
    char* end = tok;
    while (*end && *end != ' ') ++end;
    const char saved = *end;
    *end = 0;
    if (parseUCI(tok, &sol[solCount])) ++solCount;
    *end = saved;
    tok = end;
  }
  mateOf[i] = (uint8_t)((solCount + 1) / 2);  // already parsed; keep the list label in sync
  moveIndex = 0;
  selSq = -1;
  solvedNow = 0;
  hintOn = 0;
  msg = MSG_NONE;
  const int ks = kingSq(&cur, cur.turn);
  const int kf = ks >= 0 ? fileOf(ks) : 4, kr = ks >= 0 ? rankOf(ks) : 0;
  cx = cur.turn ? kf : 7 - kf;
  cy = cur.turn ? 7 - kr : kr;
  prog.current = (uint16_t)i;
  playing = 1;
  dirty = 1;
}

// The board square the on-screen cursor (cx, cy) refers to: the side to
// move is always drawn at the bottom of the screen.
static int cursorSq(void) {
  const int white = cur.turn;
  const int file = white ? cx : 7 - cx;
  const int rank = white ? 7 - cy : cy;
  return sqOf(file, rank);
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&prog, sizeof(prog)) != sizeof(prog)) {
    memset(&prog, 0, sizeof(prog));
    prog.current = 0xFFFF;
  }
  indexPuzzles();
  if (prog.current < count) sel = prog.current;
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

X4_EXPORT(event) int event(int ev) {
  if (!playing) return listEvent(ev);
  if (solvedNow) {
    if (ev != X4_CONFIRM) return 0;
    playing = 0;
    return 1;
  }
  if (ev == X4_CONFIRM_HOLD) {
    hintOn = !hintOn;
    msg = MSG_NONE;
    return 1;
  }
  if (ev >= X4_LEFT && ev <= X4_DOWN) {
    const int dx = ev == X4_LEFT ? -1 : ev == X4_RIGHT ? 1 : 0;
    const int dy = ev == X4_UP ? -1 : ev == X4_DOWN ? 1 : 0;
    cx = (cx + dx + 8) % 8;
    cy = (cy + dy + 8) % 8;
    hintOn = 0;
    msg = MSG_NONE;
    return 1;
  }
  if (ev != X4_CONFIRM) return 0;
  hintOn = 0;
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
  if (found < 0) {
    msg = MSG_ILLEGAL;
    selSq = -1;
    return 1;
  }
  Move mv = legal[found];
  if (mv.promo) mv.promo = 'q';  // no promotion-choice UI: always queen
  selSq = -1;
  Pos next = cur;
  makeMove(&next, mv);
  const int isLast = moveIndex == solCount - 1;
  if (isLast) {
    if (isCheckmate(&next)) {
      cur = next;
      ++moveIndex;
      solvedNow = 1;
      prog.solved[prog.current / 32] |= 1u << (prog.current % 32);
      dirty = 1;
    } else {
      msg = MSG_WRONG;
    }
    return 1;
  }
  const Move want = sol[moveIndex];
  if (mv.from == want.from && mv.to == want.to) {
    cur = next;
    ++moveIndex;
    if (moveIndex < solCount) {
      makeMove(&cur, sol[moveIndex]);
      ++moveIndex;
    }
  } else {
    msg = MSG_WRONG;
  }
  return 1;
}

// A piece as a disc (ring for White, solid for Black) with its letter.
static void drawPiece(int px, int py, int cell, char c) {
  const int white = isWhitePiece(c);
  const char label[2] = {(char)(c >= 'a' ? c - 32 : c), 0};
  const int d = cell * 3 / 4, ox = px + (cell - d) / 2, oy = py + (cell - d) / 2;
  x4_rfill(ox, oy, d, d, d / 2, X4_BLACK);
  if (white) x4_rfill(ox + 3, oy + 3, d - 6, d - 6, (d - 6) / 2, X4_WHITE);
  x4_text(px + cell / 2, py + (cell - x4_lineh(X4_UI12)) / 2, label, X4_UI12,
          X4_BOLD | X4_CENTER | (white ? 0 : X4_INVERT));
}

static void renderList(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "โจทย์หมากรุก" : "Chess puzzles");
  if (count == 0) {
    x4_textbox(side, (x4_top() + x4_bottom()) / 2 - 40, wd - 2 * side, 4,
               t ? "ยังไม่มีโจทย์ คัดลอก puzzles.tsv ไปที่ /apps/chess" : "No puzzles. Copy puzzles.tsv to /apps/chess",
               X4_UI12, X4_CENTER);
    x4_hints(0, 0, 0, 0);
    return;
  }
  // Two stacked lines (name, then the mate-length subtitle) with their own
  // line heights, so the row height adapts to the actual fonts instead of a
  // guessed constant (which could make the two lines overlap).
  const int lh12 = x4_lineh(X4_UI12), lh10 = x4_lineh(X4_UI10);
  const int pad = 8, lineGap = 2, gap = 6;
  const int rowH = pad * 2 + lh12 + lineGap + lh10;
  const int top = x4_top() + 8;
  int visible = (x4_bottom() - top) / (rowH + gap);
  if (visible < 1) visible = 1;
  if (sel < first) first = sel;
  if (sel >= first + visible) first = sel - visible + 1;
  char label[32];
  for (int i = first; i < count && i < first + visible; ++i) {
    ensureRow(i);  // one x4_read for a row just entering view; cached after that
    const int y = top + (i - first) * (rowH + gap), on = i == sel, done = isSolved(i);
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    const int nameY = y + pad, subY = nameY + lh12 + lineGap;
    x4_text(side + 16, nameY, names[i][0] ? names[i] : "?", X4_UI12, flags);
    fmtInt(label, t ? "รุกฆาตใน " : "Mate in ", mateOf[i]);
    x4_text(side + 16, subY, label, X4_UI10, flags);
    if (done) {
      const char* tick = t ? "เสร็จแล้ว" : "Solved";
      x4_text(wd - side - 16 - x4_textw(tick, X4_UI10, 0), y + (rowH - lh10) / 2, tick, X4_UI10, flags);
    }
  }
  x4_hints(0, t ? "เล่น" : "Play", "<", ">");
}

static void renderPuzzle(void) {
  const int t = th(), wd = x4_width(), top = x4_top(), bottom = x4_bottom();
  char title[48];
  if (solvedNow) {
    x4_title(t ? "รุกฆาต!" : "Checkmate!");
  } else {
    fmtInt(title, t ? "หมากรุก #" : "Chess #", prog.current + 1);
    x4_title(title);
  }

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
  const int hintSq = hintOn && moveIndex < solCount ? sol[moveIndex].from : -1;

  for (int row = 0; row < 8; ++row)
    for (int col = 0; col < 8; ++col) {
      const int file = cur.turn ? col : 7 - col;
      const int rank = cur.turn ? 7 - row : row;
      const int sq = sqOf(file, rank);
      const int px = gx + col * cell, py = gy + row * cell;
      const int dark = (file + rank) % 2 == 0;
      x4_fill(px, py, cell, cell, dark ? X4_LIGHT : X4_WHITE);
      if (sq == selSq) x4_frame(px + 2, py + 2, cell - 4, cell - 4, 4, X4_BLACK);
      for (int i = 0; i < lsn; ++i)
        if (legalForSel[i].to == sq) {
          x4_frame(px + 7, py + 7, cell - 14, cell - 14, 2, X4_BLACK);
          break;
        }
      const char c = cur.board[sq];
      if (c != '.') drawPiece(px, py, cell, c);
      if (sq == hintSq) x4_frame(px + 1, py + 1, cell - 2, cell - 2, 3, X4_DARK);
      if (col == cx && row == cy && !solvedNow) x4_frame(px, py, cell, cell, 3, X4_BLACK);
    }

  const int msgY = gy + cell * 8 + 10;
  if (solvedNow) {
    x4_text(wd / 2, msgY, t ? "รุกฆาต!" : "Checkmate!", X4_UI12, X4_BOLD | X4_CENTER);
    x4_refresh(X4_HALF);
  } else if (msg == MSG_ILLEGAL) {
    x4_text(wd / 2, msgY, t ? "เดินไม่ได้" : "Illegal move", X4_UI10, X4_CENTER);
  } else if (msg == MSG_WRONG) {
    x4_text(wd / 2, msgY, t ? "ผิด ลองอีกครั้ง" : "Wrong, try again", X4_UI10, X4_CENTER);
  } else {
    x4_text(wd / 2, msgY, t ? "กด Confirm ค้างเพื่อคำแนะนำ" : "Hold Confirm for a hint", X4_UI10, X4_CENTER);
  }
  x4_hints(0, solvedNow ? (t ? "เสร็จ" : "Done") : (t ? "เลือก" : "Select"), "<", ">");
}

X4_EXPORT(render) void render(void) {
  if (playing) renderPuzzle();
  else renderList();
}
