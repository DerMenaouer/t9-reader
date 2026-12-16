#include "Textvp_v2.h"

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

VMWCHAR oneDisplay[MAX_DISPLAY_LINES][MAX_LINE_CHARS];
int currentLineCount = 0;

VMINT trigeris = 1;
VMINT trigeris1 = 0;
VMINT trigeris2 = 0;

int My_screen_width = 0;
int My_screen_height = 0;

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
    vm_font_set_font_size(VM_SMALL_FONT);
    checkFileExist();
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
            if (trigeris2 == 1) { vm_exit_app(); }

            vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
            dynamicPosition = pageStartPos;
            mre_read_file_display(file_pathw);
            break;

        case VM_MSG_INACTIVE:
            vm_switch_power_saving_mode(turn_on_mode);
            if (layer_hdl[0] != -1) {
                vm_graphic_delete_layer(layer_hdl[0]);
                layer_hdl[0] = -1;
            }
            break;

        case VM_MSG_QUIT:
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

    /* Exit app */
    if (keycode == VM_KEY_RIGHT_SOFTKEY) {
        if (layer_hdl[0] != -1) {
            vm_graphic_delete_layer(layer_hdl[0]);
            layer_hdl[0] = -1;
        }
        vm_exit_app();
        return;
    }

    /* Open file selector (Left Softkey OR Num 3) */
    if (keycode == VM_KEY_LEFT_SOFTKEY || keycode == VM_KEY_NUM3) {
        vm_selector_run(0, FILE_PATH, file);
        return;
    }

    /* '*' (STAR): Toggle Font Size between Normal and Large */
    if (keycode == VM_KEY_STAR) {
        g_font_mode = (g_font_mode == 0) ? 1 : 0;
        vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);

        /* Recalculate estimated total pages for the new font size */
        lapu_kiekis = 0;
        simbl_kiek_pirm_lape = 0;
        dynamicPosition = pageStartPos;
        mre_read_file_display(file_pathw);
        return;
    }

    /* '#' (POUND): Toggle Dark Mode (default) / Light Mode */
    if (keycode == VM_KEY_POUND) {
        g_dark_mode = g_dark_mode ? 0 : 1;
        fromArrToDisplay();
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
        } else if (pageStartPos > 0) {
            pageStartPos = 0;
            pageCounter = 1;
            dynamicPosition = 0;
            mre_read_file_display(file_pathw);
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
        }
        return;
    }

    /* NUM 5: Jump Forward ~5 Pages (moved from NUM 8) */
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
        }
        return;
    }

    /* NUM 4: Jump Backward ~10% (mirrors NUM 6) */
    if (keycode == VM_KEY_NUM4) {
        int jump_bytes = endFlPosition / 10;
        int step = (simbl_kiek_pirm_lape > 0) ? simbl_kiek_pirm_lape : 380;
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
        }
        return;
    }
}

/*****************************************************************************
- file: Callback when user selects a new text file
 *****************************************************************************/
VMINT file(VMWCHAR *FILE_PATH, VMINT wlen) {
    trigeris = 1;
    trigeris1 = 0;
    trigeris2 = 0;

    vm_wstrcpy(file_pathw, FILE_PATH);
    pageCounter = 1;
    filledDsplByLines = 0;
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

        while (cur < chunk_len) {
            unsigned char ch = (unsigned char)chunk[cur];

            if (ch == '\r') {
                cur++;
                continue;
            }
            if (ch == '\n') {
                hit_newline = 1;
                break;
            }

            int clen = utf8_char_bytes(ch);
            if (cur + clen > chunk_len) {
                break;
            }

            int cand_bytes = (cur + clen) - line_start;
            if (cand_bytes >= (int)sizeof(line_utf8) - 2) {
                break;
            }

            /* Build clean UTF-8 candidate without '\r' */
            int out_j = 0;
            int k;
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

        int line_end = cur;
        int next_idx = cur;

        if (hit_newline) {
            line_end = cur;
            next_idx = cur + 1;
        } else if (cur >= chunk_len) {
            line_end = chunk_len;
            next_idx = chunk_len;
        } else {
            /* Line exceeded max_w: prefer breaking at the last space so words stay intact */
            if (last_space_idx > line_start) {
                line_end = last_space_idx;
                next_idx = last_space_idx;
                /* Trim trailing spaces from the drawn line */
                while (line_end > line_start && (chunk[line_end - 1] == ' ' || chunk[line_end - 1] == '\t')) {
                    line_end--;
                }
                /* Skip extra spaces at the start of the next wrapped line */
                while (next_idx < chunk_len && (chunk[next_idx] == ' ' || chunk[next_idx] == '\t')) {
                    next_idx++;
                }
            } else if (last_fit_idx > line_start) {
                /* Single word or divider wider than screen: fall back to character break */
                line_end = last_fit_idx;
                next_idx = last_fit_idx;
            } else {
                int clen = utf8_char_bytes((unsigned char)chunk[line_start]);
                line_end = line_start + clen;
                next_idx = line_end;
            }
        }

        /* Convert finalized line into oneDisplay[currentLineCount] */
        int out_j = 0;
        int k;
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
- checkFileExist
 *****************************************************************************/
void checkFileExist(void) {
    VMWCHAR appName[100];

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
- fromArrToDisplay: Renders wrapped lines with active theme & bezel margins
 *****************************************************************************/
void fromArrToDisplay(void) {
    VMINT curr_y = MARGIN_TOP;
    VMINT line_h = get_line_height();
    VMUINT16 bg = get_bg_color();
    VMUINT16 fg = get_fg_color();
    int i;

    vm_font_set_font_size(g_font_mode == 1 ? VM_LARGE_FONT : VM_SMALL_FONT);
    vm_graphic_fill_rect(buffer, MRE_SCREEN_START_X, MRE_SCREEN_START_Y, My_screen_width, My_screen_height, bg, bg);

    for (i = 0; i < currentLineCount; i++) {
        if (oneDisplay[i][0] != 0) {
            vm_graphic_textout(buffer, MARGIN_LEFT, curr_y, oneDisplay[i], wstrlen(oneDisplay[i]), fg);
        }
        curr_y += line_h;
    }

    /* Subtle bottom-edge reading progress bar */
    if (endFlPosition > 0) {
        VMINT bar_w = ((My_screen_width - MARGIN_LEFT - MARGIN_RIGHT) * dynamicPosition) / endFlPosition;
        if (bar_w > 0) {
            vm_graphic_fill_rect(buffer, MARGIN_LEFT, My_screen_height - 2, bar_w, 1, fg, fg);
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
