// Klondike solitaire for the Pocket SDK, draw-1 (hold Confirm on the stock
// toggles draw-3). Cards are 0..51 (suit = card / 13, rank = card % 13, ace
// low); suits 0 spades, 1 hearts, 2 diamonds, 3 clubs (1 and 2 are red).
//
// Every card lives in a "pile" (0 stock, 1 waste, 2..5 foundation by suit,
// 6..12 tableau column 0..6) at a stack position ("order", bottom = 0); the
// high bit of the order byte is the face-up flag. A pile's top card is the
// one with the highest order. This needs no per-pile capacity limit (a pile
// can never hold more than all 52 cards) and makes every move a matter of
// re-tagging the moved cards' pile and order.
//
// Controls: Left/Right move the cursor between the 13 piles; on a tableau
// column, Up/Down pick how many of its face-up cards (from the top) a pickup
// would take. Confirm: on the stock, draws; on a pile with nothing held,
// picks up that card (or run); holding, drops onto the cursor's pile (onto
// the held pile cancels). Holding Confirm sends the held card, or the
// cursor's top card, to its foundation if legal; held on the stock with
// nothing picked up, it switches draw-1/draw-3. Confirm on a won game deals
// again.
#include "x4.h"

enum { STOCK = 0, WASTE = 1, FOUND0 = 2, TAB0 = 6, NPILES = 13, NONE = 0xFF };

static struct {
  uint8_t pile[52];   // 0..12 per card
  uint8_t order[52];  // bit7 face-up, bits0-5 stack position (0..51)
  uint8_t drawThree;
  uint8_t cursorPile, cursorDepth;
  uint8_t heldPile, heldCount;
  uint8_t won;
} g;
_Static_assert(sizeof(g) == 110, "manifest.json \"save\" must match");

static int suitOf(int card) { return card / 13; }
static int rankOf(int card) { return card % 13; }  // 0 = ace .. 12 = king
static int isRed(int card) { return suitOf(card) == 1 || suitOf(card) == 2; }
static int faceUp(int card) { return (g.order[card] & 0x80) != 0; }
static int orderOf(int card) { return g.order[card] & 0x3F; }
static void place(int card, int pile, int ord, int up) {
  g.pile[card] = (uint8_t)pile;
  g.order[card] = (uint8_t)((up ? 0x80 : 0) | (ord & 0x3F));
}

static int countInPile(int p) {
  int n = 0;
  for (int c = 0; c < 52; ++c) n += g.pile[c] == p;
  return n;
}
static int topOrderOfPile(int p) {  // -1 if empty
  int top = -1;
  for (int c = 0; c < 52; ++c)
    if (g.pile[c] == p && orderOf(c) > top) top = orderOf(c);
  return top;
}
static int cardAtOrder(int p, int ord) {
  for (int c = 0; c < 52; ++c)
    if (g.pile[c] == p && orderOf(c) == ord) return c;
  return -1;
}
static int topCard(int p) {
  const int t = topOrderOfPile(p);
  return t < 0 ? -1 : cardAtOrder(p, t);
}
static int faceUpCountOf(int col) {
  int n = 0;
  for (int c = 0; c < 52; ++c)
    if (g.pile[c] == TAB0 + col && faceUp(c)) ++n;
  return n;
}

static void newGame(void) {
  uint8_t deck[52];
  for (int i = 0; i < 52; ++i) deck[i] = (uint8_t)i;
  for (int i = 51; i > 0; --i) {  // Fisher-Yates with the hardware RNG
    const int j = (int)(x4_rnd() % (uint32_t)(i + 1));
    const uint8_t t = deck[i];
    deck[i] = deck[j];
    deck[j] = t;
  }
  int idx = 0;
  for (int col = 0; col < 7; ++col)
    for (int row = 0; row <= col; ++row) place(deck[idx++], TAB0 + col, row, row == col);
  for (int k = 0; k < 24; ++k) place(deck[idx++], STOCK, k, 1);
  g.cursorPile = STOCK;
  g.cursorDepth = 0;
  g.heldPile = NONE;
  g.heldCount = 0;
  g.won = 0;
}

