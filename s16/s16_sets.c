/*
 * The ROM sets, from MAME's sega/segas16b.cpp. The files are found by size
 * and CRC32 (romload.c), so their names are only for messages.
 *
 * Golden Axe: MAME's goldnaxe (set 6, US, 8751 317-123A, ROM board
 * 171-5797) and goldnaxe2 (set 2, US, 8751 317-0112, 171-5704). The FD1094
 * sets are not offered.
 *
 * Aurail: MAME's aurail (set 3, US, unprotected, 171-5704).
 *
 * A file that versions share is listed once, for all of them: the loader
 * matches by CRC and would otherwise find the same file twice. MAME's merged
 * zips hold every version (the clones in subfolders); a split or non-merged
 * set holds one.
 *
 * The DIP switches start at MAME's defaults. A menu offers the coinage and
 * the game's own switches but the cabinet (the flipped picture is not
 * emulated) and the unused ones.
 */
#include "s16.h"
#include "fd1089.h"

#define N(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))

#define V0 0x001
#define V1 0x002
#define V2 0x004

/* Generated from MAME's ROM_START blocks: ROM_LOAD16_BYTE files go to the
 * even or odd region at half their offset (MAME's ROM_CONTINUE: the second
 * half of the file at `cont`). */
static const s16_romfile_t files_goldnaxe[] = {
    {"epr-12385.ic19", 0xb8a4e7e0, 0x20000, S16_R_TILES, 0x00000, 0x00000, 0},
    {"epr-12386.ic20", 0x25d7d779, 0x20000, S16_R_TILES, 0x20000, 0x00000, 0},
    {"epr-12387.ic21", 0xc7fcadf3, 0x20000, S16_R_TILES, 0x40000, 0x00000, 0},
    {"mpr-12378.ic9", 0x119e5a82, 0x40000, S16_R_SPRITES_ODD, 0x00000, 0x80000, 0},
    {"mpr-12379.ic12", 0x1a0e8c57, 0x40000, S16_R_SPRITES_EVEN, 0x00000, 0x80000, 0},
    {"mpr-12380.ic10", 0xbb2c0853, 0x40000, S16_R_SPRITES_ODD, 0x20000, 0xa0000, 0},
    {"mpr-12381.ic13", 0x81ba6ecc, 0x40000, S16_R_SPRITES_EVEN, 0x20000, 0xa0000, 0},
    {"mpr-12382.ic11", 0x81601c6f, 0x40000, S16_R_SPRITES_ODD, 0x40000, 0xc0000, 0},
    {"mpr-12383.ic14", 0x5dbacf7a, 0x40000, S16_R_SPRITES_EVEN, 0x40000, 0xc0000, 0},
    {"epr-12390.ic8", 0x399fc5f5, 0x8000, S16_R_SOUND, 0x00000, 0x00000, 0},
    {"mpr-12384.ic6", 0x6218d8e7, 0x20000, S16_R_SOUND, 0x10000, 0x00000, 0},
    {"epr-12545.ic2", 0xa97c4e4d, 0x40000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V0},
    {"epr-12544.ic1", 0x5e38f668, 0x40000, S16_R_MAIN_ODD, 0x00000, 0x00000, V0},
    {"317-0123a.c2", 0xcf19e7d4, 0x1000, S16_R_MCU, 0x00000, 0x00000, V0},
    {"epr-12523.a7", 0x8e6128d7, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V1},
    {"epr-12522.a5", 0xb6c35160, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, V1},
    {"epr-12521.a8", 0x5001d713, 0x20000, S16_R_MAIN_EVEN, 0x20000, 0x00000, V1},
    {"epr-12519.a6", 0x4438ca8e, 0x20000, S16_R_MAIN_ODD, 0x20000, 0x00000, V1},
    {"317-0112.c2", 0xbda31044, 0x1000, S16_R_MCU, 0x00000, 0x00000, V1},
}; /* 19 files */
static const s16_romfile_t files_aurail[] = {
    {"epr-13577.a7", 0x6701b686, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, 0},
    {"epr-13576.a5", 0x1e428d94, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, 0},
    {"epr-13447.a8", 0x70a52167, 0x20000, S16_R_MAIN_EVEN, 0x20000, 0x00000, 0},
    {"epr-13445.a6", 0x28dfc3dd, 0x20000, S16_R_MAIN_ODD, 0x20000, 0x00000, 0},
    {"mpr-13450.a14", 0x0fc4a7a8, 0x20000, S16_R_TILES, 0x00000, 0x00000, 0},
    {"mpr-13465.b14", 0xe08135e0, 0x20000, S16_R_TILES, 0x20000, 0x00000, 0},
    {"mpr-13451.a15", 0x1c49852f, 0x20000, S16_R_TILES, 0x40000, 0x00000, 0},
    {"mpr-13466.b15", 0xe14c6684, 0x20000, S16_R_TILES, 0x60000, 0x00000, 0},
    {"mpr-13452.a16", 0x047bde5e, 0x20000, S16_R_TILES, 0x80000, 0x00000, 0},
    {"mpr-13467.b16", 0x6309fec4, 0x20000, S16_R_TILES, 0xa0000, 0x00000, 0},
    {"mpr-13453.b1", 0x5fa0a9f8, 0x20000, S16_R_SPRITES_ODD, 0x00000, 0x00000, 0},
    {"mpr-13457.b5", 0x0d1b54da, 0x20000, S16_R_SPRITES_EVEN, 0x00000, 0x00000, 0},
    {"mpr-13454.b2", 0x5f6b33b1, 0x20000, S16_R_SPRITES_ODD, 0x20000, 0x00000, 0},
    {"mpr-13458.b6", 0xbad340c3, 0x20000, S16_R_SPRITES_EVEN, 0x20000, 0x00000, 0},
    {"mpr-13455.b3", 0x4e80520b, 0x20000, S16_R_SPRITES_ODD, 0x40000, 0x00000, 0},
    {"mpr-13459.b7", 0x7e9165ac, 0x20000, S16_R_SPRITES_EVEN, 0x40000, 0x00000, 0},
    {"mpr-13456.b4", 0x5733c428, 0x20000, S16_R_SPRITES_ODD, 0x60000, 0x00000, 0},
    {"mpr-13460.b8", 0x66b8f9b3, 0x20000, S16_R_SPRITES_EVEN, 0x60000, 0x00000, 0},
    {"mpr-13440.a1", 0x4f370b2b, 0x20000, S16_R_SPRITES_ODD, 0x80000, 0x00000, 0},
    {"mpr-13461.b10", 0xf76014bf, 0x20000, S16_R_SPRITES_EVEN, 0x80000, 0x00000, 0},
    {"mpr-13441.a2", 0x37cf9cb4, 0x20000, S16_R_SPRITES_ODD, 0xa0000, 0x00000, 0},
    {"mpr-13462.b11", 0x1061e7da, 0x20000, S16_R_SPRITES_EVEN, 0xa0000, 0x00000, 0},
    {"mpr-13442.a3", 0x049698ef, 0x20000, S16_R_SPRITES_ODD, 0xc0000, 0x00000, 0},
    {"mpr-13463.b12", 0x7dbcfbf1, 0x20000, S16_R_SPRITES_EVEN, 0xc0000, 0x00000, 0},
    {"mpr-13443.a4", 0x77a8989e, 0x20000, S16_R_SPRITES_ODD, 0xe0000, 0x00000, 0},
    {"mpr-13464.b13", 0x551df422, 0x20000, S16_R_SPRITES_EVEN, 0xe0000, 0x00000, 0},
    {"epr-13448.a10", 0xb5183fb9, 0x8000, S16_R_SOUND, 0x00000, 0x00000, 0},
    {"mpr-13449.a11", 0xd3d9aaf9, 0x20000, S16_R_SOUND, 0x10000, 0x00000, 0},
}; /* 28 files */

