/* tagpu_wikistate.c -- the in-game wiki's render-thread half. Contract: tagpu_wikistate.h. */
#include <windows.h>
#include <math.h>
#include <string.h>
#include "tagpu.h"
#include "tagpu_wikistate.h"
#include "tagpu_wikiview.h"
#include "tagpu_wikilay.h"
#include "tagpu_hudstate.h"
#include "tagpu_hudart.h"
#include "tagpu_hudtext.h"
#include "tagpu_hud.h"
#include "tagpu_log.h"
#include "tagpu_gaf.h"
#include "tagpu_gui.h"
#include "tagpu_pal.h"
#include "tagpu_wikiasset.h"
#include "tagpu_wikiside.h"
#include "tagpu_wikibar.h"
#include "tagpu_wikiframe.h"
#include "tagpu_modslay.h"
#include "tagpu_modsui.h"
#include "tagpu_perpetual.h"
#include "mouse.h"
#include "tagpu_wikitech.h"
#include <stdio.h>
#include <stdlib.h>

/* the frame record's fork block is the packet's (tagpu_wikiframe.h, THE FORKS THE STAGE HUD LISTS) */
typedef char wikistate_forks_are_the_packets[WIKIFRAME_FORKS == TAGPU_PK_HUD_FORKS && WIKIFRAME_FORK_WATCHED == TAGPU_PK_FORK_WATCHED &&
                                             WIKIFRAME_FORK_CHAIN == TAGPU_PK_FORK_CHAIN && WIKIFRAME_FORK_ARMED == TAGPU_PK_FORK_ARMED ? 1 : -1];

static HUDOPS        s_ops;             /* the page's; 400 KB, never on a stack                  */
static WIKISTAGEOPS  s_stage;           /* the stage's; 0.9 MB                                   */
static WIKISTAGEVIEW s_view;            /* the record's stage, copied and bounded as data        */
static WIKIPAGE      s_page;
static WIKIFRAME     s_fr;
static int      s_have, s_haveStage;
static unsigned s_frame;                /* the render-thread frame the ops are for              */
static float    s_px;
static int      s_ox, s_oy;
static int16_t dev(int o, double snapped);
/* the unit view's rect and its clip, device pixels x0 y0 x1 y1, and the page's first op over it */
static int      s_uvOn, s_uv[4], s_uvClip[4], s_uvCut;
static int      s_open, s_ptr;          /* the record's: the window open, a pointer in the picture */
static int      s_tryPtr;               /* this frame is in Try it yourself with a view, and the
                                           record's pointer lies inside its stage               */
static int      s_curList, s_curAt;     /* the op that draws the stage's cursor: its list, 1 the
                                           stage's or 2 the ops over the image, 0 none; its index */
static int      s_stageCursor;          /* the HUD pass drew the stage's cursor this frame      */
static volatile LONG s_refused;         /* the layout refused: said once, drawn never; read by the
                                           game thread (tagpu_wikistate_refused)                */
static int      s_saidOver;             /* the page's ops overflowed: said once                 */
static int      s_drew;                 /* this frame's layer was drawn                         */
static TAGPU_CMD_WIKI s_map;
static int      s_mapCut;
/* the 3D stage: what tagpu_wikistate_scene answers, and the stage's ops split for its image */
static int      s_viewOk;               /* this frame's stage draws the record's view           */
static int      s_viewSide;             /* and that view's sidebar rows, 0 without one          */
static int      s_entry, s_demo;
static uint32_t s_shot;
static HUDRECT  s_stageRect;
static int      s_split;                /* tagpu_wikistate_image ran for s_frame                */
static HUDOP    s_over[WIKI_MAXOP];     /* the ops over the image, in their order; 0.8 MB       */
static int      s_nover;

/* ---- a frame:game stage: its record and its HUD --------------------------------------------------
   THE STAGE HUD IS THIS THREAD'S OWN: its state and its ops are these statics, never the replay
   HUD's (tagpu_hudstate.c's state, tagpu_vk_hud.c's ops), which are in use when the wiki is open
   over a replay; the game thread never reads them, and their hits enter the wiki's map only, never
   tagpu_hudstate_drawn's, so the stage can never drive the real replay. */
#define WIKISTATE_TOPMAX 64             /* the frame's TOP range: Leave's question and the viewer's
                                           cursor, about a dozen ops (tagpu_wikistage.c frame_top) */
static WIKIFRAMEREC s_rec;              /* the record's frame, copied and bounded as data        */
static uint32_t     s_repSerial;        /* the packet's rep_serial, of the frame s_rec is from   */
static int          s_frameOn;          /* this frame's stage is a game frame with its record     */
static HUDSTATE     s_hst;              /* 35 KB                                                  */
static HUDSTATE     s_pst;              /* a return glide's pressed HUD (tagpu_wikiframe_pressed) */
static HUDOPS       s_hops;             /* 0.5 MB                                                 */
static HUDSTATE     s_vst;              /* the HUD with the pointer on a row (hover_hud)          */
static HUDOPS       s_vops;             /* its controls, 0.5 MB                                   */
static int          s_hudOn;            /* s_hops holds this frame's stage HUD                    */
static float        s_hpx;              /* its unit: the frame's height / 720 device pixels       */
static int          s_hox, s_hoy;       /* the frame's corner on the attachment                   */
static int          s_cv[4];            /* the stage's canvas on the attachment: x0 y0 x1 y1      */
static WIKIFRAMEDLG s_dlg;              /* Leave's question, canvas device pixels                 */
static int          s_dlgX, s_dlgY;     /* the canvas's corner on the attachment                  */
static HUDOP        s_top[WIKISTATE_TOPMAX];
static int          s_ntop, s_saidTop;
/* THE FRAME'S BARS (tagpu_wikibar.h): composed when what they are composed of changes -- the
   published sidebar art, which is immutable, the side, the top bar's side, the colour, the frame's
   size and the numbers (bar_bind) -- and only then, which is exact, since the composer is pure. A
   new composition moves the generation, which tagpu_vk_hud.c sends whole. This thread's alone. */
static uint8_t          s_barIdx[WIKIBAR_W * WIKIBAR_H];          /* 128 KB               */
static unsigned char    s_barRgba[WIKIBAR_W * WIKIBAR_H * 4];     /* 512 KB               */
static unsigned         s_barGen;       /* bumped at every new composition; 0: none yet       */
static int              s_barW;         /* its width, -1 when the key composes nothing        */
static const WIKISIDE*  s_barOf;
static int              s_barSide = -2, s_barTop = -2, s_barColour = -1, s_barWg, s_barHg;
static WIKIFRAMEBAR     s_barNum;       /* the numbers composed                               */
/* what the stage HUD costs this thread, told when the window closes */
static LARGE_INTEGER    s_qpf;
static double           s_costHud, s_costBar;
static unsigned         s_costFrames;

/* ---- what the page and the stage need of the loaded art: set once, from the published art,
   which is immutable (tagpu_hudart.h) ---- */

static const WIKIART* s_art;
static UIFACES     s_faces;
static int         s_mods;     /* this frame's page is the Mods screen's */
static unsigned    s_modsGen;  /* ...and its generation */
/* THE MAIN MENU'S WIDGET'S BOX, kept level with what is on screen (tagpu_perpetual_drawn): posted
   by the frame whose pass recorded the widget (tagpu_wikistate_menu_drawn), withdrawn by the
   first present whose frame is not going to draw it, by the present after a frame that meant to
   and did not (the pass refused, or drew no main menu to lay it over), and by a frame the overlay
   sits out (tagpu_wikistate_absent). */
static int         s_menu;     /* this frame's page is the main menu's widget (menu_present)   */
static int         s_menuDrew; /* ...and the pass drew it                                       */
static int         s_menuOut;  /* a box is posted                                               */
static WIKISTAGEART  s_sart;
static int           s_toastFace;
static WTART         s_tart;            /* the tech tree's text: its roles' styles and measure     */
static int           s_tface[WT_ROLES];
static double tech_measure(void* ctx, int role, double size, const char* s);

static double stage_measure(void* ctx, double size, const char* s)
{
    const HUDGLOBALS* g = tagpu_hudlay_globals(s_art->draw.lay);
    (void)ctx;
    return tagpu_hudtext_width(&s_art->draw.face[s_toastFace].info, (float)size, g->style[s_sart.style].spacing,
                               g->style[s_sart.style].upper, s, strlen(s));
}

static void stage_log(void* ctx, const char* line)
{
    (void)ctx;
    tagpu_logf("%s", line);
}

/* 0 when the art lacks what the stage draws with: the layout refuses the session then */
static int art_bind(const WIKIART* a)
{
    /* the kit's icons by WIKI_CURSOR_* (stage.js CURSOR): reclaim draws the arrow's */
    static const char* const CURSOR[WIKI_CURSOR_N] = { "cursor_arrow", "cursor_move", "cursor_build", "cursor_arrow" };
    const HUDGLOBALS* g = tagpu_hudlay_globals(a->draw.lay);
    int i;
    s_art = a;
    memset(&s_faces, 0, sizeof s_faces);
    for (i = 0; i < g->nstyle && i < 24; i++) {
        const HUDFACE* f = &a->draw.face[a->draw.style_face[i]];
        s_faces.face[i].info = &f->info;
        s_faces.face[i].ascent = f->ascent;
        s_faces.face[i].descent = f->descent;
    }
    memset(&s_sart, 0, sizeof s_sart);
    /* the stage's text is layout.json's `toast` style (stage.js FACE) */
    if ((s_sart.style = (int16_t)tagpu_hudlay_style_index(a->draw.lay, "toast")) < 0) return 0;
    s_toastFace = a->draw.style_face[s_sart.style];
    s_sart.measure = stage_measure;
    s_sart.log = stage_log;
    /* the tech tree's text: layout.json's tech_title, tech_body and tech_label (techtree.js roles) */
    {
        static const char* const ROLE[WT_ROLES] = { "tech_title", "tech_body", "tech_label" };
        memset(&s_tart, 0, sizeof s_tart);
        for (i = 0; i < WT_ROLES; i++) {
            if ((s_tart.style[i] = (int16_t)tagpu_hudlay_style_index(a->draw.lay, ROLE[i])) < 0) return 0;
            s_tface[i] = a->draw.style_face[s_tart.style[i]];
        }
        s_tart.measure = tech_measure;
    }
    for (i = 0; i < WIKI_CURSOR_N; i++) {
        const int k = tagpu_hudlay_part_index(a->draw.lay, CURSOR[i]);
        const HUDPART* p = k >= 0 ? tagpu_hudlay_part(a->draw.lay, k) : NULL;
        s_sart.cursor[i] = (int16_t)k;
        if (p && p->scale > 0) { s_sart.cursor_w[i] = (float)p->pw / p->scale; s_sart.cursor_h[i] = (float)p->ph / p->scale; }
    }
    /* the game frame's emblems in its top bar (stage.js EMBLEM) */
    s_sart.emblem[0] = (int16_t)tagpu_hudlay_part_index(a->draw.lay, "wiki_emblem");
    s_sart.emblem[1] = (int16_t)tagpu_hudlay_part_index(a->draw.lay, "config_emblem");
    return 1;
}

