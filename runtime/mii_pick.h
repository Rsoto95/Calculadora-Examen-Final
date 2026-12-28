/* The player's Mii Fighters for the matches that do not come from the game's own character select (the Ranked Room, the
 * tournaments): mii_pick.c. No game content in this file. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MII_PICK_H
#define MII_PICK_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* What makes a Mii Fighter, as the panel state holds it at + 0xb0 .. + 0x137 (read in the record builder 0x7101788260, 13.0.4):
 * + 0 name (UTF-16, 11), + 0x18 outfit (0x13 << 56 | hash40), + 0x20 headgear (0x5a << 56 | hash40), + 0x28 outfit variant,
 * + 0x29 voice, + 0x2a..0x2d the four specials (0..2), + 0x30 the face (nn::mii::CharInfo, 0x58 bytes). */
#define MII_BLOCK 0x88
#define MII_BLOCK_OUTFIT 0x18
#define MII_BLOCK_HEADGEAR 0x20
#define MII_BLOCK_SPECIALS 0x2a
#define MII_BLOCK_FACE 0x30
enum { MII_BRAWLER = 0, MII_SWORD = 1, MII_GUNNER = 2, MII_KINDS = 3 };
#define MII_LIST_MAX 96
typedef struct { int file; char name[40]; uint8_t sp[4]; } MiiSaved;       /* file: mii_<file>.bin; sp: the specials it was made with */

int mii_kind_of_id(const char *internal);               /* "miifighter" / "miiswordsman" / "miigunner" -> kind, -1 no Mii */
int mii_kind_of_chara(uint64_t ui_chara);               /* a ui_chara value -> kind, -1 no Mii */
int mii_list(int kind, MiiSaved *out, int max);         /* the save's Miis of that kind (the basic one first); reads the files */
void mii_choice_get(int kind, int *file, uint8_t sp[4]);        /* the Mii used in the rooms (remembered; the basic 1111 at first) */
void mii_choice_set(int kind, int file, const uint8_t sp[4]);
int mii_choice_block(int kind, uint8_t out[MII_BLOCK]);         /* that Mii, ready for the match */
void mii_block_clean(uint8_t b[MII_BLOCK]);             /* a block from a file or from the network: only values the game can hold */
#ifdef __cplusplus
}
#endif
#endif