static const s16_romfile_t files_altbeast[] = {
    {"epr-11671.a10", 0x2b71343b, 0x8000, S16_R_SOUND, 0x00000, 0x00000, 0},
    {"opr-11672.a11", 0xbbd7f460, 0x20000, S16_R_SOUND, 0x10000, 0x00000, 0},
    {"opr-11673.a12", 0x400c4a36, 0x20000, S16_R_SOUND, 0x30000, 0x00000, 0},
    {"epr-11907.a7", 0x29e0c3ad, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V0},
    {"epr-11906.a5", 0x4c9e9cd8, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, V0},
    {"opr-11674.a14", 0xa57a66d5, 0x20000, S16_R_TILES, 0x00000, 0x00000, V0},
    {"opr-11675.a15", 0x2ef2f144, 0x20000, S16_R_TILES, 0x20000, 0x00000, V0},
    {"opr-11676.a16", 0x0c04acac, 0x20000, S16_R_TILES, 0x40000, 0x00000, V0},
    {"epr-11677.b1", 0xa01425cd, 0x20000, S16_R_SPRITES_ODD, 0x00000, 0x00000, V0},
    {"epr-11681.b5", 0xd9e03363, 0x20000, S16_R_SPRITES_EVEN, 0x00000, 0x00000, V0},
    {"epr-11678.b2", 0x17a9fc53, 0x20000, S16_R_SPRITES_ODD, 0x20000, 0x00000, V0},
    {"epr-11682.b6", 0xe3f77c5e, 0x20000, S16_R_SPRITES_EVEN, 0x20000, 0x00000, V0},
    {"epr-11679.b3", 0x14dcc245, 0x20000, S16_R_SPRITES_ODD, 0x40000, 0x00000, V0},
    {"epr-11683.b7", 0xf9a60f06, 0x20000, S16_R_SPRITES_EVEN, 0x40000, 0x00000, V0},
    {"epr-11680.b4", 0xf43dcdec, 0x20000, S16_R_SPRITES_ODD, 0x60000, 0x00000, V0},
    {"epr-11684.b8", 0xb20c0edb, 0x20000, S16_R_SPRITES_EVEN, 0x60000, 0x00000, V0},
    {"317-0078.c2", 0x8101925f, 0x1000, S16_R_MCU, 0x00000, 0x00000, V0},
    {"epr-11885.a7", 0x5bb715aa, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V1},
    {"epr-11884.a5", 0xe1707090, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, V1},
    {"epr-11722.a14", 0xadaa8db5, 0x10000, S16_R_TILES, 0x00000, 0x00000, V1 | V2},
    {"epr-11736.b14", 0xe9ad5e89, 0x10000, S16_R_TILES, 0x20000, 0x00000, V1 | V2},
    {"epr-11723.a15", 0x131a3f9a, 0x10000, S16_R_TILES, 0x40000, 0x00000, V1 | V2},
    {"epr-11737.b15", 0x2e420023, 0x10000, S16_R_TILES, 0x60000, 0x00000, V1 | V2},
    {"epr-11724.a16", 0x6f2ed50a, 0x10000, S16_R_TILES, 0x80000, 0x00000, V1 | V2},
    {"epr-11738.b16", 0xde3d6d02, 0x10000, S16_R_TILES, 0xa0000, 0x00000, V1 | V2},
    {"epr-11725.b1", 0xf8b3684e, 0x10000, S16_R_SPRITES_ODD, 0x00000, 0x00000, V1 | V2},
    {"epr-11729.b5", 0xae3c2793, 0x10000, S16_R_SPRITES_EVEN, 0x00000, 0x00000, V1 | V2},
    {"epr-11726.b2", 0x3cce5419, 0x10000, S16_R_SPRITES_ODD, 0x20000, 0x00000, V1 | V2},
    {"epr-11730.b6", 0x3af62b55, 0x10000, S16_R_SPRITES_EVEN, 0x20000, 0x00000, V1 | V2},
    {"epr-11727.b3", 0xb0390078, 0x10000, S16_R_SPRITES_ODD, 0x40000, 0x00000, V1 | V2},
    {"epr-11731.b7", 0x2a87744a, 0x10000, S16_R_SPRITES_EVEN, 0x40000, 0x00000, V1 | V2},
    {"epr-11728.b4", 0xf3a43fd8, 0x10000, S16_R_SPRITES_ODD, 0x60000, 0x00000, V1 | V2},
    {"epr-11732.b8", 0x2fb3e355, 0x10000, S16_R_SPRITES_EVEN, 0x60000, 0x00000, V1 | V2},
    {"epr-11717.a1", 0x676be0cb, 0x10000, S16_R_SPRITES_ODD, 0x80000, 0x00000, V1 | V2},
    {"epr-11733.b10", 0x802cac94, 0x10000, S16_R_SPRITES_EVEN, 0x80000, 0x00000, V1 | V2},
    {"epr-11718.a2", 0x882864c2, 0x10000, S16_R_SPRITES_ODD, 0xa0000, 0x00000, V1 | V2},
    {"epr-11734.b11", 0x76c704d2, 0x10000, S16_R_SPRITES_EVEN, 0xa0000, 0x00000, V1 | V2},
    {"epr-11719.a3", 0x339987f7, 0x10000, S16_R_SPRITES_ODD, 0xc0000, 0x00000, V1 | V2},
    {"epr-11735.b12", 0x4fe406aa, 0x10000, S16_R_SPRITES_EVEN, 0xc0000, 0x00000, V1 | V2},
    {"317-0077.c2", 0xeef80d68, 0x1000, S16_R_MCU, 0x00000, 0x00000, V1},
    {"epr-11883.a7", 0xc5b3e8f7, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V2},
    {"epr-11882.a5", 0x9c01170b, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, V2},
    {"317-0076.c2", 0x32c91f89, 0x1000, S16_R_MCU, 0x00000, 0x00000, V2},
}; /* 43 files */
static const s16_romfile_t files_wb3[] = {
    {"epr-12259.a7", 0x54927c7e, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, 0},
    {"epr-12258.a5", 0x01f5898c, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, 0},
    {"epr-12124.a14", 0xdacefb6f, 0x10000, S16_R_TILES, 0x00000, 0x00000, 0},
    {"epr-12125.a15", 0x9fc36df7, 0x10000, S16_R_TILES, 0x10000, 0x00000, 0},
    {"epr-12126.a16", 0xa693fd94, 0x10000, S16_R_TILES, 0x20000, 0x00000, 0},
    {"epr-12090.b1", 0xaeeecfca, 0x10000, S16_R_SPRITES_ODD, 0x00000, 0x00000, 0},
    {"epr-12094.b5", 0x615e4927, 0x10000, S16_R_SPRITES_EVEN, 0x00000, 0x00000, 0},
    {"epr-12091.b2", 0x8409a243, 0x10000, S16_R_SPRITES_ODD, 0x20000, 0x00000, 0},
    {"epr-12095.b6", 0xe774ec2c, 0x10000, S16_R_SPRITES_EVEN, 0x20000, 0x00000, 0},
    {"epr-12092.b3", 0x5c2f0d90, 0x10000, S16_R_SPRITES_ODD, 0x40000, 0x00000, 0},
    {"epr-12096.b7", 0x0cd59d6e, 0x10000, S16_R_SPRITES_EVEN, 0x40000, 0x00000, 0},
    {"epr-12093.b4", 0x4891e7bb, 0x10000, S16_R_SPRITES_ODD, 0x60000, 0x00000, 0},
    {"epr-12097.b8", 0xe645902c, 0x10000, S16_R_SPRITES_EVEN, 0x60000, 0x00000, 0},
    {"epr-12127.a10", 0x0bb901bb, 0x8000, S16_R_SOUND, 0x00000, 0x00000, 0},
}; /* 14 files */
static const s16_romfile_t files_ddux[] = {
    {"epr-12189.a7", 0x558e9b5d, 0x20000, S16_R_MAIN_EVEN, 0x00000, 0x00000, 0},
    {"epr-12188.a5", 0x802a240f, 0x20000, S16_R_MAIN_ODD, 0x00000, 0x00000, 0},
    {"epr-11915.a8", 0xd8ed3132, 0x20000, S16_R_MAIN_EVEN, 0x20000, 0x00000, 0},
    {"epr-11913.a6", 0x30c6cb92, 0x20000, S16_R_MAIN_ODD, 0x20000, 0x00000, 0},
    {"mpr-11917.a14", 0x6f772190, 0x10000, S16_R_TILES, 0x00000, 0x00000, 0},
    {"mpr-11918.a15", 0xc731db95, 0x10000, S16_R_TILES, 0x10000, 0x00000, 0},
    {"mpr-11919.a16", 0x64d5a491, 0x10000, S16_R_TILES, 0x20000, 0x00000, 0},
    {"mpr-11920.b1", 0xe5d1e3cd, 0x20000, S16_R_SPRITES_ODD, 0x00000, 0x00000, 0},
    {"mpr-11922.b5", 0x70b0c4dd, 0x20000, S16_R_SPRITES_EVEN, 0x00000, 0x00000, 0},
    {"mpr-11921.b2", 0x61d2358c, 0x20000, S16_R_SPRITES_ODD, 0x20000, 0x00000, 0},
    {"mpr-11923.b6", 0xc9ffe47d, 0x20000, S16_R_SPRITES_EVEN, 0x20000, 0x00000, 0},
    {"epr-11916.a10", 0x7ab541cf, 0x8000, S16_R_SOUND, 0x00000, 0x00000, 0},
    {"317-0095.c2", 0xb06b4ca7, 0x1000, S16_R_MCU, 0x00000, 0x00000, 0},
}; /* 13 files */

