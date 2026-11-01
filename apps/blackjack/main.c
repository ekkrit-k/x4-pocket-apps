// Blackjack for the Pocket SDK. A 6-deck shoe (312 cards), reshuffled once it is about 75% spent.
// Dealer stands on soft 17; blackjack pays 3:2. Betting: Left/Right change the bet, Confirm deals.
// In a hand: Confirm hits, Right stands, Up doubles down (double only on the first two cards, and
// only with enough chips left). Bankroll and stats are saved on exit; broke, Confirm gives a fresh
// 100 chips. Back always exits.
#include <string.h>

#include "x4.h"

#define SHOE_CARDS (52 * 6)  // 6 decks
#define RESHUFFLE_AT (SHOE_CARDS * 3 / 4)
#define MAX_HAND 16
#define BET_STEP 10

typedef uint8_t Card;  // 0..51: rank = card % 13 (0=A .. 9=10, 10=J, 11=Q, 12=K), suit = card / 13

enum { BETTING, PLAYING, RESULT };
enum { R_LOSE, R_WIN, R_PUSH, R_BLACKJACK };

static struct {
  uint32_t chips, hands, wins, losses, pushes, blackjacks;
} S;
_Static_assert(sizeof(S) == 24, "manifest.json \"save\" must match");

static Card shoe[SHOE_CARDS];
static int shoePos;

static int state, dirty;
static uint32_t bet, wager;
static Card player[MAX_HAND], dealer[MAX_HAND];
static int playerCount, dealerCount, playerValue, dealerValue, doubled, outcome;

static int th(void) { return x4_lang() == 1; }
static int cardRank(Card c) { return c % 13; }
static int cardSuit(Card c) { return c / 13; }
static int cardValue(Card c) {
  const int r = cardRank(c);
  return r == 0 ? 11 : r >= 9 ? 10 : r + 1;
}

// Best total for `cards[0..n)`, reducing aces from 11 to 1 to avoid busting; *soft is whether an
// ace is still counted as 11.
static int handValue(const Card* cards, int n, int* soft) {
  int sum = 0, aces = 0;
  for (int i = 0; i < n; ++i) {
    sum += cardValue(cards[i]);
    aces += cardRank(cards[i]) == 0;
  }
  while (sum > 21 && aces > 0) {
    sum -= 10;
    --aces;
  }
  *soft = aces > 0 && sum <= 21;
  return sum;
}

static void shuffleShoe(void) {
  int c = 0;
  for (int d = 0; d < 6; ++d)
    for (int i = 0; i < 52; ++i) shoe[c++] = (Card)i;
  for (int i = SHOE_CARDS - 1; i > 0; --i) {
    const int j = (int)(x4_rnd() % (uint32_t)(i + 1));
    const Card t = shoe[i];
    shoe[i] = shoe[j];
    shoe[j] = t;
  }
  shoePos = 0;
}

static Card drawCard(void) {
  if (shoePos >= SHOE_CARDS) shuffleShoe();
  return shoe[shoePos++];
}

static uint32_t maxBet(void) { return S.chips; }

static void clampBet(void) {
  if (bet > maxBet()) bet = maxBet();
  if (bet == 0) bet = maxBet() < BET_STEP ? maxBet() : BET_STEP;
}

static void resolve(void) {
  int s;
  playerValue = handValue(player, playerCount, &s);
  dealerValue = handValue(dealer, dealerCount, &s);
  const int pBust = playerValue > 21, dBust = dealerValue > 21;
  const int pBJ = playerCount == 2 && playerValue == 21, dBJ = dealerCount == 2 && dealerValue == 21;
  ++S.hands;
  if (pBust) {
    outcome = R_LOSE;
    ++S.losses;
  } else if (pBJ && dBJ) {
    outcome = R_PUSH;
    S.chips += wager;
    ++S.pushes;
  } else if (pBJ) {
    outcome = R_BLACKJACK;
    S.chips += wager + wager * 3 / 2;
    ++S.wins;
    ++S.blackjacks;
  } else if (dBJ || (!dBust && dealerValue > playerValue)) {
    outcome = R_LOSE;
    ++S.losses;
  } else if (dBust || playerValue > dealerValue) {
    outcome = R_WIN;
    S.chips += wager * 2;
    ++S.wins;
  } else {
    outcome = R_PUSH;
    S.chips += wager;
    ++S.pushes;
  }
  dirty = 1;
  state = RESULT;
}

