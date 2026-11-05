// Pok Deng (ป๊อกเด้ง) for the Pocket SDK: the player against the dealer, one 52-card deck
// reshuffled every round. Card drawing (drawPip, renderHand, CARD_W/CARD_H, put/putU) is copied
// from apps/blackjack/main.c, which is real-device-tested; card encoding (0..51, rank = card % 13
// with 0=A..9=10..12=K, suit = card / 13 with 0 spade/1 heart/2 diamond/3 club) matches blackjack
// and apps/solitaire.
//
// Rules implemented (documented here and exercised in tests/test_pokdeng.c):
//  - Score = sum of card values mod 10. Card value: A=1, 2-9 face value, 10/J/Q/K=0.
//  - Pok: a two-card score of 8 or 9. Dealt 2 cards each; if either side has a pok, the hand ends
//    immediately (no further draws): the higher pok wins; a pok tie goes to the DEALER (the house
//    rule this implementation uses - a real table's exact tie-break varies).
//  - Otherwise the player chooses to draw a third card (Confirm) or stand (Right). Then the
//    dealer acts with a fixed, deterministic rule (since there is no human dealer to improvise):
//    the dealer draws a third card only when its own first two cards score 3 or less, and stands
//    pat otherwise, regardless of what the player did. This is the "dealer rule" the brief asks to
//    document; real houses sometimes make the dealer's draw depend on the player's hand instead.
//  - Final scores (2 or 3 cards per side) are compared; higher wins, a tie goes to the dealer.
//  - Payout multiplier ("เด้ง"), applied to the WINNING hand only:
//      2-card hand: same suit or a pair (same rank)                      -> 2x
//      3-card hand, first match wins:
//        three of a kind (ตอง)                                           -> 5x
//        three consecutive ranks, ace low, no wrap e.g. Q-K-A (เรียง)     -> 3x
//        three picture cards J/Q/K, any ranks/suits (เซียน)               -> 3x
//        three cards of one suit (สามเด้ง)                               -> 3x
//        otherwise                                                        -> 1x
//    A winning multiplier of m credits the winner wager + wager*m (so m=1 behaves like a plain
//    double-your-bet win, the same convention apps/blackjack uses for an ordinary win).
#include <string.h>

#include "x4.h"

#define MAX_HAND 3
#define BET_STEP 10

typedef uint8_t Card;  // 0..51: rank = card % 13 (0=A..9=10,10=J,11=Q,12=K), suit = card / 13

enum { BETTING, PLAYING, RESULT };
enum { OUT_PLAYER, OUT_DEALER };

static struct {
  uint32_t chips, hands, wins, losses, poks;
} S;
_Static_assert(sizeof(S) == 20, "manifest.json \"save\" must match");

static Card deck[52];
static int deckPos;

static int state, dirty;
static uint32_t bet, wager;
static Card player[MAX_HAND], dealer[MAX_HAND];
static int playerCount, dealerCount, playerPok, dealerPok, outcome, mult;

static int th(void) { return x4_lang() == 1; }
static int cardRank(Card c) { return c % 13; }
static int cardSuit(Card c) { return c / 13; }

// A=1, 2..9 face value, 10/J/Q/K=0 (the brief's exact scoring rule).
static int cardValue(Card c) {
  const int r = cardRank(c);
  return r == 0 ? 1 : r <= 8 ? r + 1 : 0;
}
static int handScore(const Card* c, int n) {
  int sum = 0;
  for (int i = 0; i < n; ++i) sum += cardValue(c[i]);
  return sum % 10;
}
// 8 or 9 on exactly two cards is a "pok"; returns that score, or 0 (never a valid pok score).
static int pokOf(const Card* c) {
  const int s = handScore(c, 2);
  return (s == 8 || s == 9) ? s : 0;
}

// See the multiplier table in the file comment. n is 2 or 3 (the only hand sizes this game deals).
static int multiplierOf(const Card* c, int n) {
  if (n == 2) return (cardRank(c[0]) == cardRank(c[1]) || cardSuit(c[0]) == cardSuit(c[1])) ? 2 : 1;
  const int r0 = cardRank(c[0]), r1 = cardRank(c[1]), r2 = cardRank(c[2]);
  if (r0 == r1 && r1 == r2) return 5;  // ตอง
  int x0 = r0, x1 = r1, x2 = r2, t;    // tiny manual sort (3 items: no stdlib qsort needed)
  if (x1 < x0) { t = x0; x0 = x1; x1 = t; }
  if (x2 < x1) { t = x1; x1 = x2; x2 = t; }
  if (x1 < x0) { t = x0; x0 = x1; x1 = t; }
  if (x1 == x0 + 1 && x2 == x1 + 1) return 3;  // เรียง
  if (r0 >= 10 && r1 >= 10 && r2 >= 10) return 3;  // เซียน (J/Q/K, any combination)
  if (cardSuit(c[0]) == cardSuit(c[1]) && cardSuit(c[1]) == cardSuit(c[2])) return 3;  // สามเด้ง
  return 1;
}