static const s16_romfile_t files_sdi[] = {
    {"epr-10829.a6", 0xa431ab08, 0x8000, S16_R_MAIN_EVEN, 0x10000, 0x00000, 0},
    {"epr-10826.a3", 0x2ed8e4b7, 0x8000, S16_R_MAIN_ODD, 0x10000, 0x00000, 0},
    {"10760.b1", 0x70de327b, 0x10000, S16_R_SPRITES_ODD, 0x00000, 0x00000, 0},
    {"10763.b5", 0x99ec5cb5, 0x10000, S16_R_SPRITES_EVEN, 0x00000, 0x00000, 0},
    {"10761.b2", 0x4e80f80d, 0x10000, S16_R_SPRITES_ODD, 0x10000, 0x00000, 0},
    {"10764.b6", 0x602da5d5, 0x10000, S16_R_SPRITES_EVEN, 0x10000, 0x00000, 0},
    {"10762.b3", 0x464b5f78, 0x10000, S16_R_SPRITES_ODD, 0x20000, 0x00000, 0},
    {"10765.b7", 0x0a73a057, 0x10000, S16_R_SPRITES_EVEN, 0x20000, 0x00000, 0},
    {"10775.a7", 0x4cbd55a8, 0x8000, S16_R_SOUND, 0x00000, 0x00000, 0},
    /* both sets' FD1089A key (317-0028; MAME marks it BAD_DUMP) */
    {"317-0028.key", 0x1514662f, 0x2000, S16_R_KEY, 0x00000, 0x00000, 0},
    {"epr-10986a.a4", 0x3e136215, 0x8000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V0},
    {"epr-10984a.a1", 0x44bf3cf5, 0x8000, S16_R_MAIN_ODD, 0x00000, 0x00000, V0},
    {"epr-10987a.a5", 0xcfd79404, 0x8000, S16_R_MAIN_EVEN, 0x08000, 0x00000, V0},
    {"epr-10985a.a2", 0x1c21a03f, 0x8000, S16_R_MAIN_ODD, 0x08000, 0x00000, V0},
    {"epr-10772.b9", 0x182b6301, 0x10000, S16_R_TILES, 0x00000, 0x00000, V0},
    {"epr-10773.b10", 0x8f7129a2, 0x10000, S16_R_TILES, 0x10000, 0x00000, V0},
    {"epr-10774.b11", 0x4409411f, 0x10000, S16_R_TILES, 0x20000, 0x00000, V0},
    {"epr-10917a.a4", 0xd91ac47c, 0x8000, S16_R_MAIN_EVEN, 0x00000, 0x00000, V1},
    {"epr-10915.a1", 0x7344c510, 0x8000, S16_R_MAIN_ODD, 0x00000, 0x00000, V1},
    {"epr-10918a.a5", 0xe41befcd, 0x8000, S16_R_MAIN_EVEN, 0x08000, 0x00000, V1},
    {"epr-10916a.a2", 0x7f58ba12, 0x8000, S16_R_MAIN_ODD, 0x08000, 0x00000, V1},
    {"10919.b9", 0x23b88f82, 0x10000, S16_R_TILES, 0x00000, 0x00000, V1},
    {"10920.b10", 0x22b1fb4c, 0x10000, S16_R_TILES, 0x10000, 0x00000, V1},
    {"10921.b11", 0x7788f55d, 0x10000, S16_R_TILES, 0x20000, 0x00000, V1},
}; /* 24 files */

