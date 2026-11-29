// Simulated online: the squad members' looks, made the way a player makes an avatar in the creator.
//
// Everything comes from the game's own creator tables, read once through the game's table reader (squad_local_cell):
// the 14 player faces with their limits (MNU_AvatarCharList), the hairstyles each face offers (ITM_AvatarHairList,
// AvtChrID = the face's set; NPC hair is never used), the voices (ITM_AvatarVoiceList) and the creator's 28 presets
// (DEF_PcList rows 109..136, which also pair each face with its hair set and give the natural colors). So a squad
// member can only look like something a player could have made, and never like a story character.
//
// The mix: about 40% a preset with one or two changes, 45% mixed from parts, 15% bold (unusual
// hair or eye colors, face paint, the ends of the height range). Body type follows the name where the first name
// clearly suggests one (always: a "Hugo" with a female body stood out), otherwise even. Each look is fixed per BLADE (made from the pool seed).
//
// The look goes into the avatar block (main+0x4e742c's layout, sim_online.c pack_avatar) at these offsets (mapped
// 2026-11-23 with the XCX_SIM_LOOK probe; the names are DEF_PcList's columns):
//   +0x24 FaceID, +0x26 HairBaseID, +0x28 HairOptionID, +0x2a Mole, +0x2b Freckle, +0x2c Rouge, +0x2d Scar,
//   +0x2e face paint (TexB), +0x2f EyeTex, +0x30 Sex (1/2), +0x31 Family, +0x32 Scale (%), +0x33 VoiceID,
//   +0x34.. Color0..7 (u16: skin, -, lips, eyes, -, hair, highlight, -), +0x44 Beard, +0x45.. BustScale X/Y/Z,
//   +0x48 Material.
// A value outside the creator's lists can crash the game when the model loads, so nothing here is made up.
#include "host.h"
#include "cfg.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The tables, by their name hash (the game's table reader wants its own list number, found by scanning that list)
#define H_DEF_PC 0xB9F05EBBu   // DEF_PcList
#define H_HAIR 0xB81DF083u     // ITM_AvatarHairList
#define H_VOICE 0x3FA0F7DDu    // ITM_AvatarVoiceList
#define H_FACE 0x14380249u     // MNU_AvatarCharList
#define TABLE_LIST 0x1d55a10ull   // main+: the game's table list object (main+0x34bbb0 reads it)
#define TABLE_SLOTS 0x4c50u       // its table pointers, one per list number (main+0x342d24)
#define N_TABLE_SLOTS 388u        // list numbers 0..0x183
static unsigned T_DEF_PC, T_HAIR, T_VOICE, T_FACE;

// A table's number in the game's table list by its name hash (~0u when it isn't there). The list's slots point at
// the tables as they are in the file: "BDAT", the string table offset at +40, the table's name hash at string table
// + 1 (the same layout the BDAT merge reads).
unsigned sim_table_number(uint32_t hash) {
    const RtLoaded *m = ldr_module(0);
    uint64_t lp = m ? *(const uint64_t *)(uintptr_t)(m->base + TABLE_LIST) : 0;
    uint64_t list = lp ? *(const uint64_t *)(uintptr_t)lp : 0;
    for (unsigned i = 0; list && i < N_TABLE_SLOTS; i++) {
        uint64_t t = *(const uint64_t *)(uintptr_t)(list + TABLE_SLOTS + 8ull * i);
        if (!t || memcmp((const void *)(uintptr_t)t, "BDAT", 4)) continue;
        uint32_t so, h;
        memcpy(&so, (const void *)(uintptr_t)(t + 40), 4);
        memcpy(&h, (const void *)(uintptr_t)(t + so + 1), 4);
        if (h == hash) return i;
    }
    return ~0u;
}
#define PRESET_FIRST 109u
#define N_PRESETS 28
#define N_FACES 14        // MNU_AvatarCharList rows 0..13: the player faces (the rest are story characters)
#define N_HAIR_ROWS 141u
#define N_VOICE_ROWS 20u