static void drawFromStock(void) {
  const int avail = countInPile(STOCK);
  if (avail == 0) {  // recycle: waste -> stock, reversed so the same draws come up again
    const int m = countInPile(WASTE);
    for (int o = 0; o < m; ++o) place(cardAtOrder(WASTE, o), STOCK, m - 1 - o, 1);
    return;
  }
  int n = g.drawThree ? 3 : 1;
  if (n > avail) n = avail;
  const int top = topOrderOfPile(STOCK), wTop = topOrderOfPile(WASTE), start = top - n + 1;
  for (int o = start; o <= top; ++o) place(cardAtOrder(STOCK, o), WASTE, wTop + 1 + (o - start), 1);
}

static int legalFoundation(int card, int dst) {
  if (suitOf(card) != dst - FOUND0) return 0;
  const int t = topCard(dst);
  return t < 0 ? rankOf(card) == 0 : rankOf(card) == rankOf(t) + 1;
}
static int legalTableau(int card, int dst) {
  const int t = topCard(dst);
  return t < 0 ? rankOf(card) == 12 : rankOf(card) == rankOf(t) - 1 && isRed(card) != isRed(t);
}

// Moves the top `count` cards of `src` onto `dst` if legal: 1 when it did
// (flipping the newly exposed source card and checking for a win).
static int tryMove(int src, int count, int dst) {
  if (dst == STOCK || dst == WASTE) return 0;
  const int top = topOrderOfPile(src), start = top - count + 1;
  const int lift = cardAtOrder(src, start);
  if (lift < 0) return 0;
  if (dst < TAB0) {
    if (count != 1 || !legalFoundation(lift, dst)) return 0;
  } else if (!legalTableau(lift, dst)) {
    return 0;
  }
  const int dstTop = topOrderOfPile(dst);
  for (int o = start; o <= top; ++o) {
    const int c = cardAtOrder(src, o);
    place(c, dst, dstTop + 1 + (o - start), faceUp(c));
  }
  if (src >= TAB0) {
    const int t = topCard(src);
    if (t >= 0 && !faceUp(t)) g.order[t] |= 0x80;
  }
  int s = 0;
  for (int i = 0; i < 4; ++i) s += countInPile(FOUND0 + i);
  if (s == 52) g.won = 1;
  return 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&g, sizeof(g)) != sizeof(g) || g.cursorPile >= NPILES ||
      (g.heldPile != NONE && g.heldPile >= NPILES))
    newGame();
}

X4_EXPORT(exit) void exit_(void) { x4_save(&g, sizeof(g)); }

X4_EXPORT(event) int event(int ev) {
  if (g.won) {
    if (ev != X4_CONFIRM) return 0;
    newGame();
    return 1;
  }
  if (ev == X4_LEFT || ev == X4_RIGHT) {
    g.cursorPile = (uint8_t)((g.cursorPile + (ev == X4_RIGHT ? 1 : NPILES - 1)) % NPILES);
    g.cursorDepth = 0;
    return 1;
  }
  if (ev == X4_UP || ev == X4_DOWN) {
    if (g.heldPile != NONE || g.cursorPile < TAB0) return 0;
    const int fu = faceUpCountOf(g.cursorPile - TAB0), maxDepth = fu > 0 ? fu - 1 : 0;
    int nd = g.cursorDepth + (ev == X4_UP ? 1 : -1);
    if (nd < 0) nd = 0;
    if (nd > maxDepth) nd = maxDepth;
    if (nd == g.cursorDepth) return 0;
    g.cursorDepth = (uint8_t)nd;
    return 1;
  }
  if (ev == X4_CONFIRM) {
    if (g.heldPile == NONE) {
      if (g.cursorPile == STOCK) {
        drawFromStock();
        return 1;
      }
      if (g.cursorPile == WASTE) {
        if (countInPile(WASTE) == 0) return 0;
        g.heldPile = WASTE;
        g.heldCount = 1;
        return 1;
      }
      if (g.cursorPile < TAB0) return 0;  // a foundation cannot be picked up from
      const int fu = faceUpCountOf(g.cursorPile - TAB0);
      if (fu == 0) return 0;
      int take = g.cursorDepth + 1;
      if (take > fu) take = fu;
      g.heldPile = g.cursorPile;
      g.heldCount = (uint8_t)take;
      return 1;
    }
    if (g.cursorPile == g.heldPile) {  // put back down where it came from
      g.heldPile = NONE;
      g.heldCount = 0;
      g.cursorDepth = 0;
      return 1;
    }
    if (!tryMove(g.heldPile, g.heldCount, g.cursorPile)) return 0;
    g.heldPile = NONE;
    g.heldCount = 0;
    g.cursorDepth = 0;
    return 1;
  }
  if (ev == X4_CONFIRM_HOLD) {
    if (g.cursorPile == STOCK && g.heldPile == NONE) {
      g.drawThree = (uint8_t)!g.drawThree;
      return 1;
    }
    int src;
    if (g.heldPile != NONE) {
      if (g.heldCount != 1) return 0;
      src = g.heldPile;
    } else if (g.cursorPile == WASTE) {
      if (countInPile(WASTE) == 0) return 0;
      src = WASTE;
    } else if (g.cursorPile >= TAB0) {
      if (faceUpCountOf(g.cursorPile - TAB0) == 0) return 0;
      src = g.cursorPile;
    } else {
      return 0;
    }
    const int top = topCard(src);
    if (top < 0 || !tryMove(src, 1, FOUND0 + suitOf(top))) return 0;
    g.heldPile = NONE;
    g.heldCount = 0;
    g.cursorDepth = 0;
    return 1;
  }
  return 0;
}

