// Game models placed by reference: see map_place.h.
//
// A prop group chunk (map/ma9990.wismda, the chunk a group entry of the header points at), as read here: u32 word 6
// of the chunk is the base B of the part below; every offset in it counts from B. At B, u32 words:
//   1 prop count, 2 prop list offset (8 bytes a prop: LOD list start (low 28 bits), LOD count)
//   3 LOD count, 4 LOD list offset (36 bytes: 8 floats, then the model number in the low 24 bits)
//   5 instance count, 6 instance list offset (108-byte records: a 4x4 matrix (rows = the axes, row 3 = position),
//     position again at +64, bounds centre at +76, radius at +88, prop number (u16) at +92)
//   9 render node count, 10 node list offset, 11 top-level node count (the first nodes of the list). A node, 32 bytes:
//     centre xyz, radius, draw value (about the distance squared it is drawn to), child list offset (u16 node numbers),
//     instance list offset (u32 instance numbers), counts (low u16 children, high u16 instances)
//   19 stream table (word 14 holds the same offset in most groups, something else in some): u32 A offset, A count (u16 vertex data numbers), B offset, B count (u16
//     texture numbers), C offset, C count, C count again. C = boxes of 44 bytes: centre xyz, half-extents xyz, a float,
//     u32 offset of a u16 list into A, u32 offset of a u16 list into B, u32 (A list count << 16 | lo), u32 (hi << 16 |
//     B list count). While the camera is inside a box the game streams the data its lists name: A's values are
//     vertex data numbers, B's texture numbers (of the whole map).
// Above B, in u32 words of the chunk: 3 the model header (+24 model list offset, +28 count; 68-byte models: +0 mesh
// list offset from the header, +4 mesh count; 64-byte meshes: material number u16 at +20), 4 the material header (+0
// list offset, +4 count; 136-byte materials: +60 texture reference list offset, +64 count, both from the header; 4-byte
// references: u16 texture of the group), 8 and 9 the group's texture list offset and count (8 bytes: the low u16 of
// the second u32 is the map's texture number, 0xffff none), 10 and 11 a list of one u32 per model: its vertex data
// number. Every model's vertex data and textures are in the lists of the boxes holding its instances.
// The group's models (word 3 of the chunk) are left alone: placements reuse them. New parts go at the chunk's end;
// the old ones stay where they are, unused.
#include "map_place.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The numbers are worked out in double and rounded to float only where stored, without fused multiply-adds, so
// tools/map_pieces.py place_group gets the same bytes.
#pragma STDC FP_CONTRACT OFF

#define REC 108
#define NODE 32
#define BOX 44

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static float rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static void wrf(uint8_t *p, float v) { memcpy(p, &v, 4); }

// A growing copy of the chunk.
typedef struct { uint8_t *d; size_t n, cap; } Buf;
static int put(Buf *b, const void *src, size_t len, size_t align, size_t *at) {
    size_t a = (b->n + align - 1) & ~(align - 1);
    if (a + len > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < a + len) c *= 2;
        uint8_t *q = realloc(b->d, c);
        if (!q) return 0;
        b->d = q;
        b->cap = c;
    }
    memset(b->d + b->n, 0, a - b->n);
    if (src) memcpy(b->d + a, src, len);
    else memset(b->d + a, 0, len);
    b->n = a + len;
    if (at) *at = a;
    return 1;
}

static int in(size_t n, uint64_t at, uint64_t len) { return at <= n && len <= n - at; }

#define SET_BITS 65536   // vertex data and texture numbers in the stream lists are u16
static void set_bit(uint8_t *set, uint32_t v) { set[v >> 3] |= (uint8_t)(1u << (v & 7)); }
static int has_bit(const uint8_t *set, uint32_t v) { return v < SET_BITS && set[v >> 3] >> (v & 7) & 1; }

