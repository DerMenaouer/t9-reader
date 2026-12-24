#include "t9-reader.h"

#ifndef MRE_SCREEN_START_X
#define MRE_SCREEN_START_X 0
#endif
#ifndef MRE_SCREEN_START_Y
#define MRE_SCREEN_START_Y 0
#endif

#define RGB565(r, g, b) ((VMUINT16)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3)))

/* Theme states: 0 = Light, 1 = Dark, 2 = Night (Warm Dim Amber) */
enum {
    THEME_LIGHT = 0,
    THEME_DARK  = 1,
    THEME_NIGHT = 2
};

/* Warm low-blue amber text for night reading (cuts harsh white/blue glare) */
#define NIGHT_BG_COLOR  RGB565(0, 0, 0)
#define NIGHT_FG_COLOR  RGB565(136, 88, 24)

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
VMINT get_line_height(void);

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

/* Page history stack so Up-arrow lands on the exact previous page */
int pageHistory[MAX_PAGE_HISTORY];
int pageHistoryCount = 0;

/* Font state: 0 = Normal (VM_SMALL_FONT), 1 = Large (VM_LARGE_FONT) */
int g_font_mode = 0;

/* Theme state: 0 = Light, 1 = Dark (default), 2 = Night */
int g_dark_mode = THEME_DARK;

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
#define MAX_CANDIDATES      10
#define MAX_CAND_DEFS       6
#define BOOKMARK_FILE       "t9-reader.dat"
#define BOOKMARK_TMP        "t9-reader.tmp"
#define LEGACY_BM_FILE      "textvp_pos.dat"

typedef struct {
    int row;
    int col_start;
    int len;
    int x;
    int w;
} ScreenWord;

typedef struct {
    char word[48];
    VMWCHAR wword[48];
    VMUINT32 offs[MAX_CAND_DEFS];
    VMUINT32 lens[MAX_CAND_DEFS];
    int def_count;
} DictCandidate;

enum {
    DICT_MODE_READ = 0,
    DICT_MODE_SELECT = 1,
    DICT_MODE_POPUP = 2,
    DICT_MODE_CANDIDATES = 3
};

static int g_dict_mode = DICT_MODE_READ;
static ScreenWord g_scr_words[MAX_SCREEN_WORDS];
static int g_scr_word_count = 0;
static int g_scr_word_sel = 0;

static DictCandidate g_cands[MAX_CANDIDATES];
static int g_cand_count = 0;
static int g_cand_sel = 0;
static int g_cand_scroll = 0;

static VMWCHAR g_dict_title[64];
static VMWCHAR g_dict_lines[DICT_MAX_LINES][MAX_LINE_CHARS];
static int g_dict_line_count = 0;
static int g_dict_scroll = 0;

/* Cached open file handles for repeated dictionary lookups */
static VMFILE g_f_idx = -1;
static VMUINT g_idx_sz = 0;
static VMFILE g_f_dat = -1;

/*****************************************************************************
- Core UI, Font, Charset & RTL Helpers (DRY primitives)
 *****************************************************************************/
static VMUINT16 get_bg_color(void) {
    if (g_dark_mode == THEME_LIGHT) return VM_COLOR_WHITE;
    if (g_dark_mode == THEME_NIGHT) return NIGHT_BG_COLOR;
    return VM_COLOR_BLACK;
}

static VMUINT16 get_fg_color(void) {
    if (g_dark_mode == THEME_LIGHT) return VM_COLOR_BLACK;
    if (g_dark_mode == THEME_NIGHT) return NIGHT_FG_COLOR;
    return VM_COLOR_WHITE;
}

static void apply_reader_font(void) {
    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
}

static void utf8_to_ucs2_buf(const char *utf8, VMWCHAR *out, int out_bytes) {
    memset(out, 0, out_bytes);
    vm_chset_convert(VM_CHSET_UTF8, VM_CHSET_UCS2, (VMCHAR *)utf8, (VMCHAR *)out, out_bytes - 2);
}

static int is_arabic_char(VMWCHAR ch) {
    return (ch >= 0x0600 && ch <= 0x06FF) ||
           (ch >= 0x0750 && ch <= 0x077F) ||
           (ch >= 0xFB50 && ch <= 0xFDFF) ||
           (ch >= 0xFE70 && ch <= 0xFEFF);
}

static int line_has_arabic(const VMWCHAR *s) {
    int i;
    for (i = 0; s[i] != 0; i++) {
        if (is_arabic_char(s[i])) {
            return 1;
        }
    }
    return 0;
}

static void draw_aligned_line(VMINT y, const VMWCHAR *text, VMUINT16 fg) {
    VMINT x = MARGIN_LEFT;
    if (line_has_arabic(text)) {
        VMINT line_w = vm_graphic_get_string_width((VMWSTR)text);
        x = My_screen_width - MARGIN_RIGHT - line_w;
        if (x < MARGIN_LEFT) {
            x = MARGIN_LEFT;
        }
    }
    vm_graphic_textout(buffer, x, y, (VMWSTR)text, wstrlen((VMWSTR)text), fg);
}

static void draw_popup_chrome(const VMWCHAR *title, const char *footer_ascii) {
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();
    int hdr_h = get_line_height() + 4;
    VMWCHAR footer_w[48];

    vm_graphic_fill_rect(buffer, 0, 0, My_screen_width, hdr_h, fg, fg);
    vm_graphic_textout(buffer, MARGIN_LEFT, 2, (VMWSTR)title, wstrlen((VMWSTR)title), bg);

    vm_font_set_font_size(VM_SMALL_FONT);
    vm_graphic_fill_rect(buffer, 0, My_screen_height - 16, My_screen_width, 16, fg, fg);
    vm_ascii_to_ucs2(footer_w, sizeof(footer_w), (VMCHAR *)footer_ascii);
    vm_graphic_textout(buffer, MARGIN_LEFT, My_screen_height - 15, footer_w, wstrlen(footer_w), bg);
    apply_reader_font();
}

static void close_dict_files(void) {
    if (g_f_idx >= 0) {
        vm_file_close(g_f_idx);
        g_f_idx = -1;
        g_idx_sz = 0;
    }
    if (g_f_dat >= 0) {
        vm_file_close(g_f_dat);
        g_f_dat = -1;
    }
}

/*****************************************************************************
- Bookmark Database (E:\t9-reader.dat, MRU up to MAX_BOOKMARKS)
 *****************************************************************************/
static void get_root_file_path(const char *ascii_name, VMWSTR out_path) {
    VMWCHAR fname[32];
    vm_ascii_to_ucs2(fname, sizeof(fname), (VMCHAR *)ascii_name);
    create_auto_full_path_name(out_path, fname);
}

