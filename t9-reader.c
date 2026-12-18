#include "t9-reader.h"

#ifndef MRE_SCREEN_START_X
#define MRE_SCREEN_START_X 0
#endif
#ifndef MRE_SCREEN_START_Y
#define MRE_SCREEN_START_Y 0
#endif

/* Forward declarations for t9-reader.c */
void handle_sysevt(VMINT message, VMINT param);
void handle_keyevt(VMINT event, VMINT keycode);
VMINT file(VMWCHAR *FILE_PATH, VMINT wlen);
VMINT mre_read_file_display(VMWSTR path);
void vertical_scrolling_ucs2_text(VMWSTR ucs2_string);
void checkFileExist(void);
void mre_draw_black_rectangle(void);
void create_app_txt_filename(VMWSTR text);
void create_auto_full_path_name(VMWSTR result, VMWSTR fname);
void fromArrToDisplay(void);
void draw_ucs2_text1(void);

VMWCHAR file_pathw[100];
VMUINT8 *buffer;
VMFILE f_read;

int filledDsplByLines = 0;
int dynamicPosition = 0;
int pageStartPos = 0;
int endFlPosition = 0;
int pageCounter = 1;
int lapu_kiekis = 0;
int simbl_kiek_pirm_lape = 0;
int plusPage = 0;

/* Page history stack so Up-arrow always lands on the exact previous page */
int pageHistory[MAX_PAGE_HISTORY];
int pageHistoryCount = 0;

/* Font state: 0 = Normal (VM_SMALL_FONT), 1 = Large (VM_LARGE_FONT) */
int g_font_mode = 0;

/* Theme state: 1 = Dark Mode (default), 0 = Light Mode */
int g_dark_mode = 1;

/* Counts page turns since last disk save */
int g_unsaved_turns = 0;

VMWCHAR oneDisplay[MAX_DISPLAY_LINES][MAX_LINE_CHARS];
int currentLineCount = 0;

VMINT trigeris = 1;
VMINT trigeris1 = 0;
VMINT trigeris2 = 0;

int My_screen_width = 0;
int My_screen_height = 0;

/* ---------------- Dictionary & Word-Cursor State ---------------- */

#define MAX_SCREEN_WORDS    180
#define DICT_RAW_MAX        3072
#define DICT_MAX_LINES      120
#define NUM_IDX_ANCHORS     256

typedef struct {
    int row;
    int col_start;
    int len;
    int x;
    int w;
} ScreenWord;

/* 0 = Reading, 1 = Word Select, 2 = Dictionary Popup */
static int g_dict_mode = 0;
static ScreenWord g_scr_words[MAX_SCREEN_WORDS];
static int g_scr_word_count = 0;
static int g_scr_word_sel = 0;

static VMWCHAR g_dict_title[64];
static VMWCHAR g_dict_lines[DICT_MAX_LINES][MAX_LINE_CHARS];
static int g_dict_line_count = 0;
static int g_dict_scroll = 0;

static VMINT g_idx_anchors[NUM_IDX_ANCHORS];
static VMINT g_idx_anchor_size = -1;

/*****************************************************************************
- Helper: Active background & foreground colors based on g_dark_mode
 *****************************************************************************/
static VMUINT16 get_bg_color(void) {
    return g_dark_mode ? VM_COLOR_BLACK : VM_COLOR_WHITE;
}

static VMUINT16 get_fg_color(void) {
    return g_dark_mode ? VM_COLOR_WHITE : VM_COLOR_BLACK;
}

/*****************************************************************************
- Helpers: Arabic Right-to-Left (RTL) line detection
 *****************************************************************************/
static int is_arabic_char(VMWCHAR ch) {
    return (ch >= 0x0600 && ch <= 0x06FF) ||
           (ch >= 0x0750 && ch <= 0x077F) ||
           (ch >= 0xFB50 && ch <= 0xFDFF) ||
           (ch >= 0xFE70 && ch <= 0xFEFF);
}

static int line_has_arabic(const VMWCHAR *s) {
    int i;
    for (i = 0; s[i] != 0; i++) {
        if (is_arabic_char(s[i])) return 1;
    }
    return 0;
}

/*****************************************************************************
- Helper: Build full path for bookmark database (e.g., E:\textvp_pos.dat)
 *****************************************************************************/
static void get_bookmark_path(VMWSTR out_path) {
    VMWCHAR fname[32];
    vm_ascii_to_ucs2(fname, sizeof(fname), "textvp_pos.dat");
    create_auto_full_path_name(out_path, fname);
}

/*****************************************************************************
- Helper: Apply a BookmarkRecord to the active reading state (returns 1 if file valid)
 *****************************************************************************/
static VMINT apply_bookmark_record(const BookmarkRecord *rec) {
    VMFILE f_chk;
    VMINT fsize = 0;

    if (rec->file_path[0] == 0) {
        return 0;
    }

    f_chk = vm_file_open((VMWSTR)rec->file_path, MODE_READ, FALSE);
    if (f_chk < 0) {
        return 0;
    }

    vm_file_seek(f_chk, 0, BASE_END);
    fsize = vm_file_tell(f_chk);
    vm_file_close(f_chk);

    if (fsize <= 0) {
        return 0;
    }

    vm_wstrcpy(file_pathw, (VMWSTR)rec->file_path);
    endFlPosition = fsize;
    pageStartPos = (rec->pageStartPos >= 0 && rec->pageStartPos < fsize) ? rec->pageStartPos : 0;
    dynamicPosition = pageStartPos;
    pageCounter = (rec->pageCounter >= 1) ? rec->pageCounter : 1;
    g_font_mode = (rec->font_mode == 1) ? 1 : 0;
    g_dark_mode = (rec->dark_mode == 0) ? 0 : 1;
    pageHistoryCount = 0;
    lapu_kiekis = 0;
    simbl_kiek_pirm_lape = 0;
    g_unsaved_turns = 0;

    return 1;
}

/*****************************************************************************
- save_bookmark: Upsert current book at index 0 (Most Recently Used, max 100)
 *****************************************************************************/
void save_bookmark(void) {
    VMWCHAR bm_path[100];
    VMWCHAR tmp_path[100];
    VMWCHAR tmp_name[32];
    VMFILE f_in;
    VMFILE f_out;
    VMUINT nread = 0;
    VMUINT written = 0;
    BookmarkHeader hdr;
    BookmarkRecord cur;
    BookmarkRecord item;
    int existing_count = 0;
    int kept = 0;
    int i;

    if (file_pathw[0] == 0) {
        return;
    }

    memset(&cur, 0, sizeof(cur));
    vm_wstrcpy(cur.file_path, file_pathw);
    cur.pageStartPos = pageStartPos;
    cur.pageCounter = pageCounter;
    cur.font_mode = g_font_mode;
    cur.dark_mode = g_dark_mode;

    get_bookmark_path(bm_path);
    vm_ascii_to_ucs2(tmp_name, sizeof(tmp_name), "textvp_pos.tmp");
    create_auto_full_path_name(tmp_path, tmp_name);

    f_in = vm_file_open(bm_path, MODE_READ, TRUE);
    if (f_in >= 0) {
        memset(&hdr, 0, sizeof(hdr));
        vm_file_read(f_in, &hdr, sizeof(hdr), &nread);
        if (nread == sizeof(hdr) && hdr.magic == BOOKMARK_MAGIC && hdr.count > 0) {
            existing_count = (hdr.count > MAX_BOOKMARKS) ? MAX_BOOKMARKS : hdr.count;
            for (i = 0; i < existing_count && kept < (MAX_BOOKMARKS - 1); i++) {
                memset(&item, 0, sizeof(item));
                vm_file_read(f_in, &item, sizeof(item), &nread);
                if (nread != sizeof(item)) {
                    break;
                }
                if (item.file_path[0] != 0 && vm_wstrcmp(item.file_path, cur.file_path) != 0) {
                    kept++;
                }
            }
        }
        vm_file_close(f_in);
    }

    f_out = vm_file_open(tmp_path, MODE_CREATE_ALWAYS_WRITE, TRUE);
    if (f_out < 0) {
        return;
    }

    hdr.magic = BOOKMARK_MAGIC;
    hdr.count = 1 + kept;
    vm_file_write(f_out, &hdr, sizeof(hdr), &written);
    vm_file_write(f_out, &cur, sizeof(cur), &written);

    if (kept > 0) {
        f_in = vm_file_open(bm_path, MODE_READ, TRUE);
        if (f_in >= 0) {
            BookmarkHeader old_hdr;
            int copied = 0;
            vm_file_read(f_in, &old_hdr, sizeof(old_hdr), &nread);
            for (i = 0; i < existing_count && copied < kept; i++) {
                memset(&item, 0, sizeof(item));
                vm_file_read(f_in, &item, sizeof(item), &nread);
                if (nread != sizeof(item)) {
                    break;
                }
                if (item.file_path[0] != 0 && vm_wstrcmp(item.file_path, cur.file_path) != 0) {
                    vm_file_write(f_out, &item, sizeof(item), &written);
                    copied++;
                }
            }
            vm_file_close(f_in);
        }
    }

    vm_file_close(f_out);
    vm_file_delete(bm_path);
    vm_file_rename(tmp_path, bm_path);
    g_unsaved_turns = 0;
}

