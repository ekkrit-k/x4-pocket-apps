// Random for the Pocket SDK: a short list of random-draw modes. Left/Right switch mode, Confirm
// draws again. Each mode keeps its own short history (last 10 results), shown as a row of small
// drawn marks rather than text, so it reads the same in either language. Back always exits.
//
//   Coin flip (หัวก้อย): a fair 50/50 coin, drawn as a coin face with an engraved emblem (no font
//   glyphs), plus a running head/tail count.
//   Yes / No (ใช่ / ไม่ใช่): big centred text. A rarer third answer, "Maybe" (ไม่แน่), is mixed in:
//   45% No, 45% Yes, 10% Maybe (see drawYesNo below) -- this is the one documented, optional
//   addition to the plain yes/no the brief asked for.
#include <string.h>

#include "x4.h"

enum { MODE_COIN, MODE_YESNO, MODE_COUNT };
enum { COIN_HEADS, COIN_TAILS };
enum { YN_NO, YN_YES, YN_MAYBE };
#define HIST_MAX 10

static struct {
  uint32_t coinHeads, coinTails;
  uint8_t coinHist[HIST_MAX], coinHistLen;
  uint8_t ynHist[HIST_MAX], ynHistLen;
  uint8_t mode;
} S;
_Static_assert(sizeof(S) == 32, "manifest.json \"save\" must match");

static int dirty, lastCoin = -1, lastYN = -1;  // -1: nothing drawn yet this mode

static int th(void) { return x4_lang() == 1; }

static int flipCoin(void) { return (int)(x4_rnd() & 1); }

// 45% No, 45% Yes, 10% Maybe -- see the file comment.
static int drawYesNo(void) {
  const uint32_t r = x4_rnd() % 100;
  if (r < 45) return YN_NO;
  if (r < 90) return YN_YES;
  return YN_MAYBE;
}

static void pushHist(uint8_t* hist, uint8_t* len, uint8_t v) {
  if (*len < HIST_MAX) {
    hist[(*len)++] = v;
  } else {
    for (int i = 1; i < HIST_MAX; ++i) hist[i - 1] = hist[i];
    hist[HIST_MAX - 1] = v;
  }
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&S, sizeof(S)) != sizeof(S)) memset(&S, 0, sizeof(S));
  if (S.mode >= MODE_COUNT) S.mode = MODE_COIN;
  lastCoin = lastYN = -1;
}

X4_EXPORT(exit) void exit_(void) {
  if (dirty) x4_save(&S, sizeof(S));
}

X4_EXPORT(event) int event(int ev) {
  if (ev == X4_LEFT || ev == X4_RIGHT) {
    S.mode = (uint8_t)((S.mode + MODE_COUNT + (ev == X4_RIGHT ? 1 : -1)) % MODE_COUNT);
    dirty = 1;
  } else if (ev == X4_CONFIRM) {
    if (S.mode == MODE_COIN) {
      lastCoin = flipCoin();
      if (lastCoin == COIN_HEADS) ++S.coinHeads; else ++S.coinTails;
      pushHist(S.coinHist, &S.coinHistLen, (uint8_t)lastCoin);
    } else {
      lastYN = drawYesNo();
      pushHist(S.ynHist, &S.ynHistLen, (uint8_t)lastYN);
    }
    dirty = 1;
  } else {
    return 0;
  }
  return 1;
}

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

// A coin face: a solid disc with a thin rim, engraved in black on the white face -- heads gets a
// sun/star burst, tails a plain bar -- so the two sides are tellable apart without any text.
static void drawCoin(int cx, int cy, int r, int heads) {
  x4_rfill(cx - r, cy - r, 2 * r, 2 * r, r, X4_BLACK);
  const int ir = r - r / 6;
  x4_rfill(cx - ir, cy - ir, 2 * ir, 2 * ir, ir, X4_WHITE);
  if (heads) {
    static const int8_t DX[5] = {0, 95, 59, -59, -95}, DY[5] = {-100, -31, 81, 81, -31};
    for (int i = 0; i < 5; ++i) x4_line(cx, cy, cx + DX[i] * ir / 140, cy + DY[i] * ir / 140, 3, X4_BLACK);
    x4_rfill(cx - 3, cy - 3, 6, 6, 3, X4_BLACK);
  } else {
    x4_fill(cx - ir * 3 / 5, cy - 3, ir * 6 / 5, 6, X4_BLACK);
    x4_frame(cx - ir * 2 / 3, cy - ir * 2 / 3, ir * 4 / 3, ir * 4 / 3, 2, X4_BLACK);
  }
}