// The vertex data (vd) and textures (tex) the models of the placed props use, every LOD, as bit sets over the map's
// numbers (see the top comment). 0 when any of it is outside the chunk: the twins then keep the source's lists whole.
static int used_sets(const uint8_t *src, size_t n, uint32_t B, const MapPlace *pl, int np, uint8_t *vd, uint8_t *tex) {
    const uint8_t *w = src + B;
    uint32_t props = rd32(w + 4), prop_off = rd32(w + 8), lods = rd32(w + 12), lod_off = rd32(w + 16);
    uint32_t mo = rd32(src + 12), mh = rd32(src + 16), tl = rd32(src + 32), tn = rd32(src + 36), vl = rd32(src + 40),
             vn = rd32(src + 44);
    if (!in(n, mo, 32) || !in(n, mh, 8) || !in(n, tl, (uint64_t)tn * 8) || !in(n, vl, (uint64_t)vn * 4)) return 0;
    uint32_t ml = rd32(src + mo + 24), mc = rd32(src + mo + 28), al = rd32(src + mh), ac = rd32(src + mh + 4);
    if (!in(n, (uint64_t)mo + ml, (uint64_t)mc * 68) || !in(n, (uint64_t)mh + al, (uint64_t)ac * 136)) return 0;
    for (int k = 0; k < np; k++) {
        if (pl[k].prop >= props) return 0;
        uint32_t lb = rd32(src + B + prop_off + 8 * (size_t)pl[k].prop) & 0x0fffffff;
        uint32_t lc = rd32(src + B + prop_off + 8 * (size_t)pl[k].prop + 4);
        if (lb > lods || lc > lods - lb) return 0;
        for (uint32_t l = 0; l < lc; l++) {
            uint32_t model = rd32(src + B + lod_off + 36 * (size_t)(lb + l) + 32) & 0xffffff;
            if (model >= mc || model >= vn || rd32(src + vl + 4 * (size_t)model) >= SET_BITS) return 0;
            set_bit(vd, rd32(src + vl + 4 * (size_t)model));
            const uint8_t *md = src + mo + ml + 68 * (size_t)model;
            uint32_t meshes = rd32(md), count = rd32(md + 4);
            if (!in(n, (uint64_t)mo + meshes, (uint64_t)count * 64)) return 0;
            for (uint32_t j = 0; j < count; j++) {
                uint32_t mat = (uint32_t)(src[mo + meshes + 64 * (size_t)j + 20] | src[mo + meshes + 64 * (size_t)j + 21] << 8);
                if (mat >= ac) return 0;
                const uint8_t *ma = src + mh + al + 136 * (size_t)mat;
                uint32_t ro = rd32(ma + 60), rc = rd32(ma + 64);
                if (!in(n, (uint64_t)mh + ro, (uint64_t)rc * 4)) return 0;
                for (uint32_t r = 0; r < rc; r++) {
                    uint32_t t = (uint32_t)(src[mh + ro + 4 * (size_t)r] | src[mh + ro + 4 * (size_t)r + 1] << 8);
                    if (t >= tn) return 0;
                    uint32_t g = rd32(src + tl + 8 * (size_t)t + 4) & 0xffff;
                    if (g != 0xffff) set_bit(tex, g);
                }
            }
        }
    }
    return 1;
}

// row vector v times the turn-and-scale matrix (about +y)
static void turn(const double v[3], double c, double s, double k, double o[3]) {   // o may be v
    double x = v[0], y = v[1], z = v[2];
    o[0] = (x * c + z * s) * k;
    o[1] = y * k;
    o[2] = (-x * s + z * c) * k;
}

