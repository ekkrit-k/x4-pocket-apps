#include "stub.h"

#include "../apps/pokdeng/main.c"

int main(void) {
  stub_app("pokdeng");

  // Scores: A=1, 2-9 face, 10/J/Q/K=0; sum mod 10.
  CHECK(handScore((const Card[]){0, 8 + 13}, 2) == 0);             // A(1) + 9(9) = 10 -> 0
  CHECK(handScore((const Card[]){12, 8 + 13}, 2) == 9);            // K(0) + 9(9) = 9 -> pok 9
  CHECK(handScore((const Card[]){8, 8 + 13}, 2) == 8);             // 9(9) + 9(9) = 18 -> pok 8
  CHECK(handScore((const Card[]){9, 10 + 13, 11 + 26}, 3) == 0);   // 10 + J + Q = 0+0+0 = 0

  // pokOf: only a two-card 8 or 9 counts.
  CHECK(pokOf((const Card[]){12, 8 + 13}) == 9);
  CHECK(pokOf((const Card[]){8, 8 + 13}) == 8);
  CHECK(pokOf((const Card[]){0, 0 + 13}) == 0);  // A + A = 2, not a pok

  // Every multiplier.
  CHECK(multiplierOf((const Card[]){5, 5 + 13}, 2) == 2);              // pair, different suits
  CHECK(multiplierOf((const Card[]){5, 7}, 2) == 2);                   // same suit, different rank
  CHECK(multiplierOf((const Card[]){5, 7 + 13}, 2) == 1);               // neither
  CHECK(multiplierOf((const Card[]){3, 3 + 13, 3 + 26}, 3) == 5);       // ตอง: three of a kind
  CHECK(multiplierOf((const Card[]){4, 5 + 13, 6 + 26}, 3) == 3);       // เรียง: 5,6,7 consecutive, mixed suits/colours
  CHECK(multiplierOf((const Card[]){10, 11 + 13, 12 + 26}, 3) == 3);    // เซียน: J, Q, K (mixed suits, not consecutive-suited)
  CHECK(multiplierOf((const Card[]){0, 2, 5}, 3) == 3);                 // สามเด้ง: three cards, one suit, no other pattern
  CHECK(multiplierOf((const Card[]){0, 4 + 13, 8 + 26}, 3) == 1);       // A, 5, 9: no pattern at all
  // ตอง beats a same-suit coincidence: three 7s that also happen to share a suit is still 5x, not 3x.
  CHECK(multiplierOf((const Card[]){6, 6, 6}, 3) == 5);

  // Pok rules: higher pok wins; a pok tie goes to the dealer; a lone pok wins outright.
  memset(&S, 0, sizeof(S));
  playerCount = dealerCount = 2;
  player[0] = 8; player[1] = 8 + 13;        // player pok 8 (9+9)
  dealer[0] = 12; dealer[1] = 8 + 26;       // dealer pok 9 (K+9)
  wager = 10;
  playerPok = pokOf(player);
  dealerPok = pokOf(dealer);
  resolvePok();
  CHECK(outcome == OUT_DEALER && S.chips == 0 && S.losses == 1);

  memset(&S, 0, sizeof(S));
  player[0] = 8; player[1] = 8 + 13;   // pok 8
  dealer[0] = 8 + 26; dealer[1] = 8 + 39;  // pok 8 too: a tie goes to the dealer
  wager = 10;
  playerPok = pokOf(player);
  dealerPok = pokOf(dealer);
  resolvePok();
  CHECK(outcome == OUT_DEALER && S.losses == 1);

  memset(&S, 0, sizeof(S));
  player[0] = 12; player[1] = 8 + 13;  // pok 9, a pair/suit multiplier doesn't apply (K + 9 share neither)
  dealer[0] = 0; dealer[1] = 1 + 13;   // A + 2 = 3, no pok
  wager = 10;
  playerPok = pokOf(player);
  dealerPok = pokOf(dealer);
  resolvePok();
  CHECK(outcome == OUT_PLAYER && S.chips == 10 + 10 * 1 && S.wins == 1 && S.poks == 1);

  memset(&S, 0, sizeof(S));
  player[0] = 0; player[1] = 1 + 13;   // no pok
  dealer[0] = 8 + 26; dealer[1] = 8 + 39;  // pok 8
  wager = 10;
  playerPok = pokOf(player);
  dealerPok = pokOf(dealer);
  resolvePok();
  CHECK(outcome == OUT_DEALER && S.losses == 1);

  // Dealer rule: draws a third card only when its own first two score 3 or less.
  memset(&S, 0, sizeof(S));
  S.chips = 100;
  dealerCount = 2;
  dealer[0] = 0; dealer[1] = 1;  // A(1) + 2(2) = 3 -> must draw
  playerCount = 2;
  player[0] = 4; player[1] = 5 + 13;  // irrelevant to the dealer rule itself
  stub_seed = 9;
  shuffleDeck();
  wager = 10;
  dealerPlay();
  CHECK(dealerCount == 3);

  memset(&S, 0, sizeof(S));
  S.chips = 100;
  dealerCount = 2;
  dealer[0] = 2; dealer[1] = 1;  // 3(3) + 2(2) = 5 -> stands pat
  playerCount = 2;
  player[0] = 4; player[1] = 5 + 13;
  stub_seed = 9;
  shuffleDeck();
  wager = 10;
  dealerPlay();
  CHECK(dealerCount == 2);

  // Full round-trip through event(): bet, deal, draw-or-stand, result, continue. Try several
  // seeds so both the immediate-pok branch and the player-decision branch get exercised.
  for (uint32_t seed = 1; seed <= 30; ++seed) {
    memset(&S, 0, sizeof(S));
    S.chips = 100;
    stub_seed = seed;
    init();
    CHECK(state == BETTING && bet == BET_STEP);
    CHECK(event(X4_CONFIRM) == 1);
    CHECK(state == PLAYING || state == RESULT);
    while (state == PLAYING) event(X4_RIGHT);  // stand immediately if still deciding
    CHECK(state == RESULT);
    RENDER();
    CHECK(stub_draws < 400);
    CHECK(event(X4_CONFIRM) == 1 && state == BETTING);
  }

  // A hand where the player draws a third card.
  memset(&S, 0, sizeof(S));
  S.chips = 100;
  stub_seed = 5;
  init();
  event(X4_CONFIRM);  // deal
  if (state == PLAYING) {
    CHECK(event(X4_CONFIRM) == 1);  // draw a third card
    CHECK(playerCount == 3);
    CHECK(state == RESULT);
  }

  // init() does no x4_read/x4_fsize calls (no data files at all).
  CHECK(stub_reads == 0);

  // Broke: Confirm resets to 100 chips.
  memset(&S, 0, sizeof(S));
  state = BETTING;
  RENDER();
  CHECK(event(X4_LEFT) == 0 && event(X4_CONFIRM) == 1 && S.chips == 100);

  // Save / load round trip.
  S.chips = 55;
  S.hands = 4;
  S.poks = 2;
  dirty = 1;
  exit_();
  memset(&S, 0, sizeof(S));
  init();
  CHECK(S.chips == 55 && S.hands == 4 && S.poks == 2);

  return stub_failures != 0;
}
