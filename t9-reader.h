#ifndef _VRE_APP_WIZARDTEMPLATE_
#define _VRE_APP_WIZARDTEMPLATE_

#include "vmio.h"
#include "vmgraph.h"
#include "vmstdlib.h"
#include "vmchset.h"
#include "stdint.h"
#include <string.h>

#define MARGIN_LEFT         5
#define MARGIN_RIGHT        7
#define MARGIN_TOP          6
#define MARGIN_BOTTOM       20
#define LINE_GAP            2
#define MAX_DISPLAY_LINES   24
#define MAX_LINE_CHARS      80
#define MAX_PAGE_HISTORY    2048
#define MAX_PAGE_WORDS      180
#define MAX_DICT_LINES      48

#define UI_MODE_READ        0
#define UI_MODE_CURSOR      1
#define UI_MODE_DICT        2

#define BOOKMARK_MAGIC      0x54565033
#define MAX_BOOKMARKS       100

typedef struct {
    VMWCHAR file_path[100];
    VMINT   pageStartPos;
    VMINT   pageCounter;
    VMINT   font_mode;
    VMINT   dark_mode;
} BookmarkRecord;

typedef struct {
    VMUINT32 magic;
    VMINT    count;
} BookmarkHeader;

typedef struct {
    VMINT line_idx;
    VMINT start_col;
    VMINT len;
    VMINT x_px;
} PageWord;

VMINT layer_hdl[1];

#endif
