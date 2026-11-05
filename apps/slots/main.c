// Slot Machine for the Pocket SDK: play credits only, never real money (said on screen). Three
// reels, each showing the symbol on the payline plus the one above and below it, like a real
// machine's window. Left/Right change the bet (levels 1-5, 10 credits each), Confirm spins, Up
// shows the paytable. Credits start at 100 and reset to 100 once spent; spin count and the
// biggest win are saved. Back always exits.
//
// Symbols are hand-drawn with fills/lines (the device fonts have no slot-icon glyphs), each with
// a small, size-independent number of drawing calls (no per-pixel/per-row loops), so a render
// stays cheap regardless of symbol size.
#include <string.h>

#include "x4.h"

enum { SYM_CHERRY, SYM_LEMON, SYM_BELL, SYM_STAR, SYM_BAR, SYM_DIAMOND, SYM_SEVEN, SYM_COUNT };

// One shared reel strip; each reel samples a uniformly random position on it, so a symbol's
// chance of appearing is (its count on the strip) / STRIP_LEN -- a static, weighted table, same
// idea as a real machine's physical reel. No run of 3 identical symbols (cyclically), so the
// above/below neighbours shown next to a win are never a disguised second win.
#define STRIP_LEN 35
static const uint8_t STRIP[STRIP_LEN] = {
    SYM_BELL, SYM_LEMON, SYM_LEMON, SYM_BELL, SYM_BELL, SYM_STAR, SYM_BELL, SYM_STAR, SYM_BELL, SYM_CHERRY,
    SYM_SEVEN, SYM_LEMON, SYM_BAR, SYM_LEMON, SYM_STAR, SYM_CHERRY, SYM_LEMON, SYM_STAR, SYM_DIAMOND, SYM_LEMON,
    SYM_BAR, SYM_LEMON, SYM_CHERRY, SYM_BELL, SYM_BELL, SYM_LEMON, SYM_CHERRY, SYM_LEMON, SYM_LEMON, SYM_BELL,
    SYM_BAR, SYM_CHERRY, SYM_LEMON, SYM_CHERRY, SYM_LEMON,
};
// Counts on the strip above: CHERRY 6, LEMON 12, BELL 8, STAR 4, BAR 3, DIAMOND 1, SEVEN 1 (35 total).

// Payout, in multiples of the bet: three of a kind (SEVEN is the jackpot), or -- failing that --
// cherries anywhere on the payline (2 cherries beats 1, which just returns most of the stake).
static const uint32_t MULT3[SYM_COUNT] = {
    [SYM_CHERRY] = 4, [SYM_LEMON] = 5, [SYM_BELL] = 10, [SYM_STAR] = 8, [SYM_BAR] = 20, [SYM_DIAMOND] = 15,
    [SYM_SEVEN] = 80,
};
#define MULT_CHERRY2 3
#define MULT_CHERRY1 1

// Return-to-player, computed from the table above over all 7^3 equally-weighted-by-strip-position
// outcomes (see the sibling tests/test_slots.c RTP simulation, which drives this same table through
// many spins with a fixed RNG and checks it lands close to this number):
//   P(sym) = count/35: cherry .1714  lemon .3429  bell .2286  star .1143  bar .0857  diamond .0286  seven .0286
//   E[payout/bet] = sum P(s0)P(s1)P(s2) * payout(s0,s1,s2) = 0.94006 -> RTP ~= 94.0%, inside the 90-97% target.
#define BET_STEP 10
#define BET_LEVELS 5
#define RESET_CREDITS 100

enum { SCR_MAIN, SCR_PAYTABLE };

static struct {
  uint32_t credits, spins, biggest_win;
} S;
_Static_assert(sizeof(S) == 12, "manifest.json \"save\" must match");

static int screen, dirty, level;      // level: 1..BET_LEVELS
static int reelIdx[3];                // last spin's index on STRIP, per reel
static uint32_t lastBet, lastWin;      // for the result line; lastBet == 0 before the first spin

static int th(void) { return x4_lang() == 1; }

static uint32_t betAmount(int lvl) { return (uint32_t)lvl * BET_STEP; }