#define DIP_HELP(text) text ". Saving restarts game"
#define DIP(label, text, port, mask, names, values) {label, DIP_HELP(text), port, mask, N(values), names, values}

/* SEGA_COINAGE_LOC: coin A in the low nibble, coin B in the high one */
static const char *const coin_names[] = {
    "1 coin, 1 credit",    "1 coin, 2 credits",   "1 coin, 3 credits",   "1 coin, 4 credits",
    "1 coin, 5 credits",   "1 coin, 6 credits",   "2 coins, 3 credits",  "2 coins, 1 credit",
    "3 coins, 1 credit",   "4 coins, 1 credit",   "2 coins 1 cr., 4/3",  "2 coins 1 cr., 5/3 6/4",
    "1 coin 1 credit, 2/3", "1 coin 1 credit, 4/5", "1 coin 1 credit, 5/6", "Free play (if both)"};
static const uint8_t coin_a_values[] = {0x0f, 0x0e, 0x0d, 0x0c, 0x0b, 0x0a, 0x06, 0x09,
                                        0x08, 0x07, 0x04, 0x05, 0x01, 0x02, 0x03, 0x00};
static const uint8_t coin_b_values[] = {0xf0, 0xe0, 0xd0, 0xc0, 0xb0, 0xa0, 0x60, 0x90,
                                        0x80, 0x70, 0x40, 0x50, 0x10, 0x20, 0x30, 0x00};