/* ---- the game's cursors: the sprite sheet ------------------------------------------------------
   THE STAGE'S POINTER IS THE GAME'S OWN CURSOR, decoded here from the sequences the 3D asset load
   copied out of the player's cursors.GAF (tagpu_wikiasset.h, WIKI3D `cursor`), into the sheet the
   HUD pass draws as HUD_TEX_SPRITE (tagpu_vk_hud.c). Each frame through the PRESENTED palette, the
   one the sharp layer resolves the player's cursor through (tagpu_gui_surf.c sharp_cursor), its
   colour key transparent; premultiplied RGBA, one HUD_SPRITE_CELL cell a frame.

   SAFE BY CONSTRUCTION: the sequences lie in the asset arena, which is immutable once published
   and never freed, its every pointer written by the loader to a place inside it and its every
   count bounded against the file it came from; and each frame is bounded again here, its size by
   the cell and its count by the sheet, before a texel is written. The decode, the sheet and its
   generation are this thread's alone, as is the HUD pass that uploads it. A shape whose frames do
   not fit, or did not resolve, keeps n = 0 and draws its kit icon. */
static unsigned char  s_sprite[HUD_SPRITE_CELLS * HUD_SPRITE_CELL * HUD_SPRITE_CELL * 4];  /* 512 KB */
static unsigned char  s_dec[HUD_SPRITE_CELL * HUD_SPRITE_CELL];
static unsigned       s_spriteGen;      /* bumped at every rebuild; 0: no sheet                  */
static unsigned       s_spritePal;      /* the palette serial it was decoded through             */
static const WIKI3D*  s_spriteOf;       /* the load it was decoded from                          */
static WIKISTAGESEQ   s_seq[WIKI_CURSOR_N];
static WIKISTAGESPR   s_spr[HUD_SPRITE_CELLS];
static int            s_saidUnfit;      /* a shape that does not fit was logged: said once, as each
                                           palette change decodes the same frames again          */

/* sequence `sq`'s frames into the sheet from cell `*cell`: 1 with `out` filled, 0 when one does not
   fit or does not decode (the cells it wrote are left to the next shape, which overwrites them) */
static int sprite_seq(const unsigned char* sq, const unsigned char* pal, int* cell, WIKISTAGESEQ* out)
{
    const int n = *(const uint16_t*)(sq + TAGPU_SQ_N);
    int k, x, y;
    if (n < 1 || n > HUD_SPRITE_CELLS - *cell) return 0;
    for (k = 0; k < n; k++) {
        const unsigned char* fr = *(const unsigned char* const*)(sq + TAGPU_SQ_TAB + 8 * k);
        const uint16_t dur = *(const uint16_t*)(sq + TAGPU_SQ_TAB + 8 * k + 4);
        TAGPU_GAFGEOM g;
        WIKISTAGESPR* s = &s_spr[*cell + k];
        if (!tagpu_gaf_frame_geom(fr, &g) || g.subn || g.w < 1 || g.h < 1 || g.w > HUD_SPRITE_CELL ||
            g.h > HUD_SPRITE_CELL || !tagpu_gaf_decode(fr, g.w, g.h, s_dec))
            return 0;
        for (y = 0; y < HUD_SPRITE_CELL; y++)
            for (x = 0; x < HUD_SPRITE_CELL; x++) {
                unsigned char* t = s_sprite + ((size_t)y * HUD_SPRITE_CELLS * HUD_SPRITE_CELL + (size_t)(*cell + k) * HUD_SPRITE_CELL + x) * 4;
                const int i = x < g.w && y < g.h ? s_dec[y * g.w + x] : g.ck;
                if (i == g.ck) { t[0] = t[1] = t[2] = t[3] = 0; continue; }
                t[0] = pal[i * 4];
                t[1] = pal[i * 4 + 1];
                t[2] = pal[i * 4 + 2];
                t[3] = 255;
            }
        s->w = (int16_t)g.w;
        s->h = (int16_t)g.h;
        s->hx = (int16_t)g.hotx;
        s->hy = (int16_t)g.hoty;
        s->dur = dur;
    }
    out->n = (uint8_t)n;
    out->first = (uint8_t)*cell;
    out->loop = sq[2];
    *cell += n;
    return 1;
}

/* the sheet for this frame: decoded once the load is published, again when the presented palette
   moves; the stage's art takes its table and the cursor's scale every frame */
static void sprites_bind(void)
{
    const WIKI3D* w3 = tagpu_wiki3d_get();
    const unsigned char* pal = tagpu_pal_live();
    const unsigned serial = tagpu_pal_serial();
    if (w3 && pal && (w3 != s_spriteOf || serial != s_spritePal)) {
        int k, j, cell = 0;
        memset(s_seq, 0, sizeof s_seq);
        memset(s_spr, 0, sizeof s_spr);
        for (k = 0; k < WIKI_CURSOR_N; k++) {
            for (j = 0; j < k && w3->cursor[j] != w3->cursor[k]; j++) {}
            if (j < k) s_seq[k] = s_seq[j];
            else if (w3->cursor[k] && !sprite_seq((const unsigned char*)w3->cursor[k], pal, &cell, &s_seq[k]) &&
                     !s_saidUnfit) {
                s_saidUnfit = 1;
                tagpu_logf("wiki: the game's cursor for shape %d does not fit the sprite sheet - its kit icon is "
                           "drawn (said once)", k);
            }
        }
        s_spriteOf = w3;
        s_spritePal = serial;
        if (++s_spriteGen == 0) s_spriteGen = 1;
    }
    memcpy(s_sart.seq, s_seq, sizeof s_sart.seq);
    memcpy(s_sart.spr, s_spr, sizeof s_sart.spr);
    s_sart.spr_scale = tagpu_gui_cursor_scale();
}

const unsigned char* tagpu_wikistate_sprites(unsigned* gen)
{
    *gen = s_spriteGen;
    return s_sprite;
}

/* ---- the sidebar ---------------------------------------------------------------------------------
   THE VIEW NAMES ITS LAYOUT BY A VALUE (WIKISTAGE_LAYOUT_*), resolved here to a layout this thread
   holds itself: the fixture of the wiki's data, published with the art this thread draws from, or
   the running mod's, read through tagpu_wikiside_get, whose interlocked read pairs with the
   loader's one publishing store, so the block is whole; both are immutable and never freed. The
   game thread names the mod's only after it read WIKISIDE_READY, which is final, so a READY is
   always here to resolve it; a record that says otherwise is resolved to no layout, and the stage
   draws the column and its minimap alone, as stage.js does with no layout. A source out of range
   draws no sidebar at all (view_bound). The mod's pictures are used only with the mod's layout. */
static const WIKILAYOUT* side_resolve(const WIKISTAGEVIEW* v, const WIKIART* art, const WIKISIDE** side)
{
    const WIKISIDE* s = NULL;
    *side = NULL;
    if (!v || !v->has_side) return NULL;
    if (v->layout_src == WIKISTAGE_LAYOUT_FIXTURE) return art->data ? art->data->fixture : NULL;
    if (v->layout_src != WIKISTAGE_LAYOUT_MOD || tagpu_wikiside_get(&s) != WIKISIDE_READY || !s) return NULL;
    *side = s;
    return &s->layout;
}

/* THE COMPOSED COLUMN (tagpu_wikiside.h), the texels of HUD_TEX_SIDE the stage's HOP_SIDE op draws:
   composed every frame from the frame's view into the one of two buffers that does not hold the
   column drawn last, and compared with that one byte for byte -- its rows, its indices and its
   coverage -- so the RGBA is remade, with a new generation that tagpu_vk_hud.c sends whole, exactly
   when a texel can differ, never on a hash's say-so: a frame never shows another frame's column as
   its own. The comparison is two memcmp over at most 2 x 128 x WIKI_SIDE_ROWS bytes on columns
   that agree: MEASURED 2026-10-27 at 5.9 us for a 480-row column and 12.9 us for 1024 rows, i686
   -O2 -msse2 under Wine on the reference setup (1.5 and 3.2 us native x86-64). This thread's alone. */
static WIKISIDECOL    s_col[2];                                   /* 192 KB each          */
static int            s_colCur;         /* s_col[s_colCur] is the column s_colRgba holds        */
static unsigned char  s_colRgba[HUD_SIDE_W * HUD_SIDE_H * 4];     /* 512 KB               */
static const WIKISIDE* s_colOf;
static unsigned       s_colGen;         /* bumped at every new column; 0: none yet            */

typedef char side_texture_fits[HUD_SIDE_W == WIKI_SIDE_W && HUD_SIDE_H == WIKI_SIDE_ROWS ? 1 : -1];

/* 1 when columns `a` and `b` give the same texels: the same rows, and the same indices and
   coverage in them (the texels below the rows are transparent in both) */
static int col_same(const WIKISIDECOL* a, const WIKISIDECOL* b)
{
    const size_t n = (size_t)WIKI_SIDE_W * (size_t)a->h;
    return a->h == b->h && !memcmp(a->idx, b->idx, n) && !memcmp(a->a, b->a, n);
}

/* this frame's column for view `v` on the mod's art, into s_sart: 1 when the stage draws it as
   its image, 0 for the whitebox column (no art, a view not on its layout, nothing composed) */
static int side_bind(const WIKISTAGEVIEW* v, const WIKIART* art, const WIKISIDE* side)
{
    const WIKI3D* w3 = tagpu_wiki3d_get();
    const WIKI3DSTAGE* st = NULL;
    WIKISIDECOL* c = &s_col[s_colCur ^ 1];
    s_sart.side = NULL;
    s_sart.side_minimap = 0;
    if (!side || !v) return 0;
    /* the stage's minimap picture: the asset arena's, the demo's scene's, NULL until it is loaded */
    if (w3 && art->data && s_entry >= 0 && s_entry < art->data->nentry)
        st = tagpu_wiki3d_stage(w3, &art->data->entry[s_entry], s_demo);
    /* a stage's minimap picture is of one map's rows: the view's map takes it only when they are its */
    if (st && (!st->minimap || st->mm_rows != v->h)) st = NULL;
    /* the side the view shows, whose PANELSIDE is drawn: data, bounded by the composer against the
       layout's sides */
    if (!tagpu_wikiside_compose(side, v, v->side.index, st ? st->minimap : NULL, st ? st->mm_w * st->mm_h : 0, c))
        return 0;
    if (!s_colGen || side != s_colOf || !col_same(c, &s_col[s_colCur])) {
        memset(s_colRgba, 0, sizeof s_colRgba);
        tagpu_wikiside_rgba(side, c, s_colRgba);
        s_colCur ^= 1;
        s_colOf = side;
        if (++s_colGen == 0) s_colGen = 1;
    }
    s_sart.side = side;
    s_sart.side_minimap = c->minimap;
    return 1;
}

const unsigned char* tagpu_wikistate_side(unsigned* gen)
{
    *gen = s_colGen;
    return s_colRgba;
}

/* THE MAP'S CELLS (HUD_TEX_CELLS), the image the stage's HOP_CELLS ops draw: made from the view the
   stage was built from, into the one of two buffers that does not hold the image drawn last, and
   compared with that one byte for byte, so a new generation, which tagpu_vk_hud.c sends whole,
   moves exactly when a texel differs -- a fog that clears, another map. 64 KB each; this thread's
   alone. */
