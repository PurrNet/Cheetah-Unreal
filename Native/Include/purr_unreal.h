#pragma once

// The match, for Unreal's C++ (unreal/Purr): plain C that MSVC reads as C++, over purr/embed.h, whose headers it can't
// read. A library of its own, purr_unreal, which exports one function: the table of what the plugin calls. Called
// from the game thread only.

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PURR_UNREAL_VERSION 16u

typedef struct purr_unreal_match purr_unreal_match;

typedef struct purr_unreal_status {
    uint32_t state, reason, player, ping_ms, verified_tick, predicted_tick, again_ticks, resyncs;
    uint32_t disconnects; // Matches left, lost or never joined, counted: one more says `reason` and `message` are new
    uint8_t server, open, quit, in_match;
    uint8_t consensus, purr_pad[3]; // 1 while a Consensus room opens, 2 in one, whose match has no host among its players
    char room[256];    // "" for none
    char message[256]; // Why the last match ended, where something was said
} purr_unreal_status;

typedef struct purr_unreal_entity {
    uint64_t birth, lineage; // Which entity: the same for its whole life
    uint32_t parent;         // Its row, or PURR_UNREAL_NONE
    uint8_t mine, owned, local, purr_pad;
} purr_unreal_entity;

#define PURR_UNREAL_NONE 0xFFFFFFFFu

typedef enum purr_unreal_log_kind {
    PURR_UNREAL_LOG_GAME = 0,    // The game's own log
    PURR_UNREAL_LOG_WARNING = 1, // Something another machine did
    PURR_UNREAL_LOG_ERROR = 2,   // Something went wrong
    PURR_UNREAL_LOG_NOTE = 3,    // A build came in. Never for the Output Log (AGENTS.md)
} purr_unreal_log_kind;
typedef void (*purr_unreal_said)(void *user, purr_unreal_log_kind kind, const char *text, uint32_t size);

// What the player's devices said this frame, in the engine's terms. Positions are pixels of the screen `frame` is told
// of, from its top left, y down
#define PURR_UNREAL_TOUCHES 10u
typedef struct purr_unreal_touch {
    uint8_t began, moved, ended, purr_pad; // Both began and ended for a tap within the frame
    float x, y;
} purr_unreal_touch;

typedef struct purr_unreal_input {
    uint8_t keys[16]; // Held, or pressed since the last frame: the bit `key` gives for each name
    float mouse_x, mouse_y, wheel_x, wheel_y; // Scroll y positive away from the user
    float moved_x, moved_y;                   // While the game holds the cursor, y down
    uint32_t mouse_buttons;                   // Left, right, middle, back, forward
    uint8_t mouse_locked, gamepad, touchscreen, purr_pad;
    float left_x, left_y, right_x, right_y, left_trigger, right_trigger; // y up
    uint32_t gamepad_buttons; // South, east, west, north, shoulders, stick buttons, start, select, d-pad up down left right
    purr_unreal_touch touches[PURR_UNREAL_TOUCHES]; // By finger
    uint32_t text_count;  // Characters typed this frame, as the keyboard's layout prints them, for views
    uint32_t text[32];    // As Unicode code points; Enter, Backspace and the like are keys, not text
} purr_unreal_input;

// Every entity that has a component, as the last frame showed them: `count` rows and, where it has fields, the values side
// by side. Not aligned: copied from
typedef struct purr_unreal_rows {
    const uint8_t *rows, *values; // uint32_t each; `stride` bytes each
    uint32_t count, stride;
} purr_unreal_rows;

// A field of a type the match holds: its place in a value, and what a list's item or a map's value takes, and a map's key
// or a set's item. `bytes` has a map as its uint32_t count, a zero, its keys side by side (to 8 bytes) and its values
typedef struct purr_unreal_field {
    uint32_t offset, size, element_size, key_size;
} purr_unreal_field;

// An event of the match this machine heard since the last frame
typedef struct purr_unreal_event {
    uint32_t type; // As `type` names it
    uint8_t verified, purr_pad[3]; // Heard twice: as predicted, and once the server confirmed it
    uint64_t birth, lineage;       // Whom it was sent to, zeros for the whole match
    const uint8_t *value;
    uint32_t size;
} purr_unreal_event;

// A value given to a command: plain bytes, a text's UTF-8, a list's `count` items side by side (`size` bytes each), or a
// struct's `count` fields side by side as Unreal declares them (a struct in it by its own), each `parts[i]` bytes, which
// the match lays out. A list of structs has `parts` too: its items' fields one item after another, `size` of them in all
typedef enum purr_unreal_kind { PURR_UNREAL_PLAIN, PURR_UNREAL_TEXT, PURR_UNREAL_LIST, PURR_UNREAL_STRUCT } purr_unreal_kind;
typedef struct purr_unreal_value {
    purr_unreal_kind kind;
    const void *data;
    uint32_t size, count;
    const uint32_t *parts; // A struct's
} purr_unreal_value;