typedef struct {
    uint16_t res;       // FaceID
    uint8_t female, beard_type, eye_max, freckle_max, rouge_max, scar_max, mole_max, paint_max;
    uint8_t scale_min, scale_max, bust_min, bust_max;
    int set;            // its hair set (AvtChrID), from the presets
} Face;

typedef struct {
    uint16_t face, hair, hair_opt, color[8];
    uint8_t mole, freckle, rouge, scar, paint, eye, female, scale, bust[3], beard, voice;
} Look;

static Face faces[N_FACES];
static struct { uint16_t res, opt; uint8_t set; } hairs[N_HAIR_ROWS];
static int nhairs;
static uint8_t voices[2][16];
static int nvoices[2];
static Look presets[N_PRESETS];
static int ready, tried;

int sim_looks_ready(void) { return ready; }

void sim_looks_init(Cpu *c) {
    if (tried || !rt_world_loaded()) return;
    tried = 1;
    T_DEF_PC = sim_table_number(H_DEF_PC), T_HAIR = sim_table_number(H_HAIR);
    T_VOICE = sim_table_number(H_VOICE), T_FACE = sim_table_number(H_FACE);
    rt_log("sim looks: table list numbers %u %u %u %u", T_DEF_PC, T_HAIR, T_VOICE, T_FACE);
    if (T_DEF_PC == ~0u || T_HAIR == ~0u || T_VOICE == ~0u || T_FACE == ~0u) {
        rt_log("sim looks: the creator's tables were not found; squad members keep the player's look");
        return;
    }
    for (unsigned r = 0; r < N_FACES; r++) {   // this table's row ids start at 0
        Face *f = &faces[r];
        f->res = (uint16_t)squad_local_cell(c, T_FACE, "ResourceID", r);
        f->female = squad_local_cell(c, T_FACE, "SexType", r) == 1;
        f->beard_type = (uint8_t)squad_local_cell(c, T_FACE, "HigeType", r);
        f->eye_max = (uint8_t)squad_local_cell(c, T_FACE, "EyeMax", r);
        f->freckle_max = (uint8_t)squad_local_cell(c, T_FACE, "FreckleMax", r);
        f->rouge_max = (uint8_t)squad_local_cell(c, T_FACE, "RougeMax", r);
        f->scar_max = (uint8_t)squad_local_cell(c, T_FACE, "ScarMax", r);
        f->mole_max = (uint8_t)squad_local_cell(c, T_FACE, "MoleMax", r);
        f->paint_max = (uint8_t)squad_local_cell(c, T_FACE, "FacepaintMax", r);
        f->scale_min = (uint8_t)squad_local_cell(c, T_FACE, "ScaleMin", r);
        f->scale_max = (uint8_t)squad_local_cell(c, T_FACE, "ScaleMax", r);
        f->bust_min = (uint8_t)squad_local_cell(c, T_FACE, "BustScaleXMin", r);
        f->bust_max = (uint8_t)squad_local_cell(c, T_FACE, "BustScaleXMax", r);
        f->set = -1;
    }
    for (unsigned r = 1; r <= N_HAIR_ROWS; r++) {
        unsigned set = squad_local_cell(c, T_HAIR, "AvtChrID", r), res = squad_local_cell(c, T_HAIR, "ResourceID", r);
        if (set >= N_FACES || !res) continue;   // story characters' hair
        hairs[nhairs].res = (uint16_t)res, hairs[nhairs].set = (uint8_t)set;
        hairs[nhairs++].opt = (uint16_t)squad_local_cell(c, T_HAIR, "AppResourceID", r);
    }
    for (unsigned r = 1; r <= N_VOICE_ROWS; r++) {
        unsigned sex = squad_local_cell(c, T_VOICE, "Sex", r), id = squad_local_cell(c, T_VOICE, "VoiceID", r);
        if ((sex == 1 || sex == 2) && id && nvoices[sex - 1] < 16) voices[sex - 1][nvoices[sex - 1]++] = (uint8_t)id;
    }
    static const char *const color_col[8] = {"Color0", "Color1", "Color2", "Color3",
                                             "Color4", "Color5", "Color6", "Color7"};
    for (unsigned k = 0; k < N_PRESETS; k++) {
        unsigned r = PRESET_FIRST + k;
        Look *p = &presets[k];
        p->face = (uint16_t)squad_local_cell(c, T_DEF_PC, "FaceID", r);
        p->hair = (uint16_t)squad_local_cell(c, T_DEF_PC, "HairBaseID", r);
        p->hair_opt = (uint16_t)squad_local_cell(c, T_DEF_PC, "HairOptionID", r);
        p->mole = (uint8_t)squad_local_cell(c, T_DEF_PC, "TexA_Mole", r);
        p->freckle = (uint8_t)squad_local_cell(c, T_DEF_PC, "TexA_Freckle", r);
        p->rouge = (uint8_t)squad_local_cell(c, T_DEF_PC, "TexA_Rouge", r);
        p->scar = (uint8_t)squad_local_cell(c, T_DEF_PC, "TexA_Scar", r);
        p->paint = (uint8_t)squad_local_cell(c, T_DEF_PC, "TexB_ID", r);
        p->eye = (uint8_t)squad_local_cell(c, T_DEF_PC, "EyeTex_ID", r);
        p->female = squad_local_cell(c, T_DEF_PC, "Sex", r) == 2;
        p->scale = (uint8_t)squad_local_cell(c, T_DEF_PC, "Scale", r);
        p->bust[0] = (uint8_t)squad_local_cell(c, T_DEF_PC, "BustScaleX", r);
        p->bust[1] = (uint8_t)squad_local_cell(c, T_DEF_PC, "BustScaleY", r);
        p->bust[2] = (uint8_t)squad_local_cell(c, T_DEF_PC, "BustScaleZ", r);
        p->beard = (uint8_t)squad_local_cell(c, T_DEF_PC, "Beard", r);
        p->voice = (uint8_t)squad_local_cell(c, T_DEF_PC, "VoiceID", r);
        for (int j = 0; j < 8; j++) p->color[j] = (uint16_t)squad_local_cell(c, T_DEF_PC, color_col[j], r);
        for (int f = 0; f < N_FACES; f++)   // the face's hair set: the set of the preset's own hairstyle
            if (faces[f].res == p->face)
                for (int h = 0; h < nhairs; h++)
                    if (hairs[h].res == p->hair) faces[f].set = hairs[h].set;
    }
    int ok = nhairs > 0 && nvoices[0] && nvoices[1];
    for (int f = 0; f < N_FACES && ok; f++) ok = faces[f].res && faces[f].set >= 0 && faces[f].scale_max;
    for (int k = 0; k < N_PRESETS && ok; k++) ok = presets[k].face && presets[k].hair && presets[k].voice;
    ready = ok;
    if (!ok)   // which table did not answer
        rt_log("sim looks: face 1 %u (sets %d), preset 1 face %u hair %u, hair row 1 %u/%u, row 2 %u, voice row 1 %u/%u",
               faces[0].res, faces[0].set, presets[0].face, presets[0].hair, squad_local_cell(c, T_HAIR, "ResourceID", 1),
               squad_local_cell(c, T_HAIR, "AvtChrID", 1), squad_local_cell(c, T_HAIR, "ResourceID", 2),
               squad_local_cell(c, T_VOICE, "Sex", 1), squad_local_cell(c, T_VOICE, "VoiceID", 1));
    rt_log("sim looks: %s (14 faces, %d hairstyles, %d + %d voices, 28 presets)",
           ok ? "the creator's lists read" : "the creator's lists look wrong; squad members keep the player's look", nhairs,
           nvoices[0], nvoices[1]);
}