static unsigned char  s_cells[2][HUD_CELLS * HUD_CELLS * 4];
static int            s_cellsCur;
static unsigned       s_cellsGen;       /* bumped at every new image; 0: none yet              */

static void cells_bind(const WIKISTAGEVIEW* v)
{
    unsigned char* t = s_cells[s_cellsCur ^ 1];
    tagpu_wikistage_cells(v, t);
    if (!s_cellsGen || memcmp(t, s_cells[s_cellsCur], sizeof s_cells[0])) {
        s_cellsCur ^= 1;
        if (++s_cellsGen == 0) s_cellsGen = 1;
    }
}

const unsigned char* tagpu_wikistate_cells(unsigned* gen)
{
    *gen = s_cellsGen;
    return s_cells[s_cellsCur];
}

/* ---- the tech tree entry (tagpu_wikitech.h; wiki.js drawTech) ------------------------------------
   THE TREE THIS THREAD DRAWS IS ITS OWN, made by tagpu_wikitech_tree from the published block --
   immutable and never freed, read through tagpu_wikitech_get, whose interlocked read pairs with the
   loader's one publishing store, so the block is whole -- for the side the packet names, bounded
   against the block first; made again when the block or the side changes. The game thread
   hit-tests on a tree of its own made the same way; neither reads the other's.

   THE SHEET (HUD_TEX_TECH) holds the side's pictures through the block's palette, its colour key
   transparent: shelf-packed tallest first, each with its edge texels repeated one texel out, so a
   filtered draw of a whole picture clamps at its edges as the canvas's drawImage does and never
   reads its neighbour. Made when the tree is, with a new generation tagpu_vk_hud.c sends in bands;
   a picture the sheet has no room for keeps an empty rect and draws its black square alone (said
   once). Every picture is bounded again here, its size by WIKITECH_PIC and its texels by the
   block's, before a texel is read. This thread's alone, as is the HUD pass that uploads it. */
static WIKITECHTREE    s_tt;
static const WIKITECH* s_ttOf;
static int             s_ttSide = -1, s_ttOk;
static const WIKITECHTREE* s_tcur;     /* this frame's tree, NULL none                          */
static int             s_tentry;       /* this frame's entry is the tech tree's                  */
static unsigned char*  s_tsheet;       /* HUD_TECH_W x HUD_TECH_H RGBA8, made at the first tree  */
static float*          s_tuv;          /* each picture of the block: [u0, v0, u1, v1], 0 off it  */
static int             s_tnuv, s_trows;
static unsigned        s_tgen;         /* bumped at every new sheet; 0: none yet                 */
static int             s_tsaidFit, s_tsaidMem;
static WTCAM           s_tcam;         /* the camera this frame drew                             */
static float           s_tlo, s_tcv[4];
static unsigned        s_ttSerial;     /* bumped at every tree made (tech_tree_rt)               */
/* THE TREE'S OPS AND THEIR GENERATION (WIKILISTS tree): this frame's split and pan, the op count
   the stage had when they were drawn, and the arguments of the pure tagpu_wikitech_stage that are
   not the pan -- a generation moves exactly when one of them does, so equal generations are equal
   ops. The sheet's generation is among them: the instances carry its uv. */
static WTSHIFT         s_tsh;
static int             s_tshN = -1, s_tsaidSplit;
static unsigned        s_treeGen;
static struct { unsigned serial, sheet; int sel, all; double z; HUDRECT stage; float u; } s_tkey;

static double tech_measure(void* ctx, int role, double size, const char* s)
{
    const HUDGLOBALS* g = tagpu_hudlay_globals(s_art->draw.lay);
    const int st = s_tart.style[role];
    (void)ctx;
    return tagpu_hudtext_width(&s_art->draw.face[s_tface[role]].info, (float)size, g->style[st].spacing, g->style[st].upper,
                               s, strlen(s));
}

/* tallest first, then widest, then by index: an insertion sort of idx[a .. b) over a side's few hundred */
static void tech_sheet_sort(const WIKITECH* t, int* idx, int a, int b)
{
    int i, j;
    for (i = a + 1; i < b; i++) {
        const int v = idx[i];
        const WIKITECHPIC* p = &t->pic[v];
        for (j = i; j > a; j--) {
            const WIKITECHPIC* q = &t->pic[idx[j - 1]];
            if (q->h > p->h || (q->h == p->h && (q->w > p->w || (q->w == p->w && idx[j - 1] < v)))) break;
            idx[j] = idx[j - 1];
        }
        idx[j] = v;
    }
}

/* The side's pictures into the sheet, from row 0, then in the rows left the pictures of the other
   units its weapons' damage lists name (the Weapons section's chips of another side): the sheet
   too full for them all leaves out the others', never the side's own. */
static void tech_sheet(const WIKITECHTREE* T)
{
    const WIKITECH* t = T->t;
    int* idx;
    unsigned char* in;
    int n = 0, nown, i, j, x = 0, y = 0, shelf = 0;
    if (!s_tsheet && !(s_tsheet = (unsigned char*)calloc((size_t)HUD_TECH_W * HUD_TECH_H, 4))) goto nomem;
    if (s_tnuv < t->npic) {
        float* v = (float*)realloc(s_tuv, (size_t)t->npic * 4 * sizeof *v);
        if (!v) goto nomem;
        s_tuv = v;
        s_tnuv = t->npic;
    }
    if (s_tuv) memset(s_tuv, 0, (size_t)s_tnuv * 4 * sizeof *s_tuv);
    memset(s_tsheet, 0, (size_t)s_trows * HUD_TECH_W * 4);
    s_trows = 0;
    /* each picture once (`in`), so `idx` holds at most npic */
    idx = (int*)malloc((size_t)(t->npic + 1) * sizeof *idx);
    in = (unsigned char*)calloc((size_t)t->npic + 1, 1);
    if (!idx || !in) { free(idx); free(in); goto nomem; }
    for (i = 0; i < T->n; i++) {
        const int p = t->unit[T->unit[i]].pic;
        if (p < 0 || p >= t->npic || in[p]) continue;
        in[p] = 1;
        idx[n++] = p;
    }
    nown = n;
    /* every index is the block's and bounded before it is used: a weapon against nweap, its list
       against nvs, a unit against nunit (tagpu_wikiasset.h) */
    for (i = 0; i < T->n; i++) {
        const WIKITECHUNIT* u = &t->unit[T->unit[i]];
        for (j = 0; j < u->nweapon && j < WIKITECH_WEAPONS; j++) {
            const int wi = u->weapon[j].weap;
            const WIKITECHWEAP* w;
            uint32_t q;
            if (wi < 0 || wi >= t->nweap) continue;
            w = &t->weap[wi];
            if (w->vs > t->nvs || w->nvs > t->nvs - w->vs) continue;
            for (q = 0; q < w->nvs; q++) {
                const uint16_t ui = t->vs[w->vs + q].unit;
                const int p = ui < t->nunit ? t->unit[ui].pic : -1;
                if (p < 0 || p >= t->npic || in[p]) continue;
                in[p] = 1;
                idx[n++] = p;
            }
        }
    }
    free(in);
    tech_sheet_sort(t, idx, 0, nown);
    tech_sheet_sort(t, idx, nown, n);
    for (i = 0; i < n; i++) {
        const WIKITECHPIC* P = &t->pic[idx[i]];
        const int w = P->w, h = P->h;
        int px, py;
        if (w < 1 || h < 1 || w > WIKITECH_PIC || h > WIKITECH_PIC || (uint64_t)P->off + (uint64_t)w * h > t->npx) continue;
        if (x + w + 2 > HUD_TECH_W) { y += shelf; x = 0; shelf = 0; }
        if (y + h + 2 > HUD_TECH_H) {
            if (!s_tsaidFit) {
                s_tsaidFit = 1;
                tagpu_logf("wiki: the tech tree's pictures do not all fit its sheet - %d are drawn as their black square, "
                           "%d of them the side's own (said once)", n - i, i < nown ? nown - i : 0);
            }
            break;
        }
        for (py = -1; py <= h; py++)
            for (px = -1; px <= w; px++) {
                const int sx = px < 0 ? 0 : px >= w ? w - 1 : px, sy = py < 0 ? 0 : py >= h ? h - 1 : py;
                const int k = t->px[P->off + (uint32_t)(sy * w + sx)];
                unsigned char* q = s_tsheet + ((size_t)(y + 1 + py) * HUD_TECH_W + (size_t)(x + 1 + px)) * 4;
                if (k == P->tkey) { q[0] = q[1] = q[2] = q[3] = 0; continue; }
                q[0] = t->pal[k * 4];
                q[1] = t->pal[k * 4 + 1];
                q[2] = t->pal[k * 4 + 2];
                q[3] = 255;
            }
        s_tuv[idx[i] * 4 + 0] = (float)(x + 1) / HUD_TECH_W;
        s_tuv[idx[i] * 4 + 1] = (float)(y + 1) / HUD_TECH_H;
        s_tuv[idx[i] * 4 + 2] = (float)(x + 1 + w) / HUD_TECH_W;
        s_tuv[idx[i] * 4 + 3] = (float)(y + 1 + h) / HUD_TECH_H;
        x += w + 2;
        if (h + 2 > shelf) shelf = h + 2;
        s_trows = y + shelf;
    }
    free(idx);
    if (++s_tgen == 0) s_tgen = 1;
    return;
nomem:
    /* no picture drawn rather than another side's: a zero rect is one HOP_PIC skips */
    if (s_tuv) memset(s_tuv, 0, (size_t)s_tnuv * 4 * sizeof *s_tuv);
    if (!s_tsaidMem) {
        s_tsaidMem = 1;
        tagpu_logf("wiki: no memory for the tech tree's picture sheet - its pictures are not drawn (said once)");
    }
}

/* this frame's tree for the packet's side: bounded against the published block; NULL while none
   is published, the side is not the block's, or the tree could not be made */
static const WIKITECHTREE* tech_tree_rt(const TAGPU_PK_WIKI* w)
{
    const WIKITECH* t = NULL;
    if (tagpu_wikitech_get(&t) != WIKISIDE_READY || !t || w->tech_side < 0 || w->tech_side >= t->nside) return NULL;
    if (t != s_ttOf || w->tech_side != s_ttSide) {
        if (s_ttOk) tagpu_wikitech_free(&s_tt);
        s_ttOk = tagpu_wikitech_tree(t, w->tech_side, &s_tt);
        s_ttSerial++;
        s_ttOf = t;
        s_ttSide = w->tech_side;
        if (s_ttOk) tech_sheet(&s_tt);
    }
    return s_ttOk ? &s_tt : NULL;
}

/* code-page bytes as UTF-8, each byte its own code point */
static void latin1(char* d, size_t n, const char* s)
{
    size_t o = 0;
    for (; *s && o + 3 < n; s++) {
        const unsigned char v = (unsigned char)*s;
        if (v < 0x80) d[o++] = (char)v;
        else { d[o++] = (char)(0xC0 | v >> 6); d[o++] = (char)(0x80 | (v & 0x3F)); }
    }
    d[o] = 0;
}