static VMFILE open_bookmark_db(int *out_count) {
    VMWCHAR bm_path[100];
    VMFILE f_bm;
    VMUINT nread = 0;
    BookmarkHeader hdr;

    get_root_file_path(BOOKMARK_FILE, bm_path);
    f_bm = vm_file_open(bm_path, MODE_READ, TRUE);
    if (f_bm < 0) {
        return -1;
    }

    memset(&hdr, 0, sizeof(hdr));
    vm_file_read(f_bm, &hdr, sizeof(hdr), &nread);
    if (nread != sizeof(hdr) || hdr.magic != BOOKMARK_MAGIC || hdr.count <= 0) {
        vm_file_close(f_bm);
        return -1;
    }

    *out_count = (hdr.count > MAX_BOOKMARKS) ? MAX_BOOKMARKS : hdr.count;
    return f_bm;
}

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
    g_dark_mode = (rec->dark_mode >= THEME_LIGHT && rec->dark_mode <= THEME_NIGHT)
                  ? rec->dark_mode : THEME_DARK;
    pageHistoryCount = 0;
    lapu_kiekis = 0;
    simbl_kiek_pirm_lape = 0;
    g_unsaved_turns = 0;

    return 1;
}

void save_bookmark(void) {
    VMWCHAR bm_path[100];
    VMWCHAR tmp_path[100];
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

    f_in = open_bookmark_db(&existing_count);
    if (f_in >= 0) {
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
        vm_file_close(f_in);
    }

    get_root_file_path(BOOKMARK_FILE, bm_path);
    get_root_file_path(BOOKMARK_TMP, tmp_path);

    f_out = vm_file_open(tmp_path, MODE_CREATE_ALWAYS_WRITE, TRUE);
    if (f_out < 0) {
        return;
    }

    hdr.magic = BOOKMARK_MAGIC;
    hdr.count = 1 + kept;
    vm_file_write(f_out, &hdr, sizeof(hdr), &written);
    vm_file_write(f_out, &cur, sizeof(cur), &written);

    if (kept > 0) {
        f_in = open_bookmark_db(&existing_count);
        if (f_in >= 0) {
            int copied = 0;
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

VMINT load_bookmark_for_path(VMWSTR target_path) {
    VMFILE f_bm;
    VMUINT nread = 0;
    BookmarkRecord item;
    int count = 0;
    int i;

    if (target_path == NULL || target_path[0] == 0) {
        return 0;
    }

    f_bm = open_bookmark_db(&count);
    if (f_bm < 0) {
        return 0;
    }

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

VMINT load_latest_bookmark(void) {
    VMFILE f_bm;
    VMUINT nread = 0;
    BookmarkRecord item;
    int count = 0;
    int i;

    f_bm = open_bookmark_db(&count);
    if (f_bm < 0) {
        VMWCHAR old_path[100];
        VMWCHAR bm_path[100];
        get_root_file_path(LEGACY_BM_FILE, old_path);
        get_root_file_path(BOOKMARK_FILE, bm_path);
        if (vm_file_rename(old_path, bm_path) == 0) {
            f_bm = open_bookmark_db(&count);
        }
    }
    if (f_bm < 0) {
        return 0;
    }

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
- Layout, UTF-8 & Pagination Helpers
 *****************************************************************************/
VMINT get_line_height(void) {
    VMINT h = vm_graphic_get_character_height();
    if (h <= 0) {
        h = (g_font_mode == 1) ? 20 : 14;
    }
    return h + LINE_GAP;
}

VMINT get_lines_per_page(void) {
    VMINT avail_h = My_screen_height - MARGIN_TOP - MARGIN_BOTTOM;
    VMINT lh = get_line_height();
    VMINT lines = avail_h / lh;
    if (lines < 1) {
        lines = 1;
    }
    if (lines > MAX_DISPLAY_LINES) {
        lines = MAX_DISPLAY_LINES;
    }
    return lines;
}

static int get_page_step_bytes(void) {
    return (simbl_kiek_pirm_lape > 0) ? simbl_kiek_pirm_lape : 380;
}

static void push_page_history(int pos) {
    if (pageHistoryCount < MAX_PAGE_HISTORY) {
        pageHistory[pageHistoryCount++] = pos;
    }
}

static void navigate_to_page(int new_start, int new_page_num, int record_history, int persist_now) {
    if (record_history) {
        push_page_history(pageStartPos);
    }
    pageStartPos = new_start;
    dynamicPosition = new_start;
    pageCounter = (new_page_num < 1) ? 1 : new_page_num;
    mre_read_file_display(file_pathw);
    if (persist_now) {
        save_bookmark();
    }
}

static int utf8_char_bytes(unsigned char c) {
    if ((c & 0x80) == 0x00) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

static int layout_single_page(const char *chunk, int chunk_len, int start_idx,
                              int max_w, int max_lines, int store_lines) {
    VMWCHAR ucs2_buf[MAX_LINE_CHARS + 4];
    char line_utf8[256];
    int idx = start_idx;
    int lines = 0;

    while (lines < max_lines && idx < chunk_len) {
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

            if (ch == '\r') {
                cur++;
                continue;
            }
            if (ch == '\n') {
                hit_newline = 1;
                break;
            }

            clen = utf8_char_bytes(ch);
            if (cur + clen > chunk_len || ((cur + clen) - line_start) >= (int)sizeof(line_utf8) - 2) {
                break;
            }

            out_j = 0;
            for (k = line_start; k < cur + clen; k++) {
                if (chunk[k] != '\r') {
                    line_utf8[out_j++] = chunk[k];
                }
            }
            line_utf8[out_j] = '\0';

            utf8_to_ucs2_buf(line_utf8, ucs2_buf, sizeof(ucs2_buf));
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
        } else if (last_space_idx > line_start) {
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
            line_end = line_start + utf8_char_bytes((unsigned char)chunk[line_start]);
            next_idx = line_end;
        }

        if (store_lines) {
            out_j = 0;
            for (k = line_start; k < line_end && out_j < (int)sizeof(line_utf8) - 2; k++) {
                if (chunk[k] != '\r' && chunk[k] != '\n') {
                    line_utf8[out_j++] = chunk[k];
                }
            }
            line_utf8[out_j] = '\0';

            if (out_j > 0) {
                utf8_to_ucs2_buf(line_utf8, ucs2_buf, sizeof(ucs2_buf));
                vm_wstrncpy(oneDisplay[lines], ucs2_buf, MAX_LINE_CHARS - 1);
                oneDisplay[lines][MAX_LINE_CHARS - 1] = 0;
            } else {
                oneDisplay[lines][0] = 0;
            }
        }

        lines++;
        idx = next_idx;
    }

    if (store_lines) {
        currentLineCount = lines;
    }
    return idx;
}

static void estimate_total_pages(VMWSTR path, int fallback_bytes) {
    VMFILE f_est;
    VMUINT nread = 0;
    char sample[4096];
    int slen = 0;
    int max_w = My_screen_width - MARGIN_LEFT - MARGIN_RIGHT;
    int max_lines = get_lines_per_page();
    int chars_per_line;
    int pos = 0, lines = 0, full_pages = 0, page_start = 0, sampled_bytes = 0;
    int avg_bytes = fallback_bytes;

    if (endFlPosition <= 0) {
        lapu_kiekis = 1;
        simbl_kiek_pirm_lape = (g_font_mode == 1) ? 240 : 420;
        return;
    }

    /* Whole book fits on this single page */
    if (pageStartPos == 0 && dynamicPosition >= endFlPosition) {
        simbl_kiek_pirm_lape = endFlPosition;
        lapu_kiekis = 1;
        return;
    }

    /* 1. Measure a fixed reference string so chars/line never drifts between pages */
    apply_reader_font();
    {
        VMWCHAR ref_w[40];
        int ref_px;
        vm_ascii_to_ucs2(ref_w, sizeof(ref_w), "abcdefghijklmnopqrstuvwxyz ");
        ref_px = vm_graphic_get_string_width(ref_w);
        if (ref_px > 0) {
            chars_per_line = (max_w * 27) / ref_px;
        } else {
            chars_per_line = (g_font_mode == 1) ? 22 : 34;
        }
        if (chars_per_line < 8) {
            chars_per_line = 8;
        }
    }

    /* 2. Read 4KB sample once */
    f_est = vm_file_open(path, MODE_READ, FALSE);
    if (f_est >= 0) {
        vm_file_seek(f_est, 0, BASE_BEGIN);
        vm_file_read(f_est, sample, sizeof(sample) - 1, &nread);
        slen = (int)nread;
        sample[slen] = '\0';
        vm_file_close(f_est);
    }

    /* 3. Fast pure-C word-wrap scan (respects newlines & blank lines, zero syscalls) */
    while (pos < slen) {
        int col = 0;
        int last_space = -1;
        while (pos < slen) {
            unsigned char ch = (unsigned char)sample[pos];
            int clen = utf8_char_bytes(ch);
            if (ch == '\r') {
                pos++;
                continue;
            }
            if (ch == '\n') {
                pos++;
                break;
            }
            if (ch == ' ' || ch == '\t') {
                last_space = pos + clen;
            }
            col++;
            pos += clen;
            if (col >= chars_per_line) {
                if (last_space > 0 && (pos - last_space) < 40) {
                    pos = last_space;
                    while (pos < slen && (sample[pos] == ' ' || sample[pos] == '\t')) {
                        pos++;
                    }
                }
                break;
            }
        }
        lines++;
        if (lines >= max_lines) {
            sampled_bytes += (pos - page_start);
            full_pages++;
            page_start = pos;
            lines = 0;
        }
    }

    /* Short book that fits completely inside 4KB */
    if (endFlPosition <= slen) {
        if (lines > 0) {
            full_pages++;
        }
        lapu_kiekis = (full_pages > 0) ? full_pages : 1;
        simbl_kiek_pirm_lape = (endFlPosition + lapu_kiekis - 1) / lapu_kiekis;
        return;
    }

    if (full_pages > 0 && sampled_bytes > 0) {
        avg_bytes = sampled_bytes / full_pages;
    }
    if (avg_bytes < 80) {
        avg_bytes = (g_font_mode == 1) ? 240 : 420;
    }

    simbl_kiek_pirm_lape = avg_bytes;
    lapu_kiekis = (endFlPosition + avg_bytes - 1) / avg_bytes;
    if (lapu_kiekis < 1) {
        lapu_kiekis = 1;
    }
}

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

static int find_last_page_offset(void) {
    VMFILE f_end;
    VMUINT nread = 0;
    char tail[2048];
    int step = get_page_step_bytes();
    int base = endFlPosition - (step * 3);
    int tail_len = 0;
    int max_w = My_screen_width - MARGIN_LEFT - MARGIN_RIGHT;
    int max_lines = get_lines_per_page();
    int pos = 0;
    int last_start = 0;

    if (endFlPosition <= 0) {
        return 0;
    }
    if (base < 0) {
        base = 0;
    }

    f_end = vm_file_open(file_pathw, MODE_READ, FALSE);
    if (f_end < 0) {
        return (endFlPosition > step) ? (endFlPosition - step) : 0;
    }

    vm_file_seek(f_end, base, BASE_BEGIN);
    vm_file_read(f_end, tail, sizeof(tail) - 1, &nread);
    tail_len = (int)nread;
    tail[tail_len] = '\0';
    vm_file_close(f_end);

    if (base > 0) {
        int i;
        for (i = 0; i < tail_len; i++) {
            if (tail[i] == '\n') {
                pos = i + 1;
                break;
            }
        }
        if (pos == 0) {
            for (i = 0; i < tail_len; i++) {
                if (tail[i] == ' ' || tail[i] == '\t') {
                    pos = i + 1;
                    break;
                }
            }
        }
    }

    apply_reader_font();
    while (pos < tail_len) {
        int next_pos = layout_single_page(tail, tail_len, pos, max_w, max_lines, 0);
        if (next_pos <= pos) {
            break;
        }
        last_start = base + pos;
        if (base + next_pos >= endFlPosition) {
            break;
        }
        pos = next_pos;
    }

    return last_start;
}

/* ============================================================================
 *  Offline StarDict Lookup (Top 10 Near Occurrences) & Word Cursor
 * ============================================================================ */

static int is_ucs2_letter(VMWCHAR ch) {
    if (ch >= L'A' && ch <= L'Z') return 1;
    if (ch >= L'a' && ch <= L'z') return 1;
    if (ch >= 0x00C0 && ch <= 0x024F) return 1;
    return 0;
}

static void update_screen_word_metrics(ScreenWord *sw) {
    VMWCHAR tmp[MAX_LINE_CHARS + 2];
    int line_len = vm_wstrlen(oneDisplay[sw->row]);

    if (sw->col_start < 0) {
        sw->col_start = 0;
    }
    if (sw->col_start >= line_len) {
        sw->col_start = (line_len > 0) ? (line_len - 1) : 0;
    }
    if (sw->len < 1) {
        sw->len = 1;
    }
    if (sw->col_start + sw->len > line_len) {
        sw->len = line_len - sw->col_start;
    }

    apply_reader_font();
    if (sw->col_start > 0) {
        vm_wstrncpy(tmp, oneDisplay[sw->row], sw->col_start);
        tmp[sw->col_start] = 0;
        sw->x = MARGIN_LEFT + vm_graphic_get_string_width(tmp);
    } else {
        sw->x = MARGIN_LEFT;
    }

    vm_wstrncpy(tmp, &oneDisplay[sw->row][sw->col_start], sw->len);
    tmp[sw->len] = 0;
    sw->w = vm_graphic_get_string_width(tmp);
}

static void adjust_selected_word(int d_start, int d_end) {
    ScreenWord *sw;
    int line_len;
    int new_start;
    int new_end;

    if (g_scr_word_count <= 0 || g_scr_word_sel < 0 || g_scr_word_sel >= g_scr_word_count) {
        return;
    }

    sw = &g_scr_words[g_scr_word_sel];
    line_len = vm_wstrlen(oneDisplay[sw->row]);
    new_start = sw->col_start + d_start;
    new_end = sw->col_start + sw->len + d_end;

    if (new_start < 0) {
        new_start = 0;
    }
    if (new_end > line_len) {
        new_end = line_len;
    }
    if ((new_end - new_start) < 1) {
        return;
    }

    sw->col_start = new_start;
    sw->len = new_end - new_start;
    update_screen_word_metrics(sw);
    fromArrToDisplay();
}

static void build_screen_words(void) {
    int r, c, len;

    apply_reader_font();
    g_scr_word_count = 0;

    for (r = 0; r < currentLineCount && g_scr_word_count < MAX_SCREEN_WORDS; r++) {
        len = vm_wstrlen(oneDisplay[r]);
        c = 0;
        while (c < len && g_scr_word_count < MAX_SCREEN_WORDS) {
            int start, wlen;
            while (c < len && !is_ucs2_letter(oneDisplay[r][c])) {
                c++;
            }
            if (c >= len) {
                break;
            }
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
                update_screen_word_metrics(sw);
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

static int sd_parse_buf_rec(const unsigned char *buf, int nread, int pos,
                            char *w, int max_w, VMUINT32 *off, VMUINT32 *len) {
    int i;
    if (pos < 0 || pos >= nread - 9 || buf[pos] < 0x20) {
        return 0;
    }
    for (i = pos; i < nread - 8 && buf[i] != '\0'; i++) {}
    if (i >= nread - 8 || i == pos) {
        return 0;
    }
    *off = sd_read_be32(&buf[i + 1]);
    *len = sd_read_be32(&buf[i + 5]);
    if (*len == 0 || *len > 500000) {
        return 0;
    }
    if (w != NULL && max_w > 0) {
        int n = ((i - pos) < max_w - 1) ? (i - pos) : (max_w - 1);
        memcpy(w, &buf[pos], n);
        w[n] = '\0';
    }
    return (i - pos) + 9;
}

static VMINT sd_find_next_record(VMFILE f, VMINT approx, VMINT idx_sz, char *out_w, int max_w) {
    unsigned char scan[512];
    VMUINT nread = 0;
    int i;

    if (approx < 0) {
        approx = 0;
    }
    vm_file_seek(f, approx, BASE_BEGIN);
    vm_file_read(f, scan, sizeof(scan), &nread);
    if ((int)nread <= 9) {
        return -1;
    }

    if (approx == 0) {
        VMUINT32 o1, l1;
        return (sd_parse_buf_rec(scan, (int)nread, 0, out_w, max_w, &o1, &l1) > 0) ? 0 : -1;
    }

    for (i = 0; i < (int)nread - 12; i++) {
        if (scan[i] == '\0') {
            int p1 = i + 9;
            VMUINT32 o1, l1, o2, l2;
            int s1 = sd_parse_buf_rec(scan, (int)nread, p1, out_w, max_w, &o1, &l1);
            if (s1 > 0) {
                if (approx + p1 + s1 >= idx_sz ||
                    sd_parse_buf_rec(scan, (int)nread, p1 + s1, NULL, 0, &o2, &l2) > 0) {
                    return approx + p1;
                }
            }
        }
    }
    return -1;
}

static void cand_add_entry(const char *w, VMUINT32 o, VMUINT32 l) {
    int i, m;

    for (i = 0; i < g_cand_count; i++) {
        if (strcmp(g_cands[i].word, w) == 0) {
            for (m = 0; m < g_cands[i].def_count; m++) {
                if (g_cands[i].offs[m] == o) {
                    return;
                }
            }
            if (g_cands[i].def_count < MAX_CAND_DEFS) {
                g_cands[i].offs[g_cands[i].def_count] = o;
                g_cands[i].lens[g_cands[i].def_count] = l;
                g_cands[i].def_count++;
            } else {
                int worst = 0;
                for (m = 1; m < g_cands[i].def_count; m++) {
                    if (g_cands[i].lens[m] > g_cands[i].lens[worst]) {
                        worst = m;
                    }
                }
                if (l < g_cands[i].lens[worst]) {
                    g_cands[i].offs[worst] = o;
                    g_cands[i].lens[worst] = l;
                }
            }
            return;
        }
    }

    if (g_cand_count < MAX_CANDIDATES) {
        DictCandidate *c = &g_cands[g_cand_count++];
        memset(c, 0, sizeof(*c));
        strncpy(c->word, w, sizeof(c->word) - 1);
        utf8_to_ucs2_buf(c->word, c->wword, sizeof(c->wword));
        c->offs[0] = o;
        c->lens[0] = l;
        c->def_count = 1;
    }
}

static void sd_collect_prefix(VMFILE f, VMINT idx_sz, const char *prefix) {
    VMINT lo = 0, hi = idx_sz;
    int plen = (int)strlen(prefix);
    VMINT cur, cpos = -1;
    unsigned char chunk[4096];
    int cvalid = 0;
    char w[256];
    int scanned = 0;

    if (plen <= 0 || idx_sz <= 0 || g_cand_count >= MAX_CANDIDATES) {
        return;
    }

    while ((hi - lo) > 2048) {
        VMINT mid = lo + ((hi - lo) / 2);
        VMINT rec = sd_find_next_record(f, mid, idx_sz, w, sizeof(w));
        if (rec < 0 || rec >= hi) {
            hi = mid;
        } else if (strcmp(w, prefix) < 0) {
            lo = rec;
        } else {
            hi = rec;
        }
    }

    cur = lo;
    while (cur < idx_sz && scanned < 40 && g_cand_count < MAX_CANDIDATES) {
        int rel, i, n, cmp;
        if (cpos < 0 || cur < cpos || (cur - cpos) > cvalid - 520) {
            VMUINT nr = 0;
            cpos = cur;
            vm_file_seek(f, cpos, BASE_BEGIN);
            vm_file_read(f, chunk, sizeof(chunk), &nr);
            cvalid = (int)nr;
            if (cvalid <= 9) {
                break;
            }
        }
        rel = (int)(cur - cpos);
        for (i = rel; i < cvalid - 8 && chunk[i] != '\0'; i++) {}
        if (i >= cvalid - 8) {
            if (rel == 0) {
                break;
            }
            cpos = -1;
            continue;
        }
        n = ((i - rel) < (int)sizeof(w) - 1) ? (i - rel) : ((int)sizeof(w) - 1);
        memcpy(w, &chunk[rel], n);
        w[n] = '\0';

        cmp = strncmp(w, prefix, plen);
        if (cmp == 0) {
            scanned++;
            cand_add_entry(w, sd_read_be32(&chunk[i + 1]), sd_read_be32(&chunk[i + 5]));
        } else if (cmp > 0) {
            break;
        }
        cur += (i - rel) + 9;
    }
}

static int utf8_lowercase_de(const char *src, char *dst, int max_bytes) {
    int i = 0, j = 0;
    while (src[i] && j < max_bytes - 2) {
        unsigned char c = (unsigned char)src[i];
        if (c >= 'A' && c <= 'Z') {
            dst[j++] = (char)(c + 32);
            i++;
        } else if (c == 0xC3 && ((unsigned char)src[i + 1] == 0x84 ||
                                  (unsigned char)src[i + 1] == 0x96 ||
                                  (unsigned char)src[i + 1] == 0x9C)) {
            dst[j++] = (char)0xC3;
            dst[j++] = (char)(src[i + 1] + 0x20);
            i += 2;
        } else {
            dst[j++] = src[i++];
        }
    }
    dst[j] = '\0';
    return j;
}

static void utf8_capitalize_de(const char *src, char *dst, int max_bytes) {
    strncpy(dst, src, max_bytes - 1);
    dst[max_bytes - 1] = '\0';
    if (dst[0] >= 'a' && dst[0] <= 'z') {
        dst[0] -= 32;
    } else if ((unsigned char)dst[0] == 0xC3 && ((unsigned char)dst[1] == 0xA4 ||
               (unsigned char)dst[1] == 0xB6 || (unsigned char)dst[1] == 0xBC)) {
        dst[1] -= 0x20;
    }
}

static void sd_collect_case_pair(VMFILE f, VMINT sz, const char *primary, const char *secondary) {
    sd_collect_prefix(f, sz, primary);
    if (strcmp(secondary, primary) != 0 && g_cand_count < MAX_CANDIDATES) {
        sd_collect_prefix(f, sz, secondary);
    }
}

static void sd_build_candidates(VMFILE f, VMINT sz, const char *word) {
    static const char *suf[] = { "en", "ten", "e", "er", "es", "em", "st", "te", "n", "s", "t", NULL };
    char low[96], cap[96], stem[96];
    int wlen, k;

    g_cand_count = 0;
    g_cand_sel = 0;
    g_cand_scroll = 0;

    wlen = utf8_lowercase_de(word, low, sizeof(low));

    /* Pass 1: Direct word + lowercase */
    sd_collect_case_pair(f, sz, word, low);

    /* Pass 2: German inflection stem fallback ONLY when Pass 1 found nothing */
    if (g_cand_count == 0) {
        for (k = 0; suf[k] != NULL; k++) {
            int slen = (int)strlen(suf[k]);
            if (wlen - slen < 3) continue;
            if (strcmp(low + wlen - slen, suf[k]) != 0) continue;

            memcpy(stem, low, wlen - slen);
            stem[wlen - slen] = '\0';
            utf8_capitalize_de(stem, cap, sizeof(cap));
            sd_collect_case_pair(f, sz, stem, cap);
            break;
        }
    }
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

static void flush_dict_line(const char *line_utf8) {
    VMWCHAR ucs2_tmp[MAX_LINE_CHARS + 4];
    utf8_to_ucs2_buf(line_utf8, ucs2_tmp, sizeof(ucs2_tmp));
    vm_wstrncpy(g_dict_lines[g_dict_line_count++], ucs2_tmp, MAX_LINE_CHARS - 1);
}

static void wrap_utf8_to_dict_lines(const char *utf8) {
    int max_w = My_screen_width - MARGIN_LEFT - MARGIN_RIGHT;
    char line[256] = "";
    char tok[128];
    char test[256];
    VMWCHAR ucs2_tmp[MAX_LINE_CHARS + 4];
    int llen = 0;
    const char *p = utf8;

    apply_reader_font();
    memset(g_dict_lines, 0, sizeof(g_dict_lines));
    g_dict_line_count = 0;

    while (*p && g_dict_line_count < DICT_MAX_LINES) {
        int tlen = 0;
        if (*p == '\n') {
            if (llen > 0) {
                flush_dict_line(line);
            } else {
                g_dict_line_count++;
            }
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
                for (b = 0; b < cb && *p; b++) {
                    tok[tlen++] = *p++;
                }
            }
        }
        tok[tlen] = '\0';
        if (llen == 0 && tok[0] == ' ') {
            continue;
        }

        if (llen + tlen < (int)sizeof(line) - 1) {
            strcpy(test, line);
            strcat(test, tok);
            utf8_to_ucs2_buf(test, ucs2_tmp, sizeof(ucs2_tmp));
            if (vm_graphic_get_string_width(ucs2_tmp) <= max_w || llen == 0) {
                strcpy(line, test);
                llen += tlen;
            } else {
                flush_dict_line(line);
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
        flush_dict_line(line);
    }
}

static void draw_candidates_popup(void) {
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();
    int line_h = get_line_height();
    int hdr_h = line_h + 4;
    int bot_y = My_screen_height - 18;
    int visible_rows = (bot_y - (hdr_h + 3)) / line_h;
    int y = hdr_h + 3;
    int i;
    char footer_a[48];

    if (visible_rows < 1) {
        visible_rows = 1;
    }
    if (g_cand_sel < g_cand_scroll) {
        g_cand_scroll = g_cand_sel;
    }
    if (g_cand_sel >= g_cand_scroll + visible_rows) {
        g_cand_scroll = g_cand_sel - visible_rows + 1;
    }

    apply_reader_font();
    vm_graphic_fill_rect(buffer, 0, 0, My_screen_width, My_screen_height, bg, bg);

    for (i = g_cand_scroll; i < g_cand_count && (y + line_h) <= bot_y; i++) {
        VMUINT16 row_fg = (i == g_cand_sel) ? bg : fg;
        if (i == g_cand_sel) {
            vm_graphic_fill_rect(buffer, 2, y - 1, My_screen_width - 4, line_h, fg, fg);
        }
        vm_graphic_textout(buffer, MARGIN_LEFT, y, g_cands[i].wword, wstrlen(g_cands[i].wword), row_fg);
        y += line_h;
    }

    sprintf(footer_a, "OK:Open  0:Read (%d/%d)", g_cand_sel + 1, g_cand_count);
    draw_popup_chrome(g_dict_title, footer_a);
    vm_graphic_flush_layer(layer_hdl, 1);
}

static void draw_dict_popup(void) {
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();
    int line_h = get_line_height();
    int bot_y = My_screen_height - 18;
    int y = line_h + 7;
    int i;
    char footer_a[48];

    apply_reader_font();
    vm_graphic_fill_rect(buffer, 0, 0, My_screen_width, My_screen_height, bg, bg);

    for (i = g_dict_scroll; i < g_dict_line_count && (y + line_h) <= bot_y; i++) {
        if (g_dict_lines[i][0] != 0) {
            draw_aligned_line(y, g_dict_lines[i], fg);
        }
        y += line_h;
    }

    sprintf(footer_a, "%s  0:Read (%d/%d)", (g_cand_count > 1) ? "OK:List" : "OK:Words",
            g_dict_scroll + 1, (g_dict_line_count > 0) ? g_dict_line_count : 1);
    draw_popup_chrome(g_dict_title, footer_a);
    vm_graphic_flush_layer(layer_hdl, 1);
}

static void show_dict_message(const char *msg_utf8) {
    wrap_utf8_to_dict_lines(msg_utf8);
    g_dict_scroll = 0;
    g_dict_mode = DICT_MODE_POPUP;
    draw_dict_popup();
}

static void open_candidate_definition(int cand_idx) {
    DictCandidate *c;
    VMUINT nread = 0;
    char raw_def[DICT_RAW_MAX];
    int h, out_pos = 0;

    if (cand_idx < 0 || cand_idx >= g_cand_count) {
        return;
    }
    c = &g_cands[cand_idx];

    vm_wstrncpy(g_dict_title, c->wword, 63);
    g_dict_title[63] = 0;

    if (g_f_dat < 0) {
        VMWCHAR dat_path[100], fname[32];
        vm_ascii_to_ucs2(fname, sizeof(fname), "Dict\\dict.dict");
        create_auto_full_path_name(dat_path, fname);
        g_f_dat = vm_file_open(dat_path, MODE_READ, TRUE);
    }

    if (g_f_dat < 0) {
        show_dict_message("Missing dictionary file:\nDict\\dict.dict");
        return;
    }

    raw_def[0] = '\0';
    for (h = 0; h < c->def_count && out_pos < DICT_RAW_MAX - 32; h++) {
        VMUINT avail;
        VMUINT to_read;
        if (h > 0) {
            strcpy(&raw_def[out_pos], "\n---\n");
            out_pos += 5;
        }
        avail = (VMUINT)(DICT_RAW_MAX - 1 - out_pos);
        to_read = (c->lens[h] < avail) ? c->lens[h] : avail;
        vm_file_seek(g_f_dat, (VMINT)c->offs[h], BASE_BEGIN);
        vm_file_read(g_f_dat, &raw_def[out_pos], to_read, &nread);
        out_pos += (int)nread;
        raw_def[out_pos] = '\0';
    }
    strip_dict_markup(raw_def);
    show_dict_message(raw_def);
}

static void lookup_selected_word(void) {
    ScreenWord *sw;
    char query_utf8[96];
    char msg[160];
    int n;

    if (g_scr_word_count <= 0 || g_scr_word_sel < 0 || g_scr_word_sel >= g_scr_word_count) {
        return;
    }

    sw = &g_scr_words[g_scr_word_sel];
    n = (sw->len < 63) ? sw->len : 63;
    vm_wstrncpy(g_dict_title, &oneDisplay[sw->row][sw->col_start], n);
    g_dict_title[n] = 0;

    ucs2_to_utf8_clean(g_dict_title, n, query_utf8, sizeof(query_utf8));

    if (g_f_idx < 0) {
        VMWCHAR idx_path[100], fname[32];
        vm_ascii_to_ucs2(fname, sizeof(fname), "Dict\\dict.idx");
        create_auto_full_path_name(idx_path, fname);
        g_f_idx = vm_file_open(idx_path, MODE_READ, TRUE);
        if (g_f_idx >= 0) {
            vm_file_getfilesize(g_f_idx, &g_idx_sz);
        }
    }

    if (g_f_idx < 0) {
        g_cand_count = 0;
        show_dict_message("Missing dictionary files:\nDict\\dict.idx\nDict\\dict.dict");
        return;
    }

    sd_build_candidates(g_f_idx, (VMINT)g_idx_sz, query_utf8);

    if (g_cand_count == 1) {
        open_candidate_definition(0);
    } else if (g_cand_count > 1) {
        g_dict_mode = DICT_MODE_CANDIDATES;
        draw_candidates_popup();
    } else {
        sprintf(msg, "Not found:\n\"%s\"", query_utf8);
        show_dict_message(msg);
    }
}

/*****************************************************************************
- Application Entry & System Events
 *****************************************************************************/
void vm_main(void) {
    layer_hdl[0] = -1;
    My_screen_width = vm_graphic_get_screen_width();
    My_screen_height = vm_graphic_get_screen_height();
    vm_reg_sysevt_callback(handle_sysevt);
    vm_reg_keyboard_callback(handle_keyevt);
    g_font_mode = 0;
    g_dark_mode = THEME_DARK;
    g_dict_mode = DICT_MODE_READ;
    checkFileExist();
    apply_reader_font();
}

static void shutdown_cleanup(void) {
    close_dict_files();
    save_bookmark();
    if (layer_hdl[0] != -1) {
        vm_graphic_delete_layer(layer_hdl[0]);
        layer_hdl[0] = -1;
    }
}

void handle_sysevt(VMINT message, VMINT param) {
    (void)param;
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

            if (trigeris1 == 1) {
                trigeris2 = 1;
            }
            if (trigeris == 0) {
                trigeris1 = 1;
            }
            if (trigeris2 == 1) {
                shutdown_cleanup();
                vm_exit_app();
            }

            if (g_dict_mode == DICT_MODE_CANDIDATES) {
                draw_candidates_popup();
            } else if (g_dict_mode == DICT_MODE_POPUP) {
                draw_dict_popup();
            } else {
                apply_reader_font();
                dynamicPosition = pageStartPos;
                mre_read_file_display(file_pathw);
            }
            break;

        case VM_MSG_INACTIVE:
            vm_switch_power_saving_mode(turn_on_mode);
            shutdown_cleanup();
            break;

        case VM_MSG_QUIT:
            shutdown_cleanup();
            break;
    }
}

/*****************************************************************************
- Keypad Input Handling
 *****************************************************************************/
static void exit_dict_to_reader(void) {
    g_dict_mode = DICT_MODE_READ;
    fromArrToDisplay();
}

static void show_info_overlay(void) {
    VMCHAR buf_a[101];
    VMWCHAR buf_w[101];
    const char *tname;
    int percentData = 0;

    if (lapu_kiekis < 1) {
        lapu_kiekis = 1;
    }
    if (pageCounter > lapu_kiekis) {
        lapu_kiekis = pageCounter;
    }

    vertical_scrolling_ucs2_text(file_pathw);

    sprintf(buf_a, "Page # %d of %d", pageCounter + plusPage, lapu_kiekis + plusPage);
    vm_ascii_to_ucs2(buf_w, (strlen(buf_a) + 1) * 2, buf_a);
    vertical_scrolling_ucs2_text(buf_w);

    if (endFlPosition > 0) {
        percentData = (dynamicPosition * 100) / endFlPosition;
    }
    if (dynamicPosition >= endFlPosition) {
        percentData = 100;
    }

    sprintf(buf_a, "Percent: %d%%", percentData);
    vm_ascii_to_ucs2(buf_w, (strlen(buf_a) + 1) * 2, buf_a);
    vertical_scrolling_ucs2_text(buf_w);

    sprintf(buf_a, "Font (*): %s", g_font_mode == 1 ? "Large" : "Normal");
    vm_ascii_to_ucs2(buf_w, (strlen(buf_a) + 1) * 2, buf_a);
    vertical_scrolling_ucs2_text(buf_w);

    tname = (g_dark_mode == THEME_NIGHT) ? "Night" :
            (g_dark_mode == THEME_DARK)  ? "Dark"  : "Light";
    sprintf(buf_a, "Theme (#): %s", tname);
    vm_ascii_to_ucs2(buf_w, (strlen(buf_a) + 1) * 2, buf_a);
    vertical_scrolling_ucs2_text(buf_w);

    filledDsplByLines = 0;
}

void handle_keyevt(VMINT event, VMINT keycode) {
    VMWCHAR *FILE_PATH = NULL;

    if (event != VM_KEY_EVENT_UP) {
        return;
    }

    /* -------- Mode 3: Dictionary Candidate List -------- */
    if (g_dict_mode == DICT_MODE_CANDIDATES) {
        if (keycode == VM_KEY_DOWN || keycode == VM_KEY_NUM8) {
            if (g_cand_sel + 1 < g_cand_count) {
                g_cand_sel++;
                draw_candidates_popup();
            }
        } else if (keycode == VM_KEY_UP || keycode == VM_KEY_NUM2) {
            if (g_cand_sel > 0) {
                g_cand_sel--;
                draw_candidates_popup();
            }
        } else if (keycode == VM_KEY_OK || keycode == VM_KEY_NUM5 ||
                   keycode == VM_KEY_RIGHT || keycode == VM_KEY_NUM6) {
            open_candidate_definition(g_cand_sel);
        } else if (keycode == VM_KEY_LEFT || keycode == VM_KEY_NUM4) {
            g_dict_mode = DICT_MODE_SELECT;
            fromArrToDisplay();
        } else if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_RIGHT_SOFTKEY) {
            exit_dict_to_reader();
        }
        return;
    }

    /* -------- Mode 2: Dictionary Definition Popup -------- */
    if (g_dict_mode == DICT_MODE_POPUP) {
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
            if (g_cand_count > 1) {
                g_dict_mode = DICT_MODE_CANDIDATES;
                draw_candidates_popup();
            } else {
                g_dict_mode = DICT_MODE_SELECT;
                fromArrToDisplay();
            }
        } else if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_RIGHT_SOFTKEY) {
            exit_dict_to_reader();
        }
        return;
    }

    /* -------- Mode 1: On-Page Word Selection Cursor -------- */
    if (g_dict_mode == DICT_MODE_SELECT) {
        if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_RIGHT_SOFTKEY) {
            exit_dict_to_reader();
        } else if (keycode == VM_KEY_NUM1) {
            adjust_selected_word(-1, 0);
        } else if (keycode == VM_KEY_NUM3) {
            adjust_selected_word(0, 1);
        } else if (keycode == VM_KEY_NUM7) {
            adjust_selected_word(1, 0);
        } else if (keycode == VM_KEY_NUM9) {
            adjust_selected_word(0, -1);
        } else if (keycode == VM_KEY_LEFT || keycode == VM_KEY_NUM4) {
            if (g_scr_word_sel > 0) {
                build_screen_words();
                g_scr_word_sel--;
                fromArrToDisplay();
            }
        } else if (keycode == VM_KEY_RIGHT || keycode == VM_KEY_NUM6) {
            if (g_scr_word_sel + 1 < g_scr_word_count) {
                build_screen_words();
                g_scr_word_sel++;
                fromArrToDisplay();
            }
        } else if (keycode == VM_KEY_UP || keycode == VM_KEY_NUM2) {
            build_screen_words();
            g_scr_word_sel = (g_scr_word_sel >= 4) ? (g_scr_word_sel - 4) : 0;
            fromArrToDisplay();
        } else if (keycode == VM_KEY_DOWN || keycode == VM_KEY_NUM8) {
            build_screen_words();
            g_scr_word_sel = (g_scr_word_sel + 4 < g_scr_word_count) ? (g_scr_word_sel + 4) : (g_scr_word_count - 1);
            fromArrToDisplay();
        } else if (keycode == VM_KEY_OK || keycode == VM_KEY_NUM5) {
            lookup_selected_word();
        }
        return;
    }

    /* -------- Mode 0: Normal Reading Mode -------- */

    if (keycode == VM_KEY_RIGHT_SOFTKEY) {
        shutdown_cleanup();
        vm_exit_app();
        return;
    }

    if (keycode == VM_KEY_LEFT_SOFTKEY || keycode == VM_KEY_NUM3) {
        save_bookmark();
        vm_selector_run(0, FILE_PATH, file);
        return;
    }

    if (keycode == VM_KEY_NUM0 || keycode == VM_KEY_OK) {
        if (g_scr_word_count > 0) {
            build_screen_words();
            g_scr_word_sel = 0;
            g_dict_mode = DICT_MODE_SELECT;
            fromArrToDisplay();
        }
        return;
    }

    if (keycode == VM_KEY_STAR) {
        int next_pg = pageCounter;
        g_font_mode = !g_font_mode;
        apply_reader_font();
        lapu_kiekis = 0;
        simbl_kiek_pirm_lape = 0;
        pageHistoryCount = 0;

        mre_read_file_display(file_pathw);

        if (pageStartPos <= 0) {
            next_pg = 1;
        } else if (endFlPosition > 0 && lapu_kiekis > 0) {
            next_pg = ((pageStartPos * lapu_kiekis) / endFlPosition) + 1;
            if (next_pg > lapu_kiekis) {
                next_pg = lapu_kiekis;
            }
        }
        pageCounter = next_pg;
        fromArrToDisplay();
        save_bookmark();
        return;
    }

    if (keycode == VM_KEY_POUND) {
        g_dark_mode = (g_dark_mode + 1) % 3;
        fromArrToDisplay();
        save_bookmark();
        return;
    }

    if (keycode == VM_KEY_DOWN) {
        if (dynamicPosition < endFlPosition) {
            g_unsaved_turns++;
            navigate_to_page(dynamicPosition, pageCounter + 1, 1,
                             (g_unsaved_turns >= 5 || dynamicPosition >= endFlPosition));
        }
        return;
    }

    if (keycode == VM_KEY_UP) {
        if (pageHistoryCount > 0) {
            g_unsaved_turns++;
            navigate_to_page(pageHistory[--pageHistoryCount], pageCounter - 1, 0,
                             (g_unsaved_turns >= 5));
        } else if (pageStartPos > 0) {
            int prev = find_prev_page_offset(pageStartPos, get_page_step_bytes());
            navigate_to_page(prev, (prev == 0) ? 1 : (pageCounter - 1), 0, 1);
        }
        return;
    }

    if (keycode == VM_KEY_NUM1) {
        show_info_overlay();
        return;
    }

    if (keycode == VM_KEY_NUM7) {
        pageHistoryCount = 0;
        navigate_to_page(0, 1, 0, 1);
        return;
    }

    if (keycode == VM_KEY_NUM9) {
        if (endFlPosition > 0) {
            int last_off = find_last_page_offset();
            pageHistoryCount = 0;
            navigate_to_page(last_off,
                             (lapu_kiekis > 0) ? lapu_kiekis : pageCounter, 0, 1);
        }
        return;
    }

    if (keycode == VM_KEY_NUM5) {
        int step = get_page_step_bytes();
        if (endFlPosition > step) {
            int target = pageStartPos + (step * 5);
            int next_pg = pageCounter + 5;
            if (target >= endFlPosition - step) {
                target = find_last_page_offset();
                if (lapu_kiekis > 0) {
                    next_pg = lapu_kiekis;
                }
            }
            pageHistoryCount = 0;
            navigate_to_page(target, next_pg, 0, 1);
        }
        return;
    }

    if (keycode == VM_KEY_NUM4) {
        int jump_bytes = endFlPosition / 10;
        if (jump_bytes > 0 && pageStartPos > 0) {
            int target = pageStartPos - jump_bytes;
            int jump_pages = (lapu_kiekis > 10) ? (lapu_kiekis / 10) : 1;
            int next_pg = (target <= 0) ? 1 : (pageCounter - jump_pages);
            pageHistoryCount = 0;
            navigate_to_page((target < 0) ? 0 : target, next_pg, 0, 1);
        }
        return;
    }

    if (keycode == VM_KEY_NUM6) {
        int jump_bytes = endFlPosition / 10;
        int step = get_page_step_bytes();
        if (jump_bytes > 0 && endFlPosition > step) {
            int target = pageStartPos + jump_bytes;
            int jump_pages = (lapu_kiekis > 10) ? (lapu_kiekis / 10) : 1;
            int next_pg = pageCounter + jump_pages;
            if (target >= endFlPosition - step) {
                target = find_last_page_offset();
                if (lapu_kiekis > 0) {
                    next_pg = lapu_kiekis;
                }
            }
            pageHistoryCount = 0;
            navigate_to_page(target, next_pg, 0, 1);
        }
        return;
    }
}

/*****************************************************************************
- File Selection & Page Rendering
 *****************************************************************************/
VMINT file(VMWCHAR *FILE_PATH, VMINT wlen) {
    (void)wlen;
    trigeris = 1;
    trigeris1 = 0;
    trigeris2 = 0;
    filledDsplByLines = 0;
    g_dict_mode = DICT_MODE_READ;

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

VMINT mre_read_file_display(VMWSTR path) {
    VMUINT nread = 0;
    char chunk[1024];
    int chunk_len = 0;
    int idx = 0;

    VMINT max_w = My_screen_width - MARGIN_LEFT - MARGIN_RIGHT;
    VMINT max_lines = get_lines_per_page();

    apply_reader_font();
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

    idx = layout_single_page(chunk, chunk_len, 0, max_w, max_lines, 1);

    dynamicPosition = pageStartPos + idx;
    if (endFlPosition > 0 && dynamicPosition > endFlPosition) {
        dynamicPosition = endFlPosition;
    }

    if (lapu_kiekis == 0 || simbl_kiek_pirm_lape == 0) {
        int bytes_on_page = dynamicPosition - pageStartPos;
        estimate_total_pages(path, (bytes_on_page > 0) ? bytes_on_page : 380);
    }

    build_screen_words();
    fromArrToDisplay();
    return 0;
}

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

void mre_draw_black_rectangle(void) {
    VMUINT16 bg = get_bg_color();
    filledDsplByLines = 0;
    vm_graphic_fill_rect(buffer, MRE_SCREEN_START_X, MRE_SCREEN_START_Y, My_screen_width, My_screen_height, bg, bg);
    vm_graphic_flush_layer(layer_hdl, 1);
}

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

    apply_reader_font();
    vm_graphic_fill_rect(buffer, MRE_SCREEN_START_X, MRE_SCREEN_START_Y, My_screen_width, My_screen_height, bg, bg);

    for (i = 0; i < currentLineCount; i++) {
        if (oneDisplay[i][0] != 0) {
            draw_aligned_line(curr_y, oneDisplay[i], fg);
        }
        curr_y += line_h;
    }

    /* Highlight active word when in Word Select Mode */
    if (g_dict_mode == DICT_MODE_SELECT && g_scr_word_count > 0 &&
        g_scr_word_sel >= 0 && g_scr_word_sel < g_scr_word_count) {
        ScreenWord *sw = &g_scr_words[g_scr_word_sel];
        VMWCHAR sel_w[MAX_LINE_CHARS + 2];
        int wy = MARGIN_TOP + sw->row * line_h;
        vm_wstrncpy(sel_w, &oneDisplay[sw->row][sw->col_start], sw->len);
        sel_w[sw->len] = 0;

        vm_graphic_fill_rect(buffer, sw->x - 1, wy, sw->w + 2, line_h, fg, fg);
        vm_graphic_textout(buffer, sw->x, wy, sel_w, sw->len, bg);
    }

    /* Compact bottom footer */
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

        if (g_dict_mode == DICT_MODE_SELECT) {
            sprintf(footer_ascii, "OK:Def 1/3/7/9:Trim 0:Exit");
        } else {
            sprintf(footer_ascii, "%d/%d", pageCounter, total_pages);
        }
        vm_ascii_to_ucs2(footer_ucs2, sizeof(footer_ucs2), footer_ascii);
        vm_graphic_textout(buffer, MARGIN_LEFT, footer_y, footer_ucs2, wstrlen(footer_ucs2), fg);

        sprintf(pct_ascii, "%d%%", pct);
        vm_ascii_to_ucs2(pct_ucs2, sizeof(pct_ucs2), pct_ascii);
        pct_w = vm_graphic_get_string_width(pct_ucs2);
        vm_graphic_textout(buffer, My_screen_width - MARGIN_RIGHT - pct_w, footer_y, pct_ucs2, wstrlen(pct_ucs2), fg);

        apply_reader_font();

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
