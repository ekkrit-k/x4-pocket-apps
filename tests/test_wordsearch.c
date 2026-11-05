#include "stub.h"

#include "../apps/wordsearch/main.c"

// Independently re-parses the shipped puzzles.tsv (not through the app's own
// parsePuzzle()) and checks every word's stored row,col,dir actually spells
// it out in the grid, in bounds, for all 8 directions as they occur.
static void checkShippedPuzzles(void) {
  FILE* f = fopen("apps/wordsearch/puzzles.tsv", "rb");
  CHECK(f != NULL);
  if (!f) return;
  char line[2048];
  int n = 0;
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == '#' || line[0] == '\n') continue;
    char* nl = strpbrk(line, "\r\n");
    if (nl) *nl = 0;
    char* tab1 = strchr(line, '\t');
    CHECK(tab1 != NULL);
    if (!tab1) continue;
    char* tab2 = strchr(tab1 + 1, '\t');
    CHECK(tab2 != NULL);
    if (!tab2) continue;
    CHECK((size_t)(tab2 - (tab1 + 1)) == CELLS);
    char gridBuf[CELLS + 1];
    memcpy(gridBuf, tab1 + 1, CELLS);
    gridBuf[CELLS] = 0;
    for (int i = 0; i < CELLS; ++i) CHECK(gridBuf[i] >= 'A' && gridBuf[i] <= 'Z');

    char* p = tab2 + 1;
    int words = 0;
    while (*p) {
      char* eq1 = strchr(p, '=');
      CHECK(eq1 != NULL);
      if (!eq1) break;
      char* eq2 = strchr(eq1 + 1, '=');
      CHECK(eq2 != NULL);
      if (!eq2) break;
      char word[WORD_LEN];
      size_t wl = (size_t)(eq1 - p);
      CHECK(wl > 0 && wl < WORD_LEN);
      memcpy(word, p, wl);
      word[wl] = 0;
      char* c1 = strchr(eq2 + 1, ',');
      CHECK(c1 != NULL);
      char* c2 = c1 ? strchr(c1 + 1, ',') : NULL;
      CHECK(c2 != NULL);
      if (!c1 || !c2) break;
      const int row = atoi(eq2 + 1), col = atoi(c1 + 1), dir = atoi(c2 + 1);
      CHECK(row >= 0 && row < GRID && col >= 0 && col < GRID && dir >= 0 && dir < 8);
      const int dx = DX[dir & 7], dy = DY[dir & 7];
      const int endR = row + (int)(wl - 1) * dy, endC = col + (int)(wl - 1) * dx;
      CHECK(endR >= 0 && endR < GRID && endC >= 0 && endC < GRID);
      for (size_t k = 0; k < wl; ++k) {
        const int r = row + (int)k * dy, c = col + (int)k * dx;
        CHECK(gridBuf[r * GRID + c] == word[k]);
      }
      ++words;
      char* semi = strchr(c2, ';');
      p = semi ? semi + 1 : c2 + strlen(c2);
    }
    CHECK(words >= 2);
    ++n;
  }
  fclose(f);
  CHECK(n >= 6);
}