static const char *const off_on_names[] = {"OFF", "ON"};
static const uint8_t demo_values[] = {0x02, 0x00};

#define COINAGE_DIPS                                                                       \
    DIP("Coin A", "Coin slot 1", S16_DIP_DSW1, 0x0f, coin_names, coin_a_values),           \
        DIP("Coin B", "Coin slot 2", S16_DIP_DSW1, 0xf0, coin_names, coin_b_values),        \
        DIP("Demo sounds", "Sound in attract", S16_DIP_DSW2, 0x02, off_on_names, demo_values)

static const char *const gaxe_credits_names[] = {"1 credit", "2 credits"};
static const uint8_t gaxe_credits_values[] = {0x01, 0x00};
static const char *const gaxe_difficulty_names[] = {"Easiest", "Easier", "Easy", "Normal",
                                                    "Hard", "Harder", "Hardest", "Special"};
static const uint8_t gaxe_difficulty_values[] = {0x14, 0x34, 0x1c, 0x3c, 0x38, 0x2c, 0x28, 0x00};

static const s16_dip_t dips_goldnaxe[] = {
    COINAGE_DIPS,
    DIP("Credits to start", "Credits to start", S16_DIP_DSW2, 0x01, gaxe_credits_names, gaxe_credits_values),
    DIP("Difficulty", "Game difficulty", S16_DIP_DSW2, 0x3c, gaxe_difficulty_names, gaxe_difficulty_values),
};

static const char *const aurail_lives_names[] = {"2", "3", "4", "5"};
static const uint8_t aurail_lives_values[] = {0x00, 0x0c, 0x08, 0x04};
static const char *const aurail_bonus_names[] = {"80k, 200k, 500k, 1000k", "100k, 300k, 700k, 1000k"};
static const uint8_t aurail_bonus_values[] = {0x10, 0x00};
static const char *const aurail_difficulty_names[] = {"Normal", "Hard"};
static const uint8_t aurail_difficulty_values[] = {0x20, 0x00};
static const char *const aurail_controller_names[] = {"1 player side", "2 players side"};
static const uint8_t aurail_controller_values[] = {0x40, 0x00};

static const s16_dip_t dips_aurail[] = {
    COINAGE_DIPS,
    DIP("Lives", "Lives at start", S16_DIP_DSW2, 0x0c, aurail_lives_names, aurail_lives_values),
    DIP("Bonus life", "Extra lives", S16_DIP_DSW2, 0x10, aurail_bonus_names, aurail_bonus_values),
    DIP("Difficulty", "Game difficulty", S16_DIP_DSW2, 0x20, aurail_difficulty_names, aurail_difficulty_values),
    DIP("Controller", "Cabinet controls", S16_DIP_DSW2, 0x40, aurail_controller_names,
        aurail_controller_values),
};


static const char *const credits_start_names[] = {"1 credit", "2 credits"};
static const uint8_t altbeast_credits_values[] = {0x01, 0x00};
static const char *const altbeast_lives_names[] = {"2", "3", "4", "Free play"};
static const uint8_t altbeast_lives_values[] = {0x08, 0x0c, 0x04, 0x00};
static const char *const altbeast_meter_names[] = {"2", "3", "4", "5"};
static const uint8_t altbeast_meter_values[] = {0x20, 0x30, 0x10, 0x00};
static const char *const difficulty4_names[] = {"Easy", "Normal", "Hard", "Hardest"};
static const uint8_t altbeast_difficulty_values[] = {0x80, 0xc0, 0x40, 0x00};