/*****************************************************************************
- load_bookmark_for_path: Look up a specific book in the database (returns 1 if found)
 *****************************************************************************/
VMINT load_bookmark_for_path(VMWSTR target_path) {
    VMWCHAR bm_path[100];
    VMFILE f_bm;
    VMUINT nread = 0;
    BookmarkHeader hdr;
    BookmarkRecord item;
    int count;
    int i;

    if (target_path == NULL || target_path[0] == 0) {
        return 0;
    }

    get_bookmark_path(bm_path);
    f_bm = vm_file_open(bm_path, MODE_READ, TRUE);
    if (f_bm < 0) {
        return 0;
    }

    memset(&hdr, 0, sizeof(hdr));
    vm_file_read(f_bm, &hdr, sizeof(hdr), &nread);
    if (nread != sizeof(hdr) || hdr.magic != BOOKMARK_MAGIC || hdr.count <= 0) {
        vm_file_close(f_bm);
        return 0;
    }

    count = (hdr.count > MAX_BOOKMARKS) ? MAX_BOOKMARKS : hdr.count;
    for (i = 0; i < count; i++) {
        memset(&item, 0, sizeof(item));
        vm_file_read(f_bm, &item, sizeof(item), &nread);
        if (nread != sizeof(item)) {
            break;
        }
        if (vm_wstrcmp(item.file_path, target_path) == 0) {
            vm_file_close(f_bm);
            return apply_bookmark_record(&item);
        }
    }

    vm_file_close(f_bm);
    return 0;
}

/*****************************************************************************
- load_latest_bookmark: Restore the most recently read book on startup
 *****************************************************************************/
VMINT load_latest_bookmark(void) {
    VMWCHAR bm_path[100];
    VMFILE f_bm;
    VMUINT nread = 0;
    BookmarkHeader hdr;
    BookmarkRecord item;
    int count;
    int i;

    get_bookmark_path(bm_path);
    f_bm = vm_file_open(bm_path, MODE_READ, TRUE);
    if (f_bm < 0) {
        return 0;
    }

    memset(&hdr, 0, sizeof(hdr));
    vm_file_read(f_bm, &hdr, sizeof(hdr), &nread);
    if (nread != sizeof(hdr) || hdr.magic != BOOKMARK_MAGIC || hdr.count <= 0) {
        vm_file_close(f_bm);
        return 0;
    }

    count = (hdr.count > MAX_BOOKMARKS) ? MAX_BOOKMARKS : hdr.count;
    for (i = 0; i < count; i++) {
        memset(&item, 0, sizeof(item));
        vm_file_read(f_bm, &item, sizeof(item), &nread);
        if (nread != sizeof(item)) {
            break;
        }
        if (apply_bookmark_record(&item)) {
            vm_file_close(f_bm);
            return 1;
        }
    }

    vm_file_close(f_bm);
    return 0;
}

/*****************************************************************************
- Helper: Return active font line height in pixels
 *****************************************************************************/
VMINT get_line_height(void) {
    VMINT h = vm_graphic_get_character_height();
    if (h <= 0) {
        h = (g_font_mode == 1) ? 20 : 14;
    }
    return h + LINE_GAP;
}

/*****************************************************************************
- Helper: Return how many lines safely fit within top/bottom bezel margins
 *****************************************************************************/
VMINT get_lines_per_page(void) {
    VMINT avail_h = My_screen_height - MARGIN_TOP - MARGIN_BOTTOM;
    VMINT lh = get_line_height();
    VMINT lines = avail_h / lh;
    if (lines < 1) lines = 1;
    if (lines > MAX_DISPLAY_LINES) lines = MAX_DISPLAY_LINES;
    return lines;
}

/*****************************************************************************
- Helper: UTF-8 sequence byte length so multi-byte characters never split
 *****************************************************************************/