// Clamps `level` so its bet never exceeds the current credits (credits and every payout are
// always a multiple of BET_STEP, so this is always exact).
static void clampLevel(void) {
  if (level < 1) level = 1;
  if (level > BET_LEVELS) level = BET_LEVELS;
  const int maxLvl = (int)(S.credits / BET_STEP);
  if (maxLvl == 0) return;  // broke: handled separately, leave level as-is
  if (level > maxLvl) level = maxLvl;
}

// Payout (in credits, not multiples) for one spin's three payline symbols.
static uint32_t payout(int s0, int s1, int s2, uint32_t bet) {
  if (s0 == s1 && s1 == s2) return bet * MULT3[s0];
  const int cherries = (s0 == SYM_CHERRY) + (s1 == SYM_CHERRY) + (s2 == SYM_CHERRY);
  if (cherries == 2) return bet * MULT_CHERRY2;
  if (cherries == 1) return bet * MULT_CHERRY1;
  return 0;
}

// Spins all three reels and settles the bet; returns the amount won (0 on a loss).
static uint32_t spin(uint32_t bet) {
  for (int i = 0; i < 3; ++i) reelIdx[i] = (int)(x4_rnd() % STRIP_LEN);
  const uint32_t win =
      payout(STRIP[reelIdx[0]], STRIP[reelIdx[1]], STRIP[reelIdx[2]], bet);
  S.credits += win;
  ++S.spins;
  if (win > S.biggest_win) S.biggest_win = win;
  return win;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&S, sizeof(S)) != sizeof(S)) {
    memset(&S, 0, sizeof(S));
    S.credits = RESET_CREDITS;
  }
  screen = SCR_MAIN;
  level = 1;
  lastBet = lastWin = 0;
  clampLevel();
}

X4_EXPORT(exit) void exit_(void) {
  if (dirty) x4_save(&S, sizeof(S));
}

X4_EXPORT(event) int event(int ev) {
  if (S.credits == 0 && screen == SCR_MAIN) {
    if (ev != X4_CONFIRM) return 0;
    S.credits = RESET_CREDITS;
    dirty = 1;
    clampLevel();
    return 1;
  }
  if (screen == SCR_PAYTABLE) {
    if (ev == X4_UP || ev == X4_CONFIRM) {
      screen = SCR_MAIN;
      return 1;
    }
    return 0;
  }
  // SCR_MAIN
  if (ev == X4_LEFT) {
    if (level > 1) --level;
  } else if (ev == X4_RIGHT) {
    if (level < BET_LEVELS) ++level;
    clampLevel();
  } else if (ev == X4_UP) {
    screen = SCR_PAYTABLE;
  } else if (ev == X4_CONFIRM) {
    clampLevel();
    const uint32_t bet = betAmount(level);
    if (bet == 0 || bet > S.credits) return 0;
    S.credits -= bet;
    lastBet = bet;
    lastWin = spin(bet);
    dirty = 1;
    clampLevel();
  } else {
    return 0;
  }
  return 1;
}

// Hand-rolled text building: see apps/blackjack/main.c for why (no stdio/snprintf on this device).
static char* put(char* p, const char* s) {
  while (*s) *p++ = *s++;
  return p;
}
static char* putU(char* p, uint32_t v) {
  char d[10];
  int n = 0;
  do d[n++] = (char)('0' + v % 10); while ((v /= 10) > 0);
  while (n) *p++ = d[--n];
  return p;
}
static char line[64];

