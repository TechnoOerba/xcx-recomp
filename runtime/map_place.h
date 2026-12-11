// Game models placed by reference (docs/map-mods.md, "Game models by reference"): a map mod names a prop of a prop group
// and where it stands; the overlay (runtime/map_overlay.c) adds the instances to that group's chunk, built from the
// player's own map data while the game runs. The mod carries no model data.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t prop;      // a prop of the group's prop list
    float pos[3];       // where its origin goes (or its lowest point, with base)
    float yaw;          // degrees, turned about +y (the same sense as the game's camera yaw: 90 = toward +x)
    float scale;        // uniform
    uint8_t base;       // pos[1] is the height of the model's lowest point, not of its origin
} MapPlace;

// A prop group chunk (unpacked) holding only the placements, for an added group entry of their own: the source
// chunk's models, materials and shaders as they are, and in place of its instances, render tree and stream boxes,
// for each placement a copy of the group's first instance of that prop (turned, scaled, moved), a render leaf with
// the draw distance of the source's leaf (times the scale squared), and a twin at the new spot of every stream box
// that holds the source instance (so the model's vertex data and textures stream there, near and far LODs alike).
// The leaves are gathered under a few top-level nodes. *out (malloc'd) is the new chunk; lo/hi the placed
// instances' bounds (for the header's group box; +-INFINITY when np is 0, a group that draws nothing). 0 with why
// set when the chunk isn't a layout this reads or a prop has no instance in the group to copy.
int map_place_group(const uint8_t *chunk, size_t n, const MapPlace *pl, int np, uint8_t **out, size_t *out_n,
                    float lo[3], float hi[3], char *why, size_t why_cap);
