#include "stub.h"

#include "../apps/slots/main.c"

int main(void) {
  stub_app("slots");

  // The reel strip has the documented counts and sums to STRIP_LEN.
  int counts[SYM_COUNT] = {0};
  for (int i = 0; i < STRIP_LEN; ++i) {
    CHECK(STRIP[i] < SYM_COUNT);
    ++counts[STRIP[i]];
  }
  CHECK(counts[SYM_CHERRY] == 6 && counts[SYM_LEMON] == 12 && counts[SYM_BELL] == 8 && counts[SYM_STAR] == 4 &&
        counts[SYM_BAR] == 3 && counts[SYM_DIAMOND] == 1 && counts[SYM_SEVEN] == 1);

  // Payouts: three of a kind, two cherries, one cherry, nothing.
  CHECK(payout(SYM_SEVEN, SYM_SEVEN, SYM_SEVEN, 10) == 10 * MULT3[SYM_SEVEN]);
  CHECK(payout(SYM_BAR, SYM_BAR, SYM_BAR, 10) == 10 * MULT3[SYM_BAR]);
  CHECK(payout(SYM_LEMON, SYM_LEMON, SYM_LEMON, 10) == 10 * MULT3[SYM_LEMON]);
  CHECK(payout(SYM_CHERRY, SYM_CHERRY, SYM_LEMON, 10) == 10 * MULT_CHERRY2);
  CHECK(payout(SYM_LEMON, SYM_CHERRY, SYM_CHERRY, 10) == 10 * MULT_CHERRY2);
  CHECK(payout(SYM_CHERRY, SYM_LEMON, SYM_BELL, 10) == 10 * MULT_CHERRY1);
  CHECK(payout(SYM_LEMON, SYM_BELL, SYM_STAR, 10) == 0);
  CHECK(payout(SYM_LEMON, SYM_BELL, SYM_LEMON, 10) == 0);  // not 3-of-a-kind, no cherries

  // RTP simulation: many spins with a fixed RNG seed, same bet every time; the long-run return
  // must land inside the 90-97% target documented at the top of apps/slots/main.c (true RTP there
  // is computed at 94.0%).
  memset(&S, 0, sizeof(S));
  S.credits = 1000000000u;
  stub_seed = 12345;
  const uint32_t bet = 10;
  uint64_t totalBet = 0, totalWin = 0;
  const int SPINS = 400000;
  for (int i = 0; i < SPINS; ++i) {
    totalWin += spin(bet);
    totalBet += bet;
  }
  const double rtp = 100.0 * (double)totalWin / (double)totalBet;
  CHECK(rtp >= 90.0 && rtp <= 97.0);
  CHECK(S.spins == (uint32_t)SPINS);

  // Betting: level is clamped so its bet never exceeds the current credits.
  S.credits = 25;
  level = 5;
  clampLevel();
  CHECK(level == 2 && betAmount(level) <= S.credits);
  S.credits = 0;
  level = 3;
  clampLevel();
  CHECK(level == 3);  // broke: left alone, the broke screen takes over instead

  // A spin through event(): bet changes, a spin settles, credits move by bet - win.
  memset(&S, 0, sizeof(S));
  S.credits = 100;
  stub_seed = 7;
  init();
  CHECK(screen == SCR_MAIN && level == 1 && lastBet == 0);
  CHECK(event(X4_RIGHT) == 1 && level == 2);
  CHECK(event(X4_LEFT) == 1 && level == 1);
  const uint32_t before = S.credits;
  CHECK(event(X4_CONFIRM) == 1);
  CHECK(lastBet == betAmount(1));
  CHECK(S.credits == before - lastBet + lastWin);
  RENDER();
  CHECK(stub_draws < 400);

  // Paytable screen toggles with Up, and stays within the render budget too.
  CHECK(event(X4_UP) == 1 && screen == SCR_PAYTABLE);
  RENDER();
  CHECK(stub_draws < 400);
  CHECK(event(X4_UP) == 1 && screen == SCR_MAIN);

  // Broke: Confirm resets to 100 credits.
  memset(&S, 0, sizeof(S));
  screen = SCR_MAIN;
  RENDER();
  CHECK(stub_draws < 400);
  CHECK(event(X4_LEFT) == 0 && event(X4_CONFIRM) == 1 && S.credits == RESET_CREDITS);

  // No file reads anywhere: slots never touches the SD card.
  CHECK(stub_reads == 0);

  // Save / load round trip.
  S.credits = 77;
  S.spins = 5;
  S.biggest_win = 40;
  dirty = 1;
  exit_();
  memset(&S, 0, sizeof(S));
  init();
  CHECK(S.credits == 77 && S.spins == 5 && S.biggest_win == 40);

  return stub_failures != 0;
}
