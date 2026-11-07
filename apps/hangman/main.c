// Hangman for the Pocket SDK. The opening screen picks a difficulty (word
// length: easy.tsv/medium.tsv/hard.tsv are separate word pools, so no row
// ever needs reading just to measure a word's length); Confirm starts a
// game with a random word from that pool. The arrows move a cursor over a
// 26-letter keyboard (two rows of 13; up/down swap rows, left/right wrap
// along the alphabet); Confirm guesses the letter under the cursor, and an
// already-guessed letter is greyed out and ignored. Six wrong guesses draws
// the full gallows figure and loses; guessing every letter wins. The word's
// Thai meaning is kept hidden until the second wrong guess, then shown as a
// hint for the rest of that round (documented design choice -- showing it
// immediately would make every round trivial, and withholding it forever
// would make the hard pool needlessly punishing). Wins/losses/streak are
// saved on exit. No Thai-guessing mode: consonant-only guessing with
// pre-shown vowels/tone marks needs its own keyboard, scoring and hint
// rules to be correct, which did not fit this app's time budget, so it is
// skipped rather than shipped half-right.
//
// easy.tsv/medium.tsv/hard.tsv: WORD<TAB>thai meaning, one word per line,
// WORD uppercase A-Z only.
#include <string.h>

#include "x4.h"

#define MAX_PER_FILE 16
#define WORD_MAX 12
#define THAI_MAX 64
#define MAX_MISS 6
#define HINT_AFTER 2

static const char* const FILES[3] = {"easy.tsv", "medium.tsv", "hard.tsv"};
static const char* const NAME_EN[3] = {"Easy", "Medium", "Hard"};
static const char* const NAME_TH[3] = {"ง่าย", "กลาง", "ยาก"};

static uint32_t rowAt[3][MAX_PER_FILE];  // byte offset of each word row, per difficulty file
static int counts[3];

static struct {
  uint32_t wins, losses, streak, bestStreak;
} stats;
_Static_assert(sizeof(stats) == 16, "manifest.json \"save\" must match");

static int playing, diffSel, dirty;
static int curDiff;
static char word[WORD_MAX], thai[THAI_MAX];
static int wordLen;
static uint32_t guessed;  // bit (c - 'A') set once c has been guessed
static int misses, cursorIdx;

static int th(void) { return x4_lang() == 1; }
static int guessedAt(int i) { return (guessed >> i) & 1u; }

static int wonNow(void) {
  for (int i = 0; i < wordLen; ++i)
    if (!guessedAt(word[i] - 'A')) return 0;
  return wordLen > 0;
}
static int lostNow(void) { return misses >= MAX_MISS; }
static int over(void) { return wonNow() || lostNow(); }

// Reads one "WORD<TAB>thai" row from `file` at `offset` into word[]/thai[].
static void loadWord(const char* file, uint32_t offset) {
  static char buf[192];
  word[0] = 0;
  thai[0] = 0;
  wordLen = 0;
  const int got = x4_read(file, (int)offset, buf, sizeof(buf) - 1);
  if (got <= 0) return;
  buf[got] = 0;
  char* nl = strchr(buf, '\n');
  if (nl) *nl = 0;
  size_t n = strlen(buf);
  if (n && buf[n - 1] == '\r') { buf[n - 1] = 0; --n; }
  char* tab = strchr(buf, '\t');
  if (!tab) return;
  size_t wl = (size_t)(tab - buf);
  if (wl >= WORD_MAX) wl = WORD_MAX - 1;
  memcpy(word, buf, wl);
  word[wl] = 0;
  wordLen = (int)wl;
  const char* t = tab + 1;
  size_t tl = strlen(t);
  if (tl >= THAI_MAX) tl = THAI_MAX - 1;
  memcpy(thai, t, tl);
  thai[tl] = 0;
}

// The firmware scans each file for x4_rows (free); the word itself is
// fetched lazily, one x4_read, only when a game actually starts.
static void indexWords(void) {
  for (int d = 0; d < 3; ++d) {
    counts[d] = x4_rows(FILES[d], rowAt[d], MAX_PER_FILE);
    if (counts[d] < 0) counts[d] = 0;
  }
}