/* before the layout: this frame's tree, and the row's title and All links (wiki.js drawTech) */
static void tech_page(const TAGPU_PK_WIKI* w, const WIKIART* art)
{
    char side[WIKI_SIDE_NAME * 2 + 1];
    int i, nu = 0, n;
    s_tcur = NULL;
    s_page.tech_title[0] = 0;
    s_page.tech = NULL;
    s_page.tech_sel = -1;
    s_page.tech_more = 0;
    s_page.tech_act = w->tv_act & TAGPU_TV_ALL;
    s_tentry = w->open && art->data && w->entry >= 0 && w->entry < art->data->nentry && art->data->entry[w->entry].techtree;
    if (!s_tentry) return;
    s_page.tech_all = w->tech_all != 0;
    if (!(s_tcur = tech_tree_rt(w))) return;
    /* the unit's panel: this thread's tree and the pick bounded by its walk, as the stage bounds it */
    s_page.tech = s_tcur;
    s_page.tech_sel = w->tech_sel >= 0 && w->tech_sel < s_tcur->n ? w->tech_sel : -1;
    s_page.tech_more = w->tech_more;
    for (i = 0; i < s_tcur->n; i++) nu += s_tcur->upgrade[i] != 0;
    latin1(side, sizeof side, s_tcur->t->side[s_tcur->side].name);
    n = snprintf(s_page.tech_title, sizeof s_page.tech_title, "%s \xC2\xB7 %d units \xC2\xB7 %d builders and factories", side,
                 s_tcur->n, s_tcur->nspine);
    if (nu && n > 0 && (size_t)n < sizeof s_page.tech_title)
        snprintf(s_page.tech_title + n, sizeof s_page.tech_title - (size_t)n, " \xC2\xB7 %d upgrades", nu);
}

/* after the layout: the stage, the tree under the packet's view bounded as data -- the pick inside
   the walk, a camera with every value finite and its zoom between the floor and four times 1:1,
   else the fit -- or the message while there is no tree */
static void tech_stage(const TAGPU_PK_WIKI* w, float u)
{
    const WIKITECH* t = NULL;
    const int st = tagpu_wikitech_get(&t);
    const WIKITECHTREE* T = s_tcur;
    double cx, cy, cw, ch, cwu;
    WTCAM fit, cam;
    int sel = -1;
    tagpu_wikistage_canvas(s_fr.stage, u, &cx, &cy, &cw, &ch);
    /* the fit leaves out what a panel over the stage's right covers (wiki.js techCovered) */
    cwu = cw;
    if (s_fr.cover > 0 && cx + cw - s_fr.cover * u > 0) cwu = cw - (cx + cw - s_fr.cover * u);
    if (cwu < 1) cwu = 1;
    memset(&cam, 0, sizeof cam);
    if (T) {
        const double hi = 4.0 * u, cz = w->tech_cam[0], ccx = w->tech_cam[1], ccy = w->tech_cam[2];
        tagpu_wikitech_fit(T, cwu, ch, u, &fit);
        /* the zoom at the packet's precision: a drag or a notch starts from the camera as drawn,
           which travels as a float (TAGPU_CMD_WIKI tech_cam), so the fitted zoom and the one the
           first drag hands back are one value and the tree's ops stay the same across them */
        fit.z = (float)fit.z;
        s_tlo = (float)(fit.z < 0.2 * u ? fit.z : 0.2 * u);
        cam = fit;
        if (!w->tech_fit && isfinite(cz) && isfinite(ccx) && isfinite(ccy) && fabs(ccx) < 1e7 && fabs(ccy) < 1e7 && cz > 0) {
            cam.z = cz < s_tlo ? s_tlo : cz > hi ? hi : cz;
            cam.x = ccx;
            cam.y = ccy;
        }
        if (w->tech_sel >= 0 && w->tech_sel < T->n) sel = w->tech_sel;
    }
    tagpu_wikitech_stage(T, st == WIKISIDE_PENDING ? "loading\xE2\x80\xA6" : "No tech tree: this mod's could not be read", &cam,
                         sel, w->tech_all != 0, &s_tart, s_fr.stage, u, &s_stage, &s_tsh);
    s_tshN = s_stage.n;
    if (s_tkey.serial != s_ttSerial || s_tkey.sheet != s_tgen || s_tkey.sel != sel || s_tkey.all != (w->tech_all != 0) ||
        s_tkey.z != cam.z || memcmp(&s_tkey.stage, &s_fr.stage, sizeof s_tkey.stage) || s_tkey.u != u || !s_treeGen) {
        s_tkey.serial = s_ttSerial;
        s_tkey.sheet = s_tgen;
        s_tkey.sel = sel;
        s_tkey.all = w->tech_all != 0;
        s_tkey.z = cam.z;
        s_tkey.stage = s_fr.stage;
        s_tkey.u = u;
        if (++s_treeGen == 0) s_treeGen = 1;
    }
    s_tcam = cam;
    s_tcv[0] = (float)(cx + s_ox);
    s_tcv[1] = (float)(cy + s_oy);
    s_tcv[2] = (float)cwu;
    s_tcv[3] = (float)ch;
}

const unsigned char* tagpu_wikistate_tech(unsigned* gen, int* rows)
{
    *gen = s_tgen;
    *rows = s_trows;
    return s_tsheet;
}

const unsigned char* tagpu_wikistate_bar(unsigned* gen)
{
    *gen = s_barGen;
    return s_barRgba;
}

/* the bars for the bounded record on `side`'s art in a frame Wg x Hg, showing its numbers (a live
   frame's memo, Watching's zeros): their width, 0 for the whitebox strips. Composed again only when
   the art, the side, the top bar's side, the badge, the size or a number changes. A live frame's
   numbers include the human seat's stored values, which move whenever the economy flows, so its
   bars are composed again about once a game tick; Watching's are zeros and compose once. The top
   bar is the record's top_side's (decision 15), the human seat's in a takeover's live game and the
   side everywhere else. */
static int bar_bind(const WIKISIDE* side, int Wg, int Hg)
{
    if (!side) return 0;
    if (side != s_barOf || s_rec.side != s_barSide || s_rec.top_side != s_barTop || s_rec.colour != s_barColour ||
        Wg != s_barWg || Hg != s_barHg || memcmp(&s_rec.bar, &s_barNum, sizeof s_barNum)) {
        const WIKIFRAMEBAR* b = &s_rec.bar;
        WIKIBARNUM n;
        memset(&n, 0, sizeof n);
        n.e = b->e; n.m = b->m; n.emax = b->emax; n.mmax = b->mmax;
        n.ei = b->ei; n.eo = b->eo; n.mi = b->mi; n.mo = b->mo;
        n.raw_e = b->raw_e; n.raw_m = b->raw_m;
        s_barOf = side;
        s_barSide = s_rec.side;
        s_barTop = s_rec.top_side;
        s_barColour = s_rec.colour;
        s_barWg = Wg;
        s_barHg = Hg;
        s_barNum = s_rec.bar;
        s_barW = s_rec.side < 0 || s_rec.top_side < 0 ? -1
                 : tagpu_wikibar_compose(side, s_rec.side, s_rec.top_side, s_rec.colour, Wg, Hg, &n, s_barIdx);
        if (s_barW > 0) {
            tagpu_wikibar_rgba(side, s_barIdx, s_barW, s_barRgba);
            if (++s_barGen == 0) s_barGen = 1;
        }
    }
    return s_barW > 0 && s_barGen ? s_barW : 0;
}

static double elapsed_ms(const LARGE_INTEGER* t0)
{
    LARGE_INTEGER t1;
    QueryPerformanceCounter(&t1);
    return s_qpf.QuadPart > 0 ? (double)(t1.QuadPart - t0->QuadPart) * 1000.0 / (double)s_qpf.QuadPart : 0;
}

/* THE HUD A ROW'S HOVER STRIP IS RESOLVED ON: the HUD `base` the trip pressed, built into `ops`,
   laid out again into `out` with the pointer on seat `seat`'s row, which is the only HUD that lays
   the row's strip out (tagpu_hudlay.c row). `ops` itself when the HUD draws no such row, or the
   build fails: the key then resolves to the rest point, as one no box holds does. */
static const HUDOPS* hover_hud(const HUDLAY* lay, const HUDSTATE* base, const HUDOPS* ops, int seat, HUDOPS* out)
{
    char err[160];
    float mx, my;
    if (!tagpu_wikiframe_row_point(ops, seat, s_hpx, &mx, &my)) return ops;
    s_vst = *base;
    s_vst.mx = mx;
    s_vst.my = my;
    return tagpu_hudlay_build(lay, &s_vst, out, err, sizeof err) ? out : ops;
}

/* THE STAGE HUD of a frame view `v` on the canvas of this frame's stage at `u`, from the bounded
   record (presentation spec 5.4): the fit, the frame's size and its HUD unit, the HUD's corner --
   the screen's corner, the canvas's and the frame's snapped one, all whole device pixels, so the
   HUD's own snap rules give the pixels the replay HUD gives on a screen of the frame's size --
   build 1 for the boxes, the viewer's point on them, build 2 with the point (a demo) or the
   player's pointer (Try it) for the hint, which is drawn last and moves no box
   (tagpu_hudlay.c hint), and the bars. Fills `sf` for the stage's build. With no HUD art yet the
   stage draws no HUD and takes no hit on it this frame. */