static int utf8_char_bytes(unsigned char c) {
    if ((c & 0x80) == 0x00) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

/*****************************************************************************
- Helper: Step backward ~1 page cleanly on a word/line boundary when history is empty
 *****************************************************************************/
static int find_prev_page_offset(int current_pos, int step) {
    VMFILE f_back;
    VMUINT nread = 0;
    char scan[64];
    int raw_start = current_pos - step;
    int i;

    if (raw_start <= 0) {
        return 0;
    }

    f_back = vm_file_open(file_pathw, MODE_READ, FALSE);
    if (f_back < 0) {
        return raw_start;
    }

    vm_file_seek(f_back, raw_start, BASE_BEGIN);
    vm_file_read(f_back, scan, sizeof(scan), &nread);
    vm_file_close(f_back);

    for (i = 0; i < (int)nread && (raw_start + i + 1) < current_pos; i++) {
        if (scan[i] == '\n') {
            return raw_start + i + 1;
        }
    }
    for (i = 0; i < (int)nread && (raw_start + i + 1) < current_pos; i++) {
        if (scan[i] == ' ' || scan[i] == '\t') {
            return raw_start + i + 1;
        }
    }

    return raw_start;
}

/* ============================================================================
 *  Anchored StarDict Lookup & Word Cursor Helpers
 * ============================================================================ */

static int is_ucs2_letter(VMWCHAR ch) {
    if (ch >= L'A' && ch <= L'Z') return 1;
    if (ch >= L'a' && ch <= L'z') return 1;
    if (ch >= 0x00C0 && ch <= 0x024F) return 1; /* Umlauts, sharp-s, Latin ext */
    return 0;
}

static void build_screen_words(void) {
    int r, c, len;
    VMWCHAR tmp[MAX_LINE_CHARS + 2];

    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
    g_scr_word_count = 0;

    for (r = 0; r < currentLineCount && g_scr_word_count < MAX_SCREEN_WORDS; r++) {
        len = vm_wstrlen(oneDisplay[r]);
        c = 0;
        while (c < len && g_scr_word_count < MAX_SCREEN_WORDS) {
            int start, wlen;
            while (c < len && !is_ucs2_letter(oneDisplay[r][c])) {
                c++;
            }
            if (c >= len) break;
            start = c;
            while (c < len && (is_ucs2_letter(oneDisplay[r][c]) ||
                   (oneDisplay[r][c] == L'-' && c + 1 < len && is_ucs2_letter(oneDisplay[r][c + 1])))) {
                c++;
            }
            wlen = c - start;
            if (wlen > 0) {
                ScreenWord *sw = &g_scr_words[g_scr_word_count++];
                sw->row = r;
                sw->col_start = start;
                sw->len = wlen;

                if (start > 0) {
                    vm_wstrncpy(tmp, oneDisplay[r], start);
                    tmp[start] = 0;
                    sw->x = MARGIN_LEFT + vm_graphic_get_string_width(tmp);
                } else {
                    sw->x = MARGIN_LEFT;
                }

                vm_wstrncpy(tmp, &oneDisplay[r][start], wlen);
                tmp[wlen] = 0;
                sw->w = vm_graphic_get_string_width(tmp);
            }
        }
    }
    if (g_scr_word_sel >= g_scr_word_count) {
        g_scr_word_sel = (g_scr_word_count > 0) ? (g_scr_word_count - 1) : 0;
    }
}

static void strip_dict_markup(char *s) {
    char *r = s;
    char *w = s;
    while (*r) {
        if (*r == '<') {
            if (!strncmp(r, "<br", 3) || !strncmp(r, "</p", 3) ||
                !strncmp(r, "</div", 5) || !strncmp(r, "</li", 4)) {
                *w++ = '\n';
            }
            while (*r && *r != '>') r++;
            if (*r == '>') r++;
        } else if (*r == '&') {
            if (!strncmp(r, "&amp;", 5))       { *w++ = '&';  r += 5; }
            else if (!strncmp(r, "&lt;", 4))   { *w++ = '<';  r += 4; }
            else if (!strncmp(r, "&gt;", 4))   { *w++ = '>';  r += 4; }
            else if (!strncmp(r, "&quot;", 6)) { *w++ = '"';  r += 6; }
            else if (!strncmp(r, "&apos;", 6)) { *w++ = '\''; r += 6; }
            else if (!strncmp(r, "&nbsp;", 6)) { *w++ = ' ';  r += 6; }
            else { *w++ = *r++; }
        } else if (*r == '\r') {
            r++;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

static VMUINT32 sd_read_be32(const unsigned char *p) {
    return ((VMUINT32)p[0] << 24) |
           ((VMUINT32)p[1] << 16) |
           ((VMUINT32)p[2] << 8)  |
           ((VMUINT32)p[3]);
}

static int sd_read_idx_at(VMFILE f, VMINT pos, char *w, int max_w, VMUINT32 *off, VMUINT32 *len) {
    unsigned char buf[160];
    VMUINT nread = 0;
    int i;
    vm_file_seek(f, pos, BASE_BEGIN);
    vm_file_read(f, buf, sizeof(buf), &nread);
    for (i = 0; i < (int)nread - 8; i++) {
        if (buf[i] == '\0') {
            int n = (i < max_w - 1) ? i : (max_w - 1);
            memcpy(w, buf, n);
            w[n] = '\0';
            *off = sd_read_be32(&buf[i + 1]);
            *len = sd_read_be32(&buf[i + 5]);
            return i + 9;
        }
    }
    return 0;
}

static int sd_valid_boundary(VMFILE f, VMINT pos, VMINT idx_sz) {
    char w1[128], w2[128];
    VMUINT32 o1, l1, o2, l2;
    int s1 = sd_read_idx_at(f, pos, w1, sizeof(w1), &o1, &l1);
    int s2;
    if (s1 <= 9 || l1 == 0 || l1 > 500000 || (unsigned char)w1[0] < 0x20) return 0;
    if (pos + s1 == idx_sz) return 1;
    s2 = sd_read_idx_at(f, pos + s1, w2, sizeof(w2), &o2, &l2);
    return (s2 > 9 && l2 > 0 && l2 <= 500000 && (unsigned char)w2[0] >= 0x20 && strcmp(w1, w2) <= 0);
}

static void sd_ensure_anchors(VMFILE f, VMINT idx_sz) {
    int k, i;
    unsigned char scan[320];
    VMUINT nread;
    if (g_idx_anchor_size == idx_sz) return;
    g_idx_anchors[0] = 0;
    for (k = 1; k < NUM_IDX_ANCHORS; k++) {
        VMINT approx = (VMINT)(((long long)idx_sz * k) / NUM_IDX_ANCHORS);
        VMINT found = -1;
        nread = 0;
        vm_file_seek(f, approx, BASE_BEGIN);
        vm_file_read(f, scan, sizeof(scan), &nread);
        for (i = 0; i < (int)nread - 12; i++) {
            if (scan[i] == '\0' && sd_valid_boundary(f, approx + i + 9, idx_sz)) {
                found = approx + i + 9;
                break;
            }
        }
        g_idx_anchors[k] = (found > g_idx_anchors[k - 1]) ? found : g_idx_anchors[k - 1];
    }
    g_idx_anchor_size = idx_sz;
}

/* Collects up to max_hits matching (offset, length) pairs, preferring shorter core definitions */
static int sd_find_word_multi(VMFILE f, VMINT idx_sz, const char *target,
                              VMUINT32 *offs, VMUINT32 *lens, int max_hits) {
    int lo = 0, hi = NUM_IDX_ANCHORS - 1;
    VMINT cur, cpos = -1;
    unsigned char chunk[4096];
    int cvalid = 0;
    char w[128];
    int hits = 0;
    int scanned = 0;

    sd_ensure_anchors(f, idx_sz);

    /* Find the LAST anchor strictly less than target so we never miss duplicate keys */
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        VMUINT32 tmp_o, tmp_l;
        if (sd_read_idx_at(f, g_idx_anchors[mid], w, sizeof(w), &tmp_o, &tmp_l) <= 0) {
            hi = mid - 1;
            continue;
        }
        if (strcmp(w, target) < 0) lo = mid;
        else hi = mid - 1;
    }

    cur = g_idx_anchors[lo];
    while (cur < idx_sz && scanned < 200) {
        int rel, i, n, cmp;
        if (cpos < 0 || cur < cpos || (cur - cpos) > cvalid - 160) {
            VMUINT nr = 0;
            cpos = cur;
            vm_file_seek(f, cpos, BASE_BEGIN);
            vm_file_read(f, chunk, sizeof(chunk), &nr);
            cvalid = (int)nr;
            if (cvalid <= 9) break;
        }
        rel = (int)(cur - cpos);
        for (i = rel; i < cvalid - 8 && chunk[i] != '\0'; i++) {}
        if (i >= cvalid - 8) break;
        n = ((i - rel) < (int)sizeof(w) - 1) ? (i - rel) : ((int)sizeof(w) - 1);
        memcpy(w, &chunk[rel], n);
        w[n] = '\0';

        cmp = strcmp(w, target);
        if (cmp == 0) {
            VMUINT32 o = sd_read_be32(&chunk[i + 1]);
            VMUINT32 l = sd_read_be32(&chunk[i + 5]);
            int dup = 0, m;
            scanned++;
            for (m = 0; m < hits; m++) {
                if (offs[m] == o) {
                    dup = 1;
                    break;
                }
            }
            if (!dup) {
                if (hits < max_hits) {
                    offs[hits] = o;
                    lens[hits] = l;
                    hits++;
                } else {
                    /* Replace longest existing entry if this one is more concise */
                    int worst = 0;
                    for (m = 1; m < hits; m++) {
                        if (lens[m] > lens[worst]) worst = m;
                    }
                    if (l < lens[worst]) {
                        offs[worst] = o;
                        lens[worst] = l;
                    }
                }
            }
        } else if (cmp > 0) {
            break;
        }
        cur += (i - rel) + 9;
    }
    return hits;
}

static int sd_lookup_german(VMFILE f, VMINT sz, const char *word,
                            VMUINT32 *offs, VMUINT32 *lens, int max_hits) {
    static const char *suf[] = { "", "en", "e", "er", "es", "em", "n", "s", "t", "te", "ten", NULL };
    char low[96], cap[96], stem[96];
    int i = 0, j = 0, k, wlen, hits;

    hits = sd_find_word_multi(f, sz, word, offs, lens, max_hits);
    if (hits > 0) return hits;

    while (word[i] && j < 94) {
        unsigned char c = (unsigned char)word[i];
        if (c >= 'A' && c <= 'Z') {
            low[j++] = (char)(c + 32);
            i++;
        } else if (c == 0xC3 && ((unsigned char)word[i + 1] == 0x84 ||
                                  (unsigned char)word[i + 1] == 0x96 ||
                                  (unsigned char)word[i + 1] == 0x9C)) {
            low[j++] = (char)0xC3;
            low[j++] = (char)(word[i + 1] + 0x20);
            i += 2;
        } else {
            low[j++] = word[i++];
        }
    }
    low[j] = '\0';
    wlen = j;

    for (k = 0; suf[k] != NULL; k++) {
        int slen = (int)strlen(suf[k]);
        if (k > 0 && wlen - slen < 3) continue;
        if (slen > 0 && strcmp(low + wlen - slen, suf[k]) != 0) continue;
        memcpy(stem, low, wlen - slen);
        stem[wlen - slen] = '\0';

        hits = sd_find_word_multi(f, sz, stem, offs, lens, max_hits);
        if (hits > 0) return hits;

        strcpy(cap, stem);
        if (cap[0] >= 'a' && cap[0] <= 'z') cap[0] -= 32;
        else if ((unsigned char)cap[0] == 0xC3 && ((unsigned char)cap[1] == 0xA4 ||
                 (unsigned char)cap[1] == 0xB6 || (unsigned char)cap[1] == 0xBC)) {
            cap[1] -= 0x20;
        }
        if (strcmp(cap, stem) != 0) {
            hits = sd_find_word_multi(f, sz, cap, offs, lens, max_hits);
            if (hits > 0) return hits;
        }

        if (k > 0 && strlen(stem) + 2 < sizeof(stem)) {
            strcat(stem, "en");
            hits = sd_find_word_multi(f, sz, stem, offs, lens, max_hits);
            if (hits > 0) return hits;
        }
    }
    return 0;
}

static void ucs2_to_utf8_clean(const VMWCHAR *src, int count, char *dst, int max_bytes) {
    int i, j = 0;
    for (i = 0; i < count && src[i] != 0; i++) {
        VMUINT16 ch = (VMUINT16)src[i];
        if (ch < 0x80) {
            if (j + 1 >= max_bytes) break;
            dst[j++] = (char)ch;
        } else if (ch < 0x800) {
            if (j + 2 >= max_bytes) break;
            dst[j++] = (char)(0xC0 | (ch >> 6));
            dst[j++] = (char)(0x80 | (ch & 0x3F));
        } else {
            if (j + 3 >= max_bytes) break;
            dst[j++] = (char)(0xE0 | (ch >> 12));
            dst[j++] = (char)(0x80 | ((ch >> 6) & 0x3F));
            dst[j++] = (char)(0x80 | (ch & 0x3F));
        }
    }
    dst[j] = '\0';
}

static void wrap_utf8_to_dict_lines(const char *utf8) {
    int max_w = My_screen_width - MARGIN_LEFT - MARGIN_RIGHT;
    char line[256] = "";
    char tok[128];
    char test[256];
    VMWCHAR ucs2_tmp[MAX_LINE_CHARS + 4];
    int llen = 0;
    const char *p = utf8;

    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
    memset(g_dict_lines, 0, sizeof(g_dict_lines));
    g_dict_line_count = 0;

    while (*p && g_dict_line_count < DICT_MAX_LINES) {
        int tlen = 0;
        if (*p == '\n') {
            if (llen > 0) {
                memset(ucs2_tmp, 0, sizeof(ucs2_tmp));
                vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, line, (VMCHAR *)ucs2_tmp, sizeof(ucs2_tmp) - 2);
                vm_wstrncpy(g_dict_lines[g_dict_line_count], ucs2_tmp, MAX_LINE_CHARS - 1);
            }
            g_dict_line_count++;
            llen = 0;
            line[0] = '\0';
            p++;
            continue;
        }
        if (*p == ' ' || *p == '\t') {
            tok[tlen++] = ' ';
            p++;
        } else {
            while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' && tlen < 120) {
                int cb = utf8_char_bytes((unsigned char)*p);
                int b;
                for (b = 0; b < cb && *p; b++) tok[tlen++] = *p++;
            }
        }
        tok[tlen] = '\0';
        if (llen == 0 && tok[0] == ' ') continue;

        if (llen + tlen < (int)sizeof(line) - 1) {
            strcpy(test, line);
            strcat(test, tok);
            memset(ucs2_tmp, 0, sizeof(ucs2_tmp));
            vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, test, (VMCHAR *)ucs2_tmp, sizeof(ucs2_tmp) - 2);
            if (vm_graphic_get_string_width(ucs2_tmp) <= max_w || llen == 0) {
                strcpy(line, test);
                llen += tlen;
            } else {
                memset(ucs2_tmp, 0, sizeof(ucs2_tmp));
                vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, line, (VMCHAR *)ucs2_tmp, sizeof(ucs2_tmp) - 2);
                vm_wstrncpy(g_dict_lines[g_dict_line_count++], ucs2_tmp, MAX_LINE_CHARS - 1);
                llen = 0;
                line[0] = '\0';
                if (tok[0] != ' ') {
                    strcpy(line, tok);
                    llen = tlen;
                }
            }
        }
    }

    if (llen > 0 && g_dict_line_count < DICT_MAX_LINES) {
        memset(ucs2_tmp, 0, sizeof(ucs2_tmp));
        vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, line, (VMCHAR *)ucs2_tmp, sizeof(ucs2_tmp) - 2);
        vm_wstrncpy(g_dict_lines[g_dict_line_count++], ucs2_tmp, MAX_LINE_CHARS - 1);
    }
}

