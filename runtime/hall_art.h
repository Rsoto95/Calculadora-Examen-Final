/* hall_art.h - the hall screen's pictures from the player's own game files (2026-12-04): fighter portraits and stage
 * pictures, read from data.arc (arc_read.c) and decoded (bntx.c) on a thread of their own, handed to the menu's renderer
 * (menu_image_take) and drawn with ImGui's AddImage by texture id. Nothing is shipped: without data.arc there are no
 * pictures and the screen draws its plain tiles. SSBU_HALL_ART=0: off. */
#ifndef HALL_ART_H
#define HALL_ART_H
#ifdef __cplusplus
extern "C" {
#endif
enum {
    ART_WIDE = 0,       /* fighter, the wide banner (chara_6: 512x256, face and shoulders): seats */
    ART_SQUARE = 1,     /* fighter, the slanted square (chara_4: 162x162): the fighter grid, the line */
    ART_STAGE = 2,      /* stage picture (stage_2: 512x256) */
    ART_OURS = 3,       /* (2026-12-08) a picture of ours beside the exe: <id>.rgba ("RGBA", u32 width, u32 height, the pixels;
                         * media/, copied there by setup.py / run.py): the owner's logo (sotosmash_logo) */
    ART_SKIN = 4,       /* (2026-12-10, shop) a skin's picture: <exe folder>\skins\thumbs\<id>.jpg (net_shop.inc; Windows' WIC decodes it;
                         * ask only once the file is there: net_skin_thumb) */
    ART_STOCK = 5,      /* (2026-12-15, owner: "nobody knows which fighter someone uses") a fighter's stock icon (chara_2):
                         * beside its name on the room's map */
    ART_KINDS
};
/* the texture id to draw (>= 2) once the picture is uploaded; 0 = not yet (asked for now) or none. Render thread. */
int hall_art(int kind, const char *id, int *w, int *h);
void hall_art_prefetch(int kind, const char *const *ids, int n);     /* ask for many at once (first open of the screen) */
int hall_art_take(int *tex, unsigned char **rgba, int *w, int *h);   /* menu_image_take's source */
unsigned char *hall_art_decode_file(const char *path, int *w, int *h);      /* (2026-12-22) a picture file -> RGBA (free() it); NULL: not read */
int hall_art_nearest(int tex);      /* (2026-12-14) 1: that texture is one of ours named hall_* (the Ranked Room's map: pixel art, drawn NEAREST) */
#ifdef __cplusplus
}
#endif
#endif