static void frame_hud(const WIKISTAGEVIEW* v, const WIKISIDE* side, float u, const TAGPU_PK_WIKI* w, WIKISTAGEFRAME* sf)
{
    const HUDART* hart = tagpu_hudart_get();
    const WIKIART* art = s_art;
    WIKISTAGEFIT fit;
    LARGE_INTEGER t0;
    char err[160];
    double X0, Y0, cw, ch, fx, fy, x, y;
    int Wg, Hg, simDrawn = 0;
    QueryPerformanceCounter(&t0);
    tagpu_wikistage_canvas(s_fr.stage, u, &X0, &Y0, &cw, &ch);
    tagpu_wikistage_fit_view(v, cw, ch, u, &fit);
    tagpu_wikiframe_view_size(v, &Wg, &Hg);
    tagpu_wikiframe_dialog(&fit, Wg, Hg, &s_dlg);
    fx = tagpu_hud_snap((float)(fit.ox + fit.x0 * fit.s));
    fy = tagpu_hud_snap((float)(fit.oz + fit.z0 * fit.s));
    s_hpx = (float)(Hg * fit.s / WIKIFRAME_HUD_H);
    s_dlgX = s_ox + (int)floor(X0 + 0.5);
    s_dlgY = s_oy + (int)floor(Y0 + 0.5);
    s_hox = s_dlgX + (int)fx;
    s_hoy = s_dlgY + (int)fy;
    s_cv[0] = s_dlgX;
    s_cv[1] = s_dlgY;
    s_cv[2] = s_dlgX + (int)floor(cw + 0.5);
    s_cv[3] = s_dlgY + (int)floor(ch + 0.5);
    memset(sf, 0, sizeof *sf);
    sf->cursor_x = sf->cursor_y = NAN;
    sf->question = s_rec.question;
    sf->held = (uint8_t)(w->leave_held <= 2 ? w->leave_held : 0);
    /* the replay's overlays in the HUD's seat colours, their arrows edged in the GUI's black
       (palette entry gui[0], wiki.js guiBlack) */
    {
        int k;
        sf->seat_rgb = 1;
        for (k = 0; k < WIKI_SEATS; k++) sf->seat[k] = tagpu_wikiframe_seat_colour(side, k);
        sf->edge = 0;
        if (side && side->has_gui) {
            const unsigned char* c = side->pal + 4 * side->gui[0];
            sf->edge = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
        }
    }
    if (art && art->lay) {
        double side_, top, right, config;
        tagpu_wikilay_button(art->lay, s_rec.live, &side_, &top, &right, &config);
        sf->btn_side = (int16_t)side_;
        sf->btn_top = (int16_t)top;
        sf->btn_right = (int16_t)right;
        sf->btn_config = (int16_t)config;
    }
    if (hart && s_hpx > 0) {
        const HUDGLOBALS* gl = tagpu_hudlay_globals(hart->lay);
        tagpu_wikiframe_hudstate(&s_rec, Wg, Hg, s_hpx, side, gl, &s_hst);
        s_hst.mx = s_hst.my = -1;
        if (tagpu_hudlay_build(hart->lay, &s_hst, &s_hops, err, sizeof err)) {
            WIKIFRAMEREC pr;
            double gx, gy;
            int rebuild = 0;
            s_hudOn = 1;
            tagpu_wikiframe_game_point(&s_rec, &fit, fx, fy, s_hpx, &gx, &gy);
            /* a return glide leaves a control its press closed: it is resolved among the HUD's
               controls as drawn at that press, and the HUD is laid out again as drawn now */
            if (s_rec.cur.on && tagpu_wikiframe_pressed(&s_rec, &pr)) {
                tagpu_wikiframe_hudstate(&pr, Wg, Hg, s_hpx, side, gl, &s_pst);
                s_pst.mx = s_pst.my = -1;
                if (!tagpu_hudlay_build(hart->lay, &s_pst, &s_hops, err, sizeof err)) s_hudOn = 0;
                rebuild = 1;
            }
            if (s_rec.cur.on && s_hudOn) {
                /* the rest point is the map's centre, a players frame's its viewport's (frame.js
                   restOf); No is the question's, NaN while it is not drawn */
                const double rx = (fit.ox + (v->screen ? v->vp_w : v->w * WIKI_CELL) / 2.0 * fit.s - fx) / s_hpx;
                const double ry = (fit.oz + (v->screen ? v->vp_h : v->h * WIKI_CELL) / 2.0 * fit.s - fy) / s_hpx;
                const double nx = s_rec.question ? (s_dlg.no.x + s_dlg.no.w / 2.0 - fx) / s_hpx : NAN;
                const double ny = s_rec.question ? (s_dlg.no.y + s_dlg.no.h / 2.0 - fy) / s_hpx : NAN;
                /* a row's hover strip is resolved on the HUD with the pointer on its row: one
                   more build for each end that names one. With two rows the second is built
                   into s_hops itself; `from` reads s_vops, or -- where its row has no box or
                   its build failed, and hover_hud left it on s_hops -- that second HUD. Either
                   way it resolves alike: its key names its own row's strip, which only the HUD
                   with the pointer on that row lays out. The build below lays s_hops out again. */
                const HUDSTATE* base = rebuild ? &s_pst : &s_hst;
                const int fs = tagpu_wikiframe_hover_seat(s_rec.cur.from), ts = tagpu_wikiframe_hover_seat(s_rec.cur.to);
                const HUDOPS* from = fs >= 0 ? hover_hud(hart->lay, base, &s_hops, fs, &s_vops) : &s_hops;
                const HUDOPS* to = ts < 0 ? &s_hops : ts == fs ? from
                                 : fs < 0 ? hover_hud(hart->lay, base, &s_hops, ts, &s_vops)
                                 : hover_hud(hart->lay, base, &s_hops, ts, &s_hops);
                tagpu_wikiframe_point(&s_rec, from, to, s_hpx, gl->track_ends, rx, ry, nx, ny, gx, gy, &x, &y);
                rebuild |= fs >= 0 || ts >= 0;
                s_hst.mx = (float)x;
                s_hst.my = (float)y;
                sf->cursor_x = fx + x * s_hpx;
                sf->cursor_y = fy + y * s_hpx;
            } else if (s_rec.simcur && !w->try_it && gx == gx && gy == gy) {
                /* THE ONE CURSOR: a demo's simulation's own, its shape and animation at its world
                   point; Try it's follows the player's pointer (below) */
                s_hst.mx = (float)gx;
                s_hst.my = (float)gy;
                sf->cursor_x = fx + gx * s_hpx;
                sf->cursor_y = fy + gy * s_hpx;
                sf->cursor_shape = s_rec.sim.shape;
                sf->cursor_age = s_rec.sim.age;
            } else if (w->try_it && w->ptr_x >= s_cv[0] && w->ptr_x < s_cv[2] && w->ptr_y >= s_cv[1] && w->ptr_y < s_cv[3]) {
                s_hst.mx = (float)((w->ptr_x - s_hox) / (double)s_hpx);
                s_hst.my = (float)((w->ptr_y - s_hoy) / (double)s_hpx);
                /* THE ONE CURSOR in Try it: after a fork the simulation's follows the player's pointer
                   over the world and is the one drawn there, its shape and animation at the pointer
                   (wiki.js drawReplay). Whether the pointer is on the world is the game thread's one
                   answer (TAGPU_PK_WIKI.try_world), which also kept the view's ghost, so the two are
                   never decided apart; the player's own is hidden only in a frame this draws
                   (tagpu_wikistate_cursor) */
                if (s_rec.simcur && w->try_world == 1) {
                    sf->cursor_x = w->ptr_x - s_dlgX;
                    sf->cursor_y = w->ptr_y - s_dlgY;
                    sf->cursor_shape = s_rec.sim.shape;
                    sf->cursor_age = s_rec.sim.age;
                    simDrawn = 1;
                }
            }
            if (s_hudOn && (rebuild || s_hst.mx >= 0) && !tagpu_hudlay_build(hart->lay, &s_hst, &s_hops, err, sizeof err))
                s_hudOn = 0;
        }
        if (!s_hudOn) {
            InterlockedExchange(&s_refused, 1);
            tagpu_logf("wiki: the stage HUD's layout refused (%s) - the wiki is not drawn this session", err);
        }
    }
    /* THE GHOST GOES WITH THE CURSOR: try_world, which kept the view's ghost, is the game
       thread's answer through an earlier frame's map, while the cursor above is placed on this
       frame's canvas, so after a resize the two can differ for a frame. The ghost is drawn only
       in a frame that draws the simulation's cursor, so no frame shows it beside the player's
       arrow (s_view is this thread's copy; the stage and the 3D scene both read it after this). */
    if (w->try_it && w->try_world == 1 && !simDrawn) s_view.has_ghost = 0;
    {
        const double hud = elapsed_ms(&t0);
        QueryPerformanceCounter(&t0);
        sf->bar_w = (int16_t)bar_bind(side, Wg, Hg);
        s_costBar = fmax(s_costBar, elapsed_ms(&t0));
        s_costHud = fmax(s_costHud, hud);
        s_costFrames++;
    }
}

/* THE TOP RANGE OUT OF THE STAGE'S OPS, in place and in order (as tagpu_wikistate_image splits):
   Leave's question and the viewer's cursor, drawn after the stage HUD whatever the image. An op
   past WIKISTATE_TOPMAX is dropped, said once. */
static void top_split(void)
{
    int i, n = s_stage.n < WIKI_MAXOP ? s_stage.n : WIKI_MAXOP, keep = 0, cut = 0;
    s_ntop = 0;
    for (i = 0; i < n; i++) {
        if (s_stage.range[i] != WIKISTAGE_IN_TOP) {
            if (i == s_curAt && s_curList == 1) s_curAt = keep;
            s_stage.range[keep] = s_stage.range[i];
            s_stage.rtype[keep] = s_stage.rtype[i];
            s_stage.op[keep++] = s_stage.op[i];
        } else if (s_ntop < WIKISTATE_TOPMAX) {
            if (i == s_curAt && s_curList == 1) {
                s_curList = 3;
                s_curAt = s_ntop;
            }
            s_top[s_ntop++] = s_stage.op[i];
        } else {
            if (i == s_curAt && s_curList == 1) s_curList = 0;
            cut++;
        }
    }
    s_stage.n = keep;
    if (cut && !s_saidTop) {
        s_saidTop = 1;
        tagpu_logf("wiki: %d ops of the frame's question and cursor past %d were dropped (said once)", cut,
                   WIKISTATE_TOPMAX);
    }
}

/* THE RECORD'S STAGE IS DATA until bounded: every count held to its array, every string ended
   inside its own, so the build cannot read past the copy whatever the record held */
static void view_bound(WIKISTAGEVIEW* v)
{
    int i;
#define HOLD(n, max) do { if ((n) < 0) (n) = 0; if ((n) > (max)) (n) = (max); } while (0)
    HOLD(v->w, WIKISTAGE_MAP);
    HOLD(v->h, WIKISTAGE_MAP);
    v->frame = (uint8_t)(v->frame != 0);
    HOLD(v->nvent, WIKISTAGE_VENTS);
    HOLD(v->nunit, WIKISTAGE_UNITS);
    HOLD(v->nsite, WIKISTAGE_SITES);
    HOLD(v->nqueued, WIKISTAGE_QUEUED);
    HOLD(v->nline, WIKISTAGE_LINES);
    HOLD(v->ntype, WIKI_MAX_DEFS);
    if (v->npart > WIKISTAGE_PARTS) v->npart = WIKISTAGE_PARTS;
    /* the features and the sweep: the counts to their arrays; the build bounds each target, the
       hover and the kind it reads */
    HOLD(v->nfeat, WIKISTAGE_FEATS);
    HOLD(v->ngone, WIKISTAGE_FEATS);
    HOLD(v->sweep.ntarget, WIKISTAGE_FEATS);
    /* the sidebar: a source no layout answers to draws none (side_resolve); its rows, states and
       the unit under the cursor held to their arrays, the locked type to the types */
    if (v->has_side != 1 || v->layout_src >= WIKISTAGE_LAYOUT_N) v->has_side = 0;
    HOLD(v->side.h, WIKI_SIDE_ROWS);
    HOLD(v->side.nstate, WIKI_SIDE_GADGETS);
    if (v->side.index < -1 || v->side.index >= WIKI_SIDE_SIDES) v->side.index = -1;
    if (v->side.under < -1 || v->side.under >= v->nunit) v->side.under = -1;
    if (v->locked != WIKI_LOCK_RECLAIM && (v->locked < -1 || v->locked >= v->ntype)) v->locked = -1;
    /* what a replay adds: the eye inside the map (tagpu_wikistage_eye), the overlays and the
       pass's dots to their arrays; the build bounds each seat, age and block it reads */
    tagpu_wikistage_eye(v);
    if (v->ncur > WIKI_SEATS) v->ncur = WIKI_SEATS;
    if (v->nclick > WIKI_CLICKS) v->nclick = WIKI_CLICKS;
    v->mini = (uint8_t)(v->mini == 1);
    HOLD(v->ndot, WIKISTAGE_UNITS);
#undef HOLD
    for (i = 0; i < v->nunit; i++) v->unit[i].label[WIKISTAGE_LABEL - 1] = 0;
    for (i = 0; i < WIKI_MAX_DEFS; i++) v->type[i][WIKISTAGE_LABEL - 1] = 0;
    v->caption[WIKISTAGE_CAPTION - 1] = 0;
}

