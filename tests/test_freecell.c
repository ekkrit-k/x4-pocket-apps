#include "stub.h"

#include "../apps/freecell/main.c"

static void clearAll(void) {  // every card off the board, so a test can place only what it needs
  for (int c = 0; c < 52; ++c) place(c, NONE, 0);
}

// Parses the standard 2-character notation rosettacode.org's "Deal cards for FreeCell" task uses
// (e.g. "JD", "TS", "AH") into this app's own card encoding (suit*13+rank, 0 spade/1 heart/2
// diamond/3 club), matching cardLabel's "SHDC" letters.
static int parseRank(char c) {
  if (c == 'A') return 0;
  if (c == 'T') return 9;
  if (c == 'J') return 10;
  if (c == 'Q') return 11;
  if (c == 'K') return 12;
  return c - '1';  // '2'..'9' -> 1..8
}
static int parseSuit(char c) { return c == 'S' ? 0 : c == 'H' ? 1 : c == 'D' ? 2 : 3; }
static int parseCard(const char* s) { return parseSuit(s[1]) * 13 + parseRank(s[0]); }

// The published layouts for Microsoft FreeCell game #1 and #617 (bottom to top per column), from
// rosettacode.org's "Deal cards for FreeCell" task - the standard reference for this algorithm.
static void checkKnownDeals(void) {
  static const char* const deal1[8][7] = {
      {"JD", "KD", "2S", "4C", "3S", "6D", "6S"}, {"2D", "KC", "KS", "5C", "TD", "8S", "9C"},
      {"9H", "9S", "9D", "TS", "4S", "8D", "2H"}, {"JC", "5S", "QD", "QH", "TH", "QS", "6H"},
      {"5D", "AD", "JS", "4H", "8H", "6C"},       {"7H", "QC", "AS", "AC", "2C", "3D"},
      {"7C", "KH", "AH", "4D", "JH", "8C"},       {"5H", "3H", "3C", "7S", "7D", "TC"},
  };
  stub_save_len = -1;
  newGame(1);
  for (int col = 0; col < 8; ++col) {
    const int n = col < 4 ? 7 : 6;
    CHECK(countInPile(CASC0 + col) == n);
    for (int o = 0; o < n; ++o) CHECK(cardAtOrder(CASC0 + col, o) == parseCard(deal1[col][o]));
  }

  static const char* const deal617[8][7] = {
      {"7D", "TD", "TH", "KD", "4C", "4S", "JD"}, {"AD", "7S", "QC", "5H", "QS", "TS", "KS"},
      {"5C", "QD", "3H", "9S", "9C", "2H", "KC"}, {"3S", "AC", "9D", "3C", "9H", "5D", "4H"},
      {"5S", "6D", "6S", "8S", "7C", "JC"},       {"8C", "8H", "8D", "7H", "6H", "6C"},
      {"2D", "AS", "3D", "4D", "2C", "JH"},       {"AH", "KH", "TC", "JS", "2S", "QH"},
  };
  newGame(617);
  for (int col = 0; col < 8; ++col) {
    const int n = col < 4 ? 7 : 6;
    CHECK(countInPile(CASC0 + col) == n);
    for (int o = 0; o < n; ++o) CHECK(cardAtOrder(CASC0 + col, o) == parseCard(deal617[col][o]));
  }
}

static void checkLegality(void) {
  clearAll();
  const int redK = 1 * 13 + 12, blackQ = 0 * 13 + 11, redQ = 2 * 13 + 11, blackJ = 3 * 13 + 10;
  place(redK, CASC0, 0);
  CHECK(legalCascadeDst(blackQ, CASC0));    // one rank down, opposite colour
  CHECK(!legalCascadeDst(redQ, CASC0));     // same colour as the red king
  CHECK(!legalCascadeDst(blackJ, CASC0));   // wrong rank
  CHECK(legalCascadeDst(blackQ, CASC0 + 1));  // any card goes onto an empty cascade

  clearAll();
  const int aceSp = 0, twoSp = 1, twoHe = 13;
  CHECK(legalFoundation(aceSp, FOUND0) && !legalFoundation(twoSp, FOUND0));
  place(aceSp, FOUND0, 0);
  CHECK(legalFoundation(twoSp, FOUND0) && !legalFoundation(twoHe, FOUND0));
}

static void checkFreeCellMoves(void) {
  clearAll();
  const int aceSp = 0, twoSp = 1;
  place(aceSp, CASC0, 0);
  place(twoSp, CASC0 + 1, 0);
  CHECK(tryMove(CASC0, 1, FREE0) == 1 && g.pile[aceSp] == FREE0);
  CHECK(tryMove(CASC0 + 1, 1, FREE0) == 0);      // FREE0 is occupied now
  CHECK(tryMove(CASC0 + 1, 1, FREE0 + 1) == 1);  // a different free cell is open
}

// A 3-card valid run, bottom to top: spade 5, heart 4, spade 3 (descending rank, alternating
// colour - exactly what a cascade pickup/supermove needs).
static void setupCascadeRun(void) {
  place(0 * 13 + 4, CASC0, 0);
  place(1 * 13 + 3, CASC0, 1);
  place(0 * 13 + 2, CASC0, 2);
}