static const s16_dip_t dips_altbeast[] = {
    COINAGE_DIPS,
    DIP("Credits to start", "Credits to start", S16_DIP_DSW2, 0x01, credits_start_names, altbeast_credits_values),
    DIP("Lives", "Lives at start", S16_DIP_DSW2, 0x0c, altbeast_lives_names, altbeast_lives_values),
    DIP("Player meter", "Energy blocks", S16_DIP_DSW2, 0x30, altbeast_meter_names, altbeast_meter_values),
    DIP("Difficulty", "Game difficulty", S16_DIP_DSW2, 0xc0, difficulty4_names, altbeast_difficulty_values),
};

static const char *const wb3_lives_names[] = {"2", "3", "4", "5"};
static const uint8_t wb3_lives_values[] = {0x00, 0x0c, 0x08, 0x04};
static const char *const wb3_bonus_names[] = {"50k/100k/180k/300k", "50k/150k/300k"};
static const uint8_t wb3_bonus_values[] = {0x10, 0x00};
static const char *const normal_hard_names[] = {"Normal", "Hard"};
static const uint8_t wb3_difficulty_values[] = {0x20, 0x00};
static const char *const no_yes_names[] = {"No", "Yes"};
static const uint8_t wb3_test_values[] = {0x40, 0x00};

static const s16_dip_t dips_wb3[] = {
    COINAGE_DIPS,
    DIP("Lives", "Lives at start", S16_DIP_DSW2, 0x0c, wb3_lives_names, wb3_lives_values),
    DIP("Bonus life", "Extra lives", S16_DIP_DSW2, 0x10, wb3_bonus_names, wb3_bonus_values),
    DIP("Difficulty", "Game difficulty", S16_DIP_DSW2, 0x20, normal_hard_names, wb3_difficulty_values),
    DIP("Test mode", "Levels, invincible", S16_DIP_DSW2, 0x40, no_yes_names, wb3_test_values),
};

/* Dynamite Dux has its demo sounds on bit 0, not on bit 1 */
static const uint8_t ddux_demo_values[] = {0x01, 0x00};
static const uint8_t ddux_difficulty_values[] = {0x04, 0x06, 0x02, 0x00};
static const char *const ddux_lives_names[] = {"2", "3", "4", "5"};
static const uint8_t ddux_lives_values[] = {0x10, 0x18, 0x08, 0x00};
static const char *const ddux_bonus_names[] = {"150k", "200k", "300k", "400k"};
static const uint8_t ddux_bonus_values[] = {0x40, 0x60, 0x20, 0x00};

static const s16_dip_t dips_ddux[] = {
    DIP("Coin A", "Coin slot 1", S16_DIP_DSW1, 0x0f, coin_names, coin_a_values),
    DIP("Coin B", "Coin slot 2", S16_DIP_DSW1, 0xf0, coin_names, coin_b_values),
    DIP("Demo sounds", "Sound in attract", S16_DIP_DSW2, 0x01, off_on_names, ddux_demo_values),
    DIP("Difficulty", "Game difficulty", S16_DIP_DSW2, 0x06, difficulty4_names, ddux_difficulty_values),
    DIP("Lives", "Lives at start", S16_DIP_DSW2, 0x18, ddux_lives_names, ddux_lives_values),
    DIP("Bonus life", "Extra life at", S16_DIP_DSW2, 0x60, ddux_bonus_names, ddux_bonus_values),
};

/* Altered Beast: set 8 has 384 KB of tiles and 1 MB of sprites, sets 7 and
 * 6 768 KB (64 KB chips in 128 KB places) and 2 MB */
static const uint32_t altbeast_sizes[][S16_R_COUNT] = {
    {[S16_R_MAIN_EVEN] = 0x20000, [S16_R_MAIN_ODD] = 0x20000, [S16_R_TILES] = 0x60000,
     [S16_R_SPRITES_EVEN] = 0x80000, [S16_R_SPRITES_ODD] = 0x80000, [S16_R_SOUND] = 0x50000, [S16_R_MCU] = 0x1000},
    {[S16_R_MAIN_EVEN] = 0x20000, [S16_R_MAIN_ODD] = 0x20000, [S16_R_TILES] = 0xc0000,
     [S16_R_SPRITES_EVEN] = 0x100000, [S16_R_SPRITES_ODD] = 0x100000, [S16_R_SOUND] = 0x50000, [S16_R_MCU] = 0x1000},
    {[S16_R_MAIN_EVEN] = 0x20000, [S16_R_MAIN_ODD] = 0x20000, [S16_R_TILES] = 0xc0000,
     [S16_R_SPRITES_EVEN] = 0x100000, [S16_R_SPRITES_ODD] = 0x100000, [S16_R_SOUND] = 0x50000, [S16_R_MCU] = 0x1000},
};


static const char *const sdi_lives_names[] = {"2", "3", "4", "Free play"};
static const uint8_t sdi_lives_values[] = {0x08, 0x0c, 0x04, 0x00};
static const uint8_t sdi_continue_values[] = {0x01, 0x00};
static const uint8_t sdi_difficulty_values[] = {0x20, 0x30, 0x10, 0x00};
static const char *const sdi_bonus_names[] = {"Every 50000", "50000", "100000", "None"};
static const uint8_t sdi_bonus_values[] = {0x80, 0xc0, 0x40, 0x00};

