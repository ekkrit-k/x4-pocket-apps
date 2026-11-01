#include "stub.h"

#include "../apps/solitaire/main.c"

static void clearAll(void) {  // every card off the board, so a test can place only what it needs
  for (int c = 0; c < 52; ++c) place(c, 255, 0, 0);
}

static void checkDeal(void) {
  for (uint32_t seed = 1; seed <= 50; ++seed) {
    stub_seed = seed;
    stub_save_len = -1;
    init();
    int seen[52] = {0}, tableau = 0, stock = 0, waste = 0, foundation = 0;
    for (int c = 0; c < 52; ++c) {
      CHECK(g.pile[c] < NPILES);
      ++seen[c];
      if (g.pile[c] == STOCK) ++stock;
      else if (g.pile[c] == WASTE) ++waste;
      else if (g.pile[c] < TAB0) ++foundation;
      else ++tableau;
    }
    for (int c = 0; c < 52; ++c) CHECK(seen[c] == 1);  // 52 unique cards, each placed once
    CHECK(tableau == 28 && stock == 24 && waste == 0 && foundation == 0);
    for (int col = 0; col < 7; ++col) {
      CHECK(countInPile(TAB0 + col) == col + 1);
      for (int o = 0; o <= col; ++o) {
        const int c = cardAtOrder(TAB0 + col, o);
        CHECK(c >= 0 && faceUp(c) == (o == col));  // only the top card starts face-up
      }
    }
  }
}

static void checkMoveLegality(void) {
  clearAll();
  // Alternating colour, descending by one: black 7 onto red 8 is legal, a red
  // 7 or a black 6 is not.
  const int red8 = 1 * 13 + 7, black7 = 3 * 13 + 6, red7 = 2 * 13 + 6, black6 = 0 * 13 + 5;
  place(red8, TAB0, 0, 1);
  CHECK(legalTableau(black7, TAB0) && !legalTableau(red7, TAB0) && !legalTableau(black6, TAB0));
  // Only a king goes onto an empty column.
  clearAll();
  const int king = 0 * 13 + 12, queen = 1 * 13 + 11;
  CHECK(legalTableau(king, TAB0 + 1) && !legalTableau(queen, TAB0 + 1));
  // Foundations: ascending by suit, ace first.
  clearAll();
  const int aceSp = 0, twoSp = 1, twoHe = 13;
  CHECK(legalFoundation(aceSp, FOUND0) && !legalFoundation(twoSp, FOUND0));
  place(aceSp, FOUND0, 0, 1);
  CHECK(legalFoundation(twoSp, FOUND0) && !legalFoundation(twoHe, FOUND0));
}

static void checkFlipAndMove(void) {
  clearAll();
  // Column 0: a face-down black 4 (spades) under a face-up red 3 (hearts).
  // Column 1: a face-up black 4 (clubs) that legally takes the red 3.
  const int buried = 0 * 13 + 3, exposed = 1 * 13 + 2, dest = 3 * 13 + 3;
  place(buried, TAB0, 0, 0);
  place(exposed, TAB0, 1, 1);
  place(dest, TAB0 + 1, 0, 1);
  CHECK(!faceUp(buried));
  CHECK(tryMove(TAB0, 1, TAB0 + 1) == 1);
  CHECK(g.pile[exposed] == (uint8_t)(TAB0 + 1));  // the card actually moved
  CHECK(faceUp(buried));                          // and the one beneath it auto-flips
}

static void checkWin(void) {
  clearAll();
  for (int suit = 0; suit < 3; ++suit)
    for (int rank = 0; rank <= 12; ++rank) place(suit * 13 + rank, FOUND0 + suit, rank, 1);
  for (int rank = 0; rank <= 11; ++rank) place(3 * 13 + rank, FOUND0 + 3, rank, 1);
  const int kingClubs = 3 * 13 + 12;
  place(kingClubs, TAB0, 0, 1);
  g.won = 0;
  CHECK(tryMove(TAB0, 1, FOUND0 + 3) == 1);
  CHECK(g.won == 1);
}

static void checkSaveLoad(void) {
  stub_seed = 7;
  stub_save_len = -1;
  init();
  event(X4_CONFIRM);  // draw from the stock, so the state isn't the fresh deal
  event(X4_RIGHT);
  event(X4_RIGHT);
  const uint8_t savedCursor = g.cursorPile;
  const int savedStockLen = countInPile(STOCK), savedWasteLen = countInPile(WASTE);
  exit_();
  memset(&g, 0xAA, sizeof(g));
  init();
  CHECK(g.cursorPile == savedCursor);
  CHECK(countInPile(STOCK) == savedStockLen && countInPile(WASTE) == savedWasteLen);
  // A corrupt save starts a fresh deal instead.
  memset(stub_save, 0xFF, sizeof(stub_save));
  stub_save_len = sizeof(g);
  init();
  CHECK(g.cursorPile == STOCK && g.heldPile == NONE && countInPile(TAB0) == 1);
}

static void checkScriptedGame(void) {
  clearAll();
  stub_save_len = -1;
  // A tiny hand-built board: column 0 has a lone black king; column 1 has a
  // red queen on a black king (queen face-up); the stock holds one card.
  const int k0 = 0 * 13 + 12, k1 = 3 * 13 + 12, q1 = 1 * 13 + 11, stockCard = 2 * 13 + 0;
  place(k0, TAB0, 0, 1);
  place(k1, TAB0 + 1, 0, 1);
  place(q1, TAB0 + 1, 1, 1);
  place(stockCard, STOCK, 0, 1);
  g.cursorPile = STOCK;
  g.cursorDepth = 0;
  g.heldPile = NONE;
  g.heldCount = 0;
  g.won = 0;
  g.drawThree = 0;

  CHECK(event(X4_CONFIRM) == 1);  // draw: stockCard -> waste
  CHECK(g.pile[stockCard] == WASTE);
  RENDER();
  CHECK(stub_drew("A"));  // the ace of diamonds drawn to the waste

  while (g.cursorPile != WASTE) event(X4_RIGHT);
  CHECK(event(X4_CONFIRM) == 1 && g.heldPile == WASTE && g.heldCount == 1);  // pick up the ace
  const int foundationPile = FOUND0 + stockCard / 13;
  while (g.cursorPile != foundationPile) event(X4_RIGHT);  // moves the cursor, keeps the hold
  CHECK(event(X4_CONFIRM) == 1);                           // drop the ace onto its foundation
  CHECK(g.pile[stockCard] == (uint8_t)foundationPile && g.heldPile == NONE);

  // Move the red queen onto the black king in column 0.
  while (g.cursorPile != TAB0 + 1) event(X4_RIGHT);
  CHECK(event(X4_CONFIRM) == 1 && g.heldPile == TAB0 + 1 && g.heldCount == 1);
  event(X4_LEFT);
  CHECK(g.cursorPile == TAB0);
  CHECK(event(X4_CONFIRM) == 1);                                      // drop onto column 0's king
  CHECK(g.pile[q1] == TAB0 && countInPile(TAB0 + 1) == 1);  // k1 is left alone in column 1

  // Holding Confirm with nothing picked up, on the stock, toggles draw mode.
  while (g.cursorPile != STOCK) event(X4_RIGHT);
  const uint8_t before = g.drawThree;
  CHECK(event(X4_CONFIRM_HOLD) == 1);
  CHECK(g.drawThree != before);
}

int main(void) {
  stub_app("solitaire");
  checkDeal();
  checkMoveLegality();
  checkFlipAndMove();
  checkWin();
  checkSaveLoad();
  checkScriptedGame();
  return stub_failures != 0;
}