/* THE CASTING THE TEXT IS FILLED WITH, from the record's layout side: the published WIKISIDE's,
   read through tagpu_wikiside_get, whose interlocked read pairs with the loader's one publishing
   store, so the block is whole; it is immutable and never freed, so the pointer holds for the
   process. The game thread names a side only after it read WIKISIDE_READY, which is final; the
   side is data all the same, bounded against WIKI_SIDE_SIDES and the layout's sides, and any
   other value, or no published block, fills with each entry's own names. */
static const WIKICASTING* casting_of(int side)
{
    const WIKISIDE* s = NULL;
    if (side < 0 || side >= WIKI_SIDE_SIDES || tagpu_wikiside_get(&s) != WIKISIDE_READY || !s || side >= s->layout.nside)
        return NULL;
    return &s->casting[side];
}

/* the record into the layout's page state: the page's fields, the context its text is filled
   with, and the caption, the keys and the locked build the demo's view holds */
typedef char wikistate_scrolls_agree[TAGPU_WIKI_NSCROLL == WIKI_NSCROLL && TAGPU_WIKI_SCROLL_UNIT == WIKI_SCROLL_UNIT ? 1 : -1];

static void page_of(WIKIPAGE* st, const TAGPU_PK_WIKI* w, const WIKISTAGEVIEW* v)
{
    int i;
    st->open = w->open;
    st->entry = w->entry;
    st->demo = w->demo;
    memcpy(st->fold, w->fold, sizeof st->fold < sizeof w->fold ? sizeof st->fold : sizeof w->fold);
    for (i = 0; i < WIKI_NSCROLL; i++) st->scroll[i] = w->scroll[i];
    st->playing = w->playing;
    st->done = w->done;
    st->speed = w->speed == 2 ? 2 : 1;
    st->try_it = w->try_it;
    st->mod = w->mod;
    st->config = w->config <= 2 ? w->config : 0;
    st->about = w->about != 0;
    st->iface = w->iface == 1;
    st->casting = casting_of(w->cast_side);
    memcpy(st->held, w->held, sizeof st->held);
    st->held[sizeof st->held - 1] = 0;
    st->caption[0] = 0;
    st->keys = 0;
    st->sim_locked = v && (v->locked >= 0 || v->locked == WIKI_LOCK_RECLAIM);
    if (v) {
        if (v->has_caption) lstrcpynA(st->caption, v->caption, sizeof st->caption);
        for (i = 0; i < WIKI_NKEYS; i++)
            if (v->held[i]) st->keys |= 1u << i;
    }
}

/* THE MODS SCREEN, in the shell: the same layer, its page built from tagpu_modsui's. The world's packet has no part in it, and
   every list but the page stays empty. Its answers go where the wiki's do (s_fr), so the hit map is built as the wiki's. */
static void mods_present(const TAGPU_FRAME* f)
{
    static MODSPAGE s_mp;
    static MODSFRAME s_mf;
    static unsigned s_mpSeen;
    const WIKIART* art;
    char err[160];
    int vw = f->vp_w, vh = f->vp_h, i;
    const int r = tagpu_modsui_page(&s_mp, &s_mpSeen);
    if (r < 0) return;
    if (!(art = tagpu_wikiart_get()) || !art->mods) {
        tagpu_hudart_start();
        return;
    }
    if (art != s_art && !art_bind(art)) {
        InterlockedExchange(&s_refused, 1);
        tagpu_logf("wiki: the kit has no `toast` style for the stage - the wiki is not drawn this session");
        return;
    }
    if (vw > 0 && vh > 0) { s_ox = f->vp_x; s_oy = f->win_height - f->vp_y - vh; }
    else { vw = f->win_width; vh = f->win_height; s_ox = s_oy = 0; }
    if (vw <= 0 || vh <= 0 || s_oy < 0) return;
    s_mp.W = (float)vw;
    s_mp.H = (float)vh;
    if (!tagpu_modslay_build(art->mods, &s_faces, &s_mp, &s_ops, &s_mf, err, sizeof err)) {
        InterlockedExchange(&s_refused, 1);
        tagpu_logf("mods: the screen's layout refused (%s) - the wiki layer is not drawn this session", err);
        return;
    }
    if (s_ops.overflow && !s_saidOver) {
        s_saidOver = 1;
        tagpu_logf("mods: the screen's ops overflowed and some were dropped (said once)");
    }
    memset(&s_fr, 0, sizeof s_fr);
    for (i = 0; i < MODS_NSCROLL; i++) {
        s_fr.scroll[i] = s_mf.scroll[i];
        s_fr.scroll_max[i] = s_mf.scroll_max[i];
        s_fr.track[i] = s_mf.track[i];
        s_fr.thumb_y[i] = s_mf.thumb_y[i];
        s_fr.thumb_h[i] = s_mf.thumb_h[i];
    }
    memset(&s_page, 0, sizeof s_page);
    s_px = (float)vh / 720.0f;
    s_frame = f->frame_counter;
    s_open = 1;
    s_ptr = 1;
    s_tryPtr = 0;
    s_have = 1;
    s_mods = 1;
    s_modsGen = s_mp.gen;
}

/* THE MAIN MENU'S WIDGET (tagpu_perpetual.h), in the shell with the Mods screen closed: the same
   layer, its page the widget alone. THE COMPOSITE SAYS WHETHER THIS FRAME IS THE MAIN MENU'S:
   tagpu_gui_shell_menu is the word of the flip the UI layer draws this frame, published by
   tagpu_gui_present earlier in this same overlay draw, so the widget lies over the main menu's
   picture and over no other screen's, the intro's movie included. The pointer lights the button
   from where the sharp cursor is drawn, the last client point. */
static void menu_present(const TAGPU_FRAME* f)
{
    static PERPLAY s_pl;
    static const HUDLAY* s_plOf;        /* the kit s_pl is resolved against */
    static int s_plOk;
    static UI s_ui;                     /* the build's scratch, 26 KB */
    PERPPAGE st;
    const WIKIART* art;
    char err[160];
    int vw = f->vp_w, vh = f->vp_h, cx, cy;
    if (tagpu_modsui_is_open() || !tagpu_perpetual_page(&st) || !tagpu_gui_shell_menu(f->frame_counter)) return;
    if (!(art = tagpu_wikiart_get())) {
        tagpu_hudart_start();
        return;
    }
    if (art != s_art && !art_bind(art)) {
        InterlockedExchange(&s_refused, 1);
        tagpu_logf("wiki: the kit has no `toast` style for the stage - the wiki is not drawn this session");
        return;
    }
    if (art->draw.lay != s_plOf) {
        s_plOf = art->draw.lay;
        if (!(s_plOk = tagpu_perplay_load(&s_pl, s_plOf, err, sizeof err)))
            tagpu_logf("perpetual: the main menu's widget is not drawn - %s", err);
    }
    if (!s_plOk) return;
    if (vw > 0 && vh > 0) { s_ox = f->vp_x; s_oy = f->win_height - f->vp_y - vh; }
    else { vw = f->win_width; vh = f->win_height; s_ox = s_oy = 0; }
    if (vw <= 0 || vh <= 0 || s_oy < 0) return;
    st.W = (float)vw;
    st.H = (float)vh;
    st.mx = st.my = -1;
    if (mouse_last_client(&cx, &cy) && cx >= s_ox && cy >= s_oy) {
        st.mx = (float)(cx - s_ox);
        st.my = (float)(cy - s_oy);
    }
    tagpu_perplay_build(&s_pl, &s_faces, &st, &s_ui, &s_ops);
    memset(&s_fr, 0, sizeof s_fr);
    memset(&s_page, 0, sizeof s_page);
    s_px = (float)vh / 720.0f;
    s_frame = f->frame_counter;
    s_open = 0;
    s_ptr = 0;
    s_tryPtr = 0;
    s_have = 1;
    s_menu = 1;
}

static void present(const TAGPU_FRAME* f);

void tagpu_wikistate_present(const TAGPU_FRAME* f)
{
    const int meant = s_menu, drew = s_menuDrew;
    s_menu = s_menuDrew = 0;
    present(f);
    if (s_menuOut && (!s_menu || (meant && !drew))) {
        tagpu_perpetual_drawn(NULL);
        s_menuOut = 0;
    }
}