// One history mark, in a `size`-wide box: a filled shape for the "positive"/first outcome of the
// pair, an outline for the second, and (yes/no only) a filled circle for the rare third outcome.
static void drawMark(int cx, int cy, int size, int v) {
  const int h = size / 2;
  if (v == 0) {
    x4_fill(cx - h, cy - h, size, size, X4_BLACK);
  } else if (v == 1) {
    x4_frame(cx - h, cy - h, size, size, 2, X4_BLACK);
  } else {
    x4_rfill(cx - h, cy - h, size, size, h, X4_BLACK);
  }
}

static void drawHistory(int y, const uint8_t* hist, int len) {
  if (len == 0) return;
  const int wd = x4_width(), mark = 16, gap = 10;
  const int totalW = len * mark + (len - 1) * gap;
  int x = (wd - totalW) / 2 + mark / 2;
  for (int i = 0; i < len; ++i, x += mark + gap) drawMark(x, y, mark, hist[i]);
}

static void renderCoin(void) {
  const int wd = x4_width(), top = x4_top(), bottom = x4_bottom();
  x4_text(wd / 2, top + 10, th() ? "หัวก้อย" : "Coin flip", X4_UI12, X4_BOLD | X4_CENTER);
  const int cy = (top + bottom) / 2 - 50, r = 70;
  if (lastCoin < 0) {
    x4_textbox(40, cy - 20, wd - 80, 3, th() ? "กด Confirm เพื่อโยนเหรียญ" : "Press Confirm to flip the coin",
               X4_UI12, X4_CENTER);
  } else {
    drawCoin(wd / 2, cy, r, lastCoin == COIN_HEADS);
    x4_text(wd / 2, cy + r + 20, lastCoin == COIN_HEADS ? (th() ? "หัว" : "Heads") : (th() ? "ก้อย" : "Tails"),
            X4_SANS18, X4_BOLD | X4_CENTER);
  }
  drawHistory(bottom - 110, S.coinHist, S.coinHistLen);
  char* p = put(line, th() ? "หัว " : "Heads ");
  p = putU(p, S.coinHeads);
  p = put(p, th() ? "  ก้อย " : "  Tails ");
  p = putU(p, S.coinTails);
  *p = 0;
  x4_text(wd / 2, bottom - 64, line, X4_UI10, X4_CENTER);
  x4_hints(0, th() ? "โยน" : "Flip", "<", ">");
}

static void renderYesNo(void) {
  const int wd = x4_width(), top = x4_top(), bottom = x4_bottom();
  x4_text(wd / 2, top + 10, th() ? "ใช่ / ไม่ใช่" : "Yes / No", X4_UI12, X4_BOLD | X4_CENTER);
  const int cy = (top + bottom) / 2 - 20;
  if (lastYN < 0) {
    x4_textbox(40, cy - 20, wd - 80, 3, th() ? "ตั้งคำถามในใจ แล้วกด Confirm" : "Think of a question, then press Confirm",
               X4_UI12, X4_CENTER);
  } else {
    static const char* const EN[3] = {"No", "Yes", "Maybe"};
    static const char* const TH_[3] = {"ไม่ใช่", "ใช่", "ไม่แน่"};
    x4_text(wd / 2, cy, th() ? TH_[lastYN] : EN[lastYN], X4_SANS18, X4_BOLD | X4_CENTER);
  }
  drawHistory(bottom - 110, S.ynHist, S.ynHistLen);
  x4_text(wd / 2, bottom - 64, th() ? "กด Confirm เพื่อถามอีกครั้ง" : "Press Confirm to ask again", X4_UI10,
          X4_CENTER);
  x4_hints(0, th() ? "ถาม" : "Ask", "<", ">");
}

X4_EXPORT(render) void render(void) {
  x4_title(th() ? "สุ่ม" : "Random");
  if (S.mode == MODE_COIN) renderCoin();
  else renderYesNo();
}
