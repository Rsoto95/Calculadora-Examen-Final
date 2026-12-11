/* arc_read.h - read one file of the game's data.arc by its archive path, from host code (2026-12-04, the hall screen's
 * pictures: fighter portraits, stage images). Read-only; the archive is opened as a plain file (SSBU_ROMFS or ..\romfs),
 * its file table parsed once, the file's zstd frame decoded with THE GAME'S OWN decoder (as nvn_vk_store.c does).
 * Thread safe (one call at a time inside). Contains no game content. */
#ifndef ARC_READ_H
#define ARC_READ_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* 1 = *out holds the file (malloc'd, free() it), *n its size; 0 = not in the archive / unreadable (reason in the log once) */
int arc_read(const char *path, uint8_t **out, size_t *n);
int arc_has(const char *path);                  /* 1 = the archive has that path */
/* (2026-12-11, report only) a background thread logs "[integrity] data.arc: ...": the file's size and an FNV-1a 64 of its
 * header and compressed file table. A data.arc a mod tool repacked (files replaced inside it) gets other offsets and
 * sizes in that table, so a fingerprint unlike every other player's of the same game version = a modified data.arc.
 * Nothing is refused or sent: the line reaches the server with the uploaded log. Once per run. */
void arc_fingerprint_start(void);
#ifdef __cplusplus
}
#endif
#endif