static void draw_dict_popup(void) {
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();
    int line_h = get_line_height();
    int hdr_h = line_h + 4;
    int bot_y = My_screen_height - 18;
    int y = hdr_h + 3;
    int i;
    VMCHAR footer_a[48];
    VMWCHAR footer_w[48];

    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
    vm_graphic_fill_rect(buffer, 0, 0, My_screen_width, My_screen_height, bg, bg);

    /* Inverted header bar with queried word */
    vm_graphic_fill_rect(buffer, 0, 0, My_screen_width, hdr_h, fg, fg);
    vm_graphic_textout(buffer, MARGIN_LEFT, 2, g_dict_title, wstrlen(g_dict_title), bg);

    for (i = g_dict_scroll; i < g_dict_line_count && (y + line_h) <= bot_y; i++) {
        if (g_dict_lines[i][0] != 0) {
            if (line_has_arabic(g_dict_lines[i])) {
                VMINT line_w = vm_graphic_get_string_width(g_dict_lines[i]);
                VMINT rx = My_screen_width - MARGIN_RIGHT - line_w;
                if (rx < MARGIN_LEFT) rx = MARGIN_LEFT;
                vm_graphic_textout(buffer, rx, y, g_dict_lines[i], wstrlen(g_dict_lines[i]), fg);
            } else {
                vm_graphic_textout(buffer, MARGIN_LEFT, y, g_dict_lines[i], wstrlen(g_dict_lines[i]), fg);
            }
        }
        y += line_h;
    }

    /* Footer */
    vm_font_set_font_size(VM_SMALL_FONT);
    vm_graphic_fill_rect(buffer, 0, My_screen_height - 16, My_screen_width, 16, fg, fg);
    sprintf(footer_a, "OK:Words  0:Read (%d/%d)", g_dict_scroll + 1,
            (g_dict_line_count > 0) ? g_dict_line_count : 1);
    vm_ascii_to_ucs2(footer_w, sizeof(footer_w), footer_a);
    vm_graphic_textout(buffer, MARGIN_LEFT, My_screen_height - 15, footer_w, wstrlen(footer_w), bg);
    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);

    vm_graphic_flush_layer(layer_hdl, 1);
}