static uint64_t mix(uint64_t x) {   // splitmix64
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull, x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
static double unit(uint64_t x) { return (double)(mix(x) >> 11) / 9007199254740992.0; }
static unsigned pick(uint64_t x, unsigned n) { return n ? (unsigned)(mix(x) % n) : 0; }
static unsigned between(uint64_t x, unsigned lo, unsigned hi) { return hi > lo ? lo + pick(x, hi - lo + 1) : lo; }
// Mostly the middle of lo..hi (two draws averaged), the ends now and then.
static unsigned middling(uint64_t x, unsigned lo, unsigned hi) {
    return hi > lo ? lo + (unsigned)((unit(x) + unit(x + 1)) / 2 * (hi - lo) + 0.5) : lo;
}

static const Face *face_of(uint16_t res) {
    for (int f = 0; f < N_FACES; f++)
        if (faces[f].res == res) return &faces[f];
    return NULL;
}

static const Look *a_preset(uint64_t x, int female) {
    unsigned n = 0, want = pick(x, N_PRESETS / 2);
    for (int k = 0; k < N_PRESETS; k++)
        if (presets[k].female == female && n++ == want) return &presets[k];
    return &presets[0];
}

// Hair colors. The values index a palette whose neighbors are unrelated colors (a sweep on 2026-11-23: 448 brown,
// 480 dark green, 512 blue), so values are never nudged. The creator's presets use 25 hair and highlight pairs, most
// of them vivid (pinks, reds, purple, mint, yellow); these are the ones that looked natural in game, judged from
// pictures of each (dark blond, copper, ash brown, black, near-black, grays, silver, auburn, navy-black).
static const uint16_t natural_hairs[][2] = {
    {453, 885}, {447, 879}, {340, 772}, {336, 768}, {335, 767}, {334, 766}, {332, 764}, {331, 763}, {556, 988}, {413, 845},
};
static int natural_hair_colour(uint16_t c) {
    for (size_t k = 0; k < sizeof natural_hairs / sizeof *natural_hairs; k++)
        if (natural_hairs[k][0] == c) return 1;
    return 0;
}
static void natural_hair(Look *l, uint64_t x) {
    unsigned k = pick(x, (unsigned)(sizeof natural_hairs / sizeof *natural_hairs));
    l->color[5] = natural_hairs[k][0], l->color[6] = natural_hairs[k][1];
}

static void new_hair(Look *l, const Face *f, uint64_t x) {
    unsigned n = 0, want;
    for (int h = 0; h < nhairs; h++) n += hairs[h].set == f->set;
    want = pick(x, n), n = 0;
    for (int h = 0; h < nhairs; h++)
        if (hairs[h].set == f->set && n++ == want) {
            l->hair = hairs[h].res;
            l->hair_opt = hairs[h].opt && unit(x + 1) < 0.2 ? hairs[h].opt : 0;   // the style's alternative piece
        }
}

// Fill a look for key (a BLADE of the pool) and sex hint (0 none, 1 male name, 2 female name).
static void make(Look *l, uint64_t key, int hint) {
    int female = hint ? hint == 2 : unit(key + 1) < 0.5;
    double style = unit(key + 2);
    *l = *a_preset(key + 3, female);
    const Face *f = face_of(l->face);
    if (style < 0.40) {   // a preset with one or two changes; unusual hair colors are left to the bold ones
        if (!natural_hair_colour(l->color[5])) natural_hair(l, key + 9);
        int changes = 1 + (unit(key + 4) < 0.4);
        for (int k = 0; k < changes; k++) {
            uint64_t x = key + 10 + 10 * (uint64_t)k;
            switch (pick(x, 5)) {
            case 0: new_hair(l, f, x + 1); break;
            case 1: natural_hair(l, x + 1); break;
            case 2: l->color[3] = a_preset(x + 1, female)->color[3]; break;
            case 3: l->mole = (uint8_t)between(x + 1, 1, f->mole_max); break;
            default: l->scale = (uint8_t)middling(x + 1, f->scale_min, f->scale_max); break;
            }
        }
        return;
    }
    // mixed from parts (and the bold ones on top): face, hair, colors from the presets, marks now and then
    unsigned want = pick(key + 5, N_FACES / 2), n = 0;
    for (int k = 0; k < N_FACES; k++)
        if (faces[k].female == female && n++ == want) f = &faces[k];
    l->face = f->res;
    new_hair(l, f, key + 6);
    for (int j = 0; j < 4; j++)   // skin, lips and eyes from the presets of that body type
        if (j != 1) l->color[j] = a_preset(key + 20 + (uint64_t)j, female)->color[j];
    natural_hair(l, key + 25);
    l->mole = unit(key + 30) < 0.25 ? (uint8_t)between(key + 31, 1, f->mole_max) : 0;
    l->freckle = unit(key + 32) < 0.15 ? (uint8_t)between(key + 33, 1, f->freckle_max) : 0;
    l->rouge = unit(key + 34) < (female ? 0.30 : 0.08) ? (uint8_t)between(key + 35, 1, f->rouge_max) : 0;
    l->scar = unit(key + 36) < (female ? 0.04 : 0.10) ? (uint8_t)between(key + 37, 1, f->scar_max) : 0;
    l->paint = unit(key + 38) < 0.04 ? (uint8_t)between(key + 39, 1, f->paint_max) : 0;
    l->beard = !female && f->beard_type && unit(key + 40) < 0.4 ? (uint8_t)between(key + 41, 1, 3) : 0;
    l->eye = unit(key + 42) < 0.75 ? l->eye : (uint8_t)between(key + 43, 1, f->eye_max);
    l->scale = (uint8_t)middling(key + 44, f->scale_min, f->scale_max);
    if (female) {
        unsigned lo = f->bust_min > 80 ? f->bust_min : 80, hi = f->bust_max < 125 ? f->bust_max : 125;
        l->bust[0] = (uint8_t)middling(key + 46, lo, hi), l->bust[1] = l->bust[2] = l->bust[0];
    }
    l->voice = voices[female][pick(key + 48, (unsigned)nvoices[female])];
    if (style < 0.85) return;
    // bold: an unusual hair color (a vivid preset's, or anywhere in the palette), maybe eyes too, face paint more
    // often, the ends of the height range
    const Look *v = &presets[pick(key + 49, N_PRESETS)];
    if (!natural_hair_colour(v->color[5]) && unit(key + 50) < 0.6) l->color[5] = v->color[5], l->color[6] = v->color[6];
    else l->color[5] = (uint16_t)pick(key + 51, 1536), l->color[6] = (uint16_t)(l->color[5] + 432);   // presets' step
    if (unit(key + 52) < 0.4) l->color[3] = (uint16_t)pick(key + 53, 2048);
    if (unit(key + 54) < 0.35) l->paint = (uint8_t)between(key + 55, 1, f->paint_max);
    if (unit(key + 56) < 0.5) l->scale = unit(key + 57) < 0.5 ? f->scale_min : f->scale_max;
}

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }

