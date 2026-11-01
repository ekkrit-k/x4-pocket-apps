// Chanting (บทสวดมนต์) for the Pocket SDK. chants.tsv lists the chants, in
// order: file<TAB>title_th<TAB>title_en. Each chant is its own .tsv, one row
// per verse line: pali_in_thai_script<TAB>thai_meaning. Confirm toggles the
// meanings, the arrows turn pages and holding Confirm goes back to the chant
// list. The last chant, page and meanings setting are saved on change.
//
// x4_textbox is a drawing call (only valid inside render()), so pagination,
// which measures wrapped line counts with it, is computed lazily on the
// first render() of the open chant, never in init() or event(). No stdio:
// on wasm32-wasi it pulls in ~20 KB of libc (buffers and a malloc arena)
// that the device can't spare, so strings are copied by hand.
#include <string.h>

#include "x4.h"

#define LIST "chants.tsv"
#define MAX_CHANTS 16
#define NAME_LEN 32
#define TITLE_LEN 64
#define MAX_LINE 1024
#define MAX_VERSES 64
#define MAX_PAGES MAX_VERSES
#define WRAP_CAP 64  // generous upper bound on wrapped lines for a measuring pass
#define SIDE 24
#define PALI_FONT X4_SANS18
#define META_FONT X4_UI12

static struct {
  uint32_t hash;     // FNV-1a of the open chant's file name, 0 = none saved
  uint32_t page;
  uint32_t meaning;  // 0/1: show the Thai meanings
} prog;
_Static_assert(sizeof(prog) == 12, "manifest.json \"save\" must match");

static char chantFile[MAX_CHANTS][NAME_LEN];
static char titleTh[MAX_CHANTS][TITLE_LEN];
static char titleEn[MAX_CHANTS][TITLE_LEN];
static int chantCount;
static uint32_t listOff[MAX_CHANTS];  // static, not a loadList() local: keeps stack frames small

static uint32_t rowAt[MAX_VERSES];
static int verses;
static uint32_t pageStart[MAX_PAGES + 1];  // pageStart[pages] == verses (sentinel)
static int pages;
static int pagesValid;      // 0: pageStart/pages are stale for the open chant + showMeaning
static int remapByVerse;    // how render() should pick `page` once it relayouts
static uint32_t resumeTopVerse;

static int reading, sel, first, chant, page, showMeaning, dirty;
static char lineBuf[MAX_LINE + 1];
static const char* pali = "";
static const char* meaning = "";

static int th(void) { return x4_lang() == 1; }

static uint32_t nameHash(const char* s) {
  uint32_t h = 2166136261u;
  for (; *s; ++s) h = (h ^ (uint8_t)*s) * 16777619u;
  return h;
}

// Bounded copy, no snprintf (see the file header).
static void copyStr(char* dst, int cap, const char* src) {
  int n = 0;
  while (src[n] && n < cap - 1) ++n;
  memcpy(dst, src, (size_t)n);
  dst[n] = 0;
}

static void chomp(char* s) {
  char* nl = strchr(s, '\n');
  if (nl) *nl = 0;
  size_t n = strlen(s);
  if (n && s[n - 1] == '\r') s[n - 1] = 0;
}

// Reads chants.tsv: file<TAB>title_th<TAB>title_en per row. Cheap (a handful
// of rows, no chant content touched), so this runs eagerly in init().
static void loadList(void) {
  chantCount = 0;
  const int n = x4_rows(LIST, listOff, MAX_CHANTS);
  if (n < 0) return;
  for (int i = 0; i < n && i < MAX_CHANTS; ++i) {
    const int got = x4_read(LIST, (int)listOff[i], lineBuf, MAX_LINE);
    if (got <= 0) continue;
    lineBuf[got] = 0;
    chomp(lineBuf);
    char* file = lineBuf;
    char* t1 = strchr(file, '\t');
    if (!t1) continue;
    *t1 = 0;
    char* t2 = strchr(t1 + 1, '\t');
    if (!t2) continue;
    *t2 = 0;
    char* end = strchr(t2 + 1, '\t');  // a fourth column is ignored
    if (end) *end = 0;
    copyStr(chantFile[chantCount], NAME_LEN, file);
    copyStr(titleTh[chantCount], TITLE_LEN, t1 + 1);
    copyStr(titleEn[chantCount], TITLE_LEN, t2 + 1);
    ++chantCount;
  }
}

// x4_rows (unlike x4_textbox) has no only-inside-render restriction, so the
// open chant can be indexed as soon as it is chosen.
static void indexChant(const char* file) {
  verses = x4_rows(file, rowAt, MAX_VERSES);
  if (verses < 0) verses = 0;
}