int main(void) {
  stub_app("wordsearch");
  checkShippedPuzzles();

  stub_dir = "apps/wordsearch";
  stub_save_len = -1;
  stub_reads = 0;
  init();
  CHECK(count >= 6);
  CHECK(stub_reads == 0);  // init() never reads a row, only x4_rows (free on the firmware)
  RENDER();
  CHECK(strcmp(stub_title, "Word Search") == 0 && stub_hint[0] != 0 && names[0][0] != 0);
  CHECK(stub_reads > 0 && stub_reads <= count);  // only the visible rows' names were fetched

  stub_reads = 0;
  CHECK(event(X4_CONFIRM) && playing);
  CHECK(stub_reads <= 2);  // opening a puzzle reads just that one row
  RENDER();
  CHECK(stub_draws > 0 && stub_draws < 400);

  // Cursor wraps in all four arrow directions.
  cx = cy = 0;
  event(X4_LEFT);
  CHECK(cx == GRID - 1 && cy == 0);
  event(X4_RIGHT);
  CHECK(cx == 0);
  event(X4_UP);
  CHECK(cy == GRID - 1);
  event(X4_DOWN);
  CHECK(cy == 0);

  // Solve the real, shipped puzzle by selecting every word at its known
  // placement, then check the app auto-advances to the next one.
  const int firstWords = wordCount, firstPuzzle = prog.current;
  CHECK(firstWords > 0);
  for (int i = 0; i < wordCount; ++i) {
    const Word* w = &words_[i];
    sx = w->col;
    sy = w->row;
    selecting = 1;
    cx = w->col + (w->len - 1) * DX[w->dir];
    cy = w->row + (w->len - 1) * DY[w->dir];
    CHECK(event(X4_CONFIRM));
    CHECK(prog.found & (1u << i));
  }
  CHECK(allFound());
  RENDER();
  CHECK(stub_drew("All found!") && stub_refresh == X4_HALF);
  CHECK(stub_draws > 0 && stub_draws < 400);
  CHECK(event(X4_CONFIRM));  // auto-advance: "next puzzle on completion"
  CHECK((int)prog.current == (firstPuzzle + 1) % count);
  CHECK(prog.found == 0);  // the new puzzle starts unfound
  CHECK(playing);

  // Hint: highlights the first word not yet found, and clears once that
  // word is actually found.
  CHECK(wordCount > 0);
  CHECK(event(X4_CONFIRM_HOLD));
  CHECK(hintWord == 0);
  {
    const Word* w = &words_[0];
    sx = w->col;
    sy = w->row;
    selecting = 1;
    cx = w->col + (w->len - 1) * DX[w->dir];
    cy = w->row + (w->len - 1) * DY[w->dir];
    event(X4_CONFIRM);
  }
  CHECK(hintWord == -1);

  // Selection logic in every one of the 8 directions, on a hand-built
  // puzzle where each word's direction is known exactly (independent of
  // whichever directions the shipped puzzles happened to randomly use).
  static const char* kGrid =
      "GCATYKNURDSCMSDLLTIZBUKSXOYRDMCYBUDERJXUTLSNKOGWOCBVHYJCGHBDMIOULFLLGVIWVUCTUFRXHFOMIUWRHVKYYBHBZKMI";
  static const char* kWords =
      "CAT=th0=0,1,0;DOG=th1=3,4,1;SUN=th2=2,3,2;SKY=th3=1,3,3;RUN=th4=0,8,4;BUS=th5=3,2,5;BOX=th6=5,8,6;"
      "KEY=th7=4,4,7";
  CHECK(strlen(kGrid) == CELLS);
  char line[512];
  char* p = put(line, "alldirs\t");
  p = put(p, kGrid);
  p = put(p, "\t");
  p = put(p, kWords);
  *p = 0;
  CHECK(parsePuzzle(line) && wordCount == 8);
  prog.found = 0;
  for (int i = 0; i < 8; ++i) {
    const Word* w = &words_[i];
    CHECK(w->dir == (uint8_t)i);  // this hand-built puzzle uses direction i for word i
    sx = w->col;
    sy = w->row;
    selecting = 1;
    cx = w->col + (w->len - 1) * DX[w->dir];
    cy = w->row + (w->len - 1) * DY[w->dir];
    CHECK(event(X4_CONFIRM));
    CHECK(prog.found & (1u << i));
  }
  CHECK(prog.found == 0xFF);

  // The same word read backwards (end -> start) is accepted too.
  prog.found = 0;
  {
    const Word* w = &words_[3];  // SKY, direction 3 (SW)
    cx = w->col;
    cy = w->row;
    sx = w->col + (w->len - 1) * DX[w->dir];
    sy = w->row + (w->len - 1) * DY[w->dir];
    selecting = 1;
    CHECK(event(X4_CONFIRM));
    CHECK(prog.found & (1u << 3));
  }

  // No false positives: a non-straight line, and picking the same cell
  // twice (cancel), never mark a word found.
  prog.found = 0;
  sx = 0;
  sy = 0;
  selecting = 1;
  cx = 2;
  cy = 1;  // dx=2, dy=1: not one of the 8 straight directions
  CHECK(event(X4_CONFIRM));
  CHECK(prog.found == 0);
  sx = sy = 4;
  selecting = 1;
  cx = cy = 4;
  CHECK(event(X4_CONFIRM));
  CHECK(prog.found == 0 && !selecting);

  // Save/load round trip: found words survive a reload, and the list
  // reopens on the puzzle last played.
  stub_dir = "apps/wordsearch";
  stub_save_len = -1;
  playing = 0;
  sel = 0;
  init();
  CHECK(event(X4_CONFIRM) && playing);  // reopens puzzle 0
  {
    const Word* w0 = &words_[0];
    sx = w0->col;
    sy = w0->row;
    selecting = 1;
    cx = w0->col + (w0->len - 1) * DX[w0->dir];
    cy = w0->row + (w0->len - 1) * DY[w0->dir];
    event(X4_CONFIRM);
  }
  CHECK(prog.found & 1u);
  exit_();
  CHECK(stub_save_len == (int)sizeof(prog));
  const uint8_t savedFound = prog.found;
  memset(&prog, 0, sizeof(prog));
  playing = 0;
  sel = 0;
  init();
  CHECK(prog.current == 0 && sel == 0 && prog.found == savedFound);

  // Thai text.
  stub_lang = 1;
  playing = 0;
  RENDER();
  CHECK(strcmp(stub_title, "ค้นหาคำ") == 0);
  stub_lang = 0;

  // No puzzles: a message and no puzzle opens.
  stub_dir = "build/tests/none";
  stub_save_len = -1;
  playing = 0;
  init();
  CHECK(count == 0 && event(X4_CONFIRM) == 0);
  RENDER();
  CHECK(stub_drew("No puzzles. Copy puzzles.tsv to /apps/wordsearch"));
  return stub_failures != 0;
}
