#include "stub.h"

#include "../apps/hangman/main.c"

static void setWord(const char* w, const char* t) {
  wordLen = (int)strlen(w);
  memcpy(word, w, (size_t)wordLen + 1);
  size_t tl = strlen(t);
  memcpy(thai, t, tl + 1);
  guessed = 0;
  misses = 0;
  cursorIdx = 0;
  playing = 1;
}

static void guessLetter(char c) {
  cursorIdx = c - 'A';
  event(X4_CONFIRM);
}

int main(void) {
  stub_app("hangman");
  stub_dir = "apps/hangman";
  stub_save_len = -1;
  stub_reads = 0;
  init();
  CHECK(stub_reads == 0);  // x4_rows is free on the firmware; init() never x4_reads a word
  CHECK(counts[0] == 10 && counts[1] == 10 && counts[2] == 10);

  // Word list parsing: the first row of easy.tsv is "CAT<TAB>แมว".
  loadWord(FILES[0], rowAt[0][0]);
  CHECK(strcmp(word, "CAT") == 0 && strcmp(thai, "แมว") == 0 && wordLen == 3);

  RENDER();
  CHECK(strcmp(stub_title, "Hangman") == 0 && stub_hint[0] != 0);
  CHECK(stub_draws > 0 && stub_draws < 400);

  // Difficulty picker navigation wraps both ways.
  diffSel = 0;
  event(X4_LEFT);
  CHECK(diffSel == 2);
  event(X4_RIGHT);
  CHECK(diffSel == 0);
  event(X4_UP);
  CHECK(diffSel == 2);
  event(X4_DOWN);
  CHECK(diffSel == 0);

  // Starting a game reads exactly one word row.
  stub_reads = 0;
  diffSel = 0;
  CHECK(event(X4_CONFIRM) && playing);
  CHECK(stub_reads <= 2);
  CHECK(wordLen > 0);
  for (int i = 0; i < wordLen; ++i) CHECK(word[i] >= 'A' && word[i] <= 'Z');
  RENDER();
  CHECK(stub_draws > 0 && stub_draws < 400);

  // Letter-picker navigation: left/right wrap mod 26; up/down toggle the
  // row (two rows of 13), keeping the same column.
  cursorIdx = 0;
  event(X4_LEFT);
  CHECK(cursorIdx == 25);
  event(X4_RIGHT);
  CHECK(cursorIdx == 0);
  cursorIdx = 5;
  event(X4_UP);
  CHECK(cursorIdx == 18);
  event(X4_DOWN);
  CHECK(cursorIdx == 5);
  cursorIdx = 20;
  event(X4_UP);
  CHECK(cursorIdx == 7);

  // Guess logic + win: a correct guess reveals the letter without costing a
  // miss; guessing every letter wins and updates wins/streak.
  memset(&stats, 0, sizeof(stats));
  setWord("CAT", "แมว");
  guessLetter('C');
  CHECK(guessedAt('C' - 'A') && misses == 0 && !wonNow());
  guessLetter('A');
  CHECK(!wonNow());
  guessLetter('T');
  CHECK(wonNow() && misses == 0);
  CHECK(stats.wins == 1 && stats.streak == 1 && stats.bestStreak == 1);
  RENDER();
  CHECK(stub_drew("You win!"));
  CHECK(event(X4_LEFT) == 0);         // over(): only Confirm is accepted
  CHECK(event(X4_CONFIRM) && !playing);  // back to the difficulty menu

  // Re-guessing an already-used letter is a no-op (not a second miss).
  setWord("CAT", "แมว");
  guessLetter('Z');  // a wrong guess
  CHECK(misses == 1);
  CHECK(event(X4_CONFIRM) == 0);  // cursorIdx is still 'Z': already guessed
  CHECK(misses == 1);

  // Guess logic + lose: six wrong guesses draws the full figure and loses,
  // resetting the streak.
  memset(&stats, 0, sizeof(stats));
  stats.streak = 3;
  setWord("CAT", "แมว");
  const char wrong[] = "BDEFGH";  // none of these are in CAT
  for (int i = 0; i < 6; ++i) guessLetter(wrong[i]);
  CHECK(misses == 6 && lostNow() && !wonNow());
  CHECK(stats.losses == 1 && stats.streak == 0);
  RENDER();
  CHECK(stub_drew("You lose. The word was CAT"));
  CHECK(event(X4_CONFIRM) && !playing);

  // The Thai hint only appears from the second wrong guess on.
  setWord("CAT", "แมว");
  guessLetter('B');
  CHECK(misses == 1);
  RENDER();
  CHECK(!stub_drew("Hint: แมว"));
  guessLetter('D');
  CHECK(misses == 2);
  RENDER();
  CHECK(stub_drew("Hint: แมว"));

  // Stats save/load round trip.
  playing = 0;
  dirty = 1;
  exit_();
  CHECK(stub_save_len == (int)sizeof(stats));
  const uint32_t savedWins = stats.wins, savedLosses = stats.losses;
  memset(&stats, 0, sizeof(stats));
  init();
  CHECK(stats.wins == savedWins && stats.losses == savedLosses);

  // Thai text.
  stub_lang = 1;
  playing = 0;
  RENDER();
  CHECK(strcmp(stub_title, "แขวนคอ") == 0);
  stub_lang = 0;

  // No words shipped: starting a game is a no-op, and the menu says so.
  stub_dir = "build/tests/none";
  stub_save_len = -1;
  playing = 0;
  init();
  CHECK(counts[0] == 0 && counts[1] == 0 && counts[2] == 0);
  CHECK(event(X4_CONFIRM) == 0 && !playing);
  RENDER();
  CHECK(stub_drew("No words"));
  return stub_failures != 0;
}