// Reads verse `i` of the open chant into pali/meaning (into lineBuf).
static void loadVerse(int i) {
  pali = meaning = "";
  const int got = x4_read(chantFile[chant], (int)rowAt[i], lineBuf, MAX_LINE);
  if (got <= 0) return;
  lineBuf[got] = 0;
  chomp(lineBuf);
  char* tab = strchr(lineBuf, '\t');
  if (!tab) return;
  *tab = 0;
  char* end = strchr(tab + 1, '\t');  // a third column is ignored
  if (end) *end = 0;
  pali = lineBuf;
  meaning = tab + 1;
}

// How tall verse `i` is, with or without its meaning; a measuring pass with
// x4_textbox drawn far above the screen (clipped) just counts the lines.
// Only called from layoutPages(), which only runs inside render().
static int rowHeight(int i, int wantMeaning) {
  loadVerse(i);
  const int w = x4_width() - 2 * SIDE;
  int paliLines = x4_textbox(SIDE, -10000, w, WRAP_CAP, pali, PALI_FONT, X4_BOLD);
  if (paliLines < 1) paliLines = 1;
  int h = paliLines * x4_lineh(PALI_FONT);
  if (wantMeaning && *meaning) {
    int metaLines = x4_textbox(SIDE, -10000, w, WRAP_CAP, meaning, META_FONT, 0);
    if (metaLines < 1) metaLines = 1;
    h += 6 + metaLines * x4_lineh(META_FONT);
  }
  return h + 18;  // gap before the next verse
}

// Fills pageStart[0..pages]: each verse lands on exactly one page, filled
// until the next verse would not fit between x4_top() and x4_bottom().
// Calls x4_textbox (via rowHeight), so only ever called from render().
static void layoutPages(void) {
  pages = 0;
  if (verses <= 0) {
    pageStart[0] = 0;
    return;
  }
  int y = x4_top() + 12, pageFirst = 0;
  for (int i = 0; i < verses; ++i) {
    const int h = rowHeight(i, showMeaning);
    if (i > pageFirst && y + h > x4_bottom() && pages + 1 < MAX_PAGES) {
      pageStart[pages++] = (uint32_t)pageFirst;
      pageFirst = i;
      y = x4_top() + 12;
    }
    y += h;
  }
  pageStart[pages++] = (uint32_t)pageFirst;
  pageStart[pages] = (uint32_t)verses;
}

// If pageStart/pages are stale (a chant was just opened, resumed or the
// meanings were toggled), recomputes them and picks `page`. Must only be
// called from render() (layoutPages() draws nothing but still calls the
// drawing-only x4_textbox to measure).
static void ensurePages(void) {
  if (pagesValid || verses == 0) return;
  layoutPages();
  if (pages <= 0) {
    page = 0;
  } else if (remapByVerse) {
    int p = 0;
    for (int i = 0; i < pages; ++i) {
      if (pageStart[i] > resumeTopVerse) break;
      p = i;
    }
    page = p;
  } else {
    if (page >= pages) page = pages - 1;
    if (page < 0) page = 0;
  }
  remapByVerse = 0;
  pagesValid = 1;
  prog.page = (uint32_t)page;
  dirty = 1;
}

static void openChant(int i) {
  chant = i;
  sel = i;
  indexChant(chantFile[i]);
  page = 0;
  pagesValid = 0;
  remapByVerse = 0;
  reading = 1;
  prog.hash = nameHash(chantFile[i]);
  prog.page = 0;
  prog.meaning = (uint32_t)showMeaning;
  dirty = 1;
}

X4_EXPORT(init) void init(void) {
  if (x4_load(&prog, sizeof(prog)) != sizeof(prog)) {
    memset(&prog, 0, sizeof(prog));
    prog.meaning = 1;  // default: show meanings
  }
  showMeaning = prog.meaning != 0;
  loadList();
  reading = 0;
  sel = 0;
  chant = -1;
  if (prog.hash != 0) {
    for (int i = 0; i < chantCount; ++i) {
      if (nameHash(chantFile[i]) == prog.hash) {
        chant = i;
        sel = i;
        break;
      }
    }
  }
  if (chant >= 0) {
    indexChant(chantFile[chant]);  // x4_rows only: safe outside render()
    page = (int)prog.page;         // tentative; render() clamps once paginated
    pagesValid = 0;
    remapByVerse = 0;
    reading = 1;
  }
}

X4_EXPORT(exit) void exit_(void) {
  if (dirty) x4_save(&prog, sizeof(prog));
}