static void present(const TAGPU_FRAME* f)
{
    const struct TAGPU_PACKET* pk = f->packet;
    const TAGPU_PK_WIKI* w;
    const WIKISTAGEVIEW* sv;
    const WIKIFRAMEREC* rec;
    const WIKISIDE* side = NULL;
    WIKISTAGEFRAME sf;
    const WIKIART* art;
    const HUDSTATE* hs;
    char err[160], msg[sizeof w->msg];
    float u, hpx;
    int vw = f->vp_w, vh = f->vp_h, pw = 128, bh = 32, q8 = 256, hox, hoy;

    s_have = s_haveStage = s_viewOk = s_viewSide = s_split = s_nover = s_curList = 0;
    s_frameOn = s_hudOn = s_ntop = s_uvOn = 0;
    if (!s_qpf.QuadPart) QueryPerformanceFrequency(&s_qpf);
    s_mods = 0;
    if (s_refused) return;
    if (!pk || !pk->in_game) {
        mods_present(f);
        if (!s_have) menu_present(f);
        return;
    }
    if (!(w = tagpu_pk_wiki(pk))) return;
    /* THE ART LOADS ON ITS OWN THREAD (tagpu_hudart.c), started by whichever half asks first; the
       wiki draws from the first frame after it is published */
    if (!(art = tagpu_wikiart_get())) {
        tagpu_hudart_start();
        return;
    }
    if (art != s_art && !art_bind(art)) {
        InterlockedExchange(&s_refused, 1);
        tagpu_logf("wiki: the kit has no `toast` style for the stage - the wiki is not drawn this session");
        return;
    }
    if (vw > 0 && vh > 0) { s_ox = f->vp_x; s_oy = f->win_height - f->vp_y - vh; }
    else { vw = f->win_width; vh = f->win_height; s_ox = s_oy = 0; }
    if (f->game_width <= 0 || f->game_height <= 0 || vw <= 0 || vh <= 0 || s_oy < 0) return;

    /* THE WIKI UNIT is the screen's height / 720 device pixels, whatever the HUD scale (the
       mockup's --u); the button alone is placed in the top bar's own pixels, which the HUD scale
       sizes: the bar's height on screen (tagpu_hud_live, as tagpu_hudstate.c reads it) */
    u = (float)vh / 720.0f;
    tagpu_hud_live(&pw, &bh, &q8);
    s_repSerial = w->rep_serial;
    sv = tagpu_pk_wiki_stage(pk);
    if (sv && w->has_stage) {
        memcpy(&s_view, sv, sizeof s_view);
        view_bound(&s_view);
        sv = &s_view;
    } else
        sv = NULL;
    memset(&s_page, 0, sizeof s_page);
    s_page.W = (float)vw;
    s_page.H = (float)vh;
    s_page.bar = (float)bh * (float)vh / (float)f->game_height / u;
    /* the rewind button's slot is taken when the same frame's HUD draws its button: the live HUD,
       or the allies' ribbon with the idle rewind beside it */
    s_page.rewind = tagpu_hudstate_frame(f->frame_counter, &hs, &hpx, &hox, &hoy) && hud_draws_rewind(hs);
    page_of(&s_page, w, sv);
    tech_page(w, art);
    s_page.tech_note = tagpu_wikiview_note(f->frame_counter);
    if (!tagpu_wikilay_build(art->lay, art->data, &s_faces, &s_page, &s_ops, &s_fr, err, sizeof err)) {
        InterlockedExchange(&s_refused, 1);
        tagpu_logf("wiki: the page's layout refused (%s) - the wiki is not drawn this session", err);
        return;
    }
    if (s_ops.overflow && !s_saidOver) {
        s_saidOver = 1;
        tagpu_logf("wiki: the page's ops overflowed and some were dropped (said once)");
    }
    s_entry = w->entry;
    s_demo = w->demo;
    s_shot = w->shot;
    s_open = w->open;
    /* the stage HUD's cost, told when the window closes (lane watch reads it) */
    if (!w->open && s_costFrames) {
        tagpu_logf("wiki: the stage HUD cost the render thread at most %.3f ms in one frame (its two builds), "
                   "the bars at most %.3f ms, over %u frames", s_costHud, s_costBar, s_costFrames);
        s_costHud = s_costBar = 0;
        s_costFrames = 0;
    }
    s_ptr = w->ptr_x >= 0 && w->ptr_y >= 0;
    /* EXACTLY ONE CURSOR IN TRY IT YOURSELF (wiki.js draw): the stage draws the simulation's
       cursor only while the record's pointer lies inside the stage's canvas as this frame places
       it, the client pixels of the stage's hit rect (tagpu_wikistate_drawn), and the player's is
       hidden only in a frame whose HUD pass drew the stage's (tagpu_wikistate_cursor). Every fact
       is of this one frame, so none shows both cursors or neither. A demo draws its scripted
       cursor wherever the pointer is. */
    s_tryPtr = 0;
    if (w->open && s_fr.stage.w > 0 && s_fr.stage.h > 0) {
        double cx, cy, cw, ch;
        tagpu_wikistage_canvas(s_fr.stage, u, &cx, &cy, &cw, &ch);
        cx += s_ox;
        cy += s_oy;
        s_viewOk = sv && sv->w > 0 && sv->h > 0;
        s_viewSide = s_viewOk && sv->has_side ? sv->side.h : 0;
        s_tryPtr = w->try_it && s_viewOk && s_ptr && w->ptr_x >= cx && w->ptr_x < cx + cw &&
                   w->ptr_y >= cy && w->ptr_y < cy + ch;
        /* THE STAGE, inside the bezel the page placed, from the record's view or its message */
        memcpy(msg, w->msg, sizeof msg);
        msg[sizeof msg - 1] = 0;
        sprites_bind();
        s_sart.side_layout = side_resolve(sv, art, &side);
        side_bind(sv, art, side);
        /* A GAME FRAME'S RECORD, carried exactly with the stage: copied, then bounded before any
           read, against the published side's layout and badge frames, or the whitebox's */
        if (sv && sv->frame && (rec = tagpu_pk_wiki_frame(pk)) != NULL && rec->on) {
            memcpy(&s_rec, rec, sizeof s_rec);
            tagpu_wikiframe_bound(&s_rec, side ? side->layout.nside : WIKI_SIDE_SIDES, side ? side->nlogo : WIKI_LOGOS);
            s_frameOn = 1;
            frame_hud(sv, side, u, w, &sf);
        }
        if (s_tentry) tech_stage(w, u);
        else {
            tagpu_wikistage_build(sv, msg[0] ? msg : NULL, s_fr.stage, u, !w->try_it || s_tryPtr, s_frameOn ? &sf : NULL,
                                  &s_sart, &s_stage);
            cells_bind(sv);
        }
        s_haveStage = 1;
        s_stageRect = s_fr.stage;
        if (s_stage.cursor >= 0 && s_stage.cursor < s_stage.n && s_stage.cursor < WIKI_MAXOP) {
            s_curList = 1;
            s_curAt = s_stage.cursor;
        }
        top_split();
    }
    s_px = u;
    /* THE UNIT VIEW'S RECT, in the device pixels its ground's op is drawn on (the hit map's edges),
       for the 3D picture tagpu_vk_wikiview.c composites there, scissored to the panel's clip */
    s_uvOn = 0;
    if (w->open && s_fr.uview.w > 0 && s_fr.uview.h > 0 && s_fr.uview_clip.w > 0 && s_fr.uview_clip.h > 0 &&
        s_fr.uview_cut >= 0 && s_fr.uview_cut <= s_ops.n) {
        const HUDRECT* r = &s_fr.uview;
        const HUDRECT* c = &s_fr.uview_clip;
        s_uv[0] = dev(s_ox, tagpu_hud_snap(r->x * u));
        s_uv[1] = dev(s_oy, tagpu_hud_snap(r->y * u));
        s_uv[2] = dev(s_ox, tagpu_hud_edge(r->x, r->w, u));
        s_uv[3] = dev(s_oy, tagpu_hud_edge(r->y, r->h, u));
        s_uvClip[0] = dev(s_ox, tagpu_hud_snap(c->x * u));
        s_uvClip[1] = dev(s_oy, tagpu_hud_snap(c->y * u));
        s_uvClip[2] = dev(s_ox, tagpu_hud_edge(c->x, c->w, u));
        s_uvClip[3] = dev(s_oy, tagpu_hud_edge(c->y, c->h, u));
        s_uvCut = s_fr.uview_cut;
        s_uvOn = s_uv[2] > s_uv[0] && s_uv[3] > s_uv[1];
    }
    s_frame = f->frame_counter;
    s_have = 1;
}

int tagpu_wikistate_uview(unsigned frame, int r[4], int clip[4])
{
    int k;
    if (!s_have || s_frame != frame || !s_uvOn) return 0;
    for (k = 0; k < 4; k++) { r[k] = s_uv[k]; clip[k] = s_uvClip[k]; }
    return 1;
}

static HUDOPLIST stage_list(void)
{
    HUDOPLIST l;
    memset(&l, 0, sizeof l);
    l.op = s_stage.op;
    l.n = s_stage.n < WIKI_MAXOP ? s_stage.n : WIKI_MAXOP;
    l.run = s_stage.run;
    l.nrun = s_stage.nrun < WIKI_MAXRUN ? s_stage.nrun : WIKI_MAXRUN;
    l.text = s_stage.text;
    l.ntext = s_stage.ntext < WIKI_TEXTMAX ? s_stage.ntext : WIKI_TEXTMAX;
    /* the whitebox sidebar's greyed buttons, one group each: without them the draw skips their ops */
    l.grp = s_stage.grp;
    l.ngrp = s_stage.ngrp < WIKI_MAXGRP ? s_stage.ngrp : WIKI_MAXGRP;
    /* the tech tree's pictures, on the sheet this thread made for the tree it drew */
    if (s_tentry && s_tcur) { l.pic = s_tuv; l.npic = s_tnuv; }
    return l;
}

int tagpu_wikistate_scene(unsigned frame, const WIKISTAGEVIEW** v, int* entry, int* demo, uint32_t* shot,
                          HUDRECT* stage, float* px, int* ox, int* oy)
{
    if (!s_have || s_frame != frame || !s_viewOk) return 0;
    *v = &s_view;
    *entry = s_entry;
    *demo = s_demo;
    *shot = s_shot;
    *stage = s_stageRect;
    *px = s_px;
    *ox = s_ox;
    *oy = s_oy;
    return 1;
}

/* THE SPLIT IS IN PLACE, ONCE: the ops kept under the image close up at the front of the stage's
   own array, in their order (an op only ever moves to an index at or before its own, so each is
   read before anything is written over it), and those over it are copied out in theirs. The
   runs and the text stay where they are, and every op still names its own. */
void tagpu_wikistate_image(unsigned frame, int image, int ground, const uint32_t* resolved)
{
    int i, n, under = 0;
    if (!s_have || s_frame != frame || !s_haveStage || s_split) return;
    s_split = 1;
    if (!image) return;
    n = s_stage.n < WIKI_MAXOP ? s_stage.n : WIKI_MAXOP;
    for (i = 0; i < n; i++) {
        const int k = tagpu_wikistage_keep(&s_stage, i, 1, ground, resolved);
        if (i == s_curAt && s_curList) {
            s_curList = k;
            s_curAt = k == 1 ? under : s_nover;
        }
        if (k == 1) s_stage.op[under++] = s_stage.op[i];
        else if (k == 2) s_over[s_nover++] = s_stage.op[i];
    }
    s_stage.n = under;
}

void tagpu_wikistate_refuse(const char* why)
{
    if (InterlockedExchange(&s_refused, 1) == 0)
        tagpu_logf("wiki: %s - the wiki is not drawn this session", why);
}

int tagpu_wikistate_refused(void)
{
    return InterlockedCompareExchange(&s_refused, 0, 0) != 0;
}

int tagpu_wikistate_frame(unsigned frame, WIKILISTS* out)
{
    memset(out, 0, sizeof *out);
    if (!s_have || s_frame != frame) return 0;
    out->page = tagpu_huddraw_list(&s_ops);
    out->page_cut = s_uvOn ? s_uvCut : out->page.n;
    /* the unit's panel draws the tree's pictures, from the same sheet as the stage */
    if (s_tentry && s_tcur) { out->page.pic = s_tuv; out->page.npic = s_tnuv; }
    out->stage.watch = out->over.watch = out->top.watch = -1;
    if (s_haveStage) {
        out->stage = stage_list();
        out->stage.watch = s_curList == 1 ? s_curAt : -1;
        /* the tech tree's ops, split off the stage's while they stand where they were drawn: no
           split by the 3D image moved them (the tree's entry has none) */
        if (s_tentry && s_tsh.tree0 >= 0 && s_tsh.tree0 < out->stage.n) {
            if (s_tshN == out->stage.n && !s_nover && !s_ntop) {
                out->tree = out->stage;
                out->tree.op = out->stage.op + s_tsh.tree0;
                out->tree.n = out->stage.n - s_tsh.tree0;
                out->tree.watch = -1;
                out->tree_dx = s_tsh.dx;
                out->tree_dy = s_tsh.dy;
                out->tree_gen = s_treeGen;
            } else if (!s_tsaidSplit) {
                s_tsaidSplit = 1;
                tagpu_logf("wiki: the tech tree's ops were moved after they were drawn - the tree is not drawn (said once)");
            }
            out->stage.n = s_tsh.tree0;
        }
        if (s_nover) {
            out->over = out->stage;
            out->over.op = s_over;
            out->over.n = s_nover;
            out->over.watch = s_curList == 2 ? s_curAt : -1;
        }
        if (s_ntop) {
            out->top = out->stage;
            out->top.op = s_top;
            out->top.n = s_ntop;
            out->top.watch = s_curList == 3 ? s_curAt : -1;
        }
    }
    out->hud = s_hudOn ? &s_hops : NULL;
    out->px = s_px;
    out->ox = s_ox;
    out->oy = s_oy;
    out->hpx = s_hpx;
    out->hox = s_hox;
    out->hoy = s_hoy;
    out->open = s_open;
    return 1;
}