static void shuffleDeck(void) {
  for (int i = 0; i < 52; ++i) deck[i] = (Card)i;
  for (int i = 51; i > 0; --i) {  // Fisher-Yates with the hardware RNG
    const int j = (int)(x4_rnd() % (uint32_t)(i + 1));
    const Card t = deck[i];
    deck[i] = deck[j];
    deck[j] = t;
  }
  deckPos = 0;
}
static Card drawCard(void) { return deck[deckPos++]; }  // a single 52-card deck lasts a whole round

static uint32_t maxBet(void) { return S.chips; }
static void clampBet(void) {
  if (bet > maxBet()) bet = maxBet();
  if (bet == 0) bet = maxBet() < BET_STEP ? maxBet() : BET_STEP;
}

// Credits the winner (wager + wager*multiplier) and updates stats; called once a side has won.
static void finishHand(const Card* winnerCards, int winnerCount) {
  mult = multiplierOf(winnerCards, winnerCount);
  ++S.hands;
  if (outcome == OUT_PLAYER) {
    S.chips += wager + wager * (uint32_t)mult;
    ++S.wins;
  } else {
    ++S.losses;
  }
  dirty = 1;
  state = RESULT;
}

// Immediate resolution when either side has a pok. A pok tie goes to the dealer.
static void resolvePok(void) {
  if (playerPok > dealerPok) outcome = OUT_PLAYER;
  else outcome = OUT_DEALER;  // dealer pok higher, or equal (tie -> dealer)
  if (outcome == OUT_PLAYER) ++S.poks;
  finishHand(outcome == OUT_PLAYER ? player : dealer, 2);
}

// Compares the final (2- or 3-card) hands; a plain tie also goes to the dealer.
static void resolveFinal(void) {
  const int ps = handScore(player, playerCount), ds = handScore(dealer, dealerCount);
  outcome = ps > ds ? OUT_PLAYER : OUT_DEALER;
  finishHand(outcome == OUT_PLAYER ? player : dealer, outcome == OUT_PLAYER ? playerCount : dealerCount);
}

// The dealer rule this implementation uses: draw a third card only on an initial score of 3 or
// less (documented in the file comment), then resolve.
static void dealerPlay(void) {
  if (handScore(dealer, 2) <= 3) dealer[dealerCount++] = drawCard();
  resolveFinal();
}

static void startHand(void) {
  shuffleDeck();
  playerCount = dealerCount = 2;
  player[0] = drawCard();
  dealer[0] = drawCard();
  player[1] = drawCard();
  dealer[1] = drawCard();
  wager = bet;
  S.chips -= bet;
  dirty = 1;
  playerPok = pokOf(player);
  dealerPok = pokOf(dealer);
  state = PLAYING;
  if (playerPok || dealerPok) resolvePok();
}

static void playerDraw(void) {
  if (state != PLAYING || playerCount >= MAX_HAND) return;
  player[playerCount++] = drawCard();
  dealerPlay();
}
static void playerStand(void) {
  if (state != PLAYING) return;
  dealerPlay();
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&S, sizeof(S)) != sizeof(S)) {
    memset(&S, 0, sizeof(S));
    S.chips = 100;
  }
  state = BETTING;
  bet = 0;
  if (S.chips > 0) clampBet();
}

X4_EXPORT(exit) void exit_(void) {
  if (dirty) x4_save(&S, sizeof(S));
}