// Hits while under 17 (stands on soft 17, as on hard 17: this table never hits at 17+).
static void dealerPlay(void) {
  int s;
  dealerValue = handValue(dealer, dealerCount, &s);
  while (dealerValue < 17 && dealerCount < MAX_HAND) {
    dealer[dealerCount++] = drawCard();
    dealerValue = handValue(dealer, dealerCount, &s);
  }
}

static void startHand(void) {
  if (shoePos >= RESHUFFLE_AT) shuffleShoe();
  playerCount = dealerCount = 0;
  player[playerCount++] = drawCard();
  dealer[dealerCount++] = drawCard();
  player[playerCount++] = drawCard();
  dealer[dealerCount++] = drawCard();
  wager = bet;
  S.chips -= bet;
  doubled = 0;
  dirty = 1;
  int s;
  playerValue = handValue(player, playerCount, &s);
  const int pBJ = playerValue == 21, dBJ = handValue(dealer, dealerCount, &s) == 21;
  state = PLAYING;
  if (pBJ || dBJ) resolve();
}

static void hit(void) {
  if (state != PLAYING || playerCount >= MAX_HAND) return;
  player[playerCount++] = drawCard();
  int s;
  playerValue = handValue(player, playerCount, &s);
  dirty = 1;
  if (playerValue > 21) resolve();
}

static void stand(void) {
  if (state != PLAYING) return;
  dealerPlay();
  resolve();
}

static int canDouble(void) { return state == PLAYING && playerCount == 2 && S.chips >= wager; }

static int doubleDown(void) {
  if (!canDouble()) return 0;
  S.chips -= wager;
  wager *= 2;
  doubled = 1;
  player[playerCount++] = drawCard();
  int s;
  playerValue = handValue(player, playerCount, &s);
  dirty = 1;
  if (playerValue > 21) {
    resolve();
  } else {
    dealerPlay();
    resolve();
  }
  return 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&S, sizeof(S)) != sizeof(S)) {
    memset(&S, 0, sizeof(S));
    S.chips = 100;
  }
  shuffleShoe();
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
    if (ev == X4_CONFIRM) hit();
    else if (ev == X4_RIGHT) stand();
    else if (ev == X4_UP) return doubleDown();
    else return 0;
    return 1;
  }
  // RESULT
  if (ev != X4_CONFIRM) return 0;
  state = BETTING;
  clampBet();
  return 1;
}

// Hand-rolled text building (no stdio/snprintf: wasm32-wasi's libc pulls in ~20 KB of stdio and
// malloc for that, more than this app's whole code). `put`/`putU` append and return the new end;
// the caller null-terminates. All scratch buffers below are static: the firmware gives each app
// only a 4 KB wasm stack.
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

