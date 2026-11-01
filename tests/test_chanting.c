#include "stub.h"

#include "../apps/chanting/main.c"

static void write(const char* path, const char* text) {
  FILE* f = fopen(path, "wb");
  fputs(text, f);
  fclose(f);
}

// Every row of `file` must have both a non-empty Pali field and a non-empty
// Thai meaning.
static void checkNoEmptyFields(const char* file) {
  indexChant(file);
  CHECK(verses > 0);
  for (int i = 0; i < verses; ++i) {
    loadVerse(i);
    CHECK(*pali != 0);
    CHECK(*meaning != 0);
  }
}

// Recomputes pageStart for the currently-indexed chant (with `showMeaning`
// as given) and checks: every verse is covered by exactly one page, pages
// are contiguous and increasing, and a page's content fits between
// x4_top() and x4_bottom() unless it holds only the one oversized verse
// that forced it onto a page by itself.
static void checkPagination(int wantMeaning) {
  showMeaning = wantMeaning;
  layoutPages();
  CHECK(pages > 0);
  CHECK(pageStart[0] == 0 && pageStart[pages] == (uint32_t)verses);
  for (int p = 0; p < pages; ++p) {
    CHECK(pageStart[p] < pageStart[p + 1]);
    int y = x4_top() + 12;
    for (uint32_t i = pageStart[p]; i < pageStart[p + 1]; ++i) y += rowHeight((int)i, showMeaning);
    const int single = pageStart[p + 1] - pageStart[p] == 1;
    CHECK(single || y <= x4_bottom());
  }
}