// The avatar's beard byte (+0x44, the save's look +0x57) holds the creator's two switches: 0x40 the beard, 0x20 the
// mustache (found 2026-11-24 from creator avatars confirmed with the beard only, 0x40, and with both, 0x60, then drawn
// on squad members; low values draw nothing). DEF_PcList's Beard column counts them as bit 0 beard, bit 1 mustache (presets
// give 3, both, or 1). A face offers what its HigeType allows: 0 nothing (every female face, and M1), 1 the beard
// only (M2, M3), 2 both (M4 to M7), as the creator's Hair page shows.
static uint8_t beard_byte(const Face *f, unsigned v) {
    if (!f || f->female || !f->beard_type) return 0;
    uint8_t b = (uint8_t)((v & 1 ? 0x40 : 0) | (v & 2 ? 0x20 : 0));
    return f->beard_type == 1 ? b & 0x40 : b;
}

void sim_look_put(uint8_t *avatar, uint64_t key, int hint) {
    if (!ready) return;
    Look l;
    make(&l, key, hint);
    put16(avatar + 0x24, l.face), put16(avatar + 0x26, l.hair), put16(avatar + 0x28, l.hair_opt);
    avatar[0x2a] = l.mole, avatar[0x2b] = l.freckle, avatar[0x2c] = l.rouge, avatar[0x2d] = l.scar;
    avatar[0x2e] = l.paint, avatar[0x2f] = l.eye, avatar[0x30] = l.female ? 2 : 1, avatar[0x31] = 0;
    avatar[0x32] = l.scale, avatar[0x33] = l.voice;
    for (int j = 0; j < 8; j++) put16(avatar + 0x34 + 2 * j, l.color[j]);
    avatar[0x44] = beard_byte(face_of(l.face), l.beard), avatar[0x45] = l.bust[0], avatar[0x46] = l.bust[1], avatar[0x47] = l.bust[2];
    avatar[0x48] = 1;
}