static void lookup_selected_word(void) {
    ScreenWord *sw;
    VMWCHAR idx_path[100], dat_path[100], fname[32];
    VMFILE f_idx, f_dat;
    VMUINT idx_sz = 0, nread = 0;
    VMUINT32 offs[6], lens[6];
    char query_utf8[96];
    char raw_def[DICT_RAW_MAX];
    int n, hits, h, out_pos = 0;

    if (g_scr_word_count <= 0 || g_scr_word_sel < 0 || g_scr_word_sel >= g_scr_word_count) {
        return;
    }

    sw = &g_scr_words[g_scr_word_sel];
    n = (sw->len < 63) ? sw->len : 63;
    vm_wstrncpy(g_dict_title, &oneDisplay[sw->row][sw->col_start], n);
    g_dict_title[n] = 0;

    ucs2_to_utf8_clean(g_dict_title, n, query_utf8, sizeof(query_utf8));

    vm_ascii_to_ucs2(fname, sizeof(fname), "Dict\\dict.idx");
    create_auto_full_path_name(idx_path, fname);
    vm_ascii_to_ucs2(fname, sizeof(fname), "Dict\\dict.dict");
    create_auto_full_path_name(dat_path, fname);

    f_idx = vm_file_open(idx_path, MODE_READ, TRUE);
    f_dat = vm_file_open(dat_path, MODE_READ, TRUE);

    if (f_idx < 0 || f_dat < 0) {
        if (f_idx >= 0) vm_file_close(f_idx);
        if (f_dat >= 0) vm_file_close(f_dat);
        wrap_utf8_to_dict_lines("Missing dictionary files:\nDict\\dict.idx\nDict\\dict.dict");
    } else {
        vm_file_getfilesize(f_idx, &idx_sz);
        hits = sd_lookup_german(f_idx, (VMINT)idx_sz, query_utf8, offs, lens, 6);
        if (hits > 0) {
            raw_def[0] = '\0';
            for (h = 0; h < hits && out_pos < DICT_RAW_MAX - 32; h++) {
                VMUINT avail = (VMUINT)(DICT_RAW_MAX - 1 - out_pos);
                VMUINT to_read = (lens[h] < avail) ? lens[h] : avail;
                if (h > 0) {
                    strcpy(&raw_def[out_pos], "\n---\n");
                    out_pos += 5;
                    avail = (VMUINT)(DICT_RAW_MAX - 1 - out_pos);
                    to_read = (lens[h] < avail) ? lens[h] : avail;
                }
                vm_file_seek(f_dat, (VMINT)offs[h], BASE_BEGIN);
                vm_file_read(f_dat, &raw_def[out_pos], to_read, &nread);
                out_pos += (int)nread;
                raw_def[out_pos] = '\0';
            }
            strip_dict_markup(raw_def);
            wrap_utf8_to_dict_lines(raw_def);
        } else {
            sprintf(raw_def, "Not found:\n\"%s\"", query_utf8);
            wrap_utf8_to_dict_lines(raw_def);
        }
        vm_file_close(f_idx);
        vm_file_close(f_dat);
    }

    g_dict_scroll = 0;
    g_dict_mode = 2;
    draw_dict_popup();
}

/*****************************************************************************
- vm_main
 *****************************************************************************/
void vm_main(void) {
    layer_hdl[0] = -1;
    My_screen_width = vm_graphic_get_screen_width();
    My_screen_height = vm_graphic_get_screen_height();
    vm_reg_sysevt_callback(handle_sysevt);
    vm_reg_keyboard_callback(handle_keyevt);
    g_font_mode = 0;
    g_dark_mode = 1;
    g_dict_mode = 0;
    checkFileExist();
    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
}

/*****************************************************************************
- handle_sysevt
 *****************************************************************************/
void handle_sysevt(VMINT message, VMINT param) {
    switch (message) {
        case VM_MSG_CREATE:
        case VM_MSG_ACTIVE:
            layer_hdl[0] = vm_graphic_create_layer(0, 0, My_screen_width, My_screen_height, -1);
            vm_graphic_set_clip(0, 0, My_screen_width, My_screen_height);
            buffer = vm_graphic_get_layer_buffer(layer_hdl[0]);
            vm_switch_power_saving_mode(turn_off_mode);
            break;

        case VM_MSG_PAINT:
            vm_switch_power_saving_mode(turn_off_mode);

            if (trigeris1 == 1) { trigeris2 = 1; }
            if (trigeris == 0) { trigeris1 = 1; }
            if (trigeris2 == 1) {
                save_bookmark();
                vm_exit_app();
            }

            if (g_dict_mode == 2) {
                draw_dict_popup();
            } else {
                vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
                dynamicPosition = pageStartPos;
                mre_read_file_display(file_pathw);
            }
            break;

        case VM_MSG_INACTIVE:
            save_bookmark();
            vm_switch_power_saving_mode(turn_on_mode);
            if (layer_hdl[0] != -1) {
                vm_graphic_delete_layer(layer_hdl[0]);
                layer_hdl[0] = -1;
            }
            break;

        case VM_MSG_QUIT:
            save_bookmark();
            if (layer_hdl[0] != -1) {
                vm_graphic_delete_layer(layer_hdl[0]);
                layer_hdl[0] = -1;
            }
            break;
    }
}

/*****************************************************************************
- handle_keyevt
 *****************************************************************************/