int main(void) {
  stub_app("chanting");
  stub_dir = "apps/chanting";

  // The shipped chant list, in order, with both titles present.
  init();
  CHECK(chantCount == 8);
  static const char* const files[8] = {"ratanattaya.tsv", "namotassa.tsv",   "tisarana.tsv", "itipiso.tsv",
                                        "karaniya.tsv",    "jinapanjara.tsv", "metta.tsv",    "kruadnam.tsv"};
  for (int i = 0; i < 8; ++i) {
    CHECK(strcmp(chantFile[i], files[i]) == 0);
    CHECK(titleTh[i][0] != 0 && titleEn[i][0] != 0);
  }

  // Every shipped chant: no empty fields, and its pagination covers every
  // verse exactly once without overflowing a page, with meanings shown or not.
  for (int i = 0; i < 8; ++i) {
    chant = i;  // loadVerse() reads chantFile[chant]
    checkNoEmptyFields(chantFile[i]);
    checkPagination(1);
    checkPagination(0);
  }

  // karaniya.tsv (20 verses) spans multiple pages with meanings shown.
  chant = 4;
  CHECK(strcmp(chantFile[chant], "karaniya.tsv") == 0);
  checkNoEmptyFields(chantFile[chant]);
  checkPagination(1);
  CHECK(pages > 1);

  // Navigation from the list: Confirm opens at page 0; pagination is only
  // computed on the next render() (x4_textbox is a drawing call), and
  // Down/Right advance, Up/Left go back, neither end wrapping.
  sel = 4;
  event(X4_CONFIRM);
  CHECK(reading && chant == 4 && page == 0);
  CHECK(!pagesValid && event(X4_DOWN) == 0);  // nothing moves before the first render()
  RENDER();
  CHECK(pagesValid && showMeaning && pages > 1);
  CHECK(event(X4_UP) == 0 && event(X4_LEFT) == 0 && page == 0);
  int steps = 0;
  while (event(X4_DOWN)) ++steps;
  CHECK(page == pages - 1 && steps == pages - 1);
  while (event(X4_UP)) {
  }
  CHECK(page == 0);

  // Confirm toggles the meanings (relayout deferred to the next render()) and
  // keeps roughly the same verse on screen.
  page = 1;
  const uint32_t topBefore = pageStart[page];
  event(X4_CONFIRM);
  CHECK(!showMeaning && !pagesValid);
  RENDER();
  CHECK(pagesValid && pageStart[page] <= topBefore);
  const int pagesNoMeaning = pages;
  event(X4_CONFIRM);
  CHECK(showMeaning && !pagesValid);
  RENDER();
  CHECK(pages > pagesNoMeaning);  // taller rows with meanings shown -> more pages

  // Hold Confirm goes back to the list with the chant as the cursor.
  event(X4_CONFIRM_HOLD);
  CHECK(!reading && sel == 4);

  // Save on exit, resume on the next init: chant, page and the meanings flag.
  event(X4_CONFIRM);  // reopen karaniya at page 0, meanings on
  CHECK(reading && page == 0);
  event(X4_CONFIRM);  // meanings off -> fewer, larger pages
  CHECK(!showMeaning);
  RENDER();  // establishes the meanings-off pagination before navigating
  while (event(X4_RIGHT)) {
  }
  const int lastPage = page;
  exit_();
  CHECK(stub_saves >= 1);
  init();
  CHECK(reading && chant == 4 && page == lastPage && !showMeaning);
  event(X4_CONFIRM_HOLD);
  CHECK(!reading);

  // List navigation wraps.
  sel = 0;
  event(X4_UP);
  CHECK(sel == 7);
  event(X4_DOWN);
  CHECK(sel == 0);

  // Rendering: the right title and language.
  stub_lang = 0;
  RENDER();
  CHECK(strcmp(stub_title, "Chanting") == 0);
  sel = 4;
  event(X4_CONFIRM);
  RENDER();
  CHECK(strcmp(stub_title, "Karaniya Metta Sutta") == 0);
  stub_lang = 1;
  RENDER();
  CHECK(strcmp(stub_title, "กรณียเมตตสูตร") == 0);
  event(X4_CONFIRM_HOLD);

  // Malformed rows: comments, blanks, a line without a TAB, BOM and CRLF,
  // and a fourth column is ignored.
  system("rm -rf build/tests/chant && mkdir -p build/tests/chant");
  write("build/tests/chant/chants.tsv",
        "\xEF\xBB\xBF# chants\r\n"
        "a.tsv\tชื่อไทย\tEnglish name\r\n"
        "\r\n"
        "no tabs here\r\n"
        "b.tsv\tอีกชื่อ\tAnother\textra column\r\n");
  write("build/tests/chant/a.tsv",
        "# a chant\r\n"
        "\r\n"
        "not a row\r\n"
        "ปาลี หนึ่ง\tความหมายหนึ่ง\r\n"
        "ปาลี สอง\tความหมายสอง\textra\r\n");
  write("build/tests/chant/b.tsv", "ข\tย\n");
  stub_dir = "build/tests/chant";
  init();
  CHECK(chantCount == 2);
  CHECK(strcmp(titleTh[0], "ชื่อไทย") == 0 && strcmp(titleEn[0], "English name") == 0);
  CHECK(strcmp(titleTh[1], "อีกชื่อ") == 0 && strcmp(titleEn[1], "Another") == 0);
  chant = 0;
  indexChant("a.tsv");
  CHECK(verses == 2);
  loadVerse(0);
  CHECK(strcmp(pali, "ปาลี หนึ่ง") == 0 && strcmp(meaning, "ความหมายหนึ่ง") == 0);
  loadVerse(1);
  CHECK(strcmp(pali, "ปาลี สอง") == 0 && strcmp(meaning, "ความหมายสอง") == 0);  // a 3rd column is ignored

  // No chants.tsv: the list is empty, and the empty-state message shows.
  stub_dir = "build/tests/none";
  reading = 0;
  init();
  CHECK(chantCount == 0 && event(X4_CONFIRM) == 0 && event(X4_UP) == 0);
  stub_lang = 0;
  RENDER();
  CHECK(stub_drew("No chants. Copy chants.tsv and the chant .tsv files to /apps/chanting"));
  stub_lang = 1;
  RENDER();
  CHECK(stub_drew("ยังไม่มีบทสวด คัดลอกไฟล์ chants.tsv และบทสวด .tsv ไปที่ /apps/chanting"));

  return stub_failures != 0;
}