static void rankStr(int rank, char* out) {
  if (rank == 0) {
    out[0] = 'A';
    out[1] = 0;
  } else if (rank == 9) {
    out[0] = '1';
    out[1] = '0';
    out[2] = 0;
  } else if (rank >= 10) {
    out[0] = (char)("JQK"[rank - 10]);
    out[1] = 0;
  } else {
    out[0] = (char)('0' + rank + 1);
    out[1] = 0;
  }
}

// A suit pip: spades and clubs solid black, hearts and diamonds dithered
// light grey (the "red" style the e-ink 1-bit screen allows).
static void drawPip(int x, int y, int size, int suit) {
  const int col = (suit == 1 || suit == 2) ? X4_LIGHT : X4_BLACK;
  if (suit == 0) {  // spade: a triangle, point up, plus a short stem
    const int h = size * 2 / 3 > 0 ? size * 2 / 3 : 1;
    for (int r = 0; r <= h; ++r) {
      const int wgt = size * r / h;
      x4_fill(x + size / 2 - wgt / 2, y + r, wgt > 0 ? wgt : 1, 1, col);
    }
    x4_fill(x + size / 2 - 1, y + h, 2, size - h, col);
  } else if (suit == 3) {  // club: three discs and a stem
    const int d = size * 2 / 3;
    x4_rfill(x + size / 2 - d / 2, y, d, d, d / 2, col);
    x4_rfill(x, y + d / 2, d, d, d / 2, col);
    x4_rfill(x + size - d, y + d / 2, d, d, d / 2, col);
    x4_fill(x + size / 2 - 1, y + d, 2, size - d, col);
  } else if (suit == 1) {  // heart: two discs over a downward triangle
    const int d = size / 2 > 0 ? size / 2 : 1;
    x4_rfill(x, y, d, d, d / 2, col);
    x4_rfill(x + size - d, y, d, d, d / 2, col);
    const int h = size / 2 > 0 ? size / 2 : 1;
    for (int r = 0; r <= h; ++r) {
      const int wgt = size - size * r / h;
      x4_fill(x + size / 2 - wgt / 2, y + d / 2 + r, wgt > 0 ? wgt : 1, 1, col);
    }
  } else {  // diamond: a rhombus
    const int h = size, half = size / 2 > 0 ? size / 2 : 1;
    for (int r = 0; r <= h; ++r) {
      const int wgt = r <= half ? size * r / half : size * (h - r) / half;
      x4_fill(x + size / 2 - wgt / 2, y + r, wgt > 0 ? wgt : 1, 1, col);
    }
  }
}

static void drawCardBack(int x, int y, int w, int h) {
  x4_rfill(x, y, w, h, 4, X4_DARK);
  x4_frame(x, y, w, h, 1, X4_BLACK);
}
static void drawCardFace(int x, int y, int w, int h, int card) {
  x4_rfill(x, y, w, h, 4, X4_WHITE);
  x4_frame(x, y, w, h, 1, X4_BLACK);
  char r[3];
  rankStr(rankOf(card), r);
  x4_text(x + 4, y + 2, r, X4_UI10, X4_BOLD);
  drawPip(x + w - 16, y + 3, 12, suitOf(card));
}