void handle_keyevt(VMINT event, VMINT keycode) {
    VMWCHAR *FILE_PATH = NULL;
    VMCHAR cPageCnter[101] = {0};
    VMWCHAR cPageCnterX[101];
    VMCHAR cpercentPosition[101] = {0};
    VMWCHAR cpercentPositionX[101];
    VMCHAR cFontInfo[101] = {0};
    VMWCHAR cFontInfoX[101];
    VMCHAR cThemeInfo[101] = {0};
    VMWCHAR cThemeInfoX[101];
    int percentData = 0;

    if (event != VM_KEY_EVENT_UP) {
        return;
    }

    /* -------- Mode 2: Dictionary Definition Popup -------- */
    if (g_dict_mode == 2) {
        if (keycode == VM_KEY_DOWN || keycode == VM_KEY_NUM8) {
            if (g_dict_scroll + 1 < g_dict_line_count) {
                g_dict_scroll++;
                draw_dict_popup();
            }
        } else if (keycode == VM_KEY_UP || keycode == VM_KEY_NUM2) {
            if (g_dict_scroll > 0) {
                g_dict_scroll--;
                draw_dict_popup();
            }
        } else if (keycode == VM_KEY_OK || keycode == VM_KEY_NUM5 ||
                   keycode == VM_KEY_LEFT || keycode == VM_KEY_NUM4) {
            g_dict_mode = 1;
            fromArrToDisplay();
        } else if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_RIGHT_SOFTKEY) {
            g_dict_mode = 0;
            fromArrToDisplay();
        }
        return;
    }

    /* -------- Mode 1: On-Page Word Selection Cursor -------- */
    if (g_dict_mode == 1) {
        if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_RIGHT_SOFTKEY) {
            g_dict_mode = 0;
            fromArrToDisplay();
        } else if (keycode == VM_KEY_LEFT || keycode == VM_KEY_NUM4) {
            if (g_scr_word_sel > 0) {
                g_scr_word_sel--;
                fromArrToDisplay();
            }
        } else if (keycode == VM_KEY_RIGHT || keycode == VM_KEY_NUM6) {
            if (g_scr_word_sel + 1 < g_scr_word_count) {
                g_scr_word_sel++;
                fromArrToDisplay();
            }
        } else if (keycode == VM_KEY_UP || keycode == VM_KEY_NUM2) {
            g_scr_word_sel = (g_scr_word_sel >= 4) ? (g_scr_word_sel - 4) : 0;
            fromArrToDisplay();
        } else if (keycode == VM_KEY_DOWN || keycode == VM_KEY_NUM8) {
            g_scr_word_sel = (g_scr_word_sel + 4 < g_scr_word_count) ? (g_scr_word_sel + 4) : (g_scr_word_count - 1);
            fromArrToDisplay();
        } else if (keycode == VM_KEY_OK || keycode == VM_KEY_NUM5) {
            lookup_selected_word();
        }
        return;
    }

    /* -------- Mode 0: Normal Reading Mode -------- */

    /* Exit app */
    if (keycode == VM_KEY_RIGHT_SOFTKEY) {
        save_bookmark();
        if (layer_hdl[0] != -1) {
            vm_graphic_delete_layer(layer_hdl[0]);
            layer_hdl[0] = -1;
        }
        vm_exit_app();
        return;
    }

    /* Open file selector (Left Softkey OR Num 3) */
    if (keycode == VM_KEY_LEFT_SOFTKEY || keycode == VM_KEY_NUM3) {
        save_bookmark();
        vm_selector_run(0, FILE_PATH, file);
        return;
    }

    /* '0' or 'OK': Enter Word Lookup Mode on current page */
    if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_OK) {
        if (g_scr_word_count > 0) {
            g_scr_word_sel = 0;
            g_dict_mode = 1;
            fromArrToDisplay();
        }
        return;
    }

    /* '*' (STAR): Toggle Font Size between Normal and Large */
    if (keycode == VM_KEY_STAR) {
        g_font_mode = (g_font_mode == 0) ? 1 : 0;
        vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);

        lapu_kiekis = 0;
        simbl_kiek_pirm_lape = 0;
        dynamicPosition = pageStartPos;
        mre_read_file_display(file_pathw);
        save_bookmark();
        return;
    }

    /* '#' (POUND): Toggle Dark Mode (default) / Light Mode */
    if (keycode == VM_KEY_POUND) {
        g_dark_mode = g_dark_mode ? 0 : 1;
        fromArrToDisplay();
        save_bookmark();
        return;
    }

    /* DOWN: Next Page */
    if (keycode == VM_KEY_DOWN) {
        if (dynamicPosition < endFlPosition) {
            if (pageHistoryCount < MAX_PAGE_HISTORY) {
                pageHistory[pageHistoryCount++] = pageStartPos;
            }
            pageStartPos = dynamicPosition;
            pageCounter++;
            mre_read_file_display(file_pathw);
            g_unsaved_turns++;
            if (g_unsaved_turns >= 5 || dynamicPosition >= endFlPosition) {
                save_bookmark();
            }
        }
        return;
    }

    /* UP: Previous Page */
    if (keycode == VM_KEY_UP) {
        if (pageHistoryCount > 0) {
            pageStartPos = pageHistory[--pageHistoryCount];
            if (pageCounter > 1) pageCounter--;
            dynamicPosition = pageStartPos;
            mre_read_file_display(file_pathw);
            g_unsaved_turns++;
            if (g_unsaved_turns >= 5) {
                save_bookmark();
            }
        } else if (pageStartPos > 0) {
            int step = (simbl_kiek_pirm_lape > 0) ? simbl_kiek_pirm_lape : 380;
            pageStartPos = find_prev_page_offset(pageStartPos, step);
            if (pageStartPos == 0) {
                pageCounter = 1;
            } else if (pageCounter > 1) {
                pageCounter--;
            }
            dynamicPosition = pageStartPos;
            mre_read_file_display(file_pathw);
            save_bookmark();
        }
        return;
    }

    /* NUM 1: Show Page / Percentage / Font / Theme Info */
    if (keycode == VM_KEY_NUM1) {
        if (lapu_kiekis < 1) { lapu_kiekis = 1; }
        if (pageCounter > lapu_kiekis) { lapu_kiekis = pageCounter; }

        vertical_scrolling_ucs2_text(file_pathw);

        sprintf(cPageCnter, "Page # %d of %d", pageCounter + plusPage, lapu_kiekis + plusPage);
        vm_ascii_to_ucs2(cPageCnterX, (strlen(cPageCnter) + 1) * 2, cPageCnter);
        vertical_scrolling_ucs2_text(cPageCnterX);

        if (endFlPosition > 0) {
            percentData = (dynamicPosition * 100) / endFlPosition;
        }
        if (dynamicPosition >= endFlPosition) { percentData = 100; }

        sprintf(cpercentPosition, "Percent: %d%%", percentData);
        vm_ascii_to_ucs2(cpercentPositionX, (strlen(cpercentPosition) + 1) * 2, cpercentPosition);
        vertical_scrolling_ucs2_text(cpercentPositionX);

        sprintf(cFontInfo, "Font (*): %s", g_font_mode == 1 ? "Large" : "Normal");
        vm_ascii_to_ucs2(cFontInfoX, (strlen(cFontInfo) + 1) * 2, cFontInfo);
        vertical_scrolling_ucs2_text(cFontInfoX);

        sprintf(cThemeInfo, "Theme (#): %s", g_dark_mode ? "Dark" : "Light");
        vm_ascii_to_ucs2(cThemeInfoX, (strlen(cThemeInfo) + 1) * 2, cThemeInfo);
        vertical_scrolling_ucs2_text(cThemeInfoX);

        filledDsplByLines = 0;
        return;
    }

    /* NUM 7: Jump to Start of File */
    if (keycode == VM_KEY_NUM7) {
        pageHistoryCount = 0;
        pageStartPos = 0;
        dynamicPosition = 0;
        pageCounter = 1;
        mre_read_file_display(file_pathw);
        save_bookmark();
        return;
    }

    /* NUM 9: Jump to End of File */
    if (keycode == VM_KEY_NUM9) {
        int step = (simbl_kiek_pirm_lape > 0) ? simbl_kiek_pirm_lape : 380;
        if (endFlPosition > step) {
            if (pageHistoryCount < MAX_PAGE_HISTORY) {
                pageHistory[pageHistoryCount++] = pageStartPos;
            }
            pageStartPos = endFlPosition - step;
            dynamicPosition = pageStartPos;
            if (lapu_kiekis > 0) pageCounter = lapu_kiekis;
            mre_read_file_display(file_pathw);
            save_bookmark();
        }
        return;
    }

    /* NUM 5: Jump Forward ~5 Pages */
    if (keycode == VM_KEY_NUM5) {
        int step = (simbl_kiek_pirm_lape > 0) ? simbl_kiek_pirm_lape : 380;
        int target = pageStartPos + (step * 5);
        if (endFlPosition > step) {
            if (pageHistoryCount < MAX_PAGE_HISTORY) {
                pageHistory[pageHistoryCount++] = pageStartPos;
            }
            if (target >= endFlPosition - step) {
                target = endFlPosition - step;
                if (lapu_kiekis > 0) pageCounter = lapu_kiekis;
            } else {
                pageCounter += 5;
            }
            pageStartPos = target;
            dynamicPosition = target;
            mre_read_file_display(file_pathw);
            save_bookmark();
        }
        return;
    }

    /* NUM 4: Jump Backward ~10% */
    if (keycode == VM_KEY_NUM4) {
        int jump_bytes = endFlPosition / 10;
        if (jump_bytes > 0 && pageStartPos > 0) {
            int target = pageStartPos - jump_bytes;
            if (pageHistoryCount < MAX_PAGE_HISTORY) {
                pageHistory[pageHistoryCount++] = pageStartPos;
            }
            if (target <= 0) {
                target = 0;
                pageCounter = 1;
            } else {
                int jump_pages = (lapu_kiekis > 0) ? (lapu_kiekis / 10) : 1;
                if (jump_pages < 1) jump_pages = 1;
                pageCounter -= jump_pages;
                if (pageCounter < 1) pageCounter = 1;
            }
            pageStartPos = target;
            dynamicPosition = target;
            mre_read_file_display(file_pathw);
            save_bookmark();
        }
        return;
    }

    /* NUM 6: Jump Forward ~10% */
    if (keycode == VM_KEY_NUM6) {
        int jump_bytes = endFlPosition / 10;
        int step = (simbl_kiek_pirm_lape > 0) ? simbl_kiek_pirm_lape : 380;
        if (jump_bytes > 0 && endFlPosition > step) {
            int target = pageStartPos + jump_bytes;
            if (pageHistoryCount < MAX_PAGE_HISTORY) {
                pageHistory[pageHistoryCount++] = pageStartPos;
            }
            if (target >= endFlPosition - step) {
                target = endFlPosition - step;
                if (lapu_kiekis > 0) pageCounter = lapu_kiekis;
            } else {
                int jump_pages = (lapu_kiekis > 0) ? (lapu_kiekis / 10) : 1;
                if (jump_pages < 1) jump_pages = 1;
                pageCounter += jump_pages;
            }
            pageStartPos = target;
            dynamicPosition = target;
            mre_read_file_display(file_pathw);
            save_bookmark();
        }
        return;
    }
}

