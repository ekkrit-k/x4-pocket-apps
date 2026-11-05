// Book of Answers for the Pocket SDK: think of a question, press Confirm, get a short vague
// answer that fits any question -- inspired by "The Book of Answers", but every line in
// answers.tsv (text_th<TAB>text_en) is original, written for this app (no text from that book).
// A calm prompt sits between answers so each draw starts with a fresh question: Confirm reveals
// an answer (never the same one as last time, even across a restart), Confirm again returns to
// the prompt, and Left/Right toggle Thai/English. Back always exits.
#include <string.h>

#include "x4.h"

#define ANS_FILE "answers.tsv"
#define ANS_MAX_ROWS 220
#define ANS_MAX_LINE 512

enum { A_TH, A_EN, A_COLUMNS };
enum { SCR_PROMPT, SCR_ANSWER };

static uint32_t aRowAt[ANS_MAX_ROWS];  // byte offset of each row in ANS_FILE
static int aRows;
static int aCurrent = -1;  // index of the answer last drawn, -1 before the first one
static int aShowThai;
static int screen;
static char aLine[ANS_MAX_LINE + 1];
static const char* aCols[A_COLUMNS];

static struct {
  int32_t lastIndex;  // the answer shown when the app last exited, -1 if none
} S;
_Static_assert(sizeof(S) == 4, "manifest.json \"save\" must match");

static int th(void) { return x4_lang() == 1; }

static void aIndex(void) {
  aRows = x4_rows(ANS_FILE, aRowAt, ANS_MAX_ROWS);
  if (aRows < 0) aRows = 0;
}

// Reads answer `index` and splits it at the TAB; missing columns are "".
static void aLoad(int index) {
  for (int i = 0; i < A_COLUMNS; ++i) aCols[i] = "";
  if (index < 0 || index >= aRows) return;
  const int got = x4_read(ANS_FILE, (int)aRowAt[index], aLine, ANS_MAX_LINE);
  if (got <= 0) {
    x4_log("answers: bad row");
    return;
  }
  aLine[got] = 0;
  char* end = strchr(aLine, '\n');
  if (end) *end = 0;
  const size_t n = strlen(aLine);
  if (n && aLine[n - 1] == '\r') aLine[n - 1] = 0;
  char* p = memcmp(aLine, "\xEF\xBB\xBF", 3) == 0 ? aLine + 3 : aLine;
  for (int i = 0; i < A_COLUMNS; ++i) {
    aCols[i] = p;
    char* t = i + 1 < A_COLUMNS ? strchr(p, '\t') : 0;
    if (!t) break;
    *t = 0;
    p = t + 1;
  }
}

// A random index in [0, aRows), never `excl` (unless there is only one answer).
static int aRandomIndex(int excl) {
  if (aRows <= 1) return 0;
  int idx = (int)(x4_rnd() % (uint32_t)aRows);
  if (idx == excl) idx = (idx + 1) % aRows;
  return idx;
}

static void aPickRandom(void) {
  aCurrent = aRandomIndex(aCurrent);
  aLoad(aCurrent);
}

X4_EXPORT(init) void init(void) {
  aIndex();
  int32_t last = -1;
  if (x4_load(&S, sizeof(S)) == (int)sizeof(S) && S.lastIndex >= 0 && S.lastIndex < aRows) {
    last = S.lastIndex;
  }
  aShowThai = th();
  aCurrent = last;
  screen = SCR_PROMPT;  // always greets with the calm prompt, never an answer left over
}

X4_EXPORT(exit) void exit_(void) {
  S.lastIndex = aCurrent;
  x4_save(&S, sizeof(S));
}

X4_EXPORT(event) int event(int ev) {
  if (aRows == 0) return 0;
  if (ev == X4_CONFIRM) {
    if (screen == SCR_PROMPT) {
      aPickRandom();
      screen = SCR_ANSWER;
    } else {
      screen = SCR_PROMPT;
    }
  } else if (ev == X4_LEFT || ev == X4_RIGHT) {
    aShowThai = !aShowThai;
  } else {
    return 0;
  }
  return 1;
}

X4_EXPORT(render) void render(void) {
  x4_title(th() ? "หนังสือคำตอบ" : "Book of Answers");
  const int wd = x4_width(), side = 28, top = x4_top(), bottom = x4_bottom();
  if (aRows == 0) {
    x4_textbox(side, (top + bottom) / 2 - 40, wd - 2 * side, 6,
               th() ? "ยังไม่มีไฟล์ answers.tsv ในโฟลเดอร์แอปนี้" : "No answers.tsv in this app's folder",
               X4_UI12, X4_CENTER);
    x4_hints(0, 0, 0, 0);
    return;
  }
  const char* langHint = aShowThai ? "English" : "ไทย";
  if (screen == SCR_PROMPT) {
    x4_textbox(side, (top + bottom) / 2 - 30, wd - 2 * side, 4,
               th() ? "ตั้งคำถามในใจ แล้วกด Confirm" : "Think of a question, then press Confirm", X4_UI12,
               X4_CENTER);
    x4_hints(0, th() ? "เปิดคำตอบ" : "Reveal", langHint, langHint);
  } else {
    const char* text = aShowThai ? aCols[A_TH] : aCols[A_EN];
    const int innerW = wd - 2 * side, maxLines = 6, lh = x4_lineh(X4_SANS18);
    const int y = top + (bottom - top - maxLines * lh) / 2;
    x4_textbox(side, y, innerW, maxLines, text, X4_SANS18, X4_CENTER);
    x4_text(wd / 2, bottom - x4_lineh(X4_UI10), th() ? "กด Confirm เพื่อถามใหม่" : "Press Confirm to ask again",
            X4_UI10, X4_CENTER);
    x4_hints(0, th() ? "ถามใหม่" : "Ask again", langHint, langHint);
  }
}