// A standout's look on top of the generated one (sim_online.c fill_record, after sim_look_put with the standout's body
// type): hair color from the natural list, beard (only on a face that has one), scar and freckles (the face's first
// one), and height (a percent, or the face's least or most), always within the face's own limits.
// The n-th hairstyle (1-based) of a face's set, or 0 when it has fewer.
static uint16_t nth_hair(const Face *f, int n, uint16_t *opt) {
    for (int h = 0; h < nhairs; h++)
        if (hairs[h].set == f->set && --n == 0) return *opt = 0, hairs[h].res;
    return 0;
}

// Put face f on the avatar with hairstyle style (1-based within the face's set; 0: one picked from seed x). The old
// face's marks may be past the new face's limits, and values outside them can crash the model load, so they are clamped;
// a change of body type also takes a voice and bust size of the new type.
static void put_face(uint8_t *avatar, const Face *f, int style, uint64_t x) {
    Look l = {0};
    if (style) l.hair = nth_hair(f, style, &l.hair_opt);
    if (!l.hair) new_hair(&l, f, x);
    put16(avatar + 0x24, f->res), put16(avatar + 0x26, l.hair), put16(avatar + 0x28, l.hair_opt);
    if (avatar[0x2a] > f->mole_max) avatar[0x2a] = f->mole_max;
    if (avatar[0x2b] > f->freckle_max) avatar[0x2b] = f->freckle_max;
    if (avatar[0x2c] > f->rouge_max) avatar[0x2c] = f->rouge_max;
    if (avatar[0x2d] > f->scar_max) avatar[0x2d] = f->scar_max;
    if (avatar[0x2e] > f->paint_max) avatar[0x2e] = f->paint_max;
    if (avatar[0x2f] > f->eye_max) avatar[0x2f] = f->eye_max;
    if (avatar[0x32] < f->scale_min) avatar[0x32] = f->scale_min;
    if (avatar[0x32] > f->scale_max) avatar[0x32] = f->scale_max;
    if ((avatar[0x30] == 2) != f->female) {
        avatar[0x30] = f->female ? 2 : 1, avatar[0x33] = voices[f->female][0];
        avatar[0x44] = 0, avatar[0x45] = avatar[0x46] = avatar[0x47] = f->female ? 100 : 0;
    }
}