// A field of the player's input, by its name
typedef struct purr_unreal_named {
    const char *name;
    purr_unreal_value value;
} purr_unreal_named;

typedef enum purr_unreal_input_set {
    PURR_UNREAL_INPUT_SET,     // Each tick sends it until the next one
    PURR_UNREAL_INPUT_LATER,   // The match is still starting: give it again after the next frame
    PURR_UNREAL_INPUT_REFUSED, // `why` says what's wrong
} purr_unreal_input_set;

// Time travel: purr/embed.h's purr_embed_travel, which says what each is
typedef enum purr_unreal_travel_state {
    PURR_UNREAL_TRAVEL_OFF, PURR_UNREAL_TRAVEL_NONE, PURR_UNREAL_TRAVEL_LIVE, PURR_UNREAL_TRAVEL_PAUSED, PURR_UNREAL_TRAVEL_REPLAY,
} purr_unreal_travel_state;
typedef struct purr_unreal_travel {
    uint32_t state, first, kept, last, shown, tick_rate, checked, differs, unreadable;
    uint8_t playing, other_build, background, followed;
    uint64_t hash, expected, got;
    char why[128], refused[128];
    uint32_t fields_reset, entities_dropped, tasks_dropped, purr_pad;
} purr_unreal_travel;

typedef enum purr_unreal_ask { PURR_UNREAL_OPEN, PURR_UNREAL_CLOSE, PURR_UNREAL_JOIN, PURR_UNREAL_LEAVE, PURR_UNREAL_CONNECT } purr_unreal_ask;

typedef bool (*purr_unreal_file)(void *user, const char *name, const uint8_t *data, uint64_t size);