// Every symbol is drawn centred at (cx, cy) inside a `size` x `size` box with a handful of fills
// and lines -- never a loop over size, so the cost of a render never scales with symbol size.
static void drawSymbol(int cx, int cy, int size, int sym) {
  const int r = size / 2;
  switch (sym) {
    case SYM_CHERRY: {
      const int cr = size * 3 / 10;
      const int lx = cx - size / 4, rx = cx + size / 4, cyc = cy + size / 6;
      x4_line(cx, cy - r, lx, cyc - cr, 3, X4_BLACK);
      x4_line(cx, cy - r, rx, cyc - cr, 3, X4_BLACK);
      x4_rfill(lx - cr, cyc - cr, cr * 2, cr * 2, cr, X4_BLACK);
      x4_rfill(rx - cr, cyc - cr, cr * 2, cr * 2, cr, X4_BLACK);
      break;
    }
    case SYM_LEMON: {
      const int w = size * 11 / 20, h = size * 9 / 10;
      x4_rfill(cx - w / 2, cy - h / 2, w, h, w / 2, X4_BLACK);
      x4_fill(cx - 2, cy - h / 2 - 5, 4, 7, X4_BLACK);
      x4_fill(cx - 2, cy + h / 2 - 2, 4, 7, X4_BLACK);
      break;
    }
    case SYM_BELL: {
      const int bw = size * 2 / 5, bh = size * 3 / 5;
      x4_rfill(cx - 4, cy - bh / 2 - 9, 8, 8, 4, X4_BLACK);                        // knob
      x4_rfill(cx - bw / 2, cy - bh / 2, bw, bh, bw / 2, X4_BLACK);                // dome/body
      x4_rfill(cx - size / 2, cy + bh / 2 - size / 10, size, size / 5, size / 10,  // base flare
               X4_BLACK);
      x4_rfill(cx - 5, cy + bh / 2 + size / 6, 10, 10, 5, X4_BLACK);               // clapper
      break;
    }
    case SYM_STAR: {
      static const int8_t DX[5] = {0, 95, 59, -59, -95}, DY[5] = {-100, -31, 81, 81, -31};
      for (int i = 0; i < 5; ++i) x4_line(cx, cy, cx + DX[i] * r / 100, cy + DY[i] * r / 100, 4, X4_BLACK);
      x4_rfill(cx - 4, cy - 4, 8, 8, 4, X4_BLACK);
      break;
    }
    case SYM_BAR: {
      const int bw = size * 9 / 10, bh = size * 3 / 5;
      x4_frame(cx - bw / 2, cy - bh / 2, bw, bh, 3, X4_BLACK);
      const int innerW = bw - 16, bx = cx - innerW / 2, barH = bh / 6;
      x4_fill(bx, cy - bh / 2 + barH, innerW, barH, X4_BLACK);
      x4_fill(bx, cy - barH / 2, innerW, barH, X4_BLACK);
      x4_fill(bx, cy + bh / 2 - 2 * barH, innerW, barH, X4_BLACK);
      break;
    }
    case SYM_DIAMOND: {
      const int hw = r * 2 / 3;
      x4_line(cx, cy - r, cx + hw, cy, 3, X4_BLACK);
      x4_line(cx + hw, cy, cx, cy + r, 3, X4_BLACK);
      x4_line(cx, cy + r, cx - hw, cy, 3, X4_BLACK);
      x4_line(cx - hw, cy, cx, cy - r, 3, X4_BLACK);
      x4_line(cx - hw, cy - r / 4, cx + hw, cy - r / 4, 2, X4_BLACK);
      break;
    }
    case SYM_SEVEN: {
      const int hw = r * 2 / 3;
      x4_fill(cx - hw, cy - r, 2 * hw, size / 6, X4_BLACK);
      x4_line(cx + hw, cy - r, cx - hw / 2, cy + r, 6, X4_BLACK);
      break;
    }
  }
}

