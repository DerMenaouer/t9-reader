# t9-reader

A lightweight, offline UTF-8 plain-text (.txt) book reader with an integrated StarDict (Dictionary) lookup engine, built in native C for MediaTek MRE Devices including Series 30+ feature phones (tested on the **Nokia 210** and **Nokia 6300 (Clone)** Series 30+, MRE SDK V3.0.00).

## Credits
* Based on **[RDZDX/textvp_v2](https://github.com/RDZDX/textvp_v2)** by RDZDX.
* All new features and modifications in `t9-reader` (StarDict offline dictionary, Word Select Mode, compound word trimming, Night Mode, UTF-8/RTL rendering, and `t9-reader.dat` multi-book bookmarks) were written by [DerMenaouer](https://github.com/DerMenaouer).

## Download
- **Download [`t9-reader.vxp`](https://github.com/DerMenaouer/t9-reader/raw/refs/heads/main/t9-reader.vxp)** — Before running it on a Series 30+ phone, get your SIM card's IMSI number (from SIM Card Info Android App) then sign the .vxp with it in [vxpatch](https://vxpatch.luxferre.top/), then copy the patched file directly to your microSD card (`E:\Apps\t9-reader.vxp`) and launch from your phone's file manager or Apps menu.


## Top Features
- **Full UTF-8 & Latin Extended Support:** Clean whole-word line wrapping with native rendering for accented characters, umlauts (`ä, ö, ü, ß`), and special punctuation.
- **Offline StarDict Dictionary Lookup:** Highlight any word directly on the page and look up definitions offline (`E:\Dict\dict.idx` & `dict.dict`) with case-fallback, basic suffix stripping, and multi-entry definitions.
- **Dark, Night & Light Themes**: High-contrast Dark Mode (default), warm low-blue **Night Mode** (dim amber on pure black for eye comfort in the dark), and Light Mode cycled on the fly.
- **Adjustable Font Size:** Instant switching between Normal (`VM_SMALL_FONT`) and Large (`VM_LARGE_FONT`) reading sizes.
- **Multi-Book Bookmarking:** Automatically saves your exact byte offset, page number, font size, and theme across up to 100 books in `E:\textvp_pos.dat` and auto-resumes on launch.
- **Fast T9 / Keypad Navigation:** Page history stack for exact backward turns, plus instant percentage and page jumps.

## Screenshots

<table>
  <tr>
    <td align="center"><sub>Night Mode (warm)</sub><br><a href="images/1.jpg"><img src="images/1.jpg" width="150" alt="1"></a></td>
    <td align="center"><sub>Dark Mode</sub><br><a href="images/2.jpg"><img src="images/2.jpg" width="150" alt="2"></a></td>
    <td align="center"><sub>Light Mode</sub><br><a href="images/3.jpg"><img src="images/3.jpg" width="150" alt="3"></a></td>
    <td align="center"><sub>Word Select Mode</sub><br><a href="images/4.jpg"><img src="images/4.jpg" width="150" alt="4"></a></td>
    <td align="center"><sub>Dictionary List Mode</sub><br><a href="images/5.jpg"><img src="images/5.jpg" width="150" alt="5"></a></td>
  </tr>
  <tr>
    <td align="center"><sub>Dictionary Popup Mode</sub><br><a href="images/6.jpg"><img src="images/6.jpg" width="150" alt="6"></a></td>
    <td align="center"><sub>Large Font</sub><br><a href="images/7.jpg"><img src="images/7.jpg" width="150" alt="7"></a></td>
    <td align="center"><sub>Light Reading Mode</sub><br><a href="images/8.jpg"><img src="images/8.jpg" width="150" alt="8"></a></td>
    <td align="center"><sub>Dark Reading Mode</sub><br><a href="images/9.jpg"><img src="images/9.jpg" width="150" alt="9"></a></td>
  </tr>
</table>

## Screen Size & Target Platform
- **Tested Devices:** Nokia 210, Nokia 6300 (MediaTek Series 30+ MRE devices)
- **Display Resolution:** `240 × 320` pixels (QVGA portrait)
- **Runtime:** MRE SDK V3.0.00 (`t9-reader.vxp`)

## SD Card Folder Structure

Place the compiled `.vxp` app, your `.txt` books, and the dictionary files on your microSD card (`E:\`) as follows:

```text
E:\
├── Apps\                  # Application files
    └── t9-reader.vxp      # Compiled MRE application
├── textvp_pos.dat         # Auto-generated bookmark database (up to 100 books )
├── Books\                 # Your UTF-8 .txt books (or anywhere on E:\)
│   └── book.txt
└── Dict\                  # Offline StarDict dictionary files
    ├── dict.idx           # Index file (sorted in raw UTF-8 byte / C strcmp order)
    └── dict.dict          # Uncompressed StarDict definition data

```
## Keybinds

### 1. Normal Reading Mode
| Key | Action |
| :--- | :--- |
| **Up** / **Down** | Previous page / Next page |
| **OK** or **0** | Enter **Word Select Mode** (to look up a word on the page) |
| **Left Softkey** or **3** | Open file browser (`.txt` picker) |
| **`*` (Star)** | Toggle font size (**Normal** / **Large**) |
| **`#` (Pound)** | Cycle theme (**Dark** / **Night** / **Light**) |
| **1** | Show book path, page count, reading percentage, font, and theme info |
| **4** / **6** | Jump backward / forward **~10%** |
| **5** | Jump forward **~5 pages** |
| **7** / **9** | Jump to **start** / **end** of file |
| **Right Softkey** | Save bookmark and exit |

### 2. Word Select Mode
| Key | Action |
| :--- | :--- |
| **Left** or **4** | Previous word |
| **Right** or **6** | Next word |
| **Up** or **2** | Jump cursor up (~4 words) |
| **Down** or **8** | Jump cursor down (~4 words) |
| **1/3** | Expand selection **1 letter left/right** (beginning/end) |
| **7/9** | Shrink selection **1 letter left/right** (beginning/end) |
| **OK** or **5** | Look up highlighted word (opens **Candidate List** if multiple matches exist, or **Dictionary Popup** directly for a single match) |
| **0** or **Right Softkey** | Exit back to reading mode |

### 3. Dictionary List Mode *(when multiple matches are found)*
| Key | Action |
| :--- | :--- |
| **Up** or **2** | Previous candidate |
| **Down** or **8** | Next candidate |
| **OK**, **5**, **Right**, or **6** | Open definition for the selected candidate |
| **Left** or **4** | Back to **Word Select Mode** |
| **0** or **Right Softkey** | Exit back to reading mode |

### 4. Dictionary Popup Mode
| Key | Action |
| :--- | :--- |
| **Up** or **2** | Scroll definition up |
| **Down** or **8** | Scroll definition down |
| **OK**, **5**, **Left**, or **4** | Back to **Candidate List** (if multiple matches) or **Word Select Mode** |
| **0** or **Right Softkey** | Exit back to reading mode |