X4_EXPORT(render) void render(void) {
  const int th = x4_lang() == 1;
  const int w = x4_width(), top = x4_top(), bottom = x4_bottom();
  const int side = 8, gap = 4, cw = (w - 2 * side - 6 * gap) / 7, rowH = cw * 7 / 5;
  const int y0top = top + 4;

  // Stock, waste, a blank spacer, then the 4 foundations: 6 of the same
  // 7-column grid the tableau uses below.
  for (int i = 0; i < 7; ++i) {
    if (i == 2) continue;
    const int x = side + i * (cw + gap);
    const int pile = i == 0 ? STOCK : i == 1 ? WASTE : FOUND0 + (i - 3);
    if (pile == STOCK) {
      if (countInPile(STOCK) > 0) drawCardBack(x, y0top, cw, rowH);
      else x4_frame(x, y0top, cw, rowH, 1, X4_DARK);
    } else {
      const int t = topCard(pile);
      if (t >= 0) {
        drawCardFace(x, y0top, cw, rowH, t);
      } else {
        x4_frame(x, y0top, cw, rowH, 1, X4_DARK);
        if (pile >= FOUND0) drawPip(x + cw / 2 - 6, y0top + rowH / 2 - 6, 12, pile - FOUND0);
      }
    }
    if (g.cursorPile == pile)
      x4_frame(x - 2, y0top - 2, cw + 4, rowH + 4, g.heldPile == pile ? 4 : 2, X4_BLACK);
  }

  // Tableau: compress the face-up fan so the longest column still fits.
  const int y0 = y0top + rowH + 10;
  for (int col = 0; col < 7; ++col) {
    const int x = side + col * (cw + gap), n = countInPile(TAB0 + col);
    if (n == 0) {
      x4_frame(x, y0, cw, rowH, 1, X4_DARK);
      if (g.cursorPile == TAB0 + col) x4_frame(x - 2, y0 - 2, cw + 4, rowH + 4, 2, X4_BLACK);
      continue;
    }
    const int fu = faceUpCountOf(col), fd = n - fu;
    const int availH = bottom - y0 - 6, pitchDown = 5;
    int pitchUp = 22;
    const int need = rowH + fd * pitchDown + (fu > 1 ? (fu - 1) * pitchUp : 0);
    if (need > availH && fu > 1) {
      pitchUp = (availH - rowH - fd * pitchDown) / (fu - 1);
      if (pitchUp < 6) pitchUp = 6;
    }
    int y = y0, yAt[64];
    for (int o = 0; o < n; ++o) {
      const int c = cardAtOrder(TAB0 + col, o);
      yAt[o] = y;
      if (faceUp(c)) drawCardFace(x, y, cw, rowH, c); else drawCardBack(x, y, cw, rowH);
      if (o < n - 1) y += faceUp(c) ? pitchUp : pitchDown;
    }
    const int lastBottom = yAt[n - 1] + rowH;
    if (g.heldPile == TAB0 + col) {
      int startO = n - g.heldCount;
      if (startO < 0) startO = 0;
      x4_frame(x - 2, yAt[startO] - 2, cw + 4, lastBottom - yAt[startO] + 4, 4, X4_BLACK);
    } else if (g.cursorPile == TAB0 + col) {
      if (g.heldPile == NONE) {
        int depth = g.cursorDepth;
        if (depth > fu - 1) depth = fu > 0 ? fu - 1 : 0;
        int startO = n - 1 - depth;
        if (startO < 0) startO = 0;
        x4_frame(x - 2, yAt[startO] - 2, cw + 4, lastBottom - yAt[startO] + 4, 3, X4_BLACK);
      } else {
        x4_frame(x - 2, y0 - 2, cw + 4, lastBottom - y0 + 4, 2, X4_BLACK);
      }
    }
  }

  if (g.won)
    x4_text(w / 2, y0top, th ? "ชนะแล้ว! กด Confirm" : "You win! Press Confirm", X4_UI12,
             X4_BOLD | X4_CENTER);
  const char* confirmHint = g.won            ? (th ? "เกมใหม่" : "New game")
                             : g.heldPile != NONE ? (th ? "วาง" : "Drop")
                             : g.cursorPile == STOCK ? (th ? "จั่ว" : "Draw")
                                                      : (th ? "หยิบ" : "Pick up");
  x4_hints(0, confirmHint, "<", ">");
  if (g.won) x4_refresh(X4_HALF);
}