int map_place_group(const uint8_t *src, size_t n, const MapPlace *pl, int np, uint8_t **out, size_t *out_n,
                    float lo[3], float hi[3], char *why, size_t why_cap) {
#define FAIL(...)                                  \
    do {                                           \
        snprintf(why, why_cap, __VA_ARGS__);       \
        free(b.d);                                 \
        free(twins);                               \
        free(sets);                                \
        free(sub);                                 \
        return 0;                                  \
    } while (0)
    Buf b = {0};
    double *twins = NULL;    // per source stream box: the low and high corners its twin covers, and 1 once used
    uint8_t *sets = NULL;    // a twin's placed models' vertex data and textures (used_sets)
    MapPlace *sub = NULL;    // the placements whose source instance a stream box holds
    size_t ntw = 0;
    *out = NULL;
    if (np < 0) FAIL("no placements");
    if (n < 28 || !in(n, rd32(src + 24), 80)) FAIL("not a prop group chunk");
    const uint32_t B = rd32(src + 24);
    const uint8_t *w = src + B;
    uint32_t props = rd32(w + 4), prop_off = rd32(w + 8), lods = rd32(w + 12), lod_off = rd32(w + 16);
    uint32_t ic = rd32(w + 20), io = rd32(w + 24), cnt = rd32(w + 36), noff = rd32(w + 40), top = rd32(w + 44);
    uint32_t st = rd32(w + 76);
    if (!in(n, (uint64_t)B + io, (uint64_t)ic * REC) || !in(n, (uint64_t)B + noff, (uint64_t)cnt * NODE) || top > cnt ||
        !in(n, (uint64_t)B + st, 28) || !in(n, (uint64_t)B + prop_off, (uint64_t)props * 8) ||
        !in(n, (uint64_t)B + lod_off, (uint64_t)lods * 36))
        FAIL("a prop group chunk this build doesn't read");
    if (np > 0x7fffffff / REC) FAIL("too many instances");
    // u16 +102 of an instance picks (from 1) an entry of the group's condition table (base word 22: u32 entry list
    // offset and count; an entry is a u32 list offset and count, the list key/value words). The game draws the
    // instance only while the entry's conditions hold, which hides many props at a given point of the story (and
    // value 0 crashes it). A placed copy takes the entry with the fewest conditions, so it shows like the props that
    // are always there; a group without the table keeps the source's value.
    uint16_t cond = 0;
    uint32_t ct = in(n, (uint64_t)B + 88, 4) ? rd32(w + 88) : 0;
    if (ct && in(n, (uint64_t)B + ct, 8)) {
        uint32_t eo = rd32(src + B + ct), en = rd32(src + B + ct + 4), best = UINT32_MAX;
        if (en && en < 0x10000 && in(n, (uint64_t)B + eo, (uint64_t)en * 8))
            for (uint32_t e = 0; e < en; e++)
                if (rd32(src + B + eo + 8 * (size_t)e + 4) < best) best = rd32(src + B + eo + 8 * (size_t)e + 4), cond = (uint16_t)(e + 1);
    }
    const uint8_t *T = src + B + st;
    uint32_t a_off = rd32(T), a_n = rd32(T + 4), b_off = rd32(T + 8), b_n = rd32(T + 12), c_off = rd32(T + 16),
             c_n = rd32(T + 20);
    if (!in(n, (uint64_t)B + c_off, (uint64_t)c_n * BOX) || !in(n, (uint64_t)B + a_off, (uint64_t)a_n * 2) ||
        !in(n, (uint64_t)B + b_off, (uint64_t)b_n * 2))
        FAIL("a stream table this build doesn't read");
    for (uint32_t i = 0; i < c_n; i++) {   // every box's lists inside the chunk (they are copied for twins)
        const uint8_t *x = src + B + c_off + (size_t)BOX * i;
        if (!in(n, (uint64_t)B + rd32(x + 28), (uint64_t)(rd32(x + 36) >> 16) * 2) ||
            !in(n, (uint64_t)B + rd32(x + 32), (uint64_t)(rd32(x + 40) & 0xffff) * 2))
            FAIL("a stream box this build doesn't read");
    }
    twins = calloc(7 * (size_t)(c_n ? c_n : 1), sizeof(double));
    sets = malloc(2 * SET_BITS / 8);
    sub = malloc(sizeof *sub * (size_t)(np ? np : 1));
    if (!twins || !sets || !sub || !put(&b, src, n, 1, NULL)) FAIL("out of memory");
    // the instances: the placed ones only
    size_t new_io;
    if (!put(&b, NULL, (size_t)np * REC, 16, &new_io)) FAIL("out of memory");
    float L[3] = {INFINITY, INFINITY, INFINITY}, H[3] = {-INFINITY, -INFINITY, -INFINITY};
    float *leaf_dv = malloc(sizeof(float) * (size_t)(np ? np : 1));
    if (!leaf_dv) FAIL("out of memory");
    for (int k = 0; k < np; k++) {
        const MapPlace *p = &pl[k];
        uint32_t si = UINT32_MAX;
        for (uint32_t i = 0; i < ic && si == UINT32_MAX; i++)
            if ((uint32_t)(src[B + io + (size_t)REC * i + 92] | src[B + io + (size_t)REC * i + 93] << 8) == p->prop) si = i;
        if (si == UINT32_MAX || p->prop >= props) {
            free(leaf_dv);
            FAIL("prop %u has no instance in this group to place", p->prop);
        }
        if (!(p->scale > 0.001f && p->scale < 1000.0f) || !isfinite(p->pos[0]) || !isfinite(p->pos[1]) ||
            !isfinite(p->pos[2]) || !isfinite(p->yaw)) {
            free(leaf_dv);
            FAIL("placement %d: a number out of range", k);
        }
        const uint8_t *s = src + B + io + (size_t)REC * si;
        uint8_t *r = b.d + new_io + (size_t)REC * (uint32_t)k;
        memcpy(r, s, REC);
        // +96: zero in almost every game instance, a small number in a few (an id the game's scripts may show or
        // hide that instance by); a placed copy is an instance of its own, so it has none
        wr32(r + 96, 0);
        if (cond) memcpy(r + 102, &cond, 2);
        double a = (double)p->yaw * 3.14159265358979323846 / 180.0, c = cos(a), sn = sin(a), K = p->scale;
        double m[16];
        for (int i = 0; i < 16; i++) m[i] = rdf(s + 4 * i);
        for (int i = 0; i < 3; i++) turn(m + 4 * i, c, sn, K, m + 4 * i);
        double y = p->pos[1];
        if (p->base) {   // the lowest corner of the model's box (LOD 0's model), turned, goes to pos[1]
            uint32_t lb = rd32(src + B + prop_off + 8 * (size_t)p->prop) & 0x0fffffff;
            if (lb >= lods) {
                free(leaf_dv);
                FAIL("prop %u: its LOD list is outside the chunk", p->prop);
            }
            uint32_t model = rd32(src + B + lod_off + 36 * (size_t)lb + 32) & 0xffffff;
            uint32_t mo = rd32(src + 12), mlist = in(n, mo, 32) ? rd32(src + mo + 24) : 0, mcount = in(n, mo, 32) ? rd32(src + mo + 28) : 0;
            if (model >= mcount || !in(n, (uint64_t)mo + mlist + 68ull * model, 68)) {
                free(leaf_dv);
                FAIL("prop %u: its model is outside the chunk", p->prop);
            }
            const uint8_t *md = src + mo + mlist + 68 * (size_t)model;
            double mx[3] = {rdf(md + 12), rdf(md + 16), rdf(md + 20)}, mn[3] = {rdf(md + 24), rdf(md + 28), rdf(md + 32)};
            double low = INFINITY;
            for (int cc = 0; cc < 8; cc++) {
                double h = 0;
                for (int i = 0; i < 3; i++) h += ((cc >> i) & 1 ? mx[i] : mn[i]) * m[4 * i + 1];
                if (h < low) low = h;
            }
            y -= low;
        }
        m[12] = p->pos[0];
        m[13] = y;
        m[14] = p->pos[2];
        for (int i = 0; i < 16; i++) m[i] = (float)m[i];   // as stored: the rest is worked out from these
        for (int i = 0; i < 16; i++) wrf(r + 4 * i, (float)m[i]);
        for (int i = 0; i < 3; i++) wrf(r + 64 + 4 * i, (float)m[12 + i]);
        double p0[3], d0[3], d1[3];
        for (int i = 0; i < 3; i++) p0[i] = rdf(s + 64 + 4 * i), d0[i] = rdf(s + 76 + 4 * i) - p0[i];
        turn(d0, c, sn, K, d1);
        float rad = (float)(rdf(s + 88) * K);
        for (int i = 0; i < 3; i++) {
            float ce = (float)(m[12 + i] + d1[i]);
            wrf(r + 76 + 4 * i, ce);
            if (ce - rad < L[i]) L[i] = ce - rad;
            if (ce + rad > H[i]) H[i] = ce + rad;
        }
        wrf(r + 88, rad);
        // the source's leaf (the smallest node listing it) gives the draw distance
        float dv = 290000.0f, best = INFINITY;
        for (uint32_t j = 0; j < cnt; j++) {
            const uint8_t *nd = src + B + noff + (size_t)NODE * j;
            uint32_t k2 = rd32(nd + 28), ni = k2 >> 16, lo2 = rd32(nd + 24);
            if (!ni || !in(n, (uint64_t)B + lo2, (uint64_t)ni * 4)) continue;
            for (uint32_t q = 0; q < ni; q++)
                if (rd32(src + B + lo2 + 4 * q) == si && rdf(nd + 12) < best) best = rdf(nd + 12), dv = rdf(nd + 16);
        }
        leaf_dv[k] = (float)(dv * K * K);
        // the stream boxes holding the source instance, moved to the spot (turned with it); the site's twin of a box
        // is the one box covering every placement's copy of it, so the table stays as small as the source's
        for (uint32_t i = 0; i < c_n; i++) {
            const uint8_t *x = src + B + c_off + (size_t)BOX * i;
            int inside = 1;
            for (int q = 0; q < 3; q++) inside &= fabs(p0[q] - rdf(x + 4 * q)) <= rdf(x + 12 + 4 * q);
            if (!inside) continue;
            double off[3], o2[3], e[3] = {rdf(x + 12), rdf(x + 16), rdf(x + 20)}, ce[3], re[3];
            for (int q = 0; q < 3; q++) off[q] = rdf(x + 4 * q) - p0[q];
            turn(off, c, sn, 1.0, o2);
            for (int q = 0; q < 3; q++) ce[q] = m[12 + q] + o2[q];
            re[0] = fabs(c) * e[0] + fabs(sn) * e[2];
            re[1] = e[1];
            re[2] = fabs(sn) * e[0] + fabs(c) * e[2];
            double *u = twins + 7 * (size_t)i;
            if (!u[6]) {
                for (int q = 0; q < 3; q++) u[q] = INFINITY, u[3 + q] = -INFINITY;
                u[6] = 1;
                ntw++;
            }
            for (int q = 0; q < 3; q++) {
                if (ce[q] - re[q] < u[q]) u[q] = ce[q] - re[q];
                if (ce[q] + re[q] > u[3 + q]) u[3 + q] = ce[q] + re[q];
            }
        }
    }
    // render nodes: one leaf per placement, gathered 8 to a parent level by level until at most 4 nodes are left for
    // the top level, as the game's groups have a few top-level nodes over a tree (many top-level leaves crashed the
    // game's tree walk at load). Nodes are numbered from the top level down, the leaves last.
    int levels = 1, total = np, at_level[16] = {np};
    while (at_level[levels - 1] > 4 && levels < 16) {
        at_level[levels] = (at_level[levels - 1] + 7) / 8;
        total += at_level[levels++];
    }
    if (cnt > 0xffff || (uint64_t)total > 0xffff) {
        free(leaf_dv);
        FAIL("too many render nodes");
    }
    int first[16];   // the node number of each level's first node; level levels-1 is the top
    for (int l = levels - 1, at = 0; l >= 0; at += at_level[l--]) first[l] = at;
    size_t ids_at, nodes_at;
    if (!put(&b, NULL, (size_t)np * 4, 4, &ids_at)) {
        free(leaf_dv);
        FAIL("out of memory");
    }
    for (int k = 0; k < np; k++) wr32(b.d + ids_at + 4 * (size_t)k, (uint32_t)k);
    size_t *kids_at = calloc((size_t)(total ? total : 1), sizeof *kids_at);
    if (!kids_at) {
        free(leaf_dv);
        FAIL("out of memory");
    }
    for (int l = 1; l < levels; l++)   // each parent's child list: the next 8 (or fewer) nodes of the level below
        for (int q = 0; q < at_level[l]; q++) {
            int nk = at_level[l - 1] - 8 * q < 8 ? at_level[l - 1] - 8 * q : 8;
            uint8_t kids[16];
            for (int c = 0; c < nk; c++) {
                kids[2 * c] = (uint8_t)(first[l - 1] + 8 * q + c);
                kids[2 * c + 1] = (uint8_t)((first[l - 1] + 8 * q + c) >> 8);
            }
            if (!put(&b, kids, (size_t)nk * 2, 4, &kids_at[first[l] + q])) {
                free(kids_at);
                free(leaf_dv);
                FAIL("out of memory");
            }
        }
    if (!put(&b, NULL, (size_t)total * NODE, 16, &nodes_at)) {
        free(kids_at);
        free(leaf_dv);
        FAIL("out of memory");
    }
    for (int k = 0; k < np; k++) {
        uint8_t *nd = b.d + nodes_at + (size_t)NODE * (uint32_t)(first[0] + k);
        memcpy(nd, b.d + new_io + (size_t)REC * (uint32_t)k + 76, 16);   // the record's centre and radius
        wrf(nd + 16, leaf_dv[k]);
        wr32(nd + 24, (uint32_t)(ids_at + 4 * (size_t)k - B));
        wr32(nd + 28, 1u << 16);
    }
    // a parent: the sphere holding its children's; its draw distance reaches as far as any child's does from the
    // parent's centre (the game's own nodes: sqrt(draw value) = max over children of sqrt(theirs) + their distance),
    // so a parent over a spread-out site is not culled while a child near the camera should be drawn
    for (int l = 1; l < levels; l++)
        for (int q = 0; q < at_level[l]; q++) {
            int nk = at_level[l - 1] - 8 * q < 8 ? at_level[l - 1] - 8 * q : 8;
            const uint8_t *ch = b.d + nodes_at + (size_t)NODE * (uint32_t)(first[l - 1] + 8 * q);
            double lo2[3] = {INFINITY, INFINITY, INFINITY}, hi2[3] = {-INFINITY, -INFINITY, -INFINITY}, c[3], r = 0;
            double dv = 0;
            for (int e = 0; e < nk; e++)
                for (int a = 0; a < 3; a++) {
                    double v = rdf(ch + NODE * e + 4 * a), rr = rdf(ch + NODE * e + 12);
                    if (v - rr < lo2[a]) lo2[a] = v - rr;
                    if (v + rr > hi2[a]) hi2[a] = v + rr;
                }
            for (int a = 0; a < 3; a++) c[a] = (lo2[a] + hi2[a]) / 2;
            for (int e = 0; e < nk; e++) {
                double dx = rdf(ch + NODE * e) - c[0], dy = rdf(ch + NODE * e + 4) - c[1], dz = rdf(ch + NODE * e + 8) - c[2];
                double dist = sqrt(dx * dx + dy * dy + dz * dz), reach = dist + rdf(ch + NODE * e + 12);
                double far = sqrt((double)rdf(ch + NODE * e + 16)) + dist;
                if (reach > r) r = reach;
                if (far * far > dv) dv = far * far;
            }
            uint8_t *nd = b.d + nodes_at + (size_t)NODE * (uint32_t)(first[l] + q);
            for (int a = 0; a < 3; a++) wrf(nd + 4 * a, (float)c[a]);
            wrf(nd + 12, (float)r);
            wrf(nd + 16, (float)dv);
            wr32(nd + 20, (uint32_t)(kids_at[first[l] + q] - B));
            wr32(nd + 28, (uint32_t)nk);
        }
    free(kids_at);
    free(leaf_dv);
    // stream table: the twins only, in the source's box order, each with its own copy of the source box's two lists,
    // cut to the entries the placed props' models use (a source box lists a whole district's data)
    size_t boxes_at, table_at;
    if (!put(&b, NULL, ntw * BOX, 4, &boxes_at)) FAIL("out of memory");
    for (uint32_t i = 0, k = 0; i < c_n; i++) {
        const double *u = twins + 7 * (size_t)i;
        if (!u[6]) continue;
        const uint8_t *x = src + B + c_off + (size_t)BOX * i;
        uint8_t t[BOX];
        memcpy(t, x, BOX);
        for (int q = 0; q < 3; q++) {
            wrf(t + 4 * q, (float)((u[q] + u[3 + q]) / 2));
            wrf(t + 12 + 4 * q, (float)((u[3 + q] - u[q]) / 2));
        }
        size_t l1, l2;
        uint32_t n1 = rd32(t + 36) >> 16, n2 = rd32(t + 40) & 0xffff, o1 = rd32(t + 28), o2 = rd32(t + 32);
        if (!put(&b, src + B + o1, (size_t)n1 * 2, 4, &l1) || !put(&b, src + B + o2, (size_t)n2 * 2, 4, &l2))
            FAIL("out of memory");
        // the placements whose source instance this box holds (the same test that made the twin)
        int ns = 0;
        for (int k = 0; k < np; k++) {
            uint32_t si = UINT32_MAX;
            for (uint32_t j = 0; j < ic && si == UINT32_MAX; j++)
                if ((uint32_t)(src[B + io + (size_t)REC * j + 92] | src[B + io + (size_t)REC * j + 93] << 8) == pl[k].prop) si = j;
            int inside = 1;
            for (int q = 0; q < 3; q++)
                inside &= fabs((double)rdf(src + B + io + (size_t)REC * si + 64 + 4 * q) - rdf(x + 4 * q)) <= rdf(x + 12 + 4 * q);
            if (inside) sub[ns++] = pl[k];
        }
        memset(sets, 0, 2 * SET_BITS / 8);
        if (used_sets(src, n, B, sub, ns, sets, sets + SET_BITS / 8)) {
            uint32_t k1 = 0, k2 = 0;
            for (uint32_t j = 0; j < n1; j++) {
                uint32_t v = (uint32_t)(b.d[l1 + 2 * j] | b.d[l1 + 2 * j + 1] << 8);
                if (v < a_n && has_bit(sets, (uint32_t)(src[B + a_off + 2 * v] | src[B + a_off + 2 * v + 1] << 8)))
                    memmove(b.d + l1 + 2 * k1++, b.d + l1 + 2 * j, 2);
            }
            for (uint32_t j = 0; j < n2; j++) {
                uint32_t v = (uint32_t)(b.d[l2 + 2 * j] | b.d[l2 + 2 * j + 1] << 8);
                if (v < b_n && has_bit(sets + SET_BITS / 8, (uint32_t)(src[B + b_off + 2 * v] | src[B + b_off + 2 * v + 1] << 8)))
                    memmove(b.d + l2 + 2 * k2++, b.d + l2 + 2 * j, 2);
            }
            memset(b.d + l1 + 2 * k1, 0, 2 * (size_t)(n1 - k1));
            memset(b.d + l2 + 2 * k2, 0, 2 * (size_t)(n2 - k2));
            wr32(t + 36, k1 << 16 | (rd32(t + 36) & 0xffff));
            wr32(t + 40, (rd32(t + 40) & 0xffff0000u) | k2);
            n1 = k1;
            n2 = k2;
        }
        wr32(t + 28, n1 ? (uint32_t)(l1 - B) : a_off);
        wr32(t + 32, n2 ? (uint32_t)(l2 - B) : b_off);
        memcpy(b.d + boxes_at + (size_t)BOX * k++, t, BOX);
    }
    uint8_t tab[28];
    wr32(tab, a_off);
    wr32(tab + 4, a_n);
    wr32(tab + 8, b_off);
    wr32(tab + 12, b_n);
    wr32(tab + 16, (uint32_t)(boxes_at - B));
    wr32(tab + 20, (uint32_t)ntw);
    wr32(tab + 24, (uint32_t)ntw);
    if (!put(&b, tab, 28, 4, &table_at) || !put(&b, NULL, 0, 16, NULL)) FAIL("out of memory");
    if (b.n > 0xffffffffu) FAIL("the chunk would pass 4 GB");
    uint8_t *W = b.d + B;
    wr32(W + 20, (uint32_t)np);
    wr32(W + 24, (uint32_t)(new_io - B));
    wr32(W + 36, (uint32_t)total);
    wr32(W + 40, (uint32_t)(nodes_at - B));
    wr32(W + 44, (uint32_t)at_level[levels - 1]);
    static const int words[] = {7, 8, 15, 16, 17, 18};   // the group's other lists name its own instances: none here
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) wr32(W + 4 * words[i], 0);
    // word 20: a list of the group's instances (by number, the ones with a u16 at +98) and a kind each; a copy's
    // numbers would point past its instances and crash the game as the group loads
    if (in(n, (uint64_t)B + 80, 4)) wr32(W + 80, 0);
    if (rd32(W + 56) == rd32(W + 76)) wr32(W + 56, (uint32_t)(table_at - B));   // word 14: only where it is the table too
    wr32(W + 76, (uint32_t)(table_at - B));
    free(twins);
    free(sets);
    free(sub);
    memcpy(lo, L, sizeof L);
    memcpy(hi, H, sizeof H);
    *out = b.d;
    *out_n = b.n;
    return 1;
#undef FAIL
}
