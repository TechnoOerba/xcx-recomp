// Simulated online's squad (sim_online.c): the BLADEs who stand in for the other players. A pool of 512 generated
// BLADEs, 64 per division (a name, a habit), the same for a profile; the squad is the ones online now, up to 32 as
// online. Its size follows the local clock per Squad activity setting, from an overnight floor to the evening peak
// Quiet floor 3, weekend peak 14; Steady
// floor 7, peak 24; Lively floor 12, full most evenings; weekdays reach 80% of the weekend peak, Friday evening 90%.
// In Living Mira the slots go to the player's division first (70-85% of the squad), then the others; in Classic
// (sim_living) divisions are mixed. Who is in it is drawn per quarter hour, so people come and go.
//
// Squad mates chip in to the running squad task (squad_local.c asks sim_roster_contribute every half minute), so a
// busier squad helps more. Each picks one target and sticks with it until it is done or they go offline,
// then picks another: their division's kind first, easy targets popular and tough ones (the mission
// table's bigger per-target ticket amounts) left to few, except Harriers, who go after the tough ones. Our own names
// and rules; nothing here comes from the game.
#include "cfg.h"
#include "host.h"
#include "sim_cast.h"
#include "platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <time.h>

enum { DIVS = 8, PER_DIV = 64, POOL = DIVS * PER_DIV, SQUAD_MAX = 32 };

static const char *const division_names[DIVS] = {"Pathfinder", "Interceptor", "Harrier", "Reclaimer",
                                                 "Curator", "Prospector", "Outfitter", "Mediator"};

