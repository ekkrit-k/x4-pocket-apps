// Shared logic for the quote-of-the-day apps (wisdom, dhamma, bible): one random quote from
// quotes.tsv (text_th<TAB>text_en<TAB>source) in the app's own folder. Confirm toggles Thai and
// English, Left/Right browse to the previous/next quote, holding Confirm picks a new random one
// (never repeating the quote on screen) and Back always exits. Not an app itself: a main.c
// including this defines QUOTE_FILE / QUOTE_TITLE_EN / QUOTE_TITLE_TH first.
//
// This file is outside apps/ on purpose so scripts/build.sh's default apps/*/ glob and
// scripts/pack.py's per-app packing never try to treat it as one.
#pragma once
#include <string.h>

#include "x4.h"

#ifndef QUOTE_FILE
#error "define QUOTE_FILE, QUOTE_TITLE_EN and QUOTE_TITLE_TH before including quote_app.h"
#endif

#define Q_MAX_ROWS 200
#define Q_MAX_LINE 1024

enum { Q_TH, Q_EN, Q_SRC, Q_COLUMNS };

static uint32_t qRowAt[Q_MAX_ROWS];  // byte offset of each quote row in QUOTE_FILE
static int qRows;
static int qCurrent;  // index of the quote on screen, -1 before the first load
static int qShowThai;
static char qLine[Q_MAX_LINE + 1];
static const char* qCols[Q_COLUMNS];

static struct {
  int32_t lastIndex;  // the quote shown when the app last exited, -1 if none
} qSave;
_Static_assert(sizeof(qSave) == 4, "manifest.json \"save\" must match");

static int qTh(void) { return x4_lang() == 1; }

static void qIndex(void) {
  qRows = x4_rows(QUOTE_FILE, qRowAt, Q_MAX_ROWS);
  if (qRows < 0) qRows = 0;
}

// Reads quote `index` and splits it at TABs; missing columns are "".
static void qLoad(int index) {
  for (int i = 0; i < Q_COLUMNS; ++i) qCols[i] = "";
  if (index < 0 || index >= qRows) return;
  const int got = x4_read(QUOTE_FILE, (int)qRowAt[index], qLine, Q_MAX_LINE);
  if (got <= 0) {
    x4_log("quote_app: bad row");
    return;
  }
  qLine[got] = 0;
  char* end = strchr(qLine, '\n');
  if (end) *end = 0;
  const size_t n = strlen(qLine);
  if (n && qLine[n - 1] == '\r') qLine[n - 1] = 0;
  char* p = memcmp(qLine, "\xEF\xBB\xBF", 3) == 0 ? qLine + 3 : qLine;
  for (int i = 0; i < Q_COLUMNS; ++i) {
    qCols[i] = p;
    char* t = i + 1 < Q_COLUMNS ? strchr(p, '\t') : 0;
    if (!t) break;
    *t = 0;
    p = t + 1;
  }
}

// A random index in [0, qRows), never `excl` (unless there is only one quote).
static int qRandomIndex(int excl) {
  if (qRows <= 1) return 0;
  int idx = (int)(x4_rnd() % (uint32_t)qRows);
  if (idx == excl) idx = (idx + 1) % qRows;
  return idx;
}

static void qPickRandom(void) {
  qCurrent = qRandomIndex(qCurrent);
  qLoad(qCurrent);
}

X4_EXPORT(init) void init(void) {
  qIndex();
  int32_t last = -1;
  if (x4_load(&qSave, sizeof(qSave)) == (int)sizeof(qSave) && qSave.lastIndex >= 0 &&
      qSave.lastIndex < qRows) {
    last = qSave.lastIndex;
  }
  qShowThai = qTh();
  qCurrent = last;
  if (qRows > 0) qPickRandom();
}

X4_EXPORT(exit) void exit_(void) {
  qSave.lastIndex = qCurrent;
  x4_save(&qSave, sizeof(qSave));
}

X4_EXPORT(event) int event(int ev) {
  if (qRows == 0) return 0;
  if (ev == X4_CONFIRM_HOLD) {
    qPickRandom();
  } else if (ev == X4_CONFIRM) {
    qShowThai = !qShowThai;
  } else if (ev == X4_LEFT || ev == X4_RIGHT) {
    qCurrent = (qCurrent + qRows + (ev == X4_RIGHT ? 1 : -1)) % qRows;
    qLoad(qCurrent);
  } else {
    return 0;
  }
  return 1;
}

X4_EXPORT(render) void render(void) {
  const int t = qTh();
  x4_title(t ? QUOTE_TITLE_TH : QUOTE_TITLE_EN);
  const int wd = x4_width(), side = 24, top = x4_top() + 12, bottom = x4_bottom() - 8;
  if (qRows == 0) {
    x4_textbox(side, (top + bottom) / 2 - 40, wd - 2 * side, 6,
               t ? "ยังไม่มีไฟล์ quotes.tsv ในโฟลเดอร์แอปนี้" : "No quotes.tsv in this app's folder",
               X4_UI12, X4_CENTER);
    x4_hints(0, 0, 0, 0);
    return;
  }
  const int innerW = wd - 2 * side;
  const char* text = qShowThai ? qCols[Q_TH] : qCols[Q_EN];
  const int quoteLines = 7, lh = x4_lineh(X4_SANS18);
  int y = top + (bottom - top - quoteLines * lh) / 3;
  y += lh * x4_textbox(side, y, innerW, quoteLines, text, X4_SANS18, 0);
  y += 16;
  x4_rfill(side, y, innerW, 4, 2, X4_LIGHT);
  y += 16;
  x4_textbox(side, y, innerW, 2, qCols[Q_SRC], X4_UI12, X4_BOLD);
  x4_text(wd / 2, bottom - x4_lineh(X4_UI10),
          t ? "กด Confirm ค้างเพื่อสุ่มใหม่" : "Hold Confirm for a new random quote", X4_UI10, X4_CENTER);
  x4_hints(0, qShowThai ? "English" : "ไทย", "<", ">");  // the language Confirm switches to
}