/* a hit edge: the device pixel the draw puts the same edge on, from the screen's corner at `o` */
static int16_t dev(int o, double snapped)
{
    double r = o + snapped;
    return (int16_t)(r < -32768.0 ? -32768 : r > 32767.0 ? 32767 : r);
}

/* the hit map's room: every page control, every stage HUD control and the question's four */
_Static_assert(WIKI_MAXHOT == 448 && HUD_MAXHOT == 128, "TAGPU_CMD_WIKIHITS counts the page's and the HUD's controls");
_Static_assert(TAGPU_CMD_WIKIHITS == WIKI_MAXHOT + HUD_MAXHOT + 4, "the hit map holds every control drawn");

/* one hit, in device pixels on the attachment; 0 when the map is full */
static int hit_add(int16_t x0, int16_t y0, int16_t x1, int16_t y1, const char* key, int src, int* cut)
{
    TAGPU_CMD_WIKIHIT* t;
    if (s_map.n >= TAGPU_CMD_WIKIHITS) { (*cut)++; return 0; }
    t = &s_map.hit[s_map.n++];
    t->x0 = x0; t->y0 = y0; t->x1 = x1; t->y1 = y1;
    t->src = (uint8_t)src;
    lstrcpynA(t->key, key, sizeof t->key);
    return 1;
}

/* the page's controls of its top layer (`top` 1: About) or of its base layer, last first */
static void page_hits(int top, int* cut)
{
    int i;
    for (i = s_ops.n - 1; i >= 0; i--) {
        const HUDOP* p = &s_ops.op[i];
        if (p->kind != HOP_HOT || ((p->flags & HOPF_TOP) != 0) != top) continue;
        hit_add(dev(s_ox, tagpu_hud_snap(p->r.x * s_px)), dev(s_oy, tagpu_hud_snap(p->r.y * s_px)),
                dev(s_ox, tagpu_hud_edge(p->r.x, p->r.w, s_px)), dev(s_oy, tagpu_hud_edge(p->r.y, p->r.h, s_px)),
                s_ops.text + p->run, WIKIHIT_PAGE, cut);
    }
}

void tagpu_wikistate_drawn(int drew, int cursor, unsigned tree_sent, int tree_dev)
{
    int i, top, cut = 0;
    memset(&s_map, 0, offsetof(TAGPU_CMD_WIKI, hit));
    s_map.n = 0;
    s_drew = s_stageCursor = 0;
    if (!drew || !s_have) return;
    s_stageCursor = cursor;
    /* THE HIT ORDER, topmost first, because what is drawn over a thing takes its click: the page's
       top layer (About lies over the stage); Leave's question while it is open, its
       frame round it counting as No; the stage HUD's controls, its top layer then its base, each
       box cut to the stage's canvas; then the page's base layer, under all of them. Within each,
       the build paints in order, so the last control painted is on top. */
    page_hits(1, &cut);
    if (s_frameOn && s_hudOn && s_rec.question) {
        static const char* const KEY[4] = { "yes", "no", "dialog", "outside" };
        const WIKIFRAMEBOX* b[4] = { &s_dlg.yes, &s_dlg.no, &s_dlg.panel, &s_dlg.frame };
        for (i = 0; i < 4; i++)
            hit_add(dev(s_dlgX, b[i]->x), dev(s_dlgY, b[i]->y), dev(s_dlgX, b[i]->x + b[i]->w), dev(s_dlgY, b[i]->y + b[i]->h),
                    KEY[i], WIKIHIT_DIALOG, &cut);
    }
    if (s_frameOn && s_hudOn)
        for (top = 1; top >= 0; top--)
            for (i = s_hops.n - 1; i >= 0; i--) {
                const HUDOP* p = &s_hops.op[i];
                int x0, y0, x1, y1;
                if (p->kind != HOP_HOT || ((p->flags & HOPF_TOP) != 0) != top) continue;
                x0 = dev(s_hox, tagpu_hud_snap(p->r.x * s_hpx));
                y0 = dev(s_hoy, tagpu_hud_snap(p->r.y * s_hpx));
                x1 = dev(s_hox, tagpu_hud_edge(p->r.x, p->r.w, s_hpx));
                y1 = dev(s_hoy, tagpu_hud_edge(p->r.y, p->r.h, s_hpx));
                if (x0 < s_cv[0]) x0 = s_cv[0];
                if (y0 < s_cv[1]) y0 = s_cv[1];
                if (x1 > s_cv[2]) x1 = s_cv[2];
                if (y1 > s_cv[3]) y1 = s_cv[3];
                if (x1 <= x0 || y1 <= y0) continue;
                hit_add((int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1, s_hops.text + p->run, WIKIHIT_HUD, &cut);
            }
    page_hits(0, &cut);
    if (cut && !s_mapCut) {
        s_mapCut = 1;
        tagpu_logf("wiki: %d controls past the hit map's %u are not clickable (said once)", cut,
                   TAGPU_CMD_WIKIHITS);
    }
    /* the scrolls and the scrollbars as this frame drew them, which every scroll the game thread
       makes is held to */
    s_map.u = s_px;
    for (i = 0; i < WIKI_NSCROLL; i++) {
        const HUDRECT* r = &s_fr.track[i];
        TAGPU_CMD_WIKIBAR* b = &s_map.bar[i];
        s_map.scroll[i] = s_fr.scroll[i];
        s_map.scroll_max[i] = s_fr.scroll_max[i];
        if (r->h <= 0) continue;
        b->x0 = dev(s_ox, tagpu_hud_snap(r->x * s_px));
        b->y0 = dev(s_oy, tagpu_hud_snap(r->y * s_px));
        b->x1 = dev(s_ox, tagpu_hud_edge(r->x, r->w, s_px));
        b->y1 = dev(s_oy, tagpu_hud_edge(r->y, r->h, s_px));
        b->thumb_y = dev(s_oy, tagpu_hud_snap(s_fr.thumb_y[i] * s_px));
        b->thumb_h = dev(0, tagpu_hud_snap(s_fr.thumb_h[i] * s_px));
        /* the scroll a pixel of thumb travel is worth: the limit over the travel, Chrome's ratio */
        if ((r->h - s_fr.thumb_h[i]) * s_px > 0.5f)
            b->per_px = s_fr.scroll_max[i] / ((r->h - s_fr.thumb_h[i]) * s_px);
    }
    s_map.drawn = 1;
    s_map.open = (uint8_t)s_open;
    s_map.entry = (int16_t)s_page.entry;
    s_map.view = (uint8_t)(s_haveStage && s_viewOk);
    s_map.side_h = (int16_t)s_viewSide;
    /* the tech tree as drawn: the camera, the zoom's floor and the canvas a pointer is read on */
    if (s_haveStage && s_tentry && s_tcur) {
        s_map.tech = 1;
        s_map.tech_side = (int8_t)s_tcur->side;
        s_map.tech_cam[0] = (float)s_tcam.z;
        s_map.tech_cam[1] = (float)s_tcam.x;
        s_map.tech_cam[2] = (float)s_tcam.y;
        s_map.tech_lo = s_tlo;
        memcpy(s_map.tech_cv, s_tcv, sizeof s_map.tech_cv);
        s_map.tech_sent = tree_sent;
        s_map.tech_dsel = (int16_t)s_tkey.sel;
        s_map.tech_dev = (uint8_t)(tree_dev != 0);
    }
    /* a game frame: its world takes a click only on a live frame in Try it, through the frame's fit
       (tagpu_wiki.c live_world), and the stage HUD's playhead run as drawn turns a pointer into a
       tick (TAGPU_CMD_WIKI hud_x0) */
    s_map.frame = (uint8_t)(s_haveStage && s_viewOk && s_view.frame);
    /* the frame's image and its clip, by the function and from the view, stage and unit the world
       composite takes them with (tagpu_wikistate_scene, tagpu_wikiworld.c) */
    if (s_map.frame) {
        int r[4], clip[4];
        tagpu_wikistage_image(&s_view, s_stageRect, s_px, r, clip);
        for (i = 0; i < 4; i++) {
            s_map.img[i] = dev(i & 1 ? s_oy : s_ox, r[i]);
            s_map.clip[i] = dev(i & 1 ? s_oy : s_ox, clip[i]);
        }
    }
    if (s_frameOn && s_hudOn && s_hops.track_x1 > s_hops.track_x0) {
        s_map.hud_x0 = dev(s_hox, tagpu_hud_snap(s_hops.track_x0 * s_hpx));
        s_map.hud_x1 = dev(s_hox, tagpu_hud_snap(s_hops.track_x1 * s_hpx));
        s_map.hud_end = s_rec.end;
        /* a live strip's run stands for [first, max(G, first)], the bounded record's; the game
           thread reads it with the run and the serial below, all of this one frame */
        if (s_rec.live) {
            s_map.hud_first = s_rec.first;
            s_map.hud_G = s_rec.G > s_rec.first ? s_rec.G : s_rec.first;
        }
    }
    /* the lanes this frame's stage HUD drew, from the bounded record its HUD state was built from
       (tagpu_wikiframe_hudstate lists the same forks in the same order as lane:<k>), so a lane's
       control names the fork the player saw on it */
    if (s_frameOn && s_hudOn) s_map.nlane = (uint8_t)tagpu_wikiframe_lanes(&s_rec, s_map.lane_id);
    /* the replay this map's HUD, run, end and lanes are of: the serial of the packet they were
       drawn from */
    s_map.rep_serial = s_repSerial;
    if (s_mods) {
        s_map.rep_serial = s_modsGen;   /* for the screen, the generation of the page this map was drawn from */
        tagpu_modsui_drawn(&s_map);
    }
    s_drew = 1;
}

int tagpu_wikistate_menu(unsigned frame)
{
    return s_have && s_menu && s_frame == frame;
}

void tagpu_wikistate_menu_drawn(unsigned frame)
{
    if (!tagpu_wikistate_menu(frame) || !s_drew) return;
    tagpu_perpetual_drawn(&s_map);
    s_menuOut = s_menuDrew = 1;
}

void tagpu_wikistate_absent(void)
{
    s_menu = s_menuDrew = 0;
    if (s_menuOut) {
        tagpu_perpetual_drawn(NULL);
        s_menuOut = 0;
    }
}

int tagpu_wikistate_cursor(unsigned frame)
{
    return s_have && s_frame == frame && s_drew && (!s_open || (s_ptr && !(s_tryPtr && s_stageCursor)));
}

void tagpu_wikistate_cmd(TAGPU_CMD_WIKI* out)
{
    *out = s_map;
    memset(&s_map, 0, offsetof(TAGPU_CMD_WIKI, hit));
}