static void newGame(int diff) {
  if (diff < 0 || diff > 2 || counts[diff] <= 0) return;
  const int idx = (int)(x4_rnd() % (uint32_t)counts[diff]);
  loadWord(FILES[diff], rowAt[diff][idx]);
  if (!wordLen) return;
  curDiff = diff;
  guessed = 0;
  misses = 0;
  cursorIdx = 0;
  playing = 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&stats, sizeof(stats)) != sizeof(stats)) memset(&stats, 0, sizeof(stats));
  indexWords();
}

X4_EXPORT(exit) void exit_(void) {
  if (dirty) x4_save(&stats, sizeof(stats));
}

X4_EXPORT(event) int event(int ev) {
  if (!playing) {
    if (ev == X4_CONFIRM) {
      newGame(diffSel);
      return playing;
    }
    if (ev == X4_UP || ev == X4_LEFT) diffSel = (diffSel + 2) % 3;
    else if (ev == X4_DOWN || ev == X4_RIGHT) diffSel = (diffSel + 1) % 3;
    else return 0;
    return 1;
  }
  if (over()) {
    if (ev != X4_CONFIRM) return 0;
    playing = 0;
    return 1;
  }
  if (ev == X4_LEFT) {
    cursorIdx = (cursorIdx + 25) % 26;
    return 1;
  }
  if (ev == X4_RIGHT) {
    cursorIdx = (cursorIdx + 1) % 26;
    return 1;
  }
  if (ev == X4_UP || ev == X4_DOWN) {
    cursorIdx = (cursorIdx + 13) % 26;  // two rows of 13: this swaps row, keeps column
    return 1;
  }
  if (ev == X4_CONFIRM) {
    if (guessedAt(cursorIdx)) return 0;  // already used: no-op
    guessed |= 1u << cursorIdx;
    const char c = (char)('A' + cursorIdx);
    int hit = 0;
    for (int i = 0; i < wordLen; ++i) hit |= word[i] == c;
    dirty = 1;
    if (!hit) {
      ++misses;
      if (misses >= MAX_MISS) {
        ++stats.losses;
        stats.streak = 0;
      }
    } else if (wonNow()) {
      ++stats.wins;
      ++stats.streak;
      if (stats.streak > stats.bestStreak) stats.bestStreak = stats.streak;
    }
    return 1;
  }
  return 0;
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

// The gallows and the progressively-added stick figure: always the frame
// (base, pole, beam, rope), then one more body part per miss up to
// MAX_MISS. Every part is a line or a small square frame, so the whole
// drawing is a fixed, small number of calls regardless of state.
static void drawGallows(int gx, int gy) {
  const int baseY = gy + 130, poleX = gx + 16, beamY = gy, ropeBottom = gy + 22;
  x4_line(gx, baseY, gx + 90, baseY, 3, X4_BLACK);
  x4_line(poleX, baseY, poleX, beamY, 3, X4_BLACK);
  x4_line(poleX, beamY, gx + 78, beamY, 3, X4_BLACK);
  x4_line(gx + 78, beamY, gx + 78, ropeBottom, 2, X4_BLACK);
  const int cx = gx + 78;
  if (misses >= 1) x4_frame(cx - 11, ropeBottom, 22, 22, 2, X4_BLACK);          // head
  if (misses >= 2) x4_line(cx, ropeBottom + 22, cx, ropeBottom + 62, 3, X4_BLACK);  // body
  if (misses >= 3) x4_line(cx, ropeBottom + 30, cx - 20, ropeBottom + 48, 2, X4_BLACK);  // left arm
  if (misses >= 4) x4_line(cx, ropeBottom + 30, cx + 20, ropeBottom + 48, 2, X4_BLACK);  // right arm
  if (misses >= 5) x4_line(cx, ropeBottom + 62, cx - 18, ropeBottom + 88, 2, X4_BLACK);  // left leg
  if (misses >= 6) x4_line(cx, ropeBottom + 62, cx + 18, ropeBottom + 88, 2, X4_BLACK);  // right leg
}

static void renderMenu(void) {
  const int t = th(), wd = x4_width(), side = 24;
  x4_title(t ? "แขวนคอ" : "Hangman");
  const int rowH = 52, gap = 8, lh = x4_lineh(X4_UI12), top = x4_top() + 16;
  for (int i = 0; i < 3; ++i) {
    const int y = top + i * (rowH + gap), on = i == diffSel;
    const int flags = on ? X4_INVERT : 0;
    if (on) x4_rfill(side, y, wd - 2 * side, rowH, 12, X4_BLACK);
    const char* label = t ? NAME_TH[i] : NAME_EN[i];
    x4_text(side + 16, y + (rowH - lh) / 2, label, X4_UI12, flags);
    if (counts[i] == 0) {
      const char* none = t ? "ไม่มีคำ" : "No words";
      x4_text(wd - side - 16 - x4_textw(none, X4_UI10, 0), y + (rowH - x4_lineh(X4_UI10)) / 2, none, X4_UI10, flags);
    }
  }
  char line[64];
  char* p = put(line, t ? "ชนะ " : "Wins ");
  p = putU(p, stats.wins);
  p = put(p, t ? "  แพ้ " : "  Losses ");
  p = putU(p, stats.losses);
  p = put(p, t ? "  ต่อเนื่อง " : "  Streak ");
  p = putU(p, stats.streak);
  *p = 0;
  x4_text(wd / 2, top + 3 * (rowH + gap) + 10, line, X4_UI10, X4_CENTER);
  x4_hints(0, t ? "เริ่ม" : "Start", "<", ">");
}

static void renderGame(void) {
  const int t = th(), wd = x4_width(), side = 16;
  x4_title(t ? NAME_TH[curDiff] : NAME_EN[curDiff]);
  const int top = x4_top();
  drawGallows(side, top);

  const int wordY = top + 170, innerW = wd - 2 * side;
  const int step = wordLen > 0 ? innerW / wordLen : innerW;
  char letter[2] = {0, 0};
  for (int i = 0; i < wordLen; ++i) {
    const int x = side + i * step + step / 2;
    letter[0] = guessedAt(word[i] - 'A') ? word[i] : '_';
    x4_text(x, wordY, letter, X4_SANS18, X4_BOLD | X4_CENTER);
  }

  const int hintY = wordY + x4_lineh(X4_SANS18) + 8;
  if (over()) {
    const char* msg = wonNow() ? (t ? "ชนะ!" : "You win!") : (t ? "แพ้แล้ว คำคือ " : "You lose. The word was ");
    char line[WORD_MAX + 40];
    char* p = put(line, msg);
    if (!wonNow()) p = put(p, word);
    *p = 0;
    x4_text(wd / 2, hintY, line, X4_UI12, X4_BOLD | X4_CENTER);
    x4_text(wd / 2, hintY + 26, thai, X4_UI10, X4_CENTER);
    x4_refresh(X4_HALF);
    x4_hints(0, t ? "ต่อ" : "Continue", 0, 0);
    return;
  }
  if (misses >= HINT_AFTER) {
    char hint[THAI_MAX + 16];
    char* p = put(hint, t ? "คำใบ้: " : "Hint: ");
    p = put(p, thai);
    *p = 0;
    x4_textbox(side, hintY, innerW, 2, hint, X4_UI10, X4_CENTER);
  }

  // The 26-letter keyboard: two rows of 13, cursor drawn last so it stays
  // visible over a greyed (already-guessed) cell.
  const int cellW = innerW / 13, cellH = 40, kbTop = x4_bottom() - 2 * cellH - 6;
  for (int i = 0; i < 26; ++i) {
    const int col = i % 13, row = i / 13;
    const int x = side + col * cellW, y = kbTop + row * cellH;
    if (guessedAt(i)) x4_rfill(x + 2, y + 2, cellW - 4, cellH - 4, 4, X4_LIGHT);
    char c[2] = {(char)('A' + i), 0};
    x4_text(x + cellW / 2, y + (cellH - x4_lineh(X4_UI12)) / 2, c, X4_UI12, X4_CENTER);
  }
  {
    const int col = cursorIdx % 13, row = cursorIdx / 13;
    x4_frame(side + col * cellW + 1, kbTop + row * cellH + 1, cellW - 2, cellH - 2, 3, X4_BLACK);
  }
  x4_hints(0, t ? "เดา" : "Guess", "<", ">");
}

X4_EXPORT(render) void render(void) {
  if (playing) {
    renderGame();
  } else {
    renderMenu();
  }
}