static void renderMain(void) {
  const int wd = x4_width(), side = 24, top = x4_top() + 8;
  char* p = put(line, th() ? "เครดิต " : "Credits ");
  p = putU(p, S.credits);
  *p = 0;
  x4_text(side, top, line, X4_UI12, X4_BOLD);
  p = put(line, th() ? "เดิมพัน " : "Bet ");
  p = putU(p, betAmount(level));
  *p = 0;
  x4_text(wd - side - x4_textw(line, X4_UI12, 0), top, line, X4_UI12, 0);

  if (S.credits == 0) {
    x4_textbox(side, top + 60, wd - 2 * side, 4,
               th() ? "เครดิตหมดแล้ว กด Confirm เพื่อรับเครดิตเล่น 100 ใหม่"
                    : "Out of credits. Press Confirm for 100 fresh play credits",
               X4_UI12, X4_CENTER);
    x4_hints(0, th() ? "รับเครดิต" : "Reset", 0, 0);
    return;
  }

  const int innerW = wd - 2 * side, colW = 134, gap = 15;
  const int colX[3] = {side + colW / 2, side + colW + gap + colW / 2, side + 2 * (colW + gap) + colW / 2};
  const int reelsTop = top + 48, rowH = 74, reelsH = 3 * rowH;
  x4_rfill(side, reelsTop + rowH, innerW, rowH, 0, X4_LIGHT);  // the payline band, behind the reels
  x4_frame(side, reelsTop, innerW, reelsH, 3, X4_BLACK);
  x4_line(side + colW + gap / 2, reelsTop, side + colW + gap / 2, reelsTop + reelsH, 2, X4_BLACK);
  x4_line(side + 2 * colW + gap + gap / 2, reelsTop, side + 2 * colW + gap + gap / 2, reelsTop + reelsH, 2,
          X4_BLACK);
  const int symBox = rowH - 16;
  for (int c = 0; c < 3; ++c) {
    const int idx = reelIdx[c];
    const int above = STRIP[(idx + STRIP_LEN - 1) % STRIP_LEN];
    const int below = STRIP[(idx + 1) % STRIP_LEN];
    drawSymbol(colX[c], reelsTop + rowH / 2, symBox * 3 / 4, above);
    drawSymbol(colX[c], reelsTop + rowH + rowH / 2, symBox, STRIP[idx]);
    drawSymbol(colX[c], reelsTop + 2 * rowH + rowH / 2, symBox * 3 / 4, below);
  }

  const int msgY = reelsTop + reelsH + 30;
  if (lastBet == 0) {
    x4_text(wd / 2, msgY, th() ? "กด Confirm เพื่อหมุน" : "Press Confirm to spin", X4_UI12, X4_CENTER);
  } else if (lastWin > 0) {
    p = put(line, th() ? "ชนะ " : "You won ");
    p = putU(p, lastWin);
    p = put(p, "!");
    *p = 0;
    x4_text(wd / 2, msgY, line, X4_SANS16, X4_BOLD | X4_CENTER);
  } else {
    x4_text(wd / 2, msgY, th() ? "ไม่ชนะ ลองอีกครั้ง" : "No win this time", X4_UI12, X4_CENTER);
  }
  p = put(line, th() ? "หมุนแล้ว " : "Spins ");
  p = putU(p, S.spins);
  p = put(p, th() ? "  ชนะสูงสุด " : "  Best win ");
  p = putU(p, S.biggest_win);
  *p = 0;
  x4_text(side, msgY + 28, line, X4_UI10, 0);
  x4_text(wd / 2, x4_bottom() - x4_lineh(X4_UI10),
          th() ? "เครดิตเล่นสนุก ไม่ใช่เงินจริง" : "Play credits only - not real money", X4_UI10, X4_CENTER);
  x4_hints(0, th() ? "หมุน" : "Spin", "-10", "+10");
}

static const char* const SYM_NAME_EN[SYM_COUNT] = {"Cherry", "Lemon", "Bell", "Star", "BAR", "Diamond", "7"};
static const char* const SYM_NAME_TH[SYM_COUNT] = {"เชอร์รี่", "เลมอน", "กระดิ่ง", "ดาว", "บาร์", "เพชร", "7"};

static void renderPaytable(void) {
  const int wd = x4_width(), side = 24, top = x4_top() + 10;
  x4_text(wd / 2, top, th() ? "ตารางจ่ายเงิน (x เดิมพัน)" : "Paytable (x bet)", X4_SANS16, X4_BOLD | X4_CENTER);
  const int rowH = 62, startY = top + 36, iconX = side + 24, textX = side + 64;
  for (int s = 0; s < SYM_COUNT; ++s) {
    const int y = startY + s * rowH;
    drawSymbol(iconX, y + rowH / 2 - 6, 44, s);
    char* p = put(line, th() ? SYM_NAME_TH[s] : SYM_NAME_EN[s]);
    p = put(p, th() ? " x3: " : " x3: ");
    p = putU(p, MULT3[s]);
    *p = 0;
    x4_text(textX, y + 8, line, X4_UI12, X4_BOLD);
  }
  const int footY = startY + SYM_COUNT * rowH + 6;
  char* p = put(line, th() ? "2 เชอร์รี่: x" : "2 cherries: x");
  p = putU(p, MULT_CHERRY2);
  p = put(p, th() ? "   1 เชอร์รี่: x" : "   1 cherry: x");
  p = putU(p, MULT_CHERRY1);
  *p = 0;
  x4_text(side, footY, line, X4_UI10, 0);
  x4_hints(0, th() ? "กลับ" : "Back to game", 0, 0);
}

X4_EXPORT(render) void render(void) {
  x4_title(th() ? "สล็อตแมชชีน" : "Slot Machine");
  if (screen == SCR_PAYTABLE) renderPaytable();
  else renderMain();
}