// The n-th face (1-based) of a body type, as the standouts' table counts them.
static const Face *nth_face(int female, int n) {
    for (int k = 0; k < N_FACES; k++)
        if (faces[k].female == female && --n == 0) return &faces[k];
    return NULL;
}

// Creator preset n (1-28, DEF_PcList rows 109..136, as the creator offers them) put on the avatar as it is, the beard
// byte in the record's bits (a standout's chosen look, sim_look_style). 0 when n is out of range or the lists aren't read.
int sim_look_preset(uint8_t *avatar, int n) {
    if (!ready || n < 1 || n > N_PRESETS) return 0;
    const Look *l = &presets[n - 1];
    put16(avatar + 0x24, l->face), put16(avatar + 0x26, l->hair), put16(avatar + 0x28, l->hair_opt);
    avatar[0x2a] = l->mole, avatar[0x2b] = l->freckle, avatar[0x2c] = l->rouge, avatar[0x2d] = l->scar;
    avatar[0x2e] = l->paint, avatar[0x2f] = l->eye, avatar[0x30] = l->female ? 2 : 1, avatar[0x31] = 0;
    avatar[0x32] = l->scale, avatar[0x33] = l->voice;
    for (int j = 0; j < 8; j++) put16(avatar + 0x34 + 2 * j, l->color[j]);
    avatar[0x44] = beard_byte(face_of(l->face), l->beard);
    avatar[0x45] = l->bust[0], avatar[0x46] = l->bust[1], avatar[0x47] = l->bust[2];
    return 1;
}