/*****************************************************************************
- file: Callback when user selects a text file (restores saved page if seen before)
 *****************************************************************************/
VMINT file(VMWCHAR *FILE_PATH, VMINT wlen) {
    (void)wlen;
    trigeris = 1;
    trigeris1 = 0;
    trigeris2 = 0;
    filledDsplByLines = 0;
    g_dict_mode = 0;

    if (!load_bookmark_for_path(FILE_PATH)) {
        vm_wstrcpy(file_pathw, FILE_PATH);
        pageCounter = 1;
        dynamicPosition = 0;
        pageStartPos = 0;
        pageHistoryCount = 0;
        lapu_kiekis = 0;
        simbl_kiek_pirm_lape = 0;

        f_read = vm_file_open(file_pathw, MODE_READ, FALSE);
        if (f_read >= 0) {
            vm_file_seek(f_read, 0, BASE_END);
            endFlPosition = vm_file_tell(f_read);
            vm_file_close(f_read);
        }
    }

    save_bookmark();
    return 0;
}

/*****************************************************************************
- mre_read_file_display: Reads one screenful with clean whole-word wrapping
 *****************************************************************************/
VMINT mre_read_file_display(VMWSTR path) {
    VMUINT nread = 0;
    char chunk[1024];
    int chunk_len = 0;
    int idx = 0;

    VMINT max_w = My_screen_width - MARGIN_LEFT - MARGIN_RIGHT;
    VMINT max_lines = get_lines_per_page();
    VMWCHAR ucs2_buf[MAX_LINE_CHARS + 4];
    char line_utf8[256];

    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);

    memset(oneDisplay, 0, sizeof(oneDisplay));
    currentLineCount = 0;
    plusPage = 0;

    f_read = vm_file_open(path, MODE_READ, FALSE);
    if (f_read < 0) {
        return -1;
    }

    vm_file_seek(f_read, pageStartPos, BASE_BEGIN);
    vm_file_read(f_read, chunk, sizeof(chunk) - 1, &nread);
    chunk_len = (int)nread;
    chunk[chunk_len] = '\0';
    vm_file_close(f_read);

    while (currentLineCount < max_lines && idx < chunk_len) {
        int line_start = idx;
        int cur = idx;
        int last_space_idx = -1;
        int last_fit_idx = -1;
        int hit_newline = 0;
        int line_end;
        int next_idx;
        int out_j;
        int k;

        while (cur < chunk_len) {
            unsigned char ch = (unsigned char)chunk[cur];
            int clen;
            int cand_bytes;

            if (ch == '\r') {
                cur++;
                continue;
            }
            if (ch == '\n') {
                hit_newline = 1;
                break;
            }

            clen = utf8_char_bytes(ch);
            if (cur + clen > chunk_len) {
                break;
            }

            cand_bytes = (cur + clen) - line_start;
            if (cand_bytes >= (int)sizeof(line_utf8) - 2) {
                break;
            }

            out_j = 0;
            for (k = line_start; k < cur + clen; k++) {
                if (chunk[k] != '\r') {
                    line_utf8[out_j++] = chunk[k];
                }
            }
            line_utf8[out_j] = '\0';

            memset(ucs2_buf, 0, sizeof(ucs2_buf));
            vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, line_utf8, (VMCHAR *)ucs2_buf, sizeof(ucs2_buf) - 2);

            if (vm_graphic_get_string_width(ucs2_buf) > max_w) {
                break;
            }

            last_fit_idx = cur + clen;
            if (ch == ' ' || ch == '\t') {
                last_space_idx = cur + clen;
            }

            cur += clen;
        }

        line_end = cur;
        next_idx = cur;

        if (hit_newline) {
            line_end = cur;
            next_idx = cur + 1;
        } else if (cur >= chunk_len) {
            line_end = chunk_len;
            next_idx = chunk_len;
        } else {
            if (last_space_idx > line_start) {
                line_end = last_space_idx;
                next_idx = last_space_idx;
                while (line_end > line_start && (chunk[line_end - 1] == ' ' || chunk[line_end - 1] == '\t')) {
                    line_end--;
                }
                while (next_idx < chunk_len && (chunk[next_idx] == ' ' || chunk[next_idx] == '\t')) {
                    next_idx++;
                }
            } else if (last_fit_idx > line_start) {
                line_end = last_fit_idx;
                next_idx = last_fit_idx;
            } else {
                int clen = utf8_char_bytes((unsigned char)chunk[line_start]);
                line_end = line_start + clen;
                next_idx = line_end;
            }
        }

        out_j = 0;
        for (k = line_start; k < line_end && out_j < (int)sizeof(line_utf8) - 2; k++) {
            if (chunk[k] != '\r' && chunk[k] != '\n') {
                line_utf8[out_j++] = chunk[k];
            }
        }
        line_utf8[out_j] = '\0';

        memset(ucs2_buf, 0, sizeof(ucs2_buf));
        if (out_j > 0) {
            vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, line_utf8, (VMCHAR *)ucs2_buf, sizeof(ucs2_buf) - 2);
            vm_wstrncpy(oneDisplay[currentLineCount], ucs2_buf, MAX_LINE_CHARS - 1);
            oneDisplay[currentLineCount][MAX_LINE_CHARS - 1] = 0;
        } else {
            oneDisplay[currentLineCount][0] = 0;
        }

        currentLineCount++;
        idx = next_idx;
    }

    dynamicPosition = pageStartPos + idx;
    if (endFlPosition > 0 && dynamicPosition > endFlPosition) {
        dynamicPosition = endFlPosition;
    }

    {
        int bytes_on_page = dynamicPosition - pageStartPos;
        if (bytes_on_page > 0 && simbl_kiek_pirm_lape == 0) {
            simbl_kiek_pirm_lape = bytes_on_page;
        }

        if (lapu_kiekis == 0 && bytes_on_page > 0 && endFlPosition > 0) {
            lapu_kiekis = endFlPosition / bytes_on_page;
            if ((endFlPosition % bytes_on_page) != 0) {
                lapu_kiekis++;
            }
        }
    }

    build_screen_words();
    fromArrToDisplay();
    return 0;
}

/*****************************************************************************
- vertical_scrolling_ucs2_text: Used for the Page/Percent/Font/Theme info overlay
 *****************************************************************************/
void vertical_scrolling_ucs2_text(VMWSTR ucs2_string) {
    int line_h = get_line_height();
    int top_pad = 0;

    if (filledDsplByLines == 0) {
        top_pad = MARGIN_TOP;
        mre_draw_black_rectangle();
    }

    vm_graphic_textout(buffer, MARGIN_LEFT, filledDsplByLines + top_pad, ucs2_string, wstrlen(ucs2_string), get_fg_color());
    vm_graphic_flush_layer(layer_hdl, 1);
    filledDsplByLines += line_h;
}