X4_EXPORT(event) int event(int ev) {
  if (state == BETTING) {
    if (S.chips == 0) {
      if (ev != X4_CONFIRM) return 0;
      S.chips = 100;
      dirty = 1;
      clampBet();
      return 1;
    }
    if (ev == X4_LEFT) {
      bet = bet > BET_STEP ? bet - BET_STEP : (maxBet() < BET_STEP ? maxBet() : BET_STEP);
    } else if (ev == X4_RIGHT) {
      const uint32_t mx = maxBet();
      bet = bet + BET_STEP <= mx ? bet + BET_STEP : mx;
    } else if (ev == X4_CONFIRM) {
      startHand();
    } else {
      return 0;
    }
    return 1;
  }
  if (state == PLAYING) {
    if (ev == X4_CONFIRM) playerDraw();
    else if (ev == X4_RIGHT) playerStand();
    else return 0;
    return 1;
  }
  // RESULT
  if (ev != X4_CONFIRM) return 0;
  state = BETTING;
  clampBet();
  return 1;
}

// Hand-rolled text building: no stdio/snprintf (pulls in ~20 KB of libc) and no malloc. Copied
// from apps/blackjack/main.c.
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

static const char* const RANKS[13] = {"A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};

// A suit pip drawn as a small vector shape (the device fonts have no suit glyphs): spades and
// clubs solid black, hearts and diamonds X4_LIGHT-dithered. Copied from apps/blackjack/main.c.
// suit: 0 spade, 1 heart, 2 diamond, 3 club.
static void drawPip(int x, int y, int size, int suit) {
  const int col = (suit == 1 || suit == 2) ? X4_LIGHT : X4_BLACK;
  if (suit == 0) {
    const int d = size / 2 > 0 ? size / 2 : 1;
    const int h = size / 2 > 0 ? size / 2 : 1;
    for (int r = 0; r <= h; ++r) {
      const int wgt = size * r / h;
      x4_fill(x + size / 2 - wgt / 2, y + r, wgt > 0 ? wgt : 1, 1, col);
    }
    x4_rfill(x, y + h - d / 2, d, d, d / 2, col);
    x4_rfill(x + size - d, y + h - d / 2, d, d, d / 2, col);
    const int stemY = y + h - d / 2 + d;
    x4_fill(x + size / 2 - 1, stemY, 2, size - (h - d / 2 + d), col);
    x4_fill(x + size / 2 - size / 10 - 1, y + size - 3, size / 5 + 2, 3, col);
  } else if (suit == 3) {
    const int d = size * 2 / 3;
    x4_rfill(x + size / 2 - d / 2, y, d, d, d / 2, col);
    x4_rfill(x, y + d / 2, d, d, d / 2, col);
    x4_rfill(x + size - d, y + d / 2, d, d, d / 2, col);
    x4_fill(x + size / 2 - 1, y + d, 2, size - d, col);
  } else if (suit == 1) {
    const int d = size / 2 > 0 ? size / 2 : 1;
    x4_rfill(x, y, d, d, d / 2, col);
    x4_rfill(x + size - d, y, d, d, d / 2, col);
    const int h = size / 2 > 0 ? size / 2 : 1;
    for (int r = 0; r <= h; ++r) {
      const int wgt = size - size * r / h;
      x4_fill(x + size / 2 - wgt / 2, y + d / 2 + r, wgt > 0 ? wgt : 1, 1, col);
    }
  } else {
    const int h = size, half = size / 2 > 0 ? size / 2 : 1;
    for (int r = 0; r <= h; ++r) {
      const int wgt = r <= half ? size * r / half : size * (h - r) / half;
      x4_fill(x + size / 2 - wgt / 2, y + r, wgt > 0 ? wgt : 1, 1, col);
    }
  }
}

#define CARD_W 100
#define CARD_H (CARD_W * 7 / 5)

// Lays out `n` cards centred in a row, fanning (overlapping) once they no longer fit side by
// side. Copied from apps/blackjack/main.c (this game never deals more than 3 cards a side, well
// inside what that layout already handles for a blackjack hand).
static void renderHand(int y, const Card* cards, int n, int hideLast) {
  const int side = 24, innerW = x4_width() - 2 * side, gap = 10;
  if (n <= 0) return;
  const int cw = CARD_W, ch = CARD_H;
  int step = cw + gap;
  if (n > 1) {
    const int fan = (innerW - cw) / (n - 1);
    const int minStep = x4_textw("10", X4_SANS18, X4_BOLD) + 14;
    if (fan < step) step = fan < minStep ? minStep : fan;
  }
  const int overlapping = step < cw + gap;
  const int pip = cw / 3;
  const int bigPip = ch * 2 / 5;
  const int totalW = cw + (n - 1) * step;
  int x = side + (innerW - totalW) / 2;
  if (x < side) x = side;
  for (int i = 0; i < n; ++i, x += step) {
    x4_rfill(x, y, cw, ch, 8, X4_WHITE);
    x4_frame(x, y, cw, ch, 2, X4_BLACK);
    if (hideLast && i == n - 1) {
      x4_rfill(x + 5, y + 5, cw - 10, ch - 10, 5, X4_DARK);
    } else {
      x4_text(x + 5, y + 4, RANKS[cardRank(cards[i])], X4_SANS18, X4_BOLD);
      drawPip(x + cw - pip - 5, y + 6, pip, cardSuit(cards[i]));
      if (!overlapping) drawPip(x + (cw - bigPip) / 2, y + (ch - bigPip) / 2, bigPip, cardSuit(cards[i]));
    }
  }
}

static char line[48];

static void renderBetting(void) {
  const int wd = x4_width(), side = 24, top = x4_top() + 8;
  if (S.chips == 0) {
    x4_textbox(side, (top + x4_bottom()) / 2 - 40, wd - 2 * side, 4,
               th() ? "คุณหมดเงินแล้ว กด Confirm เพื่อรับเงิน 100 ใหม่"
                    : "You're out of chips. Press Confirm for a fresh 100",
               X4_UI12, X4_CENTER);
    x4_hints(0, th() ? "รับเงิน" : "Reset", 0, 0);
    return;
  }
  char* p = put(line, th() ? "เงิน " : "Chips ");
  p = putU(p, S.chips);
  *p = 0;
  x4_text(side, top, line, X4_UI12, X4_BOLD);
  p = put(line, th() ? "เดิมพัน " : "Bet ");
  p = putU(p, bet);
  *p = 0;
  x4_text(wd - side - x4_textw(line, X4_UI12, 0), top, line, X4_UI12, 0);
  p = put(line, th() ? "มือ " : "Hands ");
  p = putU(p, S.hands);
  p = put(p, "  W-L ");
  p = putU(p, S.wins);
  p = put(p, "-");
  p = putU(p, S.losses);
  p = put(p, "  ");
  p = put(p, th() ? "ป๊อก " : "Poks ");
  p = putU(p, S.poks);
  *p = 0;
  x4_text(side, top + 30, line, X4_UI10, 0);
  x4_hints(0, th() ? "แจกไพ่" : "Deal", "-10", "+10");
}

static void renderTable(void) {
  const int wd = x4_width(), side = 24, top = x4_top() + 8, bottom = x4_bottom() - 8;
  const int hideHole = state == PLAYING;
  const int dealerShown = hideHole ? handScore(dealer, 1) : handScore(dealer, dealerCount);
  x4_text(side, top, th() ? "เจ้ามือ" : "Dealer", X4_UI12, X4_BOLD);
  *putU(line, (uint32_t)dealerShown) = 0;
  x4_text(wd - side - x4_textw(line, X4_UI12, 0), top, line, X4_UI12, 0);
  renderHand(top + 28, dealer, dealerCount, hideHole);

  const int midY = (top + bottom) / 2 + 10;
  x4_text(side, midY, th() ? "คุณ" : "You", X4_UI12, X4_BOLD);
  *putU(line, (uint32_t)handScore(player, playerCount)) = 0;
  x4_text(wd - side - x4_textw(line, X4_UI12, 0), midY, line, X4_UI12, 0);
  renderHand(midY + 28, player, playerCount, 0);

  const int msgY = bottom - 56;
  if (state == PLAYING) {
    x4_hints(0, th() ? "จั่ว" : "Draw", 0, th() ? "หยุด" : "Stand");
  } else {  // RESULT
    char* p = line;
    if (outcome == OUT_PLAYER) {
      p = put(p, th() ? "คุณชนะ x" : "You win x");
      p = putU(p, (uint32_t)mult);
      if (playerPok) p = put(p, th() ? " (ป๊อก)" : " (Pok)");
    } else {
      p = put(p, th() ? "เจ้ามือชนะ x" : "Dealer wins x");
      p = putU(p, (uint32_t)mult);
      if (dealerPok) p = put(p, th() ? " (ป๊อก)" : " (Pok)");
    }
    *p = 0;
    x4_text(wd / 2, msgY, line, X4_SANS16, X4_BOLD | X4_CENTER);
    x4_hints(0, th() ? "ต่อ" : "Continue", 0, 0);
  }
}

X4_EXPORT(render) void render(void) {
  x4_title(th() ? "ป๊อกเด้ง" : "Pok Deng");
  if (state == BETTING) renderBetting();
  else renderTable();
}
