# x4-pocket-apps

แอปสำหรับ Xteink X4 ที่ใช้เฟิร์มแวร์ [crosspoint-x4](https://git.ekkrit.xyz/AKKatung159/crosspoint-x4) (Pocket SDK)
แต่ละแอปเป็นไฟล์ `.xpa` (zip) — แตกไฟล์ที่ `/apps/` บน SD แล้วเปิดจาก Home → แอป
ลงทุกแอปทีเดียว: โหลด `x4-apps-all.zip` จากหน้า [Releases](https://git.ekkrit.xyz/AKKatung159/x4-pocket-apps/releases)
แล้วแตกไฟล์ที่ root ของการ์ด (ได้ `/apps/<id>/` ครบทุกตัว) ไฟล์ zip ของ source code ใช้ไม่ได้ เพราะไม่มี `app.wasm`
แอปที่ id ตรงกับแอปในเฟิร์มแวร์จะแสดงแทนตัวในเฟิร์มแวร์

<p align="center">
  <img src="docs/showcase/apps-hub.png" alt="หน้าแอปบน X4" width="23%">
  <img src="docs/showcase/apps-tarot-reversed.png" alt="ไพ่ทาโรต์ หกดาบ กลับหัว" width="23%">
  <img src="docs/showcase/apps-minesweeper.png" alt="เกมกู้ระเบิด" width="23%">
  <img src="docs/showcase/apps-flashcards.png" alt="แฟลชการ์ด" width="23%">
</p>
<p align="center">
  <img src="docs/showcase/apps-2048.png" alt="2048" width="23%">
  <img src="docs/showcase/apps-nonogram.png" alt="โนโนแกรม" width="23%">
  <img src="docs/showcase/apps-tarot.png" alt="ไพ่ทาโรต์ สองถ้วย" width="23%">
  <img src="docs/showcase/apps-sudoku.png" alt="ซูโดกุ" width="23%">
</p>
<p align="center">
  <img src="docs/showcase/apps-chess.png" alt="หมากรุก" width="23%">
  <img src="docs/showcase/apps-solitaire.png" alt="โซลิแทร์" width="23%">
  <img src="docs/showcase/apps-blackjack.png" alt="แบล็กแจ็ก" width="23%">
  <img src="docs/showcase/apps-chanting.png" alt="บทสวดมนต์" width="23%">
</p>
<p align="center">
  <img src="docs/showcase/apps-dhamma.png" alt="ธรรมะ" width="23%">
  <img src="docs/showcase/apps-quotes.png" alt="คำคม" width="23%">
  <img src="docs/showcase/apps-bible.png" alt="ไบเบิล" width="23%">
  <img src="docs/showcase/apps-checkers.png" alt="หมากฮอส" width="23%">
</p>
<p align="center">
  <img src="docs/showcase/apps-othello.png" alt="โอเทลโล" width="23%">
  <img src="docs/showcase/apps-connect4.png" alt="เรียงสี่" width="23%">
  <img src="docs/showcase/apps-pokdeng.png" alt="ป๊อกเด้ง" width="23%">
  <img src="docs/showcase/apps-freecell.png" alt="ฟรีเซลล์" width="23%">
</p>
<p align="center">
  <img src="docs/showcase/apps-sokoban.png" alt="เข็นกล่อง" width="23%">
  <img src="docs/showcase/apps-wordsearch.png" alt="ค้นหาคำ" width="23%">
  <img src="docs/showcase/apps-hangman.png" alt="แขวนคอ" width="23%">
  <img src="docs/showcase/apps-slots.png" alt="สล็อตแมชชีน" width="23%">
</p>
<p align="center">
  <img src="docs/showcase/apps-random.png" alt="หัวก้อย" width="23%">
  <img src="docs/showcase/apps-random-yesno.png" alt="ใช่/ไม่ใช่" width="23%">
  <img src="docs/showcase/apps-answers.png" alt="หนังสือคำตอบ" width="23%">
</p>

<sub>ภาพหน้าจอจาก X4 เครื่องจริง</sub>

| แอป | SDK | ปุ่ม |
|---|---|---|
| 2048 | v1 | ลูกศรทั้งสี่ทิศ · Confirm เกมใหม่เมื่อเดินไม่ได้ |
| Minesweeper (เกมกู้ระเบิด) | v1 | Confirm เปิด · กดค้าง ปักธง |
| Nonogram (โนโนแกรม) | v2 | Confirm ระบาย · กดค้าง กากบาท · Confirm บนโจทย์ที่เสร็จแล้ว กลับรายการ |
| Tarot (ไพ่ทาโรต์) | v2 | Confirm รูป/ความหมาย · ลูกศร ใบถัดไป · กดค้าง เปิดไพ่ใหม่ |
| Flashcards (แฟลชการ์ด) | v2 | Confirm พลิก · ลูกศร เลื่อนการ์ด · กดค้าง กลับรายการชุด |
| Reading stats (สถิติการอ่าน) | v2 | Confirm โหลดใหม่ |
| Dashboard (แดชบอร์ด) | v2 | Confirm ต่อ Wi-Fi แล้วโหลดแดชบอร์ดใหม่ |
| Sudoku (ซูโดกุ) | v2 | ลูกศร เลื่อนช่อง · Confirm วนเลข 1–9 · กดค้าง ลบ |
| Solitaire (โซลิแทร์) | v1 | ซ้าย/ขวา เลือกกอง · ขึ้น/ลง จำนวนไพ่ที่หยิบ · Confirm หยิบ/วาง/จั่ว · กดค้าง ส่งขึ้นกองเรียง |
| Chess (หมากรุก) | v2 | เล่นกับเครื่อง (ง่าย/กลาง/ยาก) หรือสองคน · ลูกศร เลื่อนช่อง · Confirm เลือก/เดิน · กดค้าง ย้อนตา |
| Blackjack (แบล็กแจ็ก) | v1 | ซ้าย/ขวา เดิมพัน · Confirm แจกไพ่/จั่ว · ขวา หยุด · ขึ้น เพิ่มเท่าตัว |
| Chanting (บทสวดมนต์) | v2 | ลูกศร เปลี่ยนหน้า · Confirm ซ่อน/แสดงคำแปล · กดค้าง กลับรายการบท |
| Quotes (คำคม) · Dhamma (ธรรมะ) · Bible verses (ไบเบิล) | v2 | สุ่มข้อความเมื่อเปิด · ซ้าย/ขวา ก่อนหน้า/ถัดไป · Confirm ไทย/อังกฤษ · กดค้าง สุ่มใหม่ |
| Checkers (หมากฮอส) · Othello (โอเทลโล) | v2 | เล่นกับเครื่อง (ง่าย/กลาง/ยาก) หรือสองคน · ลูกศร เลื่อนช่อง · Confirm เลือก/เดิน/วาง · กดค้าง ย้อนตา |
| Connect Four (เรียงสี่) | v2 | เล่นกับเครื่อง (ง่าย/กลาง/ยาก) หรือสองคน · ซ้าย/ขวา เลือกแถว · Confirm หยอด · กดค้าง ย้อนตา |
| Pok Deng (ป๊อกเด้ง) | v1 | ซ้าย/ขวา เดิมพัน · Confirm แจกไพ่/จั่ว · ขวา หยุด |
| FreeCell (ฟรีเซลล์) | v1 | ซ้าย/ขวา เลือกตา (กดค้าง สุ่ม) · ในเกม ซ้าย/ขวา เลือกกอง · ลง จำนวนไพ่ที่หยิบ · Confirm หยิบ/วาง · ขึ้น ย้อนกลับ |
| Sokoban (เข็นกล่อง) | v2 | เลือกด่าน · ลูกศร เดิน/ดันกล่อง · กดค้าง ย้อนกลับ (ถ้าไม่มีให้ย้อน เริ่มด่านใหม่) |
| Word search (ค้นหาคำ) | v2 | เลือกโจทย์ · ลูกศร เลื่อนช่อง · Confirm เริ่ม/จบคำ · กดค้าง ใบ้คำ |
| Hangman (แขวนคอ) | v2 | เลือกระดับ · ลูกศร เลือกตัวอักษร · Confirm เดา · มีคำใบ้ภาษาไทย |
| Slot machine (สล็อตแมชชีน) | v1 | ซ้าย/ขวา เดิมพัน · Confirm หมุน · ขึ้น ตารางรางวัล · เครดิตเล่นสนุก ไม่ใช่เงินจริง |
| Random (สุ่ม) | v1 | ซ้าย/ขวา หัวก้อย หรือ ใช่/ไม่ใช่ · Confirm โยน/ถาม |
| Book of Answers (หนังสือคำตอบ) | v2 | ตั้งคำถามในใจ · Confirm เปิดคำตอบ · ซ้าย/ขวา ไทย/อังกฤษ |

ปุ่ม Back ออกจากแอปเสมอ แอปที่ใช้ SDK v2 ต้องใช้เฟิร์มแวร์ที่มี SDK v2
หน้าแอปแสดงแอปบนการ์ดครบทุกตัวตั้งแต่ crosspoint-x4 2.0.0-th.3 เฟิร์มแวร์ก่อนหน้านั้นแสดงแค่ 16 ตัวแรก

เนื้อหาบน SD (UTF-8 คั่นด้วย TAB, ข้ามบรรทัดว่างและบรรทัดที่ขึ้นต้นด้วย `#`):

- **แฟลชการ์ด:** ไฟล์ `.tsv` ใน `/apps/flashcards/` ไฟล์ละชุด บรรทัดละใบ `หน้า<TAB>หลัง` (`\n` = ขึ้นบรรทัดใหม่)
  ชื่อไฟล์ใช้ได้แค่ `A-Z a-z 0-9 . _ -` ชุดละไม่เกิน 2,000 ใบ
- **โนโนแกรม:** `/apps/nonogram/puzzles.tsv` บรรทัดละโจทย์ `ชื่อ<TAB>แถว/แถว/...` `#` = ช่องที่ระบาย ไม่เกิน 15×15
- **ไพ่ทาโรต์:** `deck.tsv` และรูปไพ่ 78 ใบมากับแพ็ก (ภาพสแกน Rider-Waite-Smith 1909 จาก
  Wikimedia Commons, public domain แปลงด้วย `scripts/make_tarot_cards.py <โฟลเดอร์สแกน>`)

ไอคอนของแต่ละแอปคือ `apps/<id>/icon.bmp` (32×32, 1 บิต) สร้างด้วย `scripts/make_icons.py`

## ทำแอปเอง

```sh
pip install ziglang          # หรือติดตั้ง zig
scripts/build.sh apps/2048   # -> dist/2048.xpa
```

แอปคือโฟลเดอร์ `apps/<id>/` ที่มี `manifest.json`, ไฟล์ C และข้อมูลอื่น ๆ API อยู่ใน [sdk/x4.h](sdk/x4.h)
(คัดลอกมาจาก crosspoint-x4 `sdk/include/x4.h` ซึ่งเป็นต้นฉบับ) ตัวอย่างที่สั้นที่สุด: [apps/2048](apps/2048)

## เทส

```sh
tests/run.sh                                   # เทสบนคอม: กติกาและหน้าจอของทุกแอป ผ่าน stub ของ x4 API
tests/emu.sh <eink-qemu> <firmware.bin> [dir]  # Linux: ทุกแอปบน eink-qemu กับเฟิร์มแวร์ x4_th_test
```

<details><summary>English</summary>

Apps for the Xteink X4 running the crosspoint-x4 firmware (Pocket SDK). Each app ships as a `.xpa`
(a zip): unzip it into `/apps/` on the SD card and open it from Home → Apps. To install every app at once,
unzip `x4-apps-all.zip` from the releases at the root of the card; the source-code archive has no `app.wasm`. An app whose id matches a
built-in one replaces it in the list. 2048 and Minesweeper use SDK v1; Nonogram, Tarot, Flashcards, Reading stats and
Dashboard need SDK v2 (TSV row index, directory listing, reading stats, the dashboard image and Wi-Fi sync).
Also: Sudoku, Solitaire, Chess (vs the computer at three levels, or two players; real piece images), Blackjack,
Chanting (Thai Buddhist chants with meanings) and three quote apps that open on a random entry: Quotes, Dhamma and
Bible verses (KJV English; the Thai renderings and the Dhamma texts are original translations).
More games: Checkers (Thai rules), Othello and Connect Four (vs the computer at three levels, or two players),
Pok Deng, FreeCell, Sokoban, Word search, Hangman (English words with Thai hints) and a just-for-fun Slot machine,
plus Random (coin flip, yes/no) and Book of Answers (ask a question in your head, open a random answer).
The hub shows every app on the card from crosspoint-x4 2.0.0-th.3; earlier firmware lists only the first 16.
Back always leaves an app; holding Confirm returns to an app's own list where it has one.
Each app's hub icon is `apps/<id>/icon.bmp` (32x32, 1-bit, from `scripts/make_icons.py`). The tarot pack
ships the 78 Rider-Waite-Smith 1909 scans from Wikimedia Commons (public domain), converted by
`scripts/make_tarot_cards.py`.

To build: `pip install ziglang` (or install zig), then `scripts/build.sh [apps/<id>]` writes `dist/<id>.xpa`.
An app is `apps/<id>/` with `manifest.json`, C sources and any data files; the API is [sdk/x4.h](sdk/x4.h).
Tagging a commit publishes every `.xpa` as a GitHub release.

Tests: `tests/run.sh` drives every app on the host through a stub of the x4 API (CI runs it);
`tests/emu.sh <eink-qemu> <firmware.bin>` runs them all in eink-qemu against crosspoint-x4's `x4_th_test` build.

</details>
