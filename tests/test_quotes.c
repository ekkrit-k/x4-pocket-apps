// Shared src/quote_app.h logic, driven once through apps/wisdom/main.c; the other two decks
// (dhamma, bible) are checked against the same compiled logic by pointing stub_dir at them, since
// every quote app looks for the same "quotes.tsv" name in its own folder.
#include "stub.h"

#include "../apps/wisdom/main.c"

static void checkDeck(const char* id, const char* dir) {
  stub_app(id);
  stub_dir = dir;
  init();
  CHECK(qRows >= 60);
  for (int i = 0; i < qRows; ++i) {
    qLoad(i);
    for (int c = 0; c < Q_COLUMNS; ++c) CHECK(qCols[c][0] != 0);
  }
}

int main(void) {
  // All three decks parse with no empty fields and at least 60 entries.
  checkDeck("wisdom", "apps/wisdom");
  checkDeck("dhamma", "apps/dhamma");
  checkDeck("bible", "apps/bible");

  // Random pick never repeats the quote on screen, and always stays in range.
  stub_app("wisdom");
  stub_dir = "apps/wisdom";
  init();
  int prev = qCurrent;
  CHECK(prev >= 0 && prev < qRows);
  for (uint32_t seed = 1; seed <= 3000; ++seed) {
    stub_seed = seed;
    qPickRandom();
    CHECK(qCurrent >= 0 && qCurrent < qRows);
    CHECK(qCurrent != prev);
    prev = qCurrent;
  }

  // Left/Right browse, wrapping at both ends; Confirm toggles language.
  qCurrent = 0;
  qLoad(0);
  stub_lang = 0;
  RENDER();
  CHECK(!qShowThai);
  event(X4_CONFIRM);
  CHECK(qShowThai);
  event(X4_LEFT);
  CHECK(qCurrent == qRows - 1);
  event(X4_RIGHT);
  CHECK(qCurrent == 0);
  char firstEn[Q_MAX_LINE];
  snprintf(firstEn, sizeof(firstEn), "%s", qCols[Q_EN]);  // qCols points into the shared qLine buffer
  event(X4_RIGHT);
  CHECK(qCurrent == 1 && strcmp(qCols[Q_EN], firstEn) != 0);

  // Holding Confirm picks a new random quote, never repeating the one on screen.
  const int before = qCurrent;
  event(X4_CONFIRM_HOLD);
  CHECK(qCurrent != before && qCurrent >= 0 && qCurrent < qRows);

  // Save / load: the index on screen when the app exits is excluded from the next random pick.
  qCurrent = 5;
  exit_();
  CHECK(qSave.lastIndex == 5);
  init();
  CHECK(qCurrent != 5);  // the very first random pick avoids the saved last index

  return stub_failures != 0;
}