// Names (our own lists): what players called their avatars online was a mix, so the pool's names are
// too: 40% a single first name, 14% first name and surname, 4% an initial and a surname, 5% a first name with a tag
// (Kyra_M, RaviPlays, ines.v), 37% a handle of two word parts typed the ways people type them: one word (Ashwalker)
// 12%, CamelCase (AshWalker) 8%, lowercase (ashwalker) 7%, an underscore (Ash_Walker, ash_walker) 5%, a dot
// (ash.walker) 1%, and with a number on the end (ashwalker92, Nova_04) 4%. A full name reads as a player naming a
// character, so it goes more often to those whose profile line is a quoted phrase and to the dedicated (the level
// they are headed for), less to casual drop-ins: the share stays 14%. Everyone on Mira came from Earth, so first
// names and surnames come from many places. Each full name is used once in the pool; names of the game's own cast
// are never made.
static const char *const first_names[] = {
    "Kyra", "Mateo", "Aiko", "Tomas", "Nadia", "Sol", "Imani", "Felix", "Priya", "Jonah", "Leila", "Ravi", "Ines",
    "Owen", "Mei", "Dario", "Freya", "Kofi", "Anya", "Hugo", "Yara", "Bram", "Selin", "Arjun", "Noor", "Elias",
    "Rosa", "Kenji", "Talia", "Marek", "Zuri", "Luca", "Hana", "Silas", "Amara", "Viktor", "Lena", "Omar", "Sakura",
    "Diego", "Ingrid", "Tariq", "Maya", "Pavel", "Esme", "Ade", "Clara", "Joon", "Farah", "Niko", "Beatriz",
    "Callum", "Asha", "Emil", "Lucia", "Darius", "Signe", "Kwame", "Teo", "Aditi", "Bjorn", "Camila",
    "Dmitri", "Eitan", "Fiona", "Gabriel", "Hiroshi", "Isla", "Jasper", "Keiko", "Lars", "Malik", "Nina", "Oskar",
    "Paola", "Quentin", "Rhea", "Sami", "Thea", "Umar", "Vera", "Wren", "Xavier", "Yusuf", "Zelie", "Abel", "Bianca",
    "Cyrus", "Dalia", "Ezra", "Fatima", "Gideon", "Helga", "Ivan", "Jade", "Kai", "Lyra", "Milo", "Naomi", "Orla",
    "Pedro", "Quinn", "Ronan", "Saoirse", "Tobias", "Uma", "Valentin", "Willa", "Yosef", "Zara", "Ayaan", "Bea",
    "Caio", "Dara", "Elif", "Finn", "Greta", "Hamza", "Ilse", "Jun", "Kalani", "Liam", "Mariam", "Nils", "Olu",
    "Pia", "Rafael", "Sienna", "Tenzin", "Ulla", "Vikram", "Wei", "Ximena", "Yuki", "Zane", "Ayla", "Boris",
    "Chiara", "Duc", "Emre", "Flora", "Goran", "Hye", "Iker", "Jana", "Kian", "Lotte", "Mikael", "Nalani", "Ozan",
    "Petra", "Ren", "Sana", "Tuan", "Una", "Vito", "Wanda", "Yerlan", "Zoya", "Anouk", "Baraka", "Cosmin", "Desta",
    "Eero", "Femi", "Gwen", "Haruto", "Ilya", "Jorge", "Kamala", "Leon", "Meera", "Nuno", "Oona", "Paz", "Rui",
    "Soren", "Tamsin", "Uzma", "Veda", "Wiremu", "Yael", "Zofia", "Aurelio", "Brielle", "Chidi", "Daisuke",
    "Emeka", "Faye", "Gianni", "Hollis", "Idris", "Jovana", "Kemal", "Liesel", "Mattias", "Nuria", "Ottilie",
    // 2026-11-25: more first names, so each is used once across all forms
    "Adaeze", "Alina", "Annika", "Ariadne", "Astrid", "Avani", "Beatrix", "Calla", "Cecile", "Dagny",
    "Delphine", "Divya", "Eilidh", "Elodie", "Emine", "Esra", "Eva", "Fenna", "Gaia", "Hedda", "Hira", "Ida",
    "Ifeoma", "Iolanthe", "Isadora", "Jessa", "Johanna", "Juliet", "Kaia", "Kamila", "Katya", "Laila", "Leona",
    "Liora", "Lucile", "Magnhild", "Malia", "Marisol", "Marta", "Matilde", "Mina", "Nadine", "Nkechi", "Odalys",
    "Olena", "Paloma", "Priyanka", "Rahel", "Renata", "Rina", "Rukmini", "Sabine", "Safiya", "Salma", "Sanne",
    "Serafina", "Shirin", "Solveig", "Suki", "Svetlana", "Tala", "Tove", "Valeria", "Vesna", "Xiadani",
    "Yasmin", "Ysolde", "Zainab", "Zhenya", "Malin", "Noemi", "Adrian", "Akira", "Alarik", "Amadou", "Anders",
    "Anton", "Aram", "Arvid", "Bastian", "Benedek", "Bilal", "Bodhi", "Casimir", "Cedric", "Dagfinn", "Davit",
    "Dimitri", "Eamon", "Edvard", "Emilio", "Enzo", "Fabian", "Faisal", "Florin", "Gaspard", "Gustav", "Hakon",
    "Hassan", "Ignacio", "Isak", "Jabari", "Jakub", "Joaquin", "Kasper", "Kazuki", "Kenzo", "Lorcan", "Lukas",
    "Magnus", "Mahir", "Marco", "Mathis", "Mehmet", "Nikhil", "Nnamdi", "Olaf", "Orhan", "Osric", "Pablo",
    "Pieter", "Raoul", "Rasmus", "Rohan", "Ruben", "Santiago", "Sefa", "Stellan", "Tadeo", "Thiago", "Timur",
    "Torsten", "Ulrich", "Vasil", "Wendell", "Yannick", "Yuto", "Zoltan", "Ansel", "Bertil", "Alex",
    "Avery", "Blair", "Cass", "Dakota", "Eden", "Ellis", "Emery", "Jules", "Kit", "Lane", "Morgan", "Nour",
    "Remy", "Rio", "Robin", "Rowan", "Sasha", "Shay", "Tal", "Yuri", "Ari", "Noa",
};
// First names that clearly read as female or male (the rest, and handles, could be anyone): the squad member's body
// type follows them most of the time (sim_looks.c).
static const char *const female_names[] = {
    "Kyra", "Aiko", "Nadia", "Imani", "Priya", "Leila", "Ines", "Mei", "Freya", "Anya", "Yara", "Selin", "Noor",
    "Rosa", "Talia", "Zuri", "Hana", "Amara", "Lena", "Sakura", "Ingrid", "Maya", "Esme", "Clara", "Farah",
    "Beatriz", "Asha", "Lucia", "Signe", "Aditi", "Camila", "Fiona", "Isla", "Keiko", "Nina", "Paola",
    "Rhea", "Thea", "Vera", "Wren", "Zelie", "Bianca", "Dalia", "Fatima", "Helga", "Jade", "Lyra", "Naomi", "Orla",
    "Saoirse", "Uma", "Willa", "Zara", "Bea", "Elif", "Greta", "Ilse", "Kalani", "Mariam", "Pia", "Sienna", "Ulla",
    "Ximena", "Ayla", "Chiara", "Flora", "Jana", "Lotte", "Nalani", "Petra", "Sana", "Una", "Wanda", "Zoya", "Anouk",
    "Gwen", "Kamala", "Meera", "Oona", "Tamsin", "Uzma", "Veda", "Zofia", "Brielle", "Faye", "Jovana", "Liesel",
    "Nuria", "Ottilie",
    // 2026-11-25: more first names, so each is used once across all forms
    "Adaeze", "Alina", "Annika", "Ariadne", "Astrid", "Avani", "Beatrix", "Calla", "Cecile", "Dagny",
    "Delphine", "Divya", "Eilidh", "Elodie", "Emine", "Esra", "Eva", "Fenna", "Gaia", "Hedda", "Hira", "Ida",
    "Ifeoma", "Iolanthe", "Isadora", "Jessa", "Johanna", "Juliet", "Kaia", "Kamila", "Katya", "Laila", "Leona",
    "Liora", "Lucile", "Magnhild", "Malia", "Marisol", "Marta", "Matilde", "Mina", "Nadine", "Nkechi", "Odalys",
    "Olena", "Paloma", "Priyanka", "Rahel", "Renata", "Rina", "Rukmini", "Sabine", "Safiya", "Salma", "Sanne",
    "Serafina", "Shirin", "Solveig", "Suki", "Svetlana", "Tala", "Tove", "Valeria", "Vesna", "Xiadani",
    "Yasmin", "Ysolde", "Zainab", "Zhenya", "Malin", "Noemi",
    // 2026-11-25: more first names, so each is used once across all forms
    "Adrian", "Akira", "Alarik", "Amadou", "Anders", "Anton", "Aram", "Arvid", "Bastian", "Benedek", "Bilal",
    "Bodhi", "Casimir", "Cedric", "Dagfinn", "Davit", "Dimitri", "Eamon", "Edvard", "Emilio", "Enzo", "Fabian",
    "Faisal", "Florin", "Gaspard", "Gustav", "Hakon", "Hassan", "Ignacio", "Isak", "Jabari", "Jakub", "Joaquin",
    "Kasper", "Kazuki", "Kenzo", "Lorcan", "Lukas", "Magnus", "Mahir", "Marco", "Mathis", "Mehmet", "Nikhil",
    "Nnamdi", "Olaf", "Orhan", "Osric", "Pablo", "Pieter", "Raoul", "Rasmus", "Rohan", "Ruben", "Santiago",
    "Sefa", "Stellan", "Tadeo", "Thiago", "Timur", "Torsten", "Ulrich", "Vasil", "Wendell", "Yannick", "Yuto",
    "Zoltan", "Ansel", "Bertil",
};
static const char *const male_names[] = {
    "Mateo", "Tomas", "Felix", "Jonah", "Ravi", "Owen", "Dario", "Kofi", "Hugo", "Bram", "Arjun", "Elias", "Kenji",
    "Marek", "Luca", "Silas", "Viktor", "Omar", "Diego", "Tariq", "Pavel", "Joon", "Niko", "Callum", "Emil",
    "Darius", "Kwame", "Teo", "Bjorn", "Dmitri", "Eitan", "Gabriel", "Hiroshi", "Jasper", "Lars", "Malik", "Oskar",
    "Quentin", "Umar", "Xavier", "Yusuf", "Abel", "Cyrus", "Ezra", "Gideon", "Ivan", "Milo", "Pedro", "Ronan",
    "Tobias", "Valentin", "Yosef", "Ayaan", "Caio", "Finn", "Hamza", "Liam", "Nils", "Rafael", "Vikram", "Zane",
    "Boris", "Duc", "Emre", "Goran", "Iker", "Kian", "Mikael", "Ozan", "Tuan", "Vito", "Yerlan", "Baraka", "Cosmin",
    "Eero", "Haruto", "Ilya", "Jorge", "Leon", "Nuno", "Rui", "Soren", "Wiremu", "Aurelio", "Chidi", "Daisuke",
    "Emeka", "Gianni", "Idris", "Kemal", "Mattias",
};
static const char *const last_names[] = {
    "Lindqvist", "Moreau", "Tanaka", "Novak", "Haddad", "Fischer", "Mensah", "Kowalski", "Sato", "Alvarez",
    "Iyer", "Dubois", "Petrov", "Nakamura", "Costa", "Holm", "Ferreira", "Quist", "Osei", "Larsen", "Mbeki",
    "Rossi", "Chen", "Duarte", "Kaur", "Andersen", "Yilmaz", "Kim", "Nwosu", "Castillo", "Berg", "Rahman",
    "Silva", "Horvat", "Morales", "Adeyemi", "Bauer", "Cruz", "Delacroix", "Eriksen", "Fontaine", "Garcia",
    "Hashimoto", "Ivanova", "Jensen", "Kapoor", "Laurent", "Moreno", "Nyberg", "Ortega", "Popescu", "Ramos",
    "Schmidt", "Takahashi", "Uchenna", "Vasquez", "Wagner", "Xu", "Yamada", "Zielinski", "Achebe", "Bianchi",
    "Carvalho", "Demir", "Esposito", "Faulkner", "Gallo", "Hoang", "Ishikawa", "Jovanovic", "Lambert", "Medina",
    "Nguyen", "Park", "Rocha", "Santos", "Tran", "Ueda", "Vidal", "Weber", "Yoon", "Zamora", "Akhtar", "Cohen",
    "Dimitrov", "Ekwueme", "Ferraro", "Gupta", "Haugen", "Inoue", "Jaramillo", "Kurt",
    // 2026-11-25: more surnames (each used at most twice), none a standout's
    "Abernathy", "Acosta", "Adebayo", "Agarwal", "Aguilar", "Ahn", "Alexandrou", "Almeida", "Amari", "Anand",
    "Aranda", "Arslan", "Asante", "Babic", "Balogun", "Banerjee", "Barros", "Becker", "Benitez", "Bhatt",
    "Blom", "Bogdan", "Borg", "Bosch", "Calvo", "Campos", "Chaudhry", "Chiba", "Cisse", "Coelho", "Corsi",
    "Dahl", "Dang", "Diallo", "Dlamini", "Dogan", "Dossou", "Engel", "Eze", "Falk", "Farouk", "Feld", "Fonseca",
    "Fujita", "Gallagher", "Gashi", "Greco", "Grieg", "Guerrero", "Halvorsen", "Hamid", "Hartmann", "Herrera",
    "Hussain", "Ibarra", "Ilic", "Jaber", "Jovic", "Kader", "Kamau", "Karlsson", "Kato", "Keller", "Khalil",
    "Kimura", "Koch", "Kovac", "Kruger", "Lacroix", "Lagos", "Lund", "Maalouf", "Machado", "Maddox", "Marin",
    "Matsuda", "Mendes", "Mirza", "Mori", "Murphy", "Nair", "Nilsen", "Nunez", "Obi", "Ozturk", "Pajari",
    "Pereira", "Petit", "Quiroga", "Rana", "Reiss", "Rojas", "Sahin", "Salazar", "Sandoval", "Sharma", "Soto",
    "Strom", "Suzuki", "Tadesse", "Teixeira", "Torres", "Valdez", "Vogel", "Wolff", "Yadav", "Zhou", "Zubiri",
};
static const char *const handle_a[] = {
    "Sky", "Iron", "Drift", "Storm", "Ember", "Frost", "Night", "Sun", "Star", "Void", "Ash", "Glass", "Wild", "Swift",
    "Steel", "Moss", "Rust", "Ghost", "Silver", "Thorn", "Quick", "Deep", "Pale", "Red", "Blue", "Gold", "Shade",
    "Tide", "Stone", "Echo", "Nova", "Flint", "Wolf", "Raven", "Hawk", "Fox", "Lynx", "Moth", "Owl", "Crow", "Viper",
    "Bolt", "Spark", "Cinder", "Gale", "Dusk", "Dawn", "Rune", "Zero", "Lone", "Far", "High", "Long", "Last",
    "Cold", "Bright", "Dark", "Half", "Grim", "Vast", "Rift", "Arc", "Prism", "Orbit", "Comet", "Lumen", "Pulse",
    "Haze", "Mire", "Crag",
};
static const char *const handle_b[] = {
    "reach", "wing", "moth", "runner", "fall", "blade", "strider", "seeker", "walker", "rider", "song", "heart",
    "fang", "claw", "shot", "light", "shade", "born", "breaker", "maker", "hunter", "scout", "warden", "keeper",
    "drifter", "glider", "spark", "storm", "fire", "frost", "stone", "steel", "wind", "tide", "star", "dust",
    "bloom", "thorn", "watch", "guard", "path", "trail", "jack", "kid", "fox", "hawk", "wolf", "rook", "fern",
    "pike", "lance", "bolt", "arc", "line", "core", "byte", "nova", "veil", "crest", "vale", "ridge", "horn", "mark",
    "song", "flare", "gate", "ward", "loop", "dash", "leap",
};
// The game's own cast and other well-known names (handles that spell a famous hero, Nintendo characters): never made
// (compared case-blind against each word of a name, numbers after a handle ignored).
static const char *const reserved[] = {
    "Elma", "Lin", "Lao", "Doug", "Irina", "Gwin", "Lye", "Mia", "Phog", "Celica", "Nagi", "Alexa", "Hope", "Frye",
    "Yelv", "Boze", "Marnie", "Tatsu", "Vandham", "Cross", "Murderess", "Lao", "Dagahn", "Ryyz", "Goetia", "Luxaar",
    "Zelda", "Link", "Samus", "Kirby", "Fox", "Shulk", "Rex", "Pyra", "Mythra", "Noah", "Mio", "Nightwing", "Starfire",
    "Ironheart", "Darkstar", "Nightcrawler", "Ironfist", "Silverhawk", "Nightshade", "Firestar", "Starlight", "Raven",
    "Ghostrider", "Blackwolf", "Wolfsbane",
};
#define COUNT(a) (sizeof a / sizeof *a)

