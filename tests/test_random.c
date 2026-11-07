#include "stub.h"

#include "../apps/random/main.c"

int main(void) {
  stub_app("random");

  // Coin flip: distribution sanity -- a fair coin lands close to 50/50 over many flips.
  stub_seed = 99;
  int heads = 0, tails = 0;
  const int N = 200000;
  for (int i = 0; i < N; ++i) {
    if (flipCoin() == COIN_HEADS) ++heads; else ++tails;
  }
  CHECK(heads + tails == N);
  double headsPct = 100.0 * heads / N;
  CHECK(headsPct > 47.0 && headsPct < 53.0);

  // Yes/No/Maybe: distribution sanity against the documented 45/45/10 weights.
  stub_seed = 4242;
  int no = 0, yes = 0, maybe = 0;
  for (int i = 0; i < N; ++i) {
    switch (drawYesNo()) {
      case YN_NO: ++no; break;
      case YN_YES: ++yes; break;
      default: ++maybe; break;
    }
  }
  CHECK(no + yes + maybe == N);
  double noPct = 100.0 * no / N, yesPct = 100.0 * yes / N, maybePct = 100.0 * maybe / N;
  CHECK(noPct > 42.0 && noPct < 48.0);
  CHECK(yesPct > 42.0 && yesPct < 48.0);
  CHECK(maybePct > 7.0 && maybePct < 13.0);

  // History: keeps at most the last 10 results, oldest dropped first, newest at the end.
  uint8_t hist[HIST_MAX];
  uint8_t len = 0;
  memset(hist, 0, sizeof(hist));
  for (int i = 0; i < 14; ++i) pushHist(hist, &len, (uint8_t)(i % 2));
  CHECK(len == HIST_MAX);
  for (int i = 0; i < HIST_MAX; ++i) CHECK(hist[i] == (uint8_t)((i + 4) % 2));  // 14 pushes: 4 fell off the front

  // Mode switches wrap both ways and persist.
  memset(&S, 0, sizeof(S));
  init();
  CHECK(S.mode == MODE_COIN);
  CHECK(event(X4_LEFT) == 1 && S.mode == MODE_YESNO);  // wraps backward from 0
  CHECK(event(X4_RIGHT) == 1 && S.mode == MODE_COIN);
  CHECK(event(X4_RIGHT) == 1 && S.mode == MODE_YESNO);

  // Confirm draws in the current mode and updates counts/history; Up/Down are ignored.
  memset(&S, 0, sizeof(S));
  stub_seed = 123;
  init();
  CHECK(event(X4_UP) == 0 && event(X4_DOWN) == 0);
  CHECK(event(X4_CONFIRM) == 1 && lastCoin >= 0);
  CHECK(S.coinHeads + S.coinTails == 1 && S.coinHistLen == 1);
  CHECK(event(X4_LEFT) == 1 && S.mode == MODE_YESNO);
  CHECK(event(X4_CONFIRM) == 1 && lastYN >= 0 && lastYN <= YN_MAYBE);
  CHECK(S.ynHistLen == 1);

  // Render stays within budget in every screen, with and without a result yet drawn.
  memset(&S, 0, sizeof(S));
  init();
  RENDER();
  CHECK(stub_draws < 400);
  event(X4_CONFIRM);
  RENDER();
  CHECK(stub_draws < 400);
  event(X4_LEFT);
  RENDER();
  CHECK(stub_draws < 400);
  event(X4_CONFIRM);
  RENDER();
  CHECK(stub_draws < 400);

  // No file reads: random never touches the SD card.
  CHECK(stub_reads == 0);

  // Save / load round trip.
  memset(&S, 0, sizeof(S));
  S.coinHeads = 3;
  S.coinTails = 2;
  S.mode = MODE_YESNO;
  pushHist(S.ynHist, &S.ynHistLen, YN_MAYBE);
  dirty = 1;
  exit_();
  memset(&S, 0, sizeof(S));
  init();
  CHECK(S.coinHeads == 3 && S.coinTails == 2 && S.mode == MODE_YESNO);
  CHECK(S.ynHistLen == 1 && S.ynHist[0] == YN_MAYBE);

  return stub_failures != 0;
}