typedef struct purr_unreal_api {
    uint32_t version; // PURR_UNREAL_VERSION

    // Starts the game `folder` has the build of (UTF-8), one at a time a process. NULL, and `why` says what to do. With
    // `consensus`, the matches it opens and the codes it joins by are Consensus rooms', opened in PurrLay's `region`, ""
    // for the one that answers first (notes/standalone-consensus.md)
    purr_unreal_match *(*open)(const char *folder, const char *project_key, bool consensus, const char *region, char *why, uint32_t capacity);
    void (*close)(purr_unreal_match *match);

    // The bit of a key in purr_unreal_input.keys, by its name in purr/devices.h (`w`, `digit1`, `leftShift`): -1 for none
    int (*key)(const char *name);

    // One frame of `seconds`, for a screen of `width` by `height`. False where what the match shows can't be read
    // (last_error says why): the rows below are then none.
    bool (*frame)(purr_unreal_match *match, float seconds, float width, float height, const purr_unreal_input *input);
    // What the game's own Session calls do. `text`: a room's code to join, or an address to connect to (`<address>/0` has
    // a dedicated server make a match, `<address>/<id>` joins one). `port`: to open on or connect to, 0 for the default. False
    // where it can't be asked. Whether it worked comes later, in the status
    bool (*request)(purr_unreal_match *match, purr_unreal_ask ask, const char *text, uint32_t port);
    const char *(*last_error)(const purr_unreal_match *match);
    void (*status)(const purr_unreal_match *match, purr_unreal_status *out);
    void (*log)(purr_unreal_match *match, purr_unreal_said said, void *user);

    // What the last frame showed. A row is an entity's place in it, until the next frame
    uint32_t (*entity_count)(const purr_unreal_match *match);
    bool (*entity)(const purr_unreal_match *match, uint32_t row, purr_unreal_entity *out);

    // A prefab's name, by its number from 0, NULL after the last. A Prefab's value is that number and one, 0 for none
    const char *(*prefab)(const purr_unreal_match *match, uint32_t index);

    bool (*has)(const purr_unreal_match *match, uint32_t row, const char *component);
    // A component's field, as the game lays it out: its bytes into `out`, which has to be of the field's size. False
    // where the entity hasn't the component, the component hasn't the field, or the size isn't its
    bool (*read)(const purr_unreal_match *match, uint32_t row, const char *component, const char *field, void *out,
                 uint32_t size);

    // For showing a class's Actors. A type by its name, PURR_UNREAL_NONE where the game has none, the same while `build`
    // says the same
    uint64_t (*build)(const purr_unreal_match *match);
    uint32_t (*type)(const purr_unreal_match *match, const char *name);
    bool (*field)(const purr_unreal_match *match, uint32_t type, const char *name, purr_unreal_field *out);
    bool (*rows)(const purr_unreal_match *match, uint32_t component, purr_unreal_rows *out);
    // A text's UTF-8, or a list's items, which the 4 bytes at `handle` name. False where they name none
    bool (*bytes)(const purr_unreal_match *match, const uint8_t *handle, const uint8_t **out, uint32_t *size);

    // The next of the events the last frame brought, in the order they were heard. False after the last
    bool (*event)(purr_unreal_match *match, purr_unreal_event *out);
    // Sends a command to an entity, with a value for each thing it takes, in order. False, and `why` says what's wrong
    bool (*command)(purr_unreal_match *match, const char *name, uint64_t birth, uint64_t lineage, const purr_unreal_value *values,
                    uint32_t count, char *why, uint32_t capacity);

    // Sets what this player's input is from now on, by its struct's name and its fields' (notes/csharp/set-input.md). One
    // left out keeps its default, or is the devices' to fill
    purr_unreal_input_set (*set_input)(purr_unreal_match *match, const char *name, const purr_unreal_named *fields, uint32_t count,
                                       char *why, uint32_t capacity);

    // Writes a field of one of the game's local singletons, which its next ticks read. False where it has no such field
    bool (*local)(purr_unreal_match *match, uint32_t type, uint32_t offset, const void *value, uint32_t size);

    // A debugger's, as purr/embed.h has each: keep seconds of ticks (0 for none), then pause or go on, step, show a tick
    // kept and go on from it. A recording's bytes hold until the next call
    void (*travel)(const purr_unreal_match *match, purr_unreal_travel *out);
    void (*keep)(purr_unreal_match *match, float seconds);
    bool (*pause)(purr_unreal_match *match, bool paused);
    bool (*step)(purr_unreal_match *match);
    bool (*show)(purr_unreal_match *match, uint32_t tick);
    bool (*go_on)(purr_unreal_match *match);
    const uint8_t *(*recording)(purr_unreal_match *match, uint32_t *size);
    bool (*replay)(purr_unreal_match *match, const uint8_t *data, uint32_t size);
    void (*replay_end)(purr_unreal_match *match);
    // Changes a field of the match, on the machine that runs its server: its bytes, then its text or list
    bool (*change)(purr_unreal_match *match, uint32_t type, uint32_t offset, uint64_t birth, uint64_t lineage, const void *value, uint32_t size);

    // Each tick made again, and one that comes out otherwise logged as an error (notes/desync.md). Off at first
    void (*desync_check)(purr_unreal_match *match, bool on);

    // Who may join, where the game has a check of its own, as purr/embed.h has it ("Who the players are"): on, both are
    // asked for after each frame. A proof's bytes hold until the next call. An answer with no account turns the player
    // away with `message`
    void (*authenticates)(purr_unreal_match *match, bool on);
    bool (*proof_wanted)(purr_unreal_match *match);
    void (*prove)(purr_unreal_match *match, const void *proof, uint32_t size);
    void (*prove_failed)(purr_unreal_match *match, const char *message);
    bool (*check_next)(purr_unreal_match *match, uint64_t *id, const uint8_t **proof, uint32_t *size);
    bool (*check_answer)(purr_unreal_match *match, uint64_t id, const void *account, uint32_t size, const char *message);

    // A Consensus room takes the builds registered with its project. `registers` says this program can register one, as an
    // editor signed in to the project can: then `unregistered` is true every frame that a room waits for this build,
    // with its simulation's ID and its most players, until `registered` says how that went: NULL or "" for done, or
    // why it couldn't be, which the game hears
    void (*consensus_registers)(purr_unreal_match *match, bool registers);
    bool (*consensus_unregistered)(purr_unreal_match *match, uint8_t simulation[32], uint32_t *players);
    void (*consensus_registered)(purr_unreal_match *match, const char *why);

    // What fetching purr needs (unreal/Purr/Source/PurrEditor), with no match: a SHA-256, and a zip's files, each given
    // whole to `each` (a false of its own stops). Nothing is given where any file's name would land outside the folder
    // it's unpacked in. False, and `why` says what's wrong
    void (*sha256)(const void *data, uint64_t size, uint8_t out[32]);
    bool (*unpack)(const uint8_t *zip, uint64_t size, purr_unreal_file each, void *user, char *why, uint32_t capacity);
    // Null when the host was built without development tools. Borrow the answer until the next call.
    const char *(*console)(purr_unreal_match *match, const char *line, uint32_t mode);
} purr_unreal_api;

// A field across every row, borrowed until the next frame. Its first value may be unaligned.
static inline bool purr_unreal_column(const purr_unreal_api *api, const purr_unreal_match *match,
                                      const char *component, const char *field, uint32_t size,
                                      purr_unreal_rows *out)
{
    if (!match || !component || !field || !size) return false;
    const uint32_t type = api->type(match, component);
    purr_unreal_field f;
    if (type == PURR_UNREAL_NONE || !api->field(match, type, field, &f) || f.size != size) return false;
    if (!api->rows(match, type, out) || !out->count) return true; // Valid field without any instances.
    if (!out->values || f.offset > out->stride || size > out->stride - f.offset || out->count > INT32_MAX) return false;
    out->values += f.offset;
    return true;
}

#if defined(PURR_UNREAL_BUILD) && defined(_WIN32)
__declspec(dllexport)
#elif defined(PURR_UNREAL_BUILD)
__attribute__((visibility("default")))
#endif
const purr_unreal_api *purr_unreal(void);

#ifdef __cplusplus
}
#endif