X4_EXPORT(event) int event(int ev) {
  if (!reading) {
    if (chantCount == 0) return 0;
    if (ev == X4_CONFIRM) {
      openChant(sel);
      return 1;
    }
    if (ev == X4_UP || ev == X4_LEFT) {
      sel = (sel + chantCount - 1) % chantCount;
      return 1;
    }
    if (ev == X4_DOWN || ev == X4_RIGHT) {
      sel = (sel + 1) % chantCount;
      return 1;
    }
    return 0;
  }
  if (ev == X4_CONFIRM_HOLD) {
    reading = 0;
    sel = chant;
    return 1;
  }
  if (verses == 0) return 0;
  if (ev == X4_CONFIRM) {
    // pageStart is valid here: the firmware always renders after an event()
    // that returns 1, so any earlier state change already settled it.
    resumeTopVerse = pagesValid ? pageStart[page] : 0;
    remapByVerse = 1;
    showMeaning = !showMeaning;
    pagesValid = 0;
    prog.meaning = (uint32_t)showMeaning;
    dirty = 1;
    return 1;
  }
  if (!pagesValid) return 0;  // mid-relayout; wait for the next render()
  if (ev == X4_DOWN || ev == X4_RIGHT) {
    if (page + 1 >= pages) return 0;
    ++page;
    prog.page = (uint32_t)page;
    dirty = 1;
    return 1;
  }
  if (ev == X4_UP || ev == X4_LEFT) {
    if (page <= 0) return 0;
    --page;
    prog.page = (uint32_t)page;
    dirty = 1;
    return 1;
  }
  return 0;
}

static void fmtPos(char* out, int a, int b) {
  char d[12];
  int n;
  for (int k = 0; k < 2; ++k) {
    unsigned u = (unsigned)(k ? b : a);
    n = 0;
    do d[n++] = (char)('0' + u % 10); while ((u /= 10) > 0);
    while (n) *out++ = d[--n];
    if (!k) {
      memcpy(out, " / ", 3);
      out += 3;
    }
  }
  *out = 0;
}

static void renderList(void) {
  const int t = th(), wd = x4_width();
  x4_title(t ? "บทสวดมนต์" : "Chanting");
  if (chantCount == 0) {
    x4_textbox(SIDE, (x4_top() + x4_bottom()) / 2 - 60, wd - 2 * SIDE, 6,
               t ? "ยังไม่มีบทสวด คัดลอกไฟล์ chants.tsv และบทสวด .tsv ไปที่ /apps/chanting"
                 : "No chants. Copy chants.tsv and the chant .tsv files to /apps/chanting",
               X4_UI12, X4_CENTER);
    x4_hints(0, 0, 0, 0);
    return;
  }
  const int rowH = 52, gap = 6, lh = x4_lineh(X4_UI12), top = x4_top() + 8;
  int visible = (x4_bottom() - top) / (rowH + gap);
  if (visible < 1) visible = 1;
  if (sel < first) first = sel;
  if (sel >= first + visible) first = sel - visible + 1;
  for (int i = first; i < chantCount && i < first + visible; ++i) {
    const int y = top + (i - first) * (rowH + gap);
    if (i == sel) x4_rfill(SIDE, y, wd - 2 * SIDE, rowH, 12, X4_BLACK);
    x4_textbox(SIDE + 16, y + (rowH - lh) / 2, wd - 2 * SIDE - 32, 1, t ? titleTh[i] : titleEn[i], X4_UI12,
               i == sel ? X4_INVERT : 0);
  }
  x4_hints(0, t ? "เปิด" : "Open", "<", ">");
}

static void renderReading(void) {
  const int t = th(), wd = x4_width(), innerW = wd - 2 * SIDE;
  x4_title(t ? titleTh[chant] : titleEn[chant]);
  const int top = x4_top(), bottom = x4_bottom();
  if (verses == 0) {
    x4_text(wd / 2, (top + bottom) / 2, t ? "ไม่มีบทสวดในไฟล์นี้" : "No verses in this chant", X4_UI12, X4_CENTER);
    x4_hints(0, 0, 0, 0);
    return;
  }
  ensurePages();

  char pos[32];
  fmtPos(pos, page + 1, pages);
  x4_text(wd - SIDE - x4_textw(pos, X4_UI10, 0), top, pos, X4_UI10, 0);

  int y = top + 12;
  const uint32_t end = pageStart[page + 1];
  for (uint32_t i = pageStart[page]; i < end; ++i) {
    loadVerse((int)i);
    const int paliLines = x4_textbox(SIDE, y, innerW, WRAP_CAP, pali, PALI_FONT, X4_BOLD);
    y += (paliLines > 0 ? paliLines : 1) * x4_lineh(PALI_FONT);
    if (showMeaning && *meaning) {
      y += 6;
      const int metaLines = x4_textbox(SIDE, y, innerW, WRAP_CAP, meaning, META_FONT, 0);
      y += (metaLines > 0 ? metaLines : 1) * x4_lineh(META_FONT);
    }
    y += 18;
  }
  x4_hints(0, showMeaning ? (t ? "ซ่อนความหมาย" : "Hide meaning") : (t ? "ความหมาย" : "Meaning"),
           page > 0 ? "<" : 0, page + 1 < pages ? ">" : 0);
}

X4_EXPORT(render) void render(void) {
  if (reading) {
    renderReading();
  } else {
    renderList();
  }
}