typedef struct {
    char name[40];
    uint8_t division;
    uint8_t sex_hint;   // 0 the name could be anyone's, 1 a male first name, 2 a female one
    float habit;    // how likely this one is to be around compared to others (0.6..1.4)
    float credit;   // part of a count done towards the squad task
    int8_t target;  // the target slot they work on (-1: none yet)
    uint64_t task;  // the task that target belongs to
    uint16_t done;  // counts they added to squad tasks this run (chat variable {tasks})
} Member;

static Member pool[POOL];
static uint64_t seed;
static int ready;

static uint64_t mix(uint64_t x) {   // splitmix64
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull, x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
static double unit(uint64_t x) { return (double)(mix(x) >> 11) / 9007199254740992.0; }

// When the roster was made (unix seconds), kept beside the seed: the pool's levels grow with the days since
// (sim_build.c). A roster file from before this line gets one now.
static uint64_t roster_made;

static void load_or_make_seed(void) {
    const RtConfig *cfg = rt_config();
    char dir[1200], file[1300];
    const char *fixed = cfg_get("XCX_SIM_SEED");   // test knob: this seed (hex), not saved, so a test knows the codes
    if (fixed && *fixed) seed = strtoull(fixed, NULL, 16);
    if (!seed && cfg && cfg->profile) {
        snprintf(dir, sizeof dir, "%s/sim-online", cfg->profile);
        snprintf(file, sizeof file, "%s/roster.txt", dir);
        uint64_t n = 0;
        char *t = (char *)plat_file_read(file, &n);
        if (t) {
            unsigned long long s = 0, m = 0;
            if (sscanf(t, "seed %llx", &s) == 1) seed = s;
            const char *mp = strstr(t, "made ");
            if (mp && sscanf(mp, "made %llu", &m) == 1) roster_made = m;
            free(t);
        }
        if (!seed || !roster_made) {
            if (!seed) plat_random(&seed, sizeof seed);
            if (!seed) seed = (uint64_t)time(NULL) * 2654435761u;
            if (!roster_made) roster_made = (uint64_t)time(NULL);
            char line[96];
            int w = snprintf(line, sizeof line, "seed %016llx\nmade %llu\n", (unsigned long long)seed,
                             (unsigned long long)roster_made);
            plat_file_mkdir_p(dir);
            plat_file_write_atomic(file, line, (size_t)w);
        }
    }
    if (!seed) seed = 0x5eed;
    if (!roster_made) roster_made = (uint64_t)time(NULL);   // a fixed test seed or no profile: from this start
}

// Days since the roster was made (fractional). Test knob XCX_SIM_DAYS=<days>: add that many, to see the pool
// later in its life without waiting.
static void make_pool(void);
double sim_roster_days(void) {
    make_pool();
    uint64_t now = (uint64_t)time(NULL);
    double d = now > roster_made ? (double)(now - roster_made) / 86400.0 : 0;
    const char *e = cfg_get("XCX_SIM_DAYS");
    if (e && *e) d += atof(e);
    return d;
}

// The player's division, read live from the game data object (*(main+0x1dc1408), +0x79acc: 1..8 in division_names
// order; found 2026-11-23 by saving around two division changes at the Network Console), so a change shows in the
// squad at the next quarter hour. -1 when there is none (no save loaded): a mixed squad.
#define GAME_DATA_SLOT 0x1dc1408ull
#define DIVISION_OFF 0x79accull
static int player_division(void) {
    const char *e = cfg_get("XCX_SIM_DIVISION");   // test knob: 1..8, in place of the game's
    int d = e && *e ? atoi(e) : 0;
    if (!d) {
        const RtLoaded *m = ldr_module(0);
        uint64_t g = m ? *(const uint64_t *)(uintptr_t)(m->base + GAME_DATA_SLOT) : 0;
        if (g) d = *(const uint8_t *)(uintptr_t)(g + DIVISION_OFF);
    }
    static int logged = -2;
    int r = d >= 1 && d <= DIVS ? d - 1 : -1;
    if (r != logged) {
        logged = r;
        rt_log("sim online: your division: %s", r >= 0 ? division_names[r] : "none (a mixed squad)");
    }
    return r;
}

#define NAME_MAX 15   // the longest name made (to check against the game's avatar name limit)

static int reserved_word(const char *n) {
    char w[40], joined[40];
    size_t j = 0;
    for (const char *p = n; *p && j + 1 < sizeof joined; p++)   // "Night_wing" is still Nightwing
        if (*p != '_' && *p != '.') joined[j++] = *p;
    joined[j] = 0;
    while (j && joined[j - 1] >= '0' && joined[j - 1] <= '9') joined[--j] = 0;
    for (size_t r = 0; r < COUNT(reserved); r++)
        if (!strcasecmp(joined, reserved[r])) return 1;
    for (const char *p = n; *p;) {
        size_t l = strcspn(p, " _.");
        snprintf(w, sizeof w, "%.*s", (int)l, p);
        for (size_t e = strlen(w); e && w[e - 1] >= '0' && w[e - 1] <= '9';) w[--e] = 0;
        for (size_t r = 0; r < COUNT(reserved); r++)
            if (!strcasecmp(w, reserved[r])) return 1;
        p += l;
        while (*p == ' ' || *p == '_' || *p == '.') p++;
    }
    return 0;
}

// A name for pool member i from key k (the style by the mix above), drawn again while it is too long, reserved or
// already used by an earlier member.
static int name_hint(const char *f) {
    for (size_t j = 0; j < COUNT(female_names); j++)
        if (!strcmp(f, female_names[j])) return 2;
    for (size_t j = 0; j < COUNT(male_names); j++)
        if (!strcmp(f, male_names[j])) return 1;
    return 0;
}

static void lower(char *s) {
    for (; *s; s++)
        if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a');
}

// A number people put after a handle: mostly two digits, a third of them a birth year (88..05), now and then a whole
// year or a long one.
static void handle_number(char *out, size_t cap, uint64_t k) {
    double u = unit(k);
    if (u < 0.08) snprintf(out, cap, "%u", 1985 + (unsigned)(mix(k + 1) % 23));
    else if (u < 0.11) snprintf(out, cap, "%s", (const char *[]){"777", "1337", "404", "999"}[mix(k + 1) % 4]);
    else if (u < 0.40) snprintf(out, cap, "%02u", (88 + (unsigned)(mix(k + 1) % 18)) % 100);
    else snprintf(out, cap, "%u", 1 + (unsigned)(mix(k + 1) % 99));
}

// Two word parts in a typing style: 0 one word (Ashwalker), 1 CamelCase, 2 lowercase, 3 underscore (half of them
// lowercase), 4 a dot (lowercase).
static void word_handle(char *out, size_t cap, const char *a, const char *b, int style, uint64_t k) {
    char bb[24];
    snprintf(bb, sizeof bb, "%s", b);
    if (style == 1 || (style == 3 && unit(k) < 0.5)) bb[0] = (char)(bb[0] - 'a' + 'A');
    snprintf(out, cap, "%s%s%s", a, style == 3 ? "_" : style == 4 ? "." : "", bb);
    if (style == 2 || style == 4 || (style == 3 && bb[0] >= 'a')) lower(out);
}

// Each first name is used once across all its forms (Kyra, Kyra Delacroix, Kyra_M, KyraPlays: only one of them;
// ), and never one a standout's name starts with. An initial and a surname doesn't count.
static uint8_t first_used[COUNT(first_names)];
static uint8_t last_used[COUNT(last_names)];   // a surname at most twice (full names and initials)

static void mark_standout_firsts(void) {
    memset(first_used, 0, sizeof first_used);
    memset(last_used, 0, sizeof last_used);
    if (!sim_living()) return;
    for (int k = 0; k < sim_cast_count(); k++) {
        const char *n = sim_cast_table()[k].name;
        for (size_t j = 0; j < COUNT(first_names); j++) {
            size_t l = strlen(first_names[j]);
            char next = n[l];   // "Ines" in "InesFinds" or "Ines Okonkwo", not in "Inesa"
            if (!strncasecmp(n, first_names[j], l) && !(next >= 'a' && next <= 'z')) first_used[j] = 1;
            const char *key = sim_cast_table()[k].key;   // "ren-taal": Agent_Ren is a Ren too
            if (key && !strncasecmp(key, first_names[j], l) && (key[l] == '-' || !key[l])) first_used[j] = 1;
        }
    }
}

// full: this member's chance of a first name and surname (make_pool weighs it by profile line and level).
static int make_name(char *out, size_t cap, uint64_t k, int i, double full) {
    // the style is drawn once (a taken or too long name draws new parts in the same style, so the shares hold)
    const uint64_t k0 = k;
    const int is_full = unit(k0 + 6) < full;
    const double u0 = unit(k0 + 7) * 86;   // the other styles' shares out of the 86% left
    const int st = (int)(mix(k0 + 13) % 4);
    for (int tries = 0; tries < 64; tries++, k = mix(k + 0x51)) {
        size_t fi = mix(k + 1) % COUNT(first_names);
        size_t li = mix(k + 2) % COUNT(last_names);
        const char *f = first_names[fi], *l = last_names[li];
        const char *a = handle_a[mix(k + 3) % COUNT(handle_a)], *b = handle_b[mix(k + 4) % COUNT(handle_b)];
        int hint = 0;
        char num[8];
        // first names run short near the end of the pool (each is used once): after 40 tries, a one-word handle
        int late = tries >= 40 && (is_full || u0 < 40 || (u0 >= 44 && u0 < 49));
        double u = late ? 55 : u0;
        if (is_full && !late) snprintf(out, cap, "%s %s", f, l), hint = name_hint(f);
        else {
            if (u < 40) snprintf(out, cap, "%s", f), hint = name_hint(f);
            else if (u < 44) snprintf(out, cap, "%c. %s", f[0], l);   // an initial says nothing about the name
            else if (u < 49) {   // a first name with a tag
                double v = unit(k + 10);
                static const char *const tags[] = {"Plays", "GG", "Main", "Go", "TV", "XD"};
                if (v < 0.4) snprintf(out, cap, "%s_%c", f, l[0]);
                else if (v < 0.7) snprintf(out, cap, "%s%s", f, tags[mix(k + 11) % COUNT(tags)]);
                else snprintf(out, cap, "%s.%c", f, l[0]), lower(out);
                hint = name_hint(f);
            } else if (u < 61) word_handle(out, cap, a, b, 0, k + 12);
            else if (u < 69) word_handle(out, cap, a, b, 1, k + 12);
            else if (u < 76) word_handle(out, cap, a, b, 2, k + 12);
            else if (u < 81) word_handle(out, cap, a, b, 3, k + 12);
            else if (u < 82) word_handle(out, cap, a, b, 4, k + 12);
            else {   // with a number: one word, CamelCase, lowercase or an underscore before it
                word_handle(out, cap, a, b, st == 3 ? (int)(mix(k + 14) % 3) : st, k + 12);
                handle_number(num, sizeof num, k + 15);
                size_t n = strlen(out);
                snprintf(out + n, cap - n, "%s%s", st == 3 ? "_" : "", num);
            }
        }
        int uses_first = (is_full && !late) || u < 40 || (u >= 44 && u < 49);
        int uses_last = (is_full && !late) || (!is_full && u >= 40 && u < 44);
        int word = !(is_full && !late) && u >= 49;   // a handle of two word parts
        if (word && !strcasecmp(a, b)) continue;   // never one word twice ("Frostfrost")
        if (strlen(out) > NAME_MAX || reserved_word(out) || (uses_first && first_used[fi]) || (uses_last && last_used[li] >= 2))
            continue;
        int used = 0;
        for (int j = 0; j < i && !used; j++) used = !strcasecmp(pool[j].name, out);
        if (used) continue;
        if (uses_first) first_used[fi] = 1;
        if (uses_last) last_used[li]++;
        return hint;
    }
    snprintf(out, cap, "BLADE %d", i + 1);   // never in practice: 64 draws all taken
    return 0;
}

// ---- the standouts (Living Mira only): 64 hand-shaped BLADEs, 8 in each
// division's first pool slots, and 6 echoes in the next slot of their icon's division, outside the division squads.
// Who they are comes from the cast data (sim_cast.c: the built-in cast embedded from tools/data/sim-online/cast.txt
// and any content packs turned on); each keeps the same pool slot on every start (Standout.place).
#define standouts (sim_cast_table())
#define N_STANDOUTS (sim_cast_count())
_Static_assert(PER_DIV == SIM_CAST_PER_DIV, "sim_cast.h counts the pool's slots per division as sim_roster.c does");
static int16_t standout_at[POOL];   // pool slot -> standout index + 1 (0: an ordinary BLADE)
static int16_t slot_of[SIM_CAST_MAX];

static void place_standouts(void) {
    for (int k = 0; k < N_STANDOUTS; k++) {
        const Standout *s = &standouts[k];
        int slot = s->div * PER_DIV + s->place;
        Member *m = &pool[slot];
        snprintf(m->name, sizeof m->name, "%s", s->name);
        m->sex_hint = s->sex;
        static const float habit[] = {1.4f, 1.3f, 0.9f, 0.35f, 1.0f, 1.2f, 1.2f, 1.0f, 1.0f, 1.0f};
        m->habit = habit[s->sched];
        standout_at[slot] = (int16_t)(k + 1), slot_of[k] = (int16_t)slot;
    }
    rt_log("sim online: %d standouts in the pool (Living Mira)", N_STANDOUTS);
}

// The standout in pool slot id (its index, and its look and gear for the record builders), or -1.
int sim_roster_standout(int id, SimStandoutLook *out) {
    if (id < 0 || id >= POOL || !standout_at[id]) return -1;
    int k = standout_at[id] - 1;
    const Standout *s = &standouts[k];
    if (out) {
        out->lv = s->lv, out->cls = s->cls, out->gear = s->gear, out->female = s->sex == 2, out->hair = s->hair;
        out->beard = s->beard, out->scar = s->scar, out->freckle = s->freckle, out->height = s->height;
        out->face = s->face, out->style = s->style, out->preset = s->preset;
        for (int j = 0; j < 5; j++) out->piece[j] = s->piece[j], out->skill[j] = s->skill[j];
        out->art_lv = s->art_lv, out->skill_lv = s->skill_lv, out->soul = s->soul;
    }
    return k;
}
int sim_roster_standouts(void) { return N_STANDOUTS; }
// The key of the standout in pool slot id ("oskar-vant"; saves and the chat lines name them by it), or NULL.
const char *sim_roster_standout_key(int id) {
    make_pool();
    return id >= 0 && id < POOL && standout_at[id] ? standouts[standout_at[id] - 1].key : NULL;
}
int sim_roster_standout_female(int k) { return k >= 0 && k < N_STANDOUTS && standouts[k].sex == 2; }
const char *sim_roster_standout_piece(int k, int j) { return k >= 0 && k < N_STANDOUTS && j >= 0 && j < 5 ? standouts[k].piece[j] : NULL; }

static void make_pool(void) {
    if (ready) return;
    ready = 1;
    load_or_make_seed();
    // a full name's weight: a quoted profile line 2 (else 0.6), times 0.5 + the level headed for / 99; then scaled so
    // the pool's share stays 14%
    static double w[POOL];
    double sum = 0;
    for (int i = 0; i < POOL; i++) {
        unsigned lv;
        int quote;
        sim_build_name_traits(i, &lv, &quote);
        w[i] = (quote ? 2.0 : 0.6) * (0.5 + lv / 99.0);
        sum += w[i];
    }
    mark_standout_firsts();
    for (int i = 0; i < POOL; i++) {
        Member *m = &pool[i];
        uint64_t k = seed ^ ((uint64_t)i * 0x100000001B3ull);
        double full = 0.14 * w[i] * POOL / sum;
        m->sex_hint = (uint8_t)make_name(m->name, sizeof m->name, k, i, full > 0.5 ? 0.5 : full);
        m->division = (uint8_t)(i / PER_DIV);
        m->habit = (float)(0.6 + 0.8 * unit(k + 5));
        m->credit = 0, m->target = -1, m->task = 0;
    }
    if (sim_living()) place_standouts();
    int mine = player_division();
    rt_log("sim online: pool of %d BLADEs, %d per division (seed %016llx); your division: %s", POOL, PER_DIV,
           (unsigned long long)seed, mine >= 0 ? division_names[mine] : "not known yet (a mixed squad)");
    char codes[DIVS * 24] = "", one[8];
    for (int d = 0, o = 0; d < DIVS; d++) {
        sim_roster_division_passcode(d, one);   // make_pool is done (ready), so this doesn't come back here
        o += snprintf(codes + o, sizeof codes - (size_t)o, "%s%s %s", d ? ", " : "", division_names[d], one);
    }
    rt_log("sim online: division passcodes: %s", codes);   // for tests and support; the game shows them one at a time
}

// ---- squad size: from the overnight floor to the evening peak of the Squad activity setting

typedef struct { float floor, peak; } Activity;

static Activity activity(void) {
    const char *e = cfg_get("XCX_SIM_ACTIVITY");   // the Squad activity row: quiet | steady (default) | lively
    if (e && !strcmp(e, "quiet")) return (Activity){3, 14};
    if (e && !strcmp(e, "lively")) return (Activity){12, 40};   // past 32: full on most evenings
    return (Activity){7, 24};
}

// The day's shape, 0 at the quietest hour and 1 at the evening peak (an evening-heavy curve, smoothed over the hour's
// neighbors).
static double shape(int hour) {
    static const float by_hour[24] = {0.10f, 0.07f, 0.05f, 0.04f, 0.04f, 0.05f, 0.07f, 0.10f, 0.12f, 0.13f, 0.14f, 0.15f,
                                      0.17f, 0.17f, 0.16f, 0.17f, 0.19f, 0.22f, 0.27f, 0.31f, 0.33f, 0.31f, 0.25f, 0.16f};
    static double s[24];
    static int done;
    if (!done) {
        double lo = 1, hi = 0, sm[24];
        for (int h = 0; h < 24; h++) {
            sm[h] = (by_hour[(h + 23) % 24] + 2 * by_hour[h] + by_hour[(h + 1) % 24]) / 4;
            if (sm[h] < lo) lo = sm[h];
            if (sm[h] > hi) hi = sm[h];
        }
        for (int h = 0; h < 24; h++) s[h] = (sm[h] - lo) / (hi - lo);
        done = 1;
    }
    return s[((hour % 24) + 24) % 24];
}

static void local_now(time_t t, int *hour, int *wday) {
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    *hour = tm.tm_hour, *wday = tm.tm_wday;
    const char *e = cfg_get("XCX_SIM_HOUR");   // test knob: pretend the local hour is this
    if (e && *e) *hour = atoi(e) % 24;
}

// For the Global Nemesis pool (sim_nemesis.c): the squad size the curve expects at t, without the quarter hour's
// wobble, for a Squad activity setting (0 quiet, 1 steady, 2 lively; -1 the current one).
int sim_roster_activity(void) {
    Activity a = activity();
    return a.peak < 20 ? 0 : a.peak > 30 ? 2 : 1;
}
double sim_roster_crowd(int64_t t64, int setting) {
    time_t t = (time_t)t64;
    static const Activity by[3] = {{3, 14}, {7, 24}, {12, 40}};
    Activity a = setting >= 0 && setting < 3 ? by[setting] : activity();
    int hour, wday;
    local_now(t, &hour, &wday);
    double day = wday == 0 || wday == 6 ? 1.0 : wday == 5 && hour >= 17 ? 0.9 : 0.8;
    return a.floor + (a.peak * day - a.floor) * shape(hour);
}

static int squad_size(time_t t) {
    int hour, wday;
    local_now(t, &hour, &wday);
    Activity a = activity();
    double day = wday == 0 || wday == 6 ? 1.0 : wday == 5 && hour >= 17 ? 0.9 : 0.8;
    double n = a.floor + (a.peak * day - a.floor) * shape(hour);
    // a quarter hour's own wobble of about one either way, so the count isn't the same every day
    n += (unit(seed ^ (uint64_t)(t / 900) * 0xA24BAED4963EE407ull) - 0.5) * 2;
    if (sim_nemesis_up((int64_t)t)) n += 8;   // a Global Nemesis draws a crowd (up to 32)
    int k = (int)(n + 0.5);
    return k < 1 ? 1 : k > SQUAD_MAX ? SQUAD_MAX : k;
}

// The squad this quarter hour: up to SQUAD_MAX pool indexes in in[], their count returned. Own division first
// (70-85% of the slots), then the others; within each, a draw weighted by habit.
// Play with Friends (sim_online.c sim_join_friend): the squad is the friend you joined, your other friends who are
// online, then BLADEs of your division within ten levels of yours; Quick Assignment and leaving go back to
// your division's squad.
// Mode 0: your division's squad; 1: a friend's squad (host); 2: your private squad; 3: visiting another division's
// squad (host = that division, 0..7), joined with its passcode.
static int mode_friends, host_id = -1;
void sim_roster_set_mode(int friends, int host) { mode_friends = friends, host_id = host; }
int sim_roster_host(void) { return mode_friends == 1 ? host_id : -1; }

// The division whose squad you are in: the one you visit, else your own (-1: none known).
static int squad_division(void) {
    return mode_friends == 3 && host_id >= 0 && host_id < DIVS ? host_id : player_division();
}

// A division squad's passcode: fixed per division, six letters and digits like the private ones. You learn
// them by playing (your own in Squad Details, others from recruiting notices); there is no list of all eight.
void sim_roster_division_passcode(int d, char out[8]) {
    static const char abc[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    make_pool();
    uint64_t r = mix(seed ^ 0xD1F15104ull ^ ((uint64_t)(d + 1) << 40));
    for (int k = 0; k < 6; k++) out[k] = abc[(r >> (5 * k)) & 31];
    out[6] = 0;
}

// The division (0..7) whose squad has this passcode, or -1.
int sim_roster_code_division(const char *code) {
    char own[8];
    for (int d = 0; code && d < DIVS; d++) {
        sim_roster_division_passcode(d, own);
        if (!strcasecmp(code, own)) return d;
    }
    return -1;
}

int sim_roster_own_division(void) { return player_division(); }
int sim_roster_squad_division(void) { return squad_division(); }
int sim_roster_mode(void) { return mode_friends; }
const char *sim_roster_division_name(int d) { return d >= 0 && d < DIVS ? division_names[d] : "?"; }

// Your private squad (Create Private Squad): its passcode and when it was made, kept in <profile>/sim-online/private.txt
// so it stays yours across sessions. It starts with you alone; members of your division within ten levels of yours join
// it over time (one about every twenty minutes, up to the Squad activity's size), as the screen's text promises.
static char priv_code[16];
static uint64_t priv_made;

static void private_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/private.txt", cfg && cfg->profile ? cfg->profile : ".");
}

static void private_load(void) {
    if (priv_code[0]) return;
    char path[1300];
    private_path(path, sizeof path);
    uint64_t n = 0;
    char *t = (char *)plat_file_read(path, &n);
    unsigned long long made = 0;
    if (t && sscanf(t, "%15s %llu", priv_code, &made) == 2 && strlen(priv_code) == 6) priv_made = made;
    else priv_code[0] = 0;   // none yet (or an older, longer one: the game's passcode box takes six)
    free(t);
}

// The passcode of a new private squad (6 letters and digits, no look-alikes: the game's passcode box takes six), saved;
// or the one you have.
const char *sim_roster_private_create(int fresh) {
    make_pool();
    private_load();
    if (fresh || !priv_code[0]) {
        static const char abc[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        uint64_t r;
        plat_random(&r, sizeof r);
        r ^= (uint64_t)time(NULL) * 0x9E3779B97F4A7C15ull;
        for (int k = 0; k < 6; k++) priv_code[k] = abc[(r >> (5 * k)) & 31];
        priv_code[6] = 0;
        priv_made = (uint64_t)time(NULL);
        char path[1300], dir[1300], line[64];
        private_path(path, sizeof path);
        snprintf(dir, sizeof dir, "%s", path);
        char *slash = strrchr(dir, '/');
        if (slash) *slash = 0, plat_file_mkdir_p(dir);
        int w = snprintf(line, sizeof line, "%s %llu\n", priv_code, (unsigned long long)priv_made);
        plat_file_write_atomic(path, line, (size_t)w);
    }
    return priv_code;
}

// A BLADE's own private squad passcode (fixed per BLADE; friends can share theirs with you).
void sim_roster_blade_passcode(int id, char out[8]) {
    static const char abc[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    make_pool();
    uint64_t r = mix(seed ^ 0x9A55C0DEull ^ ((uint64_t)id << 16));
    for (int k = 0; k < 6; k++) out[k] = abc[(r >> (5 * k)) & 31];
    out[6] = 0;
}

// The passcode of the squad you are in (Squad Details): your private squad's, the friend's whose squad it is, or the
// division's (your own or the one you visit); "" when none is known.
void sim_roster_squad_passcode(char out[8]) {
    int d = squad_division();
    out[0] = 0;
    if (mode_friends == 2) snprintf(out, 8, "%s", sim_roster_private_create(0));
    else if (mode_friends == 1 && host_id >= 0) sim_roster_blade_passcode(host_id, out);
    else if (d >= 0 && sim_living()) sim_roster_division_passcode(d, out);   // Classic has no division squads
}

// The BLADE whose private squad has this passcode (a friend's: only friends share theirs), or -1.
int sim_roster_passcode_owner(const char *code) {
    char own[8];
    for (int id = 0; code && id < POOL; id++) {
        if (!sim_roster_is_friend(id)) continue;
        sim_roster_blade_passcode(id, own);
        if (!strcasecmp(code, own)) return id;
    }
    return -1;
}

// 1 when code is your private squad's passcode.
int sim_roster_private_matches(const char *code) {
    private_load();
    return priv_code[0] && code && !strcasecmp(code, priv_code);
}

static int player_level(void) {
    const RtLoaded *m = ldr_module(0);
    uint64_t g = m ? *(const uint64_t *)(uintptr_t)(m->base + GAME_DATA_SLOT) : 0;
    return g ? *(const uint8_t *)(uintptr_t)(g + 0xf8 + 0x7a) : 0;   // the avatar's level (sim_online.c pack_avatar)
}

// Online somewhere else on Mira this quarter hour (not counting your squad): about as likely as the squad's fill at
// this hour, times the BLADE's habit. Test knob XCX_SIM_FRIENDS: those always are.
// Is standout k around this quarter hour by its schedule (its hours, a returner's weeks away)? Echoes come by visits.
static int standout_around(int k, time_t t) {
    const Standout *s = &standouts[k];
    int hour, wday;
    local_now(t, &hour, &wday);
    switch (s->sched) {
    case SC_NIGHT: return hour >= 22 || hour <= 4;
    case SC_MORNING: return hour >= 5 && hour <= 9;
    case SC_RETURNER: {   // away 7-14 days in every 28-45, each on its own phase
        double cycle = 28 + (double)(mix(seed ^ (uint64_t)k * 77) % 18), away = 7 + (double)(mix(seed ^ (uint64_t)k * 79) % 8);
        double pos = fmod(sim_roster_days() + unit(seed ^ (uint64_t)k * 83) * cycle, cycle);
        return pos >= away;
    }
    case SC_ECHO: return 0;
    default: return 1;
    }
}

// An echo's own visit covering quarter hour b: a start in one of the six quarter hours up to b (chance p each, from
// roll x), staying four to six of them (60-90 minutes).
static int visit_covers(int64_t b, uint64_t x, double p) {
    for (int64_t s = b; s > b - 6; s--)
        if (unit(x ^ (uint64_t)s * 0x9E3779B97F4A7C15ull) < p) return b - s < 4 + (int64_t)(mix(x ^ (uint64_t)s) % 3);
    return 0;
}

// The echoes in your squad this quarter hour (Living Mira): one now and then (about one visit per
// 5-6 hours of play at Steady, more on Lively, fewer on Quiet), and, once befriended, each on visits of its own, up
// to three echoes at once. Test knob XCX_SIM_ECHO=<name>: that echo is visiting now.
static int echo_visits(time_t t, int out[3]) {
    int n = 0;
    if (!sim_living()) return 0;
    int64_t b = (int64_t)(t / 900);
    double scale = activity().peak / 24.0;   // Steady's evening peak
    const char *forced = cfg_get("XCX_SIM_ECHO");
    int echoes[8], ne = 0;
    for (int k = 0; k < N_STANDOUTS && ne < 8; k++)
        if (standouts[k].type == ST_ECHO) echoes[ne++] = k;
    for (int e = 0; forced && *forced && e < ne && n < 3; e++)
        if (!strcasecmp(forced, standouts[echoes[e]].name)) out[n++] = slot_of[echoes[e]];
    // the drop-in: one echo, whoever it is
    for (int64_t s = b; s > b - 6 && ne && n < 3; s--) {
        uint64_t x = seed ^ 0xEC40ull;
        if (unit(x ^ (uint64_t)s * 0x9E3779B97F4A7C15ull) >= scale / 22) continue;
        if (b - s < 4 + (int64_t)(mix(x ^ (uint64_t)s) % 3)) {
            int slot = slot_of[echoes[mix(seed ^ (uint64_t)s * 0xD1B54A32D192ED03ull) % (uint64_t)ne]];
            if (!n || out[0] != slot) out[n++] = slot;
        }
        break;
    }
    // befriended echoes come on visits of their own
    for (int e = 0; e < ne && n < 3; e++) {
        int slot = slot_of[echoes[e]], had = 0;
        for (int j = 0; j < n; j++) had |= out[j] == slot;
        if (!had && sim_roster_is_friend(slot) && visit_covers(b, seed ^ ((uint64_t)echoes[e] << 40) ^ 0xEC41ull, scale / 16))
            out[n++] = slot;
    }
    return n;
}

// Put pool slot id into the squad: at the end if there is room, else over the last ordinary BLADE.
static int squad_add(int *in, int n, int size, int id) {
    for (int j = 0; j < n; j++)
        if (in[j] == id) return n;
    if (n < size && n < SQUAD_MAX) {
        in[n] = id;
        return n + 1;
    }
    for (int j = n - 1; j >= 0; j--)
        if (!standout_at[in[j]]) {
            in[j] = id;
            break;
        }
    return n;
}

static int online_elsewhere(int id, time_t t) {
    const char *e = cfg_get("XCX_SIM_FRIENDS");
    for (const char *q = e; q && *q; q = strchr(q, ','), q = q ? q + 1 : NULL)
        if ((atoi(q) & (POOL - 1)) == id) return 1;
    if (!sim_build_arrived(id)) return 0;   // a latecomer not on Mira yet
    if (standout_at[id]) {
        int k = standout_at[id] - 1, ev[3], ne = echo_visits(t, ev);
        if (standouts[k].type == ST_ECHO) {
            for (int j = 0; j < ne; j++)
                if (ev[j] == id) return 1;
            return 0;
        }
        if (!standout_around(k, t)) return 0;
    }
    double p = squad_size(t) / 40.0 * pool[id].habit;
    return unit(seed ^ ((uint64_t)id << 24) ^ (uint64_t)(t / 900) * 0xC2B2AE3D27D4EB4Full) < (p > 0.95 ? 0.95 : p);
}

static int squad_now(time_t t, int in[SQUAD_MAX]) {
    make_pool();
    const char *show = cfg_get("XCX_SIM_SQUAD");   // test knob "standouts:<first>": the squad is those standouts
    if (show && !strncmp(show, "standouts:", 10) && sim_living()) {
        int first = atoi(show + 10), n = 0;
        for (int k = first; k < N_STANDOUTS && n < SQUAD_MAX; k++) in[n++] = slot_of[k];
        return n;
    }
    uint64_t block = (uint64_t)(t / 900);
    // Classic: divisions mixed as in the DE, so no division goes first (the pool has 64 of each)
    int size = squad_size(t), mine = sim_living() ? squad_division() : -1, n = 0;
    int lv = mode_friends == 1 || mode_friends == 2 ? player_level() : 0;
    if (mode_friends == 2) {   // your private squad: one more member about every twenty minutes since it was made
        private_load();
        int grown = 1 + (int)(((uint64_t)t > priv_made ? (uint64_t)t - priv_made : 0) / 1200);
        if (size > grown) size = grown;
    }
    if (mode_friends == 1 && host_id >= 0 && host_id < POOL) {
        in[n++] = host_id;
        for (int i = 0; i < POOL && n < 6; i++)
            if (i != host_id && sim_roster_is_friend(i) && online_elsewhere(i, t)) in[n++] = i;
    }
    int own = mine < 0 ? 0 : (int)(size * (0.70 + 0.15 * unit(seed ^ block * 31)) + 0.5);
    // your division's regular is there most of the time you are (85% of quarter hours)
    for (int k = 0; k < N_STANDOUTS && mine >= 0 && n < size; k++)
        if (standouts[k].type == ST_REGULAR && standouts[k].div == mine &&
            unit(seed ^ ((uint64_t)k << 44) ^ block * 0x94D049BB133111EBull) < 0.85)
            n = squad_add(in, n, size, slot_of[k]);
    int hour, wday;
    local_now(t, &hour, &wday);
    double key[POOL];
    for (int i = 0; i < POOL; i++) {
        key[i] = unit(seed ^ ((uint64_t)i << 32) ^ block * 0xD6E8FEB86659FD93ull) * pool[i].habit;
        int k = standout_at[i] - 1;
        if (k < 0) continue;
        if (standouts[k].type == ST_ECHO || !standout_around(k, t)) key[i] = -1;   // echoes visit; others keep hours
        else if (standouts[k].sched == SC_EVENING && (hour < 17 || hour > 23)) key[i] *= 0.4;
    }
    for (int pass = 0; pass < 2 && n < size; pass++) {
        int want = pass == 0 ? own : size;
        while (n < want) {   // the highest keys of the pass's group not yet in
            int best = -1;
            for (int i = 0; i < POOL; i++) {
                if ((pass == 0) != (pool[i].division == mine) && mine >= 0) continue;
                if (mode_friends && lv && abs(sim_build_level(i) - lv) > 10) continue;
                if (!sim_build_arrived(i)) continue;   // a latecomer not on Mira yet
                if (key[i] < 0) continue;              // a standout not around now
                int taken = 0;
                for (int j = 0; j < n && !taken; j++) taken = in[j] == i;
                if (!taken && (best < 0 || key[i] > key[best])) best = i;
            }
            if (best < 0) break;
            in[n++] = best;
        }
    }
    // duos come together: one in brings the other (if around)
    for (int j = 0; j < n; j++) {
        int k = standout_at[in[j]] - 1;
        if (k >= 0 && standouts[k].sched == SC_DUO && standouts[k].partner >= 0 && standout_around(standouts[k].partner, t))
            n = squad_add(in, n, size, slot_of[standouts[k].partner]);
    }
    // echoes drop in on any squad, whatever its division
    int ev[3], ne = echo_visits(t, ev);
    for (int j = 0; j < ne; j++) n = squad_add(in, n, size, ev[j]);
    return n;
}

// The feed's squad news (sim_online.c's queue): who joined and who left since the last look (at most two of each, so a
// new quarter hour doesn't post a dozen), and now and then an achievement by someone in the squad.
void sim_roster_feed(void) {
    static int last[SQUAD_MAX], nlast = -1;
    time_t t = time(NULL);
    int in[SQUAD_MAX], n = squad_now(t, in);
    if (nlast >= 0) {
        int joins = 0, leaves = 0;
        for (int k = 0; k < n && joins < 2; k++) {
            int was = 0;
            for (int j = 0; j < nlast && !was; j++) was = last[j] == in[k];
            if (!was) sim_notice_queue_from(sim_roster_is_friend(in[k]) ? 47 : 33, pool[in[k]].name, in[k]), joins++;   // Friend Online / Joined Squad
        }
        for (int j = 0; j < nlast && leaves < 2; j++) {
            int still = 0;
            for (int k = 0; k < n && !still; k++) still = in[k] == last[j];
            if (!still) sim_notice_queue_from(34, pool[last[j]].name, last[j]), leaves++;   // Left Squad
        }
        // now and then another division's squad recruits, with its passcode: about one an hour per
        // fifteen squad mates, so a livelier squad hears more; test knob XCX_SIM_RECRUIT=1: one at the first look.
        // Living Mira only: Classic has no division squads.
        static int recruit_test = -1;
        if (recruit_test < 0) {
            const char *e = cfg_get("XCX_SIM_RECRUIT");
            recruit_test = e && *e == '1';
        }
        // recruiting: another division's code, for Play in Private Squad; only while that card is ours
        if (n && sim_living() && sim_owns(OPT_PASSCODE) && (recruit_test == 1 || unit(seed ^ (uint64_t)t * 0xA24BAED4963EE407ull) < n / 15.0 / 120.0)) {
            int here = squad_division(), d = (int)(mix(seed ^ (uint64_t)t ^ 0x5EC2u) % (DIVS - 1));
            if (here >= 0 && d >= here) d++;
            char code[8], line[40];
            sim_roster_division_passcode(d, code);
            snprintf(line, sizeof line, "%s\nPasscode %s", division_names[d], code);
            sim_notice_queue(SIM_NOTICE_RECRUIT, line);
            rt_log("sim online: recruiting notice: %s %s", division_names[d], code);
            recruit_test = 2;
        }
        // about one achievement an hour per ten squad mates (the feed's calls come every half minute)
        if (n && unit(seed ^ (uint64_t)t * 0x9E3779B97F4A7C15ull) < n / 10.0 / 120.0)
            { int a = in[mix(seed ^ (uint64_t)t) % (uint64_t)n]; sim_notice_queue_from(36, pool[a].name, a); }   // Achievement (Other Player)
    }
    memcpy(last, in, sizeof in[0] * (size_t)n);
    nlast = n;
}

// The squad as it is now, for the Player List (sim_online.c): names, divisions (0..7) and pool indexes, up to cap.
int sim_roster_squad(const char **names, int *divs, int *ids, int cap) {
    int in[SQUAD_MAX], n = squad_now(time(NULL), in);
    if (n > cap) n = cap;
    for (int k = 0; k < n; k++) names[k] = pool[in[k]].name, divs[k] = pool[in[k]].division, ids[k] = in[k];
    return n;
}

// A BLADE of the pool by its index: name and division (0..7); 0 past the pool.
int sim_roster_member(int id, const char **name, int *div) {
    make_pool();
    if (id >= SIM_REGISTRY_BASE) return sim_registry_member(id, name, div);   // the scout registry (sim_registry.c)
    if (id < 0 || id >= POOL) return 0;
    *name = pool[id].name, *div = pool[id].division;
    return 1;
}

// A BLADE's look (sim_looks.c): a key from the pool seed, fixed per BLADE, and what the name suggests.
void sim_roster_look_key(int id, uint64_t *key, int *sex_hint) {
    if (id >= SIM_REGISTRY_BASE && sim_registry_key(id, key, sex_hint)) return;   // the registry: the same in every save
    *key = mix(seed ^ 0x100C5ull ^ ((uint64_t)id << 20));
    *sex_hint = id >= 0 && id < POOL ? pool[id].sex_hint : 0;
}

// ---- friends ("follow back, then friend"). Following a BLADE is one-way; now and
// then the BLADE follows you back a while later (1 to 15 minutes of play) and you are friends: 80% of those in your
// own division, 25% of the others, so changing division (Network Console) is how you make friends in the others; changing
// keeps the friends you have.
// the Friend List shows them and a Friend Online notice says so. Friends are kept in <profile>/sim-online/friends.txt
// and last while you follow them. When a friend comes online in your squad, the notice is Friend Online instead of
// Joined Squad.
static uint8_t friend_of[POOL];       // 1: friends (loaded from the file)
static uint64_t back_at[POOL];        // when a followed BLADE follows back (0: not decided this run, ~0: never)
static int friends_loaded;
static uint8_t followed_now[POOL];    // followed at the last look

static void friends_path(char *out, size_t cap) {
    const RtConfig *cfg = rt_config();
    snprintf(out, cap, "%s/sim-online/friends.txt", cfg && cfg->profile ? cfg->profile : ".");
}

// friends.txt: one friend a line, a standout as "@<key>" (their slot could change with the cast data, the key never
// does) and an ordinary BLADE as its pool index. Older files hold indexes only, which still read the same: the
// built-in standouts keep their slots. A key the cast doesn't have now (a pack turned off) is kept for later.
static char *friends_kept;   // "@key" lines read but not in this cast, written back as they were

static void friends_load(void) {
    if (friends_loaded) return;
    friends_loaded = 1;
    make_pool();
    char path[1300];
    friends_path(path, sizeof path);
    uint64_t n = 0;
    char *t = (char *)plat_file_read(path, &n);
    size_t kept = 0;
    for (char *p = t; p && *p;) {
        char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (*p == '@') {
            char key[80];
            snprintf(key, sizeof key, "%.*s", (int)(len < sizeof key ? len : sizeof key - 1), p + 1);
            key[strcspn(key, "\r")] = 0;
            int k = sim_living() ? sim_cast_find(key) : -1;
            if (k >= 0) friend_of[slot_of[k]] = 1;
            else if (strlen(key) && (friends_kept = realloc(friends_kept, kept + strlen(key) + 3)))
                kept += (size_t)sprintf(friends_kept + kept, "@%s\n", key);
        } else {
            int id = atoi(p);
            if (id >= 0 && id < POOL && (*p >= '0' && *p <= '9')) friend_of[id] = 1;
        }
        p = end ? end + 1 : NULL;
    }
    free(t);
    const char *e = cfg_get("XCX_SIM_FRIENDS");   // test knob: these pool indexes are friends
    for (const char *q = e; q && *q; q = strchr(q, ','), q = q ? q + 1 : NULL) friend_of[atoi(q) & (POOL - 1)] = 1;
}

static void friends_save(void) {
    char path[1300], dir[1300];
    friends_path(path, sizeof path);
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, plat_file_mkdir_p(dir);
    size_t cap = (size_t)POOL * 80 + (friends_kept ? strlen(friends_kept) : 0) + 64, o = 0;
    char *buf = malloc(cap);
    if (!buf) return;
    for (int i = 0; i < POOL; i++) {
        if (!friend_of[i]) continue;
        if (standout_at[i]) o += (size_t)snprintf(buf + o, cap - o, "@%s\n", standouts[standout_at[i] - 1].key);
        else o += (size_t)snprintf(buf + o, cap - o, "%d\n", i);
    }
    if (friends_kept) o += (size_t)snprintf(buf + o, cap - o, "%s", friends_kept);
    plat_file_write_atomic(path, buf, o);
    free(buf);
}

int sim_roster_is_friend(int id) {
    friends_load();
    return id >= 0 && id < POOL && friend_of[id] && followed_now[id];
}

// The registry's avatars can be followed too (the Scout Console's Y); they never follow back.
static uint8_t followed_reg[1024];
int sim_roster_is_followed(int id) {
    if (id >= SIM_REGISTRY_BASE && id < SIM_REGISTRY_BASE + 1024) return followed_reg[id - SIM_REGISTRY_BASE];
    return id >= 0 && id < POOL && followed_now[id];
}

// A duo standout's partner (its pool slot), or -1 (sim_chat.c: who is a duo is the cast's, not guessed from lines).
int sim_roster_partner(int id) {
    if (id < 0 || id >= POOL || !standout_at[id]) return -1;
    int p = standouts[standout_at[id] - 1].partner;
    return p >= 0 && p < N_STANDOUTS ? slot_of[p] : -1;
}

// Every few seconds in a squad (sim_online.c): the BLADEs the save's follow list holds now. Test knob
// XCX_SIM_FOLLOWBACK=<seconds>: every follow is followed back that many seconds later.
void sim_roster_follows(const int *ids, int n) {
    make_pool();
    friends_load();
    memset(followed_now, 0, sizeof followed_now);
    memset(followed_reg, 0, sizeof followed_reg);
    for (int k = 0; k < n; k++)
        if (ids[k] >= 0 && ids[k] < POOL) followed_now[ids[k]] = 1;
        else if (ids[k] >= SIM_REGISTRY_BASE && ids[k] < SIM_REGISTRY_BASE + 1024) followed_reg[ids[k] - SIM_REGISTRY_BASE] = 1;
    const char *knob = cfg_get("XCX_SIM_FOLLOWBACK");
    int test_s = knob && *knob ? atoi(knob) : -1;
    uint64_t now = (uint64_t)time(NULL);
    int in[SQUAD_MAX], sq = squad_now((time_t)now, in);
    for (int id = 0; id < POOL; id++) {
        if (!followed_now[id] || friend_of[id]) continue;
        if (!back_at[id]) {
            uint64_t x = seed ^ ((uint64_t)id * 0x9E3779B97F4A7C15ull) ^ 0xF011Bull;
            // Living Mira: 80% of your division, 25% of others; Classic: 66% of anyone, about Living Mira's overall
            // rate for a squad of 70-85% your division, so Classic makes friends as fast
            double p = !sim_living() ? 0.66 : pool[id].division == player_division() ? 0.80 : 0.25;
            // an echo always follows back, within one to five minutes (characters people want to friend)
            int echo = standout_at[id] && standouts[standout_at[id] - 1].type == ST_ECHO;
            int yes = test_s >= 0 || echo || unit(x) < p;
            back_at[id] = !yes ? ~0ull : now + (uint64_t)(test_s >= 0 ? test_s : echo ? 60 + (int)(unit(x + 1) * 240)
                                                                                          : 60 + (int)(unit(x + 1) * 840));
        }
        if (back_at[id] == ~0ull || now < back_at[id]) continue;
        friend_of[id] = 1;
        friends_save();
        int online = 0;
        for (int j = 0; j < sq && !online; j++) online = in[j] == id;
        rt_log("sim online: %s followed you back (friends now)", pool[id].name);
        if (online) sim_notice_queue_from(47, pool[id].name, id);   // Friend Online
    }
}

// Is BLADE id online now (somewhere on Mira, in your squad or not)? In your squad: yes. Otherwise by the quarter
// hour, about as likely as the squad's fill at this hour (Squad activity and the clock), times the BLADE's habit.
// Test knob XCX_SIM_FRIENDS: those are always online.
int sim_roster_is_online(int id) {
    make_pool();
    if (id < 0 || id >= POOL) return 0;
    time_t t = time(NULL);
    int in[SQUAD_MAX], n = squad_now(t, in);
    for (int k = 0; k < n; k++)
        if (in[k] == id) return 1;
    return online_elsewhere(id, t);
}

int sim_roster_online_now(void) {
    int in[SQUAD_MAX];
    return squad_now(time(NULL), in);
}

// How fast a member of division d works on a target of kind (0 enemies, 1 collectibles), relative to 1.
static double focus(int d, int kind) {
    switch (d) {
    case 1: case 2: return kind == 0 ? 1.6 : 0.6;           // Interceptors, Harriers: hunts
    case 3: case 4: case 5: return kind == 1 ? 1.6 : 0.6;   // Reclaimers, Curators, Prospectors: gathering
    default: return 1.0;                                    // Pathfinders, Outfitters, Mediators: a bit of everything
    }
}

// How many take a target on: its per-target ticket amount says how tough it is (10 easy .. 40 tough). Harriers
// (division 2) like it the other way round.
static double appeal(int d, unsigned tough) {
    double t = tough <= 10 ? 0 : tough >= 40 ? 1 : (tough - 10) / 30.0;   // 0 easy .. 1 tough
    return d == 2 ? 0.5 + 1.0 * t : 1.0 - 0.75 * t;
}

static int pick_target(const Member *m, const unsigned left[5], const unsigned add[5], const int kind[5],
                       const unsigned tough[5], uint64_t r) {
    double w[5], sum = 0;
    for (int s = 0; s < 5; s++)
        sum += w[s] = left[s] > add[s] ? focus(m->division, kind[s]) * appeal(m->division, tough[s]) : 0;
    if (sum <= 0) return -1;
    double x = unit(r) * sum;
    for (int s = 0; s < 5; s++) {
        if (w[s] <= 0) continue;
        if (x < w[s]) return s;
        x -= w[s];
    }
    for (int s = 4; s >= 0; s--)
        if (w[s] > 0) return s;
    return -1;
}

// How many counts BLADE id added to squad tasks this run (the chat's {tasks}), 0 for an unknown id.
int sim_roster_member_tasks(int id) { return id >= 0 && id < POOL ? pool[id].done : 0; }

// Squad mates' part of task `task` (an id that changes with each new task) over the last dt seconds: adds to add[0..4]
// what they did, for targets with left[i] > 0, kind[i] 0 enemies / 1 collectibles, tough[i] the target's ticket amount.
// Returns the number added; logs each count and each new pick.
int sim_roster_contribute(double dt, uint64_t task, const unsigned left[5], const int kind[5], const unsigned tough[5],
                          unsigned add[5]) {
    make_pool();
    // counts per squad mate a minute: ~1.8 an hour, so Steady's average squad fills about half a usual task's 42
    double rate = 1.83 / 60;
    const char *e = cfg_get("XCX_SIM_RATE");   // test knob: speed up for short tests
    if (e && *e) rate *= atof(e);
    time_t t = time(NULL);
    int in[SQUAD_MAX], n = squad_now(t, in), added = 0;
    char here[POOL] = {0};
    for (int s = 0; s < 5; s++) add[s] = 0;
    for (int k = 0; k < n; k++) here[in[k]] = 1;
    for (int i = 0; i < POOL; i++)   // gone offline: they drop what they were doing
        if (!here[i]) pool[i].target = -1, pool[i].credit = 0;
    for (int k = 0; k < n; k++) {
        Member *m = &pool[in[k]];
        m->credit += (float)(rate * dt / 60.0);
        while (m->credit >= 1.0f) {
            if (m->task != task || m->target < 0 || left[m->target] <= add[m->target]) {
                uint64_t r = seed ^ task ^ ((uint64_t)in[k] << 32) ^ (uint64_t)t * 0x632BE59BD9B4E019ull ^ (uint64_t)added;
                int s = pick_target(m, left, add, kind, tough, r);
                if (s < 0) {
                    m->credit = 0;
                    break;
                }
                if (m->task != task || m->target != s)
                    rt_log("sim online: %s %s takes on task %d", division_names[m->division], m->name, s + 1);
                m->target = (int8_t)s, m->task = task;
            }
            m->credit -= 1.0f;
            add[m->target]++, added++, m->done++;
            rt_log("sim online: %s %s: +1 for task %d", division_names[m->division], m->name, m->target + 1);
        }
    }
    return added;
}
