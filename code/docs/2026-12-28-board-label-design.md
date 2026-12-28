# Board label kept on the board

Short design, 2026-12-28. Status: approved by Ryan, 2026-12-28.

## Why

A board's label ("head", "left wrist", a swimmer's name) is kept today in each browser
(`localStorage`) and in the Android app (`PrefsLabels`) separately, so it doesn't follow the board.
Kept on the board, it shows the same on every phone and browser and goes into every recording's
CSV header.

## Approaches

| Approach | Trade-off | Verdict |
|---|---|---|
| **A. A label stored on the board; the Bluetooth name stays `XIAO-XXXX`** | Nothing that finds boards by name changes; two boards with the same label stay distinct; you still pick by the code when scanning | **Chosen (Ryan)** |
| B. The label becomes the Bluetooth name | Nicer scan list; only ~8 characters fit in the advertisement, the web chooser and scripts match on `XIAO-`, duplicates and typos make boards hard to find | Rejected |

## Design

- **Firmware:** a `label` shell command, the same over USB and Bluetooth:
  `label` → `label: left wrist` (or `label: none`); `label set <text>` → the same reply;
  `label clear` → `label: none`. Up to 40 bytes (the web input's limit), UTF-8 allowed (Chinese
  labels), no control characters, leading and trailing spaces trimmed; anything else replies
  `label: error, <reason>`. Kept across power-offs in Zephyr settings, key `board/label`, on the
  same storage the swim report's pool length uses (its Task 8 enables settings).
- **Web page:** on connect it reads `label` and shows it in the card's label box; editing the box
  sends `label set` (or `label clear`) when the box loses focus or Enter is pressed. If the board
  has no label and this browser has one from before, the page writes it to the board once, then
  forgets its local copy. The CSV's `# label` line comes from the board.
- **Android app:** the same: read on connect, write on edit, a one-time move of a label the phone
  already holds; `PrefsLabels` then only serves boards it can't reach.
- **Parsing:** a `label` section in `bt-web/test/protocol-cases.json`, used by the page's tests and
  the app's `ProtocolTest`.

## Non-goals

Changing the Bluetooth name; storing the label inside the recording on flash (the CSV header is
written at download, from the board's label at that moment).

## Left to the builder

Debounce details; how the page shows a write failure (the existing card error line).

## Order

Built after the on-board swim report's Task 10, as Task 11 of that plan, on the same branch.