static const s16_dip_t dips_sdi[] = {
    COINAGE_DIPS,
    DIP("Continue", "Continue a game", S16_DIP_DSW2, 0x01, off_on_names, sdi_continue_values),
    DIP("Lives", "Lives at start", S16_DIP_DSW2, 0x0c, sdi_lives_names, sdi_lives_values),
    DIP("Difficulty", "Game difficulty", S16_DIP_DSW2, 0x30, difficulty4_names, sdi_difficulty_values),
    DIP("Bonus life", "Extra lives", S16_DIP_DSW2, 0xc0, sdi_bonus_names, sdi_bonus_values),
};

const s16_set_info_t s16_sets[S16_SET_COUNT] = {
    [S16_SET_GOLDNAXE] =
        {
            .title = "Golden Axe",
            .folder = "GOLDNAXE",
            .mameset = "goldnaxe",
            .variant_set = {"goldnaxe", "goldnaxe2"},
            .variant_name = {"set 6, US", "set 2, US"},
            .variant_board = {S16_ROMBOARD_5797, S16_ROMBOARD_5704},
            .variant_mcu = {1, 1},
            .nvariants = 2,
            .files = files_goldnaxe,
            .nfiles = N(files_goldnaxe),
            .region_size =
                {
                    [S16_R_MAIN_EVEN] = 0x40000,
                    [S16_R_MAIN_ODD] = 0x40000,
                    [S16_R_TILES] = 0x60000,
                    [S16_R_SPRITES_EVEN] = 0xe0000,
                    [S16_R_SPRITES_ODD] = 0xe0000,
                    [S16_R_SOUND] = 0x90000,
                    [S16_R_MCU] = 0x1000,
                },
            .workram_size = 0x4000,
            .dips = dips_goldnaxe,
            .ndips = N(dips_goldnaxe),
            /* 1 coin 1 credit; 1 credit to start, demo sounds on, normal */
            .dsw = {0xff, 0xfd},
        },
    [S16_SET_AURAIL] =
        {
            .title = "Aurail",
            .folder = "AURAIL",
            .mameset = "aurail",
            .variant_set = {"aurail"},
            .variant_name = {"set 3, US"},
            .variant_board = {S16_ROMBOARD_5704},
            .variant_mcu = {0},
            .nvariants = 1,
            .files = files_aurail,
            .nfiles = N(files_aurail),
            .region_size =
                {
                    [S16_R_MAIN_EVEN] = 0x40000,
                    [S16_R_MAIN_ODD] = 0x40000,
                    [S16_R_TILES] = 0xc0000,
                    [S16_R_SPRITES_EVEN] = 0x100000,
                    [S16_R_SPRITES_ODD] = 0x100000,
                    [S16_R_SOUND] = 0x50000,
                },
            .workram_size = 0x4000,
            .dips = dips_aurail,
            .ndips = N(dips_aurail),
            /* MAME's mix peaks at about 14500 in play: 2 times that */
            .master_q8 = 512,
            /* 1 coin 1 credit; upright, demo sounds on, 3 lives, bonus at
             * 80k, normal, 1 player side, special mode off */
            .dsw = {0xff, 0xfd},
        },
    [S16_SET_ALTBEAST] =
        {
            .title = "Altered Beast",
            .folder = "ALTBEAST",
            .mameset = "altbeast",
            .variant_set = {"altbeast", "altbeastj", "altbeast6"},
            .variant_name = {"set 8", "set 7, Japan", "set 6"},
            .variant_board = {S16_ROMBOARD_5521, S16_ROMBOARD_5521, S16_ROMBOARD_5521},
            .variant_mcu = {1, 1, 1},
            .nvariants = 3,
            .files = files_altbeast,
            .nfiles = N(files_altbeast),
            .region_size =
                {
                    [S16_R_MAIN_EVEN] = 0x20000,
                    [S16_R_MAIN_ODD] = 0x20000,
                    [S16_R_TILES] = 0xc0000,
                    [S16_R_SPRITES_EVEN] = 0x100000,
                    [S16_R_SPRITES_ODD] = 0x100000,
                    [S16_R_SOUND] = 0x50000,
                    [S16_R_MCU] = 0x1000,
                },
            .variant_region_size = altbeast_sizes,
            .workram_size = 0x4000,
            .dips = dips_altbeast,
            .ndips = N(dips_altbeast),
            /* MAME's mix already peaks at the limit (the speech) */
            .master_q8 = 256,
            /* 1 coin 1 credit; 1 credit to start, demo sounds on, 3 lives,
             * player meter 3, normal */
            .dsw = {0xff, 0xfd},
        },
    [S16_SET_WB3] =
        {
            .title = "Wonder Boy III",
            .folder = "WB3",
            .mameset = "wb3",
            .variant_set = {"wb3"},
            .variant_name = {"set 6, World"},
            .variant_board = {S16_ROMBOARD_5704},
            .variant_mcu = {2},
            .nvariants = 1,
            .files = files_wb3,
            .nfiles = N(files_wb3),
            .region_size =
                {
                    [S16_R_MAIN_EVEN] = 0x20000,
                    [S16_R_MAIN_ODD] = 0x20000,
                    [S16_R_TILES] = 0x30000,
                    [S16_R_SPRITES_EVEN] = 0x80000,
                    [S16_R_SPRITES_ODD] = 0x80000,
                    [S16_R_SOUND] = 0x10000,
                },
            .workram_size = 0x4000,
            .dips = dips_wb3,
            .ndips = N(dips_wb3),
            /* 1 coin 1 credit; demo sounds on, 3 lives, bonus
             * 50k/100k/180k/300k, normal, no test mode */
            .dsw = {0xff, 0xfd},
        },
    [S16_SET_DDUX] =
        {
            .title = "Dynamite Dux",
            .folder = "DDUX",
            .mameset = "ddux",
            .variant_set = {"ddux1"},
            .variant_name = {"set 1, World"},
            .variant_board = {S16_ROMBOARD_5704},
            .variant_mcu = {1},
            .nvariants = 1,
            .files = files_ddux,
            .nfiles = N(files_ddux),
            .region_size =
                {
                    [S16_R_MAIN_EVEN] = 0x40000,
                    [S16_R_MAIN_ODD] = 0x40000,
                    [S16_R_TILES] = 0x30000,
                    [S16_R_SPRITES_EVEN] = 0x80000,
                    [S16_R_SPRITES_ODD] = 0x80000,
                    [S16_R_SOUND] = 0x10000,
                    [S16_R_MCU] = 0x1000,
                },
            .workram_size = 0x4000,
            .dips = dips_ddux,
            .ndips = N(dips_ddux),
            /* MAME's mix peaks at about 25000: 1.25 times that */
            .master_q8 = 320,
            /* 1 coin 1 credit; demo sounds on, normal, 3 lives, bonus at
             * 200k */
            .dsw = {0xff, 0xfe},
        },
    [S16_SET_SDI] =
        {
            .title = "SDI",
            .folder = "SDI",
            .mameset = "sdi",
            .variant_set = {"sdib", "defense"},
            .variant_name = {"System 16B", "Defense, System 16B"},
            .variant_board = {S16_ROMBOARD_5358_SMALL, S16_ROMBOARD_5358_SMALL},
            .variant_mcu = {0, 0},
            .variant_cpu = {S16_FD1089A, S16_FD1089A},
            .nvariants = 2,
            .files = files_sdi,
            .nfiles = N(files_sdi),
            .region_size =
                {
                    [S16_R_MAIN_EVEN] = 0x18000,
                    [S16_R_MAIN_ODD] = 0x18000,
                    [S16_R_TILES] = 0x30000,
                    [S16_R_SPRITES_EVEN] = 0x30000,
                    [S16_R_SPRITES_ODD] = 0x30000,
                    [S16_R_SOUND] = 0x10000,
                    [S16_R_KEY] = 0x2000,
                },
            .workram_size = 0x4000,
            .dips = dips_sdi,
            .ndips = N(dips_sdi),
            /* 1 coin 1 credit; no continue, demo sounds on, 3 lives,
             * normal, bonus at 50000 */
            .dsw = {0xff, 0xfd},
        },
};