// Supermove capacity = (free cells + 1) * (empty columns excluding the destination + 1): see the
// comment on maxSupermove in apps/freecell/main.c for why this formula (not a 2^empty one) was
// chosen.
static void checkSupermove(void) {
  clearAll();
  setupCascadeRun();
  for (int c = 0; c < 4; ++c) place(20 + c, FREE0 + c, 0);            // all 4 free cells full
  for (int col = 2; col < 8; ++col) place(30 + col, CASC0 + col, 0);  // CASC2..7 full; CASC0+1 empty (the dest)
  CHECK(validRunLen(CASC0) == 3);
  CHECK(tryMove(CASC0, 1, (CASC0 + 1)) == 1);  // max = (0+1)*(0+1) = 1: a single card always fits

  clearAll();
  setupCascadeRun();
  for (int c = 0; c < 4; ++c) place(20 + c, FREE0 + c, 0);
  for (int col = 2; col < 8; ++col) place(30 + col, CASC0 + col, 0);
  CHECK(tryMove(CASC0, 2, (CASC0 + 1)) == 0);  // max is still 1: a 2-card run doesn't fit

  clearAll();  // free one free cell: max becomes (1+1)*(0+1) = 2
  setupCascadeRun();
  place(21, (FREE0 + 1), 0);
  place(22, (FREE0 + 2), 0);
  place(23, (FREE0 + 3), 0);
  for (int col = 2; col < 8; ++col) place(30 + col, CASC0 + col, 0);
  CHECK(tryMove(CASC0, 2, (CASC0 + 1)) == 1);

  clearAll();
  setupCascadeRun();
  place(21, (FREE0 + 1), 0);
  place(22, (FREE0 + 2), 0);
  place(23, (FREE0 + 3), 0);
  for (int col = 2; col < 8; ++col) place(30 + col, CASC0 + col, 0);
  CHECK(tryMove(CASC0, 3, (CASC0 + 1)) == 0);  // max 2: the full 3-run doesn't fit

  clearAll();  // also free CASC2: max becomes (1+1)*(1+1) = 4
  setupCascadeRun();
  place(21, (FREE0 + 1), 0);
  place(22, (FREE0 + 2), 0);
  place(23, (FREE0 + 3), 0);
  for (int col = 3; col < 8; ++col) place(30 + col, CASC0 + col, 0);
  CHECK(tryMove(CASC0, 3, (CASC0 + 1)) == 1);
}

static void checkUndo(void) {
  clearAll();
  setupCascadeRun();
  const int top = 0 * 13 + 2;  // spade 3, the top card set up above
  g.prevValid = 0;
  CHECK(tryMove(CASC0, 1, FREE0) == 1 && g.pile[top] == FREE0 && g.prevValid == 1);
  CHECK(doUndo() == 1);
  CHECK(g.pile[top] == CASC0 && g.order[top] == 2 && g.prevValid == 0);
  CHECK(doUndo() == 0);  // a single level deep: nothing left to undo
}

static void checkWin(void) {
  clearAll();
  // All 51 other cards already home (suits 0-2 complete through king, suit 3 through queen);
  // only the club king is left, on a cascade, one move from completing the foundations.
  for (int suit = 0; suit < 4; ++suit) {
    const int top = suit == 3 ? 11 : 12;
    for (int rank = 0; rank <= top; ++rank) place(suit * 13 + rank, FOUND0 + suit, rank);
  }
  const int clubKing = 3 * 13 + 12;
  place(clubKing, CASC0, 0);
  g.won = 0;
  CHECK(tryMove(CASC0, 1, FOUND0 + 3) == 1);
  CHECK(g.won == 1);
}

static void checkAutoFoundationAndHold(void) {
  clearAll();
  place(0, CASC0, 0);  // ace of spades alone on a cascade
  g.cursorPile = CASC0;
  g.heldPile = NONE;
  g.heldCount = 0;
  g.won = 0;
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(g.pile[0] == FOUND0);
}

static void checkEventFlowAndSaveLoad(void) {
  stub_save_len = -1;
  init();
  CHECK(g.screen == SCREEN_START && dealNumber() == 1 && stub_reads == 0);
  CHECK(event(X4_RIGHT) == 1 && dealNumber() == 2);
  CHECK(event(X4_LEFT) == 1 && dealNumber() == 1);
  CHECK(event(X4_CONFIRM) == 1 && g.screen == SCREEN_PLAYING);
  RENDER();
  CHECK(stub_draws < 400);  // the busiest state: all 52 cards visible at once

  while (g.cursorPile != CASC0) event(X4_RIGHT);
  const int sixSpades = 0 * 13 + 5;  // deal #1's known top card of column 0
  CHECK(topCard(CASC0) == sixSpades);
  CHECK(event(X4_CONFIRM) == 1 && g.heldPile == CASC0 && g.heldCount == 1);
  while (g.cursorPile != FREE0) event(X4_RIGHT);
  CHECK(event(X4_CONFIRM) == 1);
  CHECK(g.pile[sixSpades] == FREE0 && g.heldPile == NONE);

  // Undo via Up on the free-cell row, cursor already on FREE0.
  CHECK(g.prevValid == 1);
  CHECK(event(X4_UP) == 1 && g.pile[sixSpades] == CASC0);
  CHECK(event(X4_UP) == 0);  // one level deep

  exit_();
  const uint8_t savedDeal = g.dealLo;
  memset(&g, 0xAA, sizeof(g));
  init();
  CHECK(g.dealLo == savedDeal && g.screen == SCREEN_PLAYING && g.pile[sixSpades] == CASC0);

  // A corrupt/garbage save falls back to the start screen instead of crashing.
  memset(stub_save, 0xFF, sizeof(stub_save));
  stub_save_len = sizeof(g);
  init();
  CHECK(g.screen == SCREEN_START);
}

int main(void) {
  stub_app("freecell");
  checkKnownDeals();
  checkLegality();
  checkFreeCellMoves();
  checkSupermove();
  checkUndo();
  checkWin();
  checkAutoFoundationAndHold();
  checkEventFlowAndSaveLoad();
  return stub_failures != 0;
}
