#include "stub.h"

#include "../apps/answers/main.c"

int main(void) {
  stub_app("answers");
  stub_dir = "apps/answers";

  // init() does no x4_read: it only asks the firmware to scan the file (x4_rows), which the
  // firmware answers for free, and shows the calm prompt -- no answer is loaded yet.
  init();
  CHECK(stub_reads == 0);
  CHECK(screen == SCR_PROMPT);
  CHECK(aRows >= 150);

  // TSV parsing: every row has both a non-empty Thai and a non-empty English field.
  for (int i = 0; i < aRows; ++i) {
    aLoad(i);
    CHECK(aCols[A_TH][0] != 0);
    CHECK(aCols[A_EN][0] != 0);
  }

  // Random pick never repeats the answer on screen, and always stays in range.
  int prev = aCurrent;
  for (uint32_t seed = 1; seed <= 3000; ++seed) {
    stub_seed = seed;
    aPickRandom();
    CHECK(aCurrent >= 0 && aCurrent < aRows);
    CHECK(aCurrent != prev);
    prev = aCurrent;
  }

  // Left/Right toggle the language, independent of the prompt/answer screen.
  stub_lang = 0;
  aShowThai = 0;
  CHECK(event(X4_LEFT) == 1 && aShowThai == 1);
  CHECK(event(X4_RIGHT) == 1 && aShowThai == 0);

  // Confirm alternates prompt -> answer -> prompt -> a different answer.
  screen = SCR_PROMPT;
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_ANSWER);
  const int shown = aCurrent;
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_PROMPT);
  CHECK(event(X4_CONFIRM) == 1 && screen == SCR_ANSWER && aCurrent != shown);

  // A render never reads the file itself: the row was already loaded when it was picked.
  const int readsBefore = stub_reads;
  RENDER();
  CHECK(stub_reads == readsBefore);
  CHECK(stub_draws < 400);
  screen = SCR_PROMPT;
  RENDER();
  CHECK(stub_draws < 400);

  // Save / load: the answer on screen when the app exits is excluded from the next pick.
  aCurrent = 5;
  exit_();
  CHECK(S.lastIndex == 5);
  init();
  CHECK(aCurrent == 5 && screen == SCR_PROMPT);  // resumes quietly at the prompt, no answer shown yet
  CHECK(event(X4_CONFIRM) == 1 && aCurrent != 5);  // the first pick after reopening avoids it

  return stub_failures != 0;
}