/*****************************************************************************
- checkFileExist: Auto-resume most recent book first, or fall back to default/picker
 *****************************************************************************/
void checkFileExist(void) {
    VMWCHAR appName[100];

    if (load_latest_bookmark()) {
        return;
    }

    create_app_txt_filename(appName);
    create_auto_full_path_name(file_pathw, appName);

    f_read = vm_file_open(file_pathw, MODE_READ, FALSE);
    pageCounter = 1;

    if (f_read < 0) {
        vm_file_close(f_read);
        trigeris = vm_selector_run(0, 0, file);
    } else {
        vm_file_seek(f_read, 0, BASE_END);
        endFlPosition = vm_file_tell(f_read);
        vm_file_close(f_read);
    }
}

/*****************************************************************************
- mre_draw_black_rectangle: Fills screen with active theme background
 *****************************************************************************/
void mre_draw_black_rectangle(void) {
    VMUINT16 bg = get_bg_color();
    filledDsplByLines = 0;
    vm_graphic_fill_rect(buffer, MRE_SCREEN_START_X, MRE_SCREEN_START_Y, My_screen_width, My_screen_height, bg, bg);
    vm_graphic_flush_layer(layer_hdl, 1);
}

/*****************************************************************************
- create_app_txt_filename
 *****************************************************************************/
void create_app_txt_filename(VMWSTR text) {
    VMWCHAR fullPath[100];
    VMWCHAR appName[100];
    VMWCHAR wfile_extension[4];

    vm_get_exec_filename(fullPath);
    vm_get_filename(fullPath, appName);
    vm_ascii_to_ucs2(wfile_extension, 8, "txt");
    vm_wstrncpy(text, appName, vm_wstrlen(appName) - 3);
    vm_wstrcat(text, wfile_extension);
}

/*****************************************************************************
- create_auto_full_path_name
 *****************************************************************************/
void create_auto_full_path_name(VMWSTR result, VMWSTR fname) {
    VMINT drv;
    VMCHAR fAutoFileName[100];
    VMWCHAR wAutoFileName[100];

    if ((drv = vm_get_removable_driver()) < 0) {
        drv = vm_get_system_driver();
    }

    sprintf(fAutoFileName, "%c:\\", drv);
    vm_ascii_to_ucs2(wAutoFileName, (strlen(fAutoFileName) + 1) * 2, fAutoFileName);
    vm_wstrcat(wAutoFileName, fname);
    vm_wstrcpy(result, wAutoFileName);
}

/*****************************************************************************
- fromArrToDisplay: Renders wrapped lines + word highlight + bottom tracker
 *****************************************************************************/
void fromArrToDisplay(void) {
    VMINT curr_y = MARGIN_TOP;
    VMINT line_h = get_line_height();
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();
    VMCHAR footer_ascii[48];
    VMWCHAR footer_ucs2[48];
    VMCHAR pct_ascii[16];
    VMWCHAR pct_ucs2[16];
    int total_pages;
    int pct = 0;
    VMINT small_h;
    VMINT footer_y;
    VMINT pct_w;
    int i;

    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
    vm_graphic_fill_rect(buffer, MRE_SCREEN_START_X, MRE_SCREEN_START_Y, My_screen_width, My_screen_height, bg, bg);

    for (i = 0; i < currentLineCount; i++) {
        if (oneDisplay[i][0] != 0) {
            if (line_has_arabic(oneDisplay[i])) {
                VMINT line_w = vm_graphic_get_string_width(oneDisplay[i]);
                VMINT rx = My_screen_width - MARGIN_RIGHT - line_w;
                if (rx < MARGIN_LEFT) rx = MARGIN_LEFT;
                vm_graphic_textout(buffer, rx, curr_y, oneDisplay[i], wstrlen(oneDisplay[i]), fg);
            } else {
                vm_graphic_textout(buffer, MARGIN_LEFT, curr_y, oneDisplay[i], wstrlen(oneDisplay[i]), fg);
            }
        }
        curr_y += line_h;
    }

    /* Highlight active word when in Word Select Mode */
    if (g_dict_mode == 1 && g_scr_word_count > 0 &&
        g_scr_word_sel >= 0 && g_scr_word_sel < g_scr_word_count) {
        ScreenWord *sw = &g_scr_words[g_scr_word_sel];
        VMWCHAR sel_w[MAX_LINE_CHARS + 2];
        int wy = MARGIN_TOP + sw->row * line_h;
        vm_wstrncpy(sel_w, &oneDisplay[sw->row][sw->col_start], sw->len);
        sel_w[sw->len] = 0;

        vm_graphic_fill_rect(buffer, sw->x - 1, wy, sw->w + 2, line_h, fg, fg);
        vm_graphic_textout(buffer, sw->x, wy, sel_w, sw->len, bg);
    }

    /* Compact bottom footer using smallest system font (VM_SMALL_FONT) */
    if (endFlPosition > 0) {
        total_pages = (lapu_kiekis > 0) ? lapu_kiekis : 1;
        if (pageCounter > total_pages) {
            total_pages = pageCounter;
        }

        pct = (dynamicPosition * 100) / endFlPosition;
        if (dynamicPosition >= endFlPosition) {
            pct = 100;
        }

        vm_font_set_font_size(VM_SMALL_FONT);
        small_h = vm_graphic_get_character_height();
        if (small_h <= 0) {
            small_h = 14;
        }
        footer_y = My_screen_height - small_h - 4;

        if (g_dict_mode == 1) {
            sprintf(footer_ascii, "OK:Define  0:Read");
        } else {
            sprintf(footer_ascii, "%d/%d", pageCounter, total_pages);
        }
        vm_ascii_to_ucs2(footer_ucs2, sizeof(footer_ucs2), footer_ascii);
        vm_graphic_textout(buffer, MARGIN_LEFT, footer_y, footer_ucs2, wstrlen(footer_ucs2), fg);

        sprintf(pct_ascii, "%d%%", pct);
        vm_ascii_to_ucs2(pct_ucs2, sizeof(pct_ucs2), pct_ascii);
        pct_w = vm_graphic_get_string_width(pct_ucs2);
        vm_graphic_textout(buffer, My_screen_width - MARGIN_RIGHT - pct_w, footer_y, pct_ucs2, wstrlen(pct_ucs2), fg);

        /* Restore active reading font */
        vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);

        /* Subtle 1px bottom-edge reading progress bar */
        {
            VMINT bar_w = ((My_screen_width - MARGIN_LEFT - MARGIN_RIGHT) * dynamicPosition) / endFlPosition;
            if (bar_w > 0) {
                vm_graphic_fill_rect(buffer, MARGIN_LEFT, My_screen_height - 2, bar_w, 1, fg, fg);
            }
        }
    }

    vm_graphic_flush_layer(layer_hdl, 1);
}

/*****************************************************************************
- draw_ucs2_text1
 *****************************************************************************/
void draw_ucs2_text1(void) {
    VMCHAR text3[100] = "Loading...";
    VMWCHAR text1[100];
    int font_height = get_line_height();
    int wstr_len;
    int x;
    int y;
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();

    vm_ascii_to_ucs2(text1, (strlen(text3) + 1) * 2, text3);
    wstr_len = vm_graphic_get_string_width(text1);
    x = (My_screen_width - wstr_len) / 2;
    y = (My_screen_height / 2) - font_height;

    vm_graphic_fill_rect(buffer, 0, 0, My_screen_width, My_screen_height, bg, bg);
    vm_graphic_textout(buffer, x, y, text1, vm_wstrlen(text1), fg);
    vm_graphic_flush_layer(layer_hdl, 1);
}
