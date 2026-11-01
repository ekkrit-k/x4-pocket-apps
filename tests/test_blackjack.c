#include "stub.h"

#include "../apps/blackjack/main.c"

int main(void) {
  stub_app("blackjack");

  // Hand values, including soft and hardened aces.
  int s;
  CHECK(handValue((const Card[]){0, 12}, 2, &s) == 21 && s == 1);         // A + K: soft 21 (blackjack)
  CHECK(handValue((const Card[]){0, 0, 8}, 3, &s) == 21 && s == 1);       // A + A + 9: one ace stays 11
  CHECK(handValue((const Card[]){0, 0, 9, 7}, 4, &s) == 20 && s == 0);    // A + A + 10 + 8: both aces hard
  CHECK(handValue((const Card[]){9, 10, 11}, 3, &s) == 30 && s == 0);     // 10 + J + Q: bust, no aces

  // Dealer stands on soft 17, hits below 17.
  dealerCount = 2;
  dealer[0] = 0;  // Ace
  dealer[1] = 5;  // 6 -> soft 17
  dealerPlay();
  CHECK(dealerCount == 2 && dealerValue == 17);
  dealerCount = 2;
  dealer[0] = 9;   // 10
  dealer[1] = 5;   // 6 -> 16, must hit
  stub_seed = 7;
  shuffleShoe();
  dealerPlay();
  CHECK(dealerCount > 2 && dealerValue >= 17);

  // Shoe: 312 cards, 6 copies of each of the 52.
  stub_seed = 42;
  shuffleShoe();
  CHECK(shoePos == 0);
  int counts[52] = {0};
  for (int i = 0; i < SHOE_CARDS; ++i) {
    CHECK(shoe[i] < 52);
    ++counts[shoe[i]];
  }
  for (int i = 0; i < 52; ++i) CHECK(counts[i] == 6);

  // Payouts: win, lose, push, blackjack.
  memset(&S, 0, sizeof(S));
  playerCount = dealerCount = 2;
  player[0] = 9; player[1] = 9 + 13;   // 10 + 10 = 20
  dealer[0] = 9 + 26; dealer[1] = 7;   // 10 + 8 = 18
  wager = 10;
  resolve();
  CHECK(outcome == R_WIN && S.chips == 20 && S.wins == 1 && S.hands == 1);

  memset(&S, 0, sizeof(S));
  player[0] = 7; player[1] = 7 + 13;   // 18
  dealer[0] = 9; dealer[1] = 9 + 13;   // 20
  wager = 10;
  resolve();
  CHECK(outcome == R_LOSE && S.chips == 0 && S.losses == 1);

  memset(&S, 0, sizeof(S));
  player[0] = 9; player[1] = 8 + 13;     // 10 + 9 = 19
  dealer[0] = 9 + 26; dealer[1] = 8 + 39; // 10 + 9 = 19
  wager = 10;
  resolve();
  CHECK(outcome == R_PUSH && S.chips == 10 && S.pushes == 1);

  memset(&S, 0, sizeof(S));
  player[0] = 0; player[1] = 12;       // A + K = blackjack
  dealer[0] = 7; dealer[1] = 6;        // 8 + 7 = 15
  wager = 10;
  resolve();
  CHECK(outcome == R_BLACKJACK && S.chips == 25 && S.blackjacks == 1 && S.wins == 1);

  // Both blackjack: push.
  memset(&S, 0, sizeof(S));
  player[0] = 0; player[1] = 12;
  dealer[0] = 0 + 13; dealer[1] = 12 + 13;
  wager = 10;
  resolve();
  CHECK(outcome == R_PUSH && S.chips == 10);

  // Double down: forced draw, dealer already settled at 17 (no further hits).
  memset(&S, 0, sizeof(S));
  S.chips = 50;
  state = PLAYING;
  playerCount = 2;
  player[0] = 4; player[1] = 5;  // 5 + 6 = 11
  dealerCount = 2;
  dealer[0] = 9; dealer[1] = 6;  // 10 + 7 = 17, dealer stands
  wager = 10;
  shoe[shoePos] = 8;  // forces a 9: player becomes 20
  CHECK(canDouble() && doubleDown());
  CHECK(doubled && wager == 20 && playerCount == 3 && playerValue == 20);
  CHECK(outcome == R_WIN && S.chips == 50 - 10 /* double stake */ + 40 /* 2x wager */);

  // Double down that busts: no dealer play, straight loss.
  memset(&S, 0, sizeof(S));
  S.chips = 50;
  state = PLAYING;
  playerCount = 2;
  player[0] = 9; player[1] = 7;  // 10 + 8 = 18
  dealerCount = 2;
  dealer[0] = 7; dealer[1] = 6;
  wager = 10;
  shoe[shoePos] = 9 + 13;  // another 10: busts at 28
  CHECK(doubleDown() && playerValue > 21 && outcome == R_LOSE && S.chips == 40);

  // Double down refused with too few chips, or past the first two cards.
  state = PLAYING;
  playerCount = 2;
  wager = 100;
  S.chips = 10;
  CHECK(!canDouble() && !doubleDown());
  S.chips = 100;
  playerCount = 3;
  CHECK(!canDouble() && !doubleDown());

  // A full hand through event(): bet, deal, hit until standing, result, continue.
  memset(&S, 0, sizeof(S));
  S.chips = 100;
  stub_seed = 3;
  init();
  CHECK(state == BETTING && bet == BET_STEP);
  event(X4_RIGHT);
  CHECK(bet == 2 * BET_STEP);
  event(X4_LEFT);
  CHECK(bet == BET_STEP);
  CHECK(event(X4_CONFIRM) == 1);
  CHECK(state == PLAYING || state == RESULT);
  while (state == PLAYING) event(X4_RIGHT);  // stand immediately
  CHECK(state == RESULT);
  CHECK(event(X4_CONFIRM) == 1 && state == BETTING);

  // Reshuffle near 75%: a new hand resets the shoe first.
  shoePos = RESHUFFLE_AT;
  S.chips = 100;
  bet = BET_STEP;
  state = BETTING;
  startHand();
  CHECK(shoePos == 4);

  // Broke: Confirm resets to 100 chips.
  memset(&S, 0, sizeof(S));
  state = BETTING;
  RENDER();
  CHECK(event(X4_LEFT) == 0 && event(X4_CONFIRM) == 1 && S.chips == 100);

  // Save / load round trip.
  S.chips = 77;
  S.hands = 3;
  dirty = 1;
  exit_();
  memset(&S, 0, sizeof(S));
  init();
  CHECK(S.chips == 77 && S.hands == 3);
  RENDER();
  return stub_failures != 0;
}
