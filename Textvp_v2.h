#ifndef _VRE_APP_WIZARDTEMPLATE_
#define	_VRE_APP_WIZARDTEMPLATE_

#define MRE_STR_SIZE_MAX            (100)
#define MRE_FILE_CREATE_FAILED  	(-5)
#define MRE_FILE_OPEN_FAILED        (-3)
#define MRE_FILE_NOT_WRITTEN        (-4)
#define MRE_TEXTBOX_CANCEL          (2)
#define MRE_ERROR                   (-1)
#define MRE_GET_FILE_TIME_FAILED    (-6)
#define MRE_DEF_STRING_SIZE	        (30)
#define MRE_INTIAL_VALUE		    (0)
#define MRE_SCREEN_START_X 		    (0)
#define MRE_SCREEN_START_Y 		    (0)

/* Safe bezel margins & layout constants for 240x320 Nokia S30+ */
#define MARGIN_LEFT                 (5)
#define MARGIN_RIGHT                (7)
#define MARGIN_TOP                  (6)
#define MARGIN_BOTTOM               (20)
#define LINE_GAP                    (2)
#define MAX_DISPLAY_LINES           (24)
#define MAX_LINE_CHARS              (80)
#define MAX_PAGE_HISTORY            (2048)

/* Multi-book LRU bookmark database ("TVP3", up to 100 books) */
#define BOOKMARK_MAGIC              (0x54565033)
#define MAX_BOOKMARKS               (100)

/* included files */
#include "vmio.h"
#include "vmgraph.h"
#include "vmstdlib.h"
#include <string.h>
#include "vmchset.h"
#include "stdint.h"

typedef struct {
    VMWCHAR  file_path[100];
    VMINT    pageStartPos;
    VMINT    pageCounter;
    VMINT    font_mode;
    VMINT    dark_mode;
} BookmarkRecord;

typedef struct {
    VMUINT32 magic;
    VMINT    count;
} BookmarkHeader;

/* ---------------------------------------------------------------------------
- global variables
- ------------------------------------------------------------------------ */
VMINT layer_hdl[1];

/* ---------------------------------------------------------------------------
- function prototypes
- ------------------------------------------------------------------------ */
void handle_sysevt(VMINT message, VMINT param);
void handle_keyevt(VMINT event, VMINT keycode);
VMINT file(VMWCHAR *FILE_PATH, VMINT wlen);
void vertical_scrolling_ucs2_text(VMWSTR ucs2_string);
VMINT mre_read_file_display(VMWSTR path);
void checkFileExist(void);
void mre_draw_black_rectangle(void);
void create_app_txt_filename(VMWSTR text);
void create_auto_full_path_name(VMWSTR result, VMWSTR fname);
void fromArrToDisplay(void);
void draw_ucs2_text1(void);
VMINT get_line_height(void);
VMINT get_lines_per_page(void);
void save_bookmark(void);
VMINT load_bookmark_for_path(VMWSTR target_path);
VMINT load_latest_bookmark(void);

#endif