void sim_look_style(uint8_t *avatar, const SimStandoutLook *s) {
    if (!ready || !s) return;
    const Face *f = face_of((uint16_t)(avatar[0x24] | avatar[0x25] << 8));
    if (!f) return;
    const Face *own = s->face ? nth_face(s->female, s->face) : NULL;   // the face picked for them
    if (s->preset && sim_look_preset(avatar, s->preset)) {   // a whole creator preset (chosen presets)
        f = face_of((uint16_t)(avatar[0x24] | avatar[0x25] << 8));
        if (!f) return;
        uint16_t opt, h = s->style ? nth_hair(f, s->style, &opt) : 0;
        if (h) put16(avatar + 0x26, h), put16(avatar + 0x28, opt);
    } else if (own) f = own, put_face(avatar, f, s->style, (uint64_t)avatar[0x26] * 0x9E3779B97F4A7C15ull);
    else if (s->beard && !s->female && !f->beard_type) {   // a bearded sketch needs a face that takes a beard
        unsigned n = 0;
        for (int k = 0; k < N_FACES; k++) n += !faces[k].female && faces[k].beard_type;
        unsigned want = n ? (unsigned)(avatar[0x26] % n) : 0;   // fixed per standout (from its hairstyle)
        for (int k = 0; k < N_FACES && n; k++)
            if (!faces[k].female && faces[k].beard_type && want-- == 0) f = &faces[k];
        put_face(avatar, f, s->style, (uint64_t)avatar[0x26] * 0x9E3779B97F4A7C15ull);
    } else if (s->style) {
        uint16_t opt, h = nth_hair(f, s->style, &opt);
        if (h) put16(avatar + 0x26, h), put16(avatar + 0x28, opt);
    }
    if (s->hair < sizeof natural_hairs / sizeof *natural_hairs)
        put16(avatar + 0x34 + 2 * 5, natural_hairs[s->hair][0]), put16(avatar + 0x34 + 2 * 6, natural_hairs[s->hair][1]);
    // a sketch's beard (all the face offers), scar and freckles; over a preset they only add to its own
    if (!s->preset || s->beard) avatar[0x44] = s->beard ? beard_byte(f, 3) : 0;
    if (!s->preset || s->scar) avatar[0x2d] = s->scar && f->scar_max ? 1 : 0;
    if (!s->preset || s->freckle) avatar[0x2b] = s->freckle && f->freckle_max ? 1 : 0;
    int h = s->height == -1 ? f->scale_min : s->height == -2 ? f->scale_max : s->height;
    if (h) avatar[0x32] = (uint8_t)(h < f->scale_min ? f->scale_min : h > f->scale_max ? f->scale_max : h);
}