// A suit pip drawn as a small vector shape, since the device fonts have no ♠♥♦♣ glyphs (they drew
// as replacement boxes): spades and clubs solid black, hearts and diamonds X4_LIGHT-dithered, the
// "red" this 1-bit e-ink screen allows. suit: 0 spade, 1 heart, 2 diamond, 3 club.
static void drawPip(int x, int y, int size, int suit) {
  const int col = (suit == 1 || suit == 2) ? X4_LIGHT : X4_BLACK;
  if (suit == 0) {  // spade: an upside-down heart (point-up triangle into two lobes) and a
                     // small flared stem, so it is not just a bare triangle (reads as an arrow)
    const int d = size / 2 > 0 ? size / 2 : 1;
    const int h = size / 2 > 0 ? size / 2 : 1;
    for (int r = 0; r <= h; ++r) {  // triangle: a point at the top, widening toward the lobes
      const int wgt = size * r / h;
      x4_fill(x + size / 2 - wgt / 2, y + r, wgt > 0 ? wgt : 1, 1, col);
    }
    x4_rfill(x, y + h - d / 2, d, d, d / 2, col);            // left lobe
    x4_rfill(x + size - d, y + h - d / 2, d, d, d / 2, col);  // right lobe
    const int stemY = y + h - d / 2 + d;
    x4_fill(x + size / 2 - 1, stemY, 2, size - (h - d / 2 + d), col);
    x4_fill(x + size / 2 - size / 10 - 1, y + size - 3, size / 5 + 2, 3, col);  // flared tip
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

#define CARD_W 100  // ~2x a thumbnail card; CARD_H keeps the same 5:7 ratio the small cards used
#define CARD_H (CARD_W * 7 / 5)

// Lays out `n` cards at CARD_W x CARD_H, centred in a row; hideLast draws the last one face down.
// A shown card has its rank top-left and its suit pip top-right, like a real card's corner, plus
// a big centred pip on the face when the cards are not overlapping. Past a hand of 4 the cards no
// longer all fit side by side, so they fan (overlap) right-to-left, each new one drawn on top but
// never covering the rank corner of the one before it.
static void renderHand(int y, const Card* cards, int n, int hideLast) {
  const int side = 24, innerW = x4_width() - 2 * side, gap = 10;
  if (n <= 0) return;
  const int cw = CARD_W, ch = CARD_H;
  int step = cw + gap;
  if (n > 1) {
    const int fan = (innerW - cw) / (n - 1);
    // Must stay wide enough to clear the rank corner (text + a small gap) of the card underneath.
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
  p = put(p, "  W-L-P ");
  p = putU(p, S.wins);
  p = put(p, "-");
  p = putU(p, S.losses);
  p = put(p, "-");
  p = putU(p, S.pushes);
  *p = 0;
  x4_text(side, top + 30, line, X4_UI10, 0);
  x4_hints(0, th() ? "แจกไพ่" : "Deal", "-10", "+10");
}

static void renderTable(void) {
  const int wd = x4_width(), side = 24, top = x4_top() + 8, bottom = x4_bottom() - 8;
  const int hideHole = state == PLAYING;
  int s;
  const int dealerShown = hideHole ? handValue(dealer, 1, &s) : handValue(dealer, dealerCount, &s);
  x4_text(side, top, th() ? "เจ้ามือ" : "Dealer", X4_UI12, X4_BOLD);
  *putU(line, (uint32_t)dealerShown) = 0;
  x4_text(wd - side - x4_textw(line, X4_UI12, 0), top, line, X4_UI12, 0);
  renderHand(top + 28, dealer, dealerCount, hideHole);

  const int midY = (top + bottom) / 2 + 10;
  x4_text(side, midY, th() ? "คุณ" : "You", X4_UI12, X4_BOLD);
  *putU(line, (uint32_t)playerValue) = 0;
  x4_text(wd - side - x4_textw(line, X4_UI12, 0), midY, line, X4_UI12, 0);
  renderHand(midY + 28, player, playerCount, 0);

  const int msgY = bottom - 56;
  if (state == PLAYING) {
    if (canDouble())
      x4_text(wd / 2, msgY, th() ? "Up = เพิ่มเท่าตัว" : "Up = Double down", X4_UI10, X4_CENTER);
    x4_hints(0, th() ? "จั่ว" : "Hit", 0, th() ? "หยุด" : "Stand");
  } else {  // RESULT
    static const char* const EN[4] = {"Dealer wins", "You win!", "Push", "Blackjack!"};
    static const char* const TH_[4] = {"เจ้ามือชนะ", "คุณชนะ!", "เสมอ", "แบล็กแจ็ก!"};
    x4_text(wd / 2, msgY, th() ? TH_[outcome] : EN[outcome], X4_SANS16, X4_BOLD | X4_CENTER);
    x4_hints(0, th() ? "ต่อ" : "Continue", 0, 0);
  }
}

X4_EXPORT(render) void render(void) {
  x4_title(th() ? "แบล็กแจ็ก" : "Blackjack");
  if (state == BETTING) renderBetting();
  else renderTable();
}