uint32_t s16_region_size(s16_set_id_t set, int variant, int region)
{
    const s16_set_info_t *s = &s16_sets[set];
    if (s->variant_region_size && variant >= 0 && variant < s->nvariants)
        return s->variant_region_size[variant][region];
    return s->region_size[region];
}

const s16_dip_t *s16_variant_dips(s16_set_id_t set, int variant, int *count)
{
    (void)variant;
    *count = s16_sets[set].ndips;
    return s16_sets[set].dips;
}

void s16_dip_defaults(s16_set_id_t set, int variant, uint8_t *ports)
{
    (void)variant;
    for (int p = 0; p < S16_DIP_PORTS; p++)
        ports[p] = s16_sets[set].dsw[p];
}

int s16_dip_choice(const s16_dip_t *d, const uint8_t *ports)
{
    for (int c = 0; c < d->count; c++)
        if ((ports[d->port] & d->mask) == d->values[c])
            return c;
    return -1;
}

void s16_dip_select(const s16_dip_t *d, uint8_t *ports, int choice)
{
    ports[d->port] = (uint8_t)((ports[d->port] & ~d->mask) | d->values[choice]);
}

s16_files_t s16_variant_files(s16_set_id_t set, int v)
{
    const s16_set_info_t *s = &s16_sets[set];
    s16_files_t m = 0;
    for (int i = 0; i < s->nfiles; i++)
        if (!s->files[i].variants || (s->files[i].variants & (1u << v)))
            m |= (s16_files_t)1 << i;
    return m;
}

int s16_variant_found(s16_set_id_t set, s16_files_t found)
{
    for (int v = 0; v < s16_sets[set].nvariants; v++)
    {
        const s16_files_t need = s16_variant_files(set, v);
        if ((found & need) == need)
            return v;
    }
    return -1;
}

int s16_variant_nearest(s16_set_id_t set, s16_files_t found)
{
    int best = 0, best_missing = 1000;
    for (int v = 0; v < s16_sets[set].nvariants; v++)
    {
        const s16_files_t missing = s16_variant_files(set, v) & ~found;
        const int n = __builtin_popcountll(missing);
        if (n < best_missing)
        {
            best_missing = n;
            best = v;
        }
    }
    return best;
}