// Test knob XCX_SIM_FACES=<face>[:<first style>]: a lineup to pick standouts' faces and hairstyles from pictures.
// <face> 1..14 (the creator's faces, female first, as the standouts' table counts them: female 1..7 = 1..7, male
// 1..7 = 8..14): squad row i wears that face with hairstyle <first style> + i. <face> F or M (F:<first>, M:<first>):
// row i wears face <first> + i of that body type (counted round past the 7th) with its first hairstyle. Each row is named after what it shows
// ("F3 hair 2"), so the Player List and the Status screen say which is which. <face>:beard (e.g. 10:beard): row i
// wears that face with its first hairstyle and, by row, no facial hair, the beard, the mustache, both. The first
// call logs each face's beard type (MNU_AvatarCharList HigeType) and the presets' beard values. Returns 1 when it
// changed the row.
int sim_look_lineup(uint8_t *avatar, int row) {
    const char *e = cfg_get("XCX_SIM_FACES");
    if (!ready || !e || !*e) return 0;
    int female, n, style, beard = -1;
    static int told;
    if (!told) {
        told = 1;
        for (int k = 0, nf = 0, nm = 0; k < N_FACES; k++)
            rt_log("sim looks: face %c%d (res %u): beard type %u", faces[k].female ? 'F' : 'M',
                   faces[k].female ? ++nf : ++nm, faces[k].res, faces[k].beard_type);
        for (int k = 0; k < N_PRESETS; k++)
            rt_log("sim looks: preset %d: %s, face res %u, hair %u, beard %u", k + 1, presets[k].female ? "female" : "male",
                   presets[k].face, presets[k].hair, presets[k].beard);
    }
    if (!strncmp(e, "presets:", 8)) {   // presets:<n>,<n>,...: row i wears creator preset n as it is (1-28)
        const char *q = e + 8;
        for (int k = 0; k < row && q; k++) q = strchr(q, ','), q = q ? q + 1 : NULL;
        int pn = q ? atoi(q) : 0;
        if (pn < 1 || pn > N_PRESETS) return 0;
        const Look *l = &presets[pn - 1];
        put16(avatar + 0x24, l->face), put16(avatar + 0x26, l->hair), put16(avatar + 0x28, l->hair_opt);
        avatar[0x2a] = l->mole, avatar[0x2b] = l->freckle, avatar[0x2c] = l->rouge, avatar[0x2d] = l->scar;
        avatar[0x2e] = l->paint, avatar[0x2f] = l->eye, avatar[0x30] = l->female ? 2 : 1, avatar[0x31] = 0;
        avatar[0x32] = l->scale, avatar[0x33] = l->voice;
        for (int j = 0; j < 8; j++) put16(avatar + 0x34 + 2 * j, l->color[j]);
        avatar[0x44] = beard_byte(face_of(l->face), l->beard), avatar[0x45] = l->bust[0], avatar[0x46] = l->bust[1], avatar[0x47] = l->bust[2];
        char name[0x20];
        int len = snprintf(name, sizeof name, "preset %d beard %u", pn, l->beard);
        memcpy(avatar, name, sizeof name), memcpy(avatar + 0x20, &len, 4);
        memcpy(avatar - 0x30, avatar, 0x20);
        rt_log("sim looks: lineup row %d: preset %d (face %u, hair %u, beard %u, colours %u %u %u %u %u %u %u %u)", row, pn,
               l->face, l->hair, l->beard, l->color[0], l->color[1], l->color[2], l->color[3], l->color[4], l->color[5],
               l->color[6], l->color[7]);
        return 1;
    }
    if (strstr(e, ":beard")) {
        int face = atoi(e);
        if (face < 1 || face > 14) return 0;
        female = face <= 7, n = female ? face : face - 7, style = 1, beard = (int[]){0, 0x40, 0x20, 0x60}[row % 4];
    } else if (*e == 'F' || *e == 'M')
        female = *e == 'F', n = ((e[1] == ':' ? atoi(e + 2) : 1) - 1 + row) % 7 + 1, n = n < 1 ? 1 : n, style = 1;
    else {
        int face = atoi(e), first = strchr(e, ':') ? atoi(strchr(e, ':') + 1) : 1;
        if (face < 1 || face > 14) return 0;
        female = face <= 7, n = female ? face : face - 7, style = first + row;
    }
    const Face *f = nth_face(female, n);
    if (!f) return 0;
    put_face(avatar, f, style, 0);
    char name[0x20];
    uint16_t opt;
    int has = nth_hair(f, style, &opt) != 0, len;
    if (beard >= 0) {
        avatar[0x44] = (uint8_t)beard;
        static const char *const what[4] = {"none", "beard", "mustache", "both"};
        len = snprintf(name, sizeof name, "%c%d %s", female ? 'F' : 'M', n, what[row % 4]);
    } else
        len = snprintf(name, sizeof name, "%c%d hair %d%s", female ? 'F' : 'M', n, style, has ? "" : "?");
    memcpy(avatar, name, sizeof name), memcpy(avatar + 0x20, &len, 4);
    memcpy(avatar - 0x30, avatar, 0x20);   // the name the list and Status show (block +0x18)
    rt_log("sim looks: lineup row %d: face %c%d (res %u), hairstyle %d%s", row, female ? 'F' : 'M', n, f->res, style,
           has ? "" : " (the face has fewer; a picked one)");
    return 1;
}
