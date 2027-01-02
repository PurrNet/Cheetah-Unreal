#pragma once

// The match, for Unreal's C++ (unreal/Purr): plain C that MSVC reads as C++, over purr/embed.h, whose headers it can't
// read. A library of its own, purr_unreal, which exports one function: the table of what the plugin calls. Called
// from the game thread only.

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The table below as it's written by hand: one more whenever that changes. What tools/embed_api.mjs writes of it changes
// with the embed's own number, so the whole's version has both
#define PURR_UNREAL_TABLE 34u
// <embed_api version>
#define PURR_UNREAL_VERSION (PURR_UNREAL_TABLE * 1000u + 73u)
// </embed_api>

typedef struct purr_unreal_match purr_unreal_match;
typedef struct purr_get purr_unreal_get;

// How the fetch of the plugin's own purr stands
enum {
    PURR_UNREAL_GET_NONE,    // The release names no purr (a checkout's)
    PURR_UNREAL_GET_MISSING, // ...or none for this system
    PURR_UNREAL_GET_IDLE,
    PURR_UNREAL_GET_FETCHING,
    PURR_UNREAL_GET_READY,
    PURR_UNREAL_GET_FAILED,
};

typedef struct purr_unreal_status {
    uint32_t state, reason, player, ping_ms, verified_tick, predicted_tick, again_ticks, resyncs;
    uint32_t disconnects; // Matches left, lost or never joined, counted: `session_next` tells each, `reason` the last one's
    uint8_t server, open, quit, in_match;
    uint8_t consensus; // 1 while a Consensus room opens, 2 in one, whose match has no host among its players
    // The next frame or request starts a match, which `opening` can say more of first: 1 for one of its own, 2 for the one
    // of the Consensus room that the match this machine runs is being opened in, or left for with a pass
    uint8_t start_held;
    uint16_t match; // The match this machine is in or last was, counted: another once one is started, joined or taken over
    char room[256];    // "" for none
    char region[64];   // Where its Consensus room is, "" for none
    char message[256]; // Why the last match ended, where something was said
    uint32_t delay_ticks;                       // Ticks this machine's input waits before it's used
    uint32_t sent_rate, received_rate, again_rate; // Bytes, bytes and ticks run again a second, of this match
    uint32_t ahead_ticks;                       // Ticks this machine has run past the last confirmed one
    float join_progress;                        // How far it is on its way into the match, 0 to 1, for a loading bar
} purr_unreal_status;

typedef struct purr_unreal_entity {
    uint64_t birth, lineage; // Which entity: the same for its whole life
    uint32_t parent;         // Its row, or PURR_UNREAL_NONE
    uint8_t mine, owned, local, purr_pad;
} purr_unreal_entity;

#define PURR_UNREAL_NONE 0xFFFFFFFFu

// How the Output Log shows a line: purr/embed.h's purr_embed_weight. A quiet one isn't shown there
typedef enum purr_unreal_weight { PURR_UNREAL_LINE, PURR_UNREAL_WARNING, PURR_UNREAL_ERROR, PURR_UNREAL_QUIET } purr_unreal_weight;
// `file` and `line`: where in the game's code an error of its was met, the C++ or what a Blueprint's was written as. "" and 0 for
// any other line, and in a game with its names stripped
typedef void (*purr_unreal_said)(void *user, purr_unreal_weight weight, const char *text, uint32_t size, const char *file, uint32_t line);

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
    // Which of the keys and buttons above went down since the last frame, let go again by now or not
    uint8_t keys_pressed[16];
    uint32_t mouse_pressed, gamepad_pressed;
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

// An entity's own place, under its parent's
typedef struct purr_unreal_place {
    float position[3], rotation[4], scale[3];
    uint32_t parent; // Its row, or PURR_UNREAL_NONE
} purr_unreal_place;

// Showing classes: a frame costs what changed in it, however many entities there are. `follow` says which classes, and
// each frame `changes` says who came, who went and what of the others is other than when it was last asked, by slot: a
// number an entity has from when it comes until it has gone. For one that came, make what shows it and `hold` its slot;
// until then it's said to have come again each time. `values` then has a class's rows to copy: those that changed, and
// every one of an entity newly held, which is said whole the next time too. `again` says one whole the next time. `let_go`
// says what showed a held one is gone, and it's said to have come again, with what is under it said whole. `lost`
// says which slots held have no row of a class any more, and of those said whole which have none.
typedef struct purr_unreal_class {
    uint32_t type;
    bool part;   // An entity isn't shown for having this one alone: a component's class
    bool refers; // It holds what shows another entity, so its rows are all said when one came or went
} purr_unreal_class;

typedef struct purr_unreal_shown {
    uint64_t birth, lineage;
    uint32_t row;
    uint32_t class_index; // The last of the classes it has, as `follow` was given them, none of them a part's
    int32_t owner;        // The player who owns it, 0 for none
    uint8_t mine, purr_pad[3];
} purr_unreal_shown;

typedef struct purr_unreal_changes { // Until the next `changes`. Slots in the order of their rows, `gone` in their own
    const purr_unreal_shown *shown; // By slot
    const uint32_t *came, *gone, *moved, *owned; // `moved`: its place, its parent's or whose child it is. `owned`: `owner` or `mine`
    uint32_t came_count, gone_count, moved_count, owned_count;
} purr_unreal_changes;

typedef struct purr_unreal_values { // Until the next `values` or `lost`. Not aligned: copied from
    const uint32_t *slots;
    const uint8_t *const *values; // `stride` bytes each
    uint32_t count, stride;
} purr_unreal_values;

// An event of the match this machine heard since the last frame
typedef struct purr_unreal_event {
    uint32_t type; // As `type` names it
    uint8_t verified, again, purr_pad[2]; // Heard twice: as predicted, and once the server confirmed it. `again`: `later` said so
    uint64_t birth, lineage;       // Whom it was sent to, zeros for the whole match
    const uint8_t *value;
    uint32_t size;
} purr_unreal_event;

// A value given to a command: `size` plain bytes, a text's UTF-8, a list's `count` items side by side (`size` bytes each),
// or a struct's `count` fields, `parts`, as Unreal declares them, those of the one it derives from first: the match puts
// each where its own struct has it. A list of structs has its items in `parts`
typedef enum purr_unreal_kind { PURR_UNREAL_PLAIN, PURR_UNREAL_TEXT, PURR_UNREAL_LIST, PURR_UNREAL_STRUCT } purr_unreal_kind;
typedef struct purr_unreal_value purr_unreal_value;
struct purr_unreal_value {
    purr_unreal_kind kind;
    const void *data;
    uint32_t size, count;
    const purr_unreal_value *parts;
};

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
    uint32_t fields_reset, entities_dropped, tasks_dropped;
    uint32_t can; // PURR_UNREAL_CAN_*, or-ed: what would do something now
} purr_unreal_travel;
enum {
    PURR_UNREAL_CAN_PAUSE = 1, PURR_UNREAL_CAN_BACK = 2, PURR_UNREAL_CAN_STEP = 4, PURR_UNREAL_CAN_CONTINUE = 8, PURR_UNREAL_CAN_SAVE = 16,
    PURR_UNREAL_CAN_OPEN = 32,
};

// What `words` says: purr/embed.h's purr_embed_words_kind
typedef enum purr_unreal_words { PURR_UNREAL_WORDS_SESSION, PURR_UNREAL_WORDS_TRAVEL, PURR_UNREAL_WORDS_TRAVEL_NOTE } purr_unreal_words;

// What came of saving or loading a match: purr/embed.h's purr_embed_checkpoint, laid out as that is
typedef struct purr_unreal_checkpoint {
    uint32_t tick, fields_reset, entities_dropped, tasks_dropped;
    uint8_t converted, reopen, purr_pad[2];
    char lost[256], said[512];
} purr_unreal_checkpoint;

typedef enum purr_unreal_ask {
    PURR_UNREAL_OPEN, PURR_UNREAL_CLOSE, PURR_UNREAL_JOIN, PURR_UNREAL_LEAVE, PURR_UNREAL_CONNECT,
    PURR_UNREAL_KICK, PURR_UNREAL_KICK_ALL, PURR_UNREAL_BAN, PURR_UNREAL_UNBAN, PURR_UNREAL_END, // Of the match this machine runs
    PURR_UNREAL_START, // One of this machine's own, as the first was
} purr_unreal_ask;

// What became of this machine's session, as purr/embed.h has each (purr_embed_session_kind)
typedef enum purr_unreal_session_kind {
    PURR_UNREAL_CONNECTED = 1, // `number`: this machine's player
    PURR_UNREAL_DISCONNECTED,  // `number`: why, in EPurrDisconnectReason's, and `text` what was said with it
    PURR_UNREAL_ROOM,          // `text`: what others join the match by, "" for no more
    PURR_UNREAL_JOINED,        // `number`: another player
    PURR_UNREAL_LEFT,
    PURR_UNREAL_HOST,          // `number`: 1 where this machine runs the match now
    PURR_UNREAL_ASKED,         // The `request` of that number is over: `ok` and `room`, or why not, as for DISCONNECTED
} purr_unreal_session_kind;

typedef struct purr_unreal_session {
    uint32_t kind, number, request;
    uint8_t ok, purr_pad[3];
    char room[64], text[256];
} purr_unreal_session;

// Who runs the matches a game opens and joins, by the numbers Project Settings keeps (EPurrHostingMode)
typedef enum purr_unreal_hosting {
    PURR_UNREAL_PLAYER = 0, // The machine that opens one
    PURR_UNREAL_CONSENSUS = 1, // Every machine in it, in PurrLay's order
    PURR_UNREAL_DEDICATED = 2, // A server of the game's, which this machine joins
    PURR_UNREAL_SINGLE = 3, // This machine alone, which nobody joins
} purr_unreal_hosting;

// `number` of a PURR_UNREAL_START: this machine runs the match with no player of its own in it (PURR_START_UNPLAYED)
#define PURR_UNREAL_UNPLAYED 1u

typedef enum purr_unreal_ready {
    PURR_UNREAL_RUNNING,    // It isn't done
    PURR_UNREAL_SHOWN,
    PURR_UNREAL_UNREADABLE, // What the match shows can't be read (last_error says why)
} purr_unreal_ready;

// purr/session.h's PURR_PACKET_TYPES and PURR_PACKET_BYTES: the types a machine hears and the bytes of a packet at most
#define PURR_UNREAL_PACKET_TYPES 32u
#define PURR_UNREAL_PACKET_BYTES 512u

typedef struct purr_unreal_api {
    uint32_t version; // PURR_UNREAL_VERSION

    // Loads the game `folder` has the build of (UTF-8), one at a time a process, in no match until one is started, opened or
    // joined (`request`). NULL, and `why` says what to do. With PURR_UNREAL_CONSENSUS, the matches it opens and the codes it
    // joins by are Consensus rooms', opened in PurrLay's `region`, "" for the one that answers first. `room`: the code the rooms it opens have, "" for a new
    // one each time. In Consensus, where that room is there already, opening is joining it
    purr_unreal_match *(*open)(const char *folder, const char *project_key, purr_unreal_hosting hosting, const char *region, const char *room, char *why, uint32_t capacity);
    void (*close)(purr_unreal_match *match);

    // The bit of a key in purr_unreal_input.keys, by its name in purr/devices.h (`w`, `digit1`, `leftShift`): -1 for none
    int (*key)(const char *name);

    // One frame of `seconds`, for a screen of `width` by `height`. False where what the match shows can't be read
    // (last_error says why): the rows below are then none.
    bool (*frame)(purr_unreal_match *match, float seconds, float width, float height, const purr_unreal_input *input);
    // The same frame on the simulation's own thread (purr_embed_frame_begin): what's read of the match is the last frame's
    // until frame_ready says that this one is shown. False where there's no thread for it, and `frame` is to be called
    bool (*frame_begin)(purr_unreal_match *match, float seconds, float width, float height, const purr_unreal_input *input);
    // The frame begun, shown where it's done; `wait`: waits until it is
    purr_unreal_ready (*frame_ready)(purr_unreal_match *match, bool wait);
    // What the game's own Session calls do. `text`: a room's code to join, or an address to connect to (`<address>/0` has
    // a dedicated server make a match, `<address>/<id>` joins one). Who's kicked or banned reads
    // it. `number`: the port to open on or connect to, 0 for the default, or the player to kick, ban or let in again. 0
    // where it does nothing, which `refused` and `log` say, else the number `session_next` says how it went by
    uint32_t (*request)(purr_unreal_match *match, purr_unreal_ask ask, const char *text, uint32_t number);
    const char *(*last_error)(const purr_unreal_match *match);
    void (*status)(const purr_unreal_match *match, purr_unreal_status *out);
    void (*log)(purr_unreal_match *match, purr_unreal_said said, void *user);
    // Why the last `request`, `command`, `opening`, `set_input`, `local` or `change` did nothing, "" where it was taken:
    // purr/embed.h's purr_embed_refused. Until the next of those
    const char *(*refused)(const purr_unreal_match *match);
    // The next thing that became of the session, in order. False for no more
    bool (*session_next)(purr_unreal_match *match, purr_unreal_session *out);
    const char *(*words)(purr_unreal_match *match, purr_unreal_words kind); // "" for nothing to say. Until the next
    // The players in the match the last frame showed, by number, the lowest first: how many, and the first `room` of them
    uint32_t (*players)(purr_unreal_match *match, uint32_t *numbers, uint32_t room);

    // What the last frame showed. A row is an entity's place in it, until the next frame, as is all that's handed out.
    // Once what's shown was said (`follow`), a frame brings what was asked for by now alone: a component first read since is
    // found in this frame too, and an event's first is one of the frame after `type` named it
    uint32_t (*entity_count)(const purr_unreal_match *match);
    bool (*entity)(const purr_unreal_match *match, uint32_t row, purr_unreal_entity *out);

    // A prefab's name, by its number from 0, NULL after the last. A Prefab's value is that number and one, 0 for none
    const char *(*prefab)(const purr_unreal_match *match, uint32_t index);

    bool (*has)(purr_unreal_match *match, uint32_t row, const char *component);
    // A component's field, as the game lays it out: its bytes into `out`, which has to be of the field's size. False
    // where the entity hasn't the component, the component hasn't the field, or the size isn't its
    bool (*read)(purr_unreal_match *match, uint32_t row, const char *component, const char *field, void *out,
                 uint32_t size);

    // For showing a class's Actors. A type by its name, PURR_UNREAL_NONE where the game has none, the same while `build`
    // says the same. What this machine alone has of a component is a type of its own: `Animator.Animated.local`
    uint64_t (*build)(const purr_unreal_match *match);
    uint32_t (*type)(purr_unreal_match *match, const char *name);
    bool (*field)(const purr_unreal_match *match, uint32_t type, const char *name, purr_unreal_field *out);
    bool (*rows)(purr_unreal_match *match, uint32_t component, purr_unreal_rows *out);
    // An entity's row, by which it is: PURR_UNREAL_NONE where the last frame didn't show it. And its place: false where it
    // has none
    uint32_t (*find)(purr_unreal_match *match, uint64_t birth, uint64_t lineage);
    bool (*place)(const purr_unreal_match *match, uint32_t row, purr_unreal_place *out);
    // Showing classes, above. `follow` again when `build` says another. `anew`: nothing is held any more. `changes` once a
    // frame, false where nothing is shown or `follow` is due
    void (*follow)(purr_unreal_match *match, const purr_unreal_class *classes, uint32_t count, bool anew);
    bool (*changes)(purr_unreal_match *match, purr_unreal_changes *out);
    void (*hold)(purr_unreal_match *match, uint32_t slot);
    void (*again)(purr_unreal_match *match, uint32_t slot);
    void (*let_go)(purr_unreal_match *match, uint32_t slot);
    void (*values)(purr_unreal_match *match, uint32_t type, purr_unreal_values *out);
    uint32_t (*lost)(purr_unreal_match *match, uint32_t type, const uint32_t **slots); // How many. Until the next, too
    // A singleton's value, by its type. False where the match has none of it
    bool (*singleton)(purr_unreal_match *match, uint32_t type, const uint8_t **out, uint32_t *size);
    // A text's UTF-8, or a list's items, which the 4 bytes at `handle` name. False where they name none
    bool (*bytes)(const purr_unreal_match *match, const uint8_t *handle, const uint8_t **out, uint32_t *size);

    // The next of the events the last frame brought, in the order they were heard. False after the last
    bool (*event)(purr_unreal_match *match, purr_unreal_event *out);
    // Where what shows an entity isn't there yet, as its level is loading (`came` says it, and nothing holds it), the last
    // event `event` gave is one of the next frame's, too: for that entity alone. False where it isn't waited for
    bool (*later)(purr_unreal_match *match, uint64_t birth, uint64_t lineage);
    // Sends a command to an entity, with a value for each thing it takes, in order. False, and `why` says what's wrong
    bool (*command)(purr_unreal_match *match, const char *name, uint64_t birth, uint64_t lineage, const purr_unreal_value *values,
                    uint32_t count, char *why, uint32_t capacity);

    // A command the match opens with, while a start is held (purr_unreal_status.start_held): heard before anything of the
    // match, on every machine in it, with a value for each thing it takes, plain ones alone. False, and `why`, as `command`
    bool (*opening)(purr_unreal_match *match, const char *name, const purr_unreal_value *values, uint32_t count, char *why, uint32_t capacity);

    // Sets what this player's input is from now on, by its struct's name and its fields'. One
    // left out keeps its default, or is the devices' to fill. One set for a match that wasn't there yet has `waited`: what
    // moved then, its Accumulate fields, is in none of the match's ticks
    purr_unreal_input_set (*set_input)(purr_unreal_match *match, const char *name, const purr_unreal_named *fields, uint32_t count,
                                       bool waited, char *why, uint32_t capacity);

    // Writes a field of one of the game's local singletons, which its next ticks read, with zeros for the entity, or of what
    // this machine alone has of an entity's component, which its next frame reads. False where there's no such field
    bool (*local)(purr_unreal_match *match, uint32_t type, uint32_t offset, uint64_t birth, uint64_t lineage, const void *value, uint32_t size);

    // purr/embed.h's calls that take and give plain values, passed on as they are: what each does is said there
    // <embed_api fields>
    void (*player_camera)(purr_unreal_match *match, double x, double y, double z, double pitch, double yaw, double roll, float field_of_view, float aspect, float near_clip, float far_clip, float half_height, bool orthographic);
    uint32_t (*player_at)(purr_unreal_match *match, uint32_t place);
    void (*keep)(purr_unreal_match *match, float seconds);
    bool (*pause)(purr_unreal_match *match, bool paused);
    bool (*step)(purr_unreal_match *match);
    bool (*show)(purr_unreal_match *match, uint32_t tick);
    bool (*go_on)(purr_unreal_match *match);
    void (*replay_end)(purr_unreal_match *match);
    void (*profile)(purr_unreal_match *match, bool on);
    void (*profile_clear)(purr_unreal_match *match);
    void (*desync_check)(purr_unreal_match *match, bool on);
    void (*correction_smoothing)(purr_unreal_match *match, float scale);
    void (*timeout)(purr_unreal_match *match, uint32_t seconds);
    void (*late_join)(purr_unreal_match *match, int32_t how);
    void (*network_says_lost)(purr_unreal_match *match, bool says);
    void (*network_reliable)(purr_unreal_match *match, uint32_t serial, bool reliable);
    void (*network_takes_codes)(purr_unreal_match *match, bool takes);
    void (*consensus_registers)(purr_unreal_match *match, bool registers);
    bool (*proof_wanted)(purr_unreal_match *match);
    // </embed_api>

    // A debugger's, as purr/embed.h has each: keep seconds of ticks (0 for none), then pause or go on, step, show a tick
    // kept and go on from it, and end a replay (above). A recording's bytes hold until the next call
    void (*travel)(const purr_unreal_match *match, purr_unreal_travel *out);
    const uint8_t *(*recording)(purr_unreal_match *match, uint32_t *size);
    bool (*replay)(purr_unreal_match *match, const uint8_t *data, uint32_t size);
    // The match saved, on the machine that runs its server, its bytes until the next call, and a match begun again from
    // those. NULL or false where it can't be. `out` has why, or what was saved or loaded and what of it was dropped
    const uint8_t *(*checkpoint_save)(purr_unreal_match *match, uint32_t *size, purr_unreal_checkpoint *out);
    bool (*checkpoint_load)(purr_unreal_match *match, const uint8_t *data, uint32_t size, purr_unreal_checkpoint *out);
    // Changes a field of the match, on the machine that runs its server or for everyone in its Consensus room: its bytes,
    // then its text or list. `fixed` says why it can't now, "" where it can, until the next call
    bool (*change)(purr_unreal_match *match, uint32_t type, uint32_t offset, uint64_t birth, uint64_t lineage, const void *value, uint32_t size);
    const char *(*fixed)(const purr_unreal_match *match);

    // Where the match's time went in the last `seconds`, or since profile_clear for 0: what the editor's Profiler window
    // shows. The bytes are laid out as purr_embed_profile_window says, hold until the next call, and are NULL while
    // there's nothing to say
    const uint8_t *(*profile_window)(purr_unreal_match *match, float seconds, uint32_t *size);

    // Who may join, where the game has a check of its own, as purr/embed.h has it ("Who the players are"): on, both are
    // asked for after each frame. A proof's bytes hold until the next call. An answer with no account turns the player
    // away with `message`. A NULL message is a check that's broken, for which there are words already
    void (*authenticates)(purr_unreal_match *match, bool on);
    void (*prove)(purr_unreal_match *match, const void *proof, uint32_t size);
    void (*prove_failed)(purr_unreal_match *match, const char *message);
    bool (*check_next)(purr_unreal_match *match, uint64_t *id, const uint8_t **proof, uint32_t *size);
    bool (*check_answer)(purr_unreal_match *match, uint64_t id, const void *account, uint32_t size, const char *message);

    // A Consensus room takes the builds registered with its project. `registers` says this program can register one, as an
    // editor signed in to the project can: then `unregistered` is true every frame that a room waits for this build,
    // with its simulation's ID and its most players, until `registered` says how that went: NULL or "" for done, or
    // why it couldn't be, which the game hears
    bool (*consensus_unregistered)(purr_unreal_match *match, uint8_t simulation[32], uint32_t *players);
    void (*consensus_registered)(purr_unreal_match *match, const char *why);

    // Packets between players' machines, outside the match, as purr/embed.h has each ("Packets"): a type's number by its name
    // and its fields, 0 where it can't have one, and the types this machine hears. `players`: `count` of them, NULL for everyone
    // else. What came holds until the next call, NULL for no more. `refused` says why one of these did nothing
    uint32_t (*packet_type)(purr_unreal_match *match, const char *name, const char *shape);
    bool (*hear_packets)(purr_unreal_match *match, const uint32_t *types, uint32_t count);
    bool (*send_packet)(purr_unreal_match *match, uint32_t type, const uint32_t *players, uint32_t count, const void *data, uint32_t size);
    const uint8_t *(*packet_next)(purr_unreal_match *match, uint32_t *sender, uint32_t *type, uint32_t *size);

    // Edits shared with everyone in a match an editor plays, between the match and `purr edits`:
    // the next line it has for it, NULL for none, until the next call, and one of the tool's answers, false for a line
    // that isn't a match's (purr/embed.h, purr_embed_edits_next)
    const char *(*edits_next)(purr_unreal_match *match);
    bool (*edits_take)(purr_unreal_match *match, const char *line);

    // The purr the plugin's release names, fetched on a thread of its own, with no match (platform/editor/get_purr.h):
    // `release` is purr.json's text and `wait_ms` 0 but in a test. A stop keeps what came.
    // `get_read` gives a purr_unreal_get_phase, how far it is, and what to do where there's something to; `get_other` what
    // to say of a purr the developer named that isn't the plugin's version, or (`answer` NULL) isn't there
    purr_unreal_get *(*get_open)(const char *release, const char *version, uint32_t wait_ms);
    void (*get_close)(purr_unreal_get *get);
    void (*get_begin)(purr_unreal_get *get);
    void (*get_stop)(purr_unreal_get *get);
    uint32_t (*get_read)(purr_unreal_get *get, uint64_t *got, uint64_t *bytes, char *words, uint32_t capacity);
    const char *(*get_folder)(const purr_unreal_get *get);
    const char *(*get_command)(const purr_unreal_get *get);
    void (*get_other)(const purr_unreal_get *get, const char *variable, const char *purr, const char *answer, char *out, uint32_t capacity);
    void (*sha256)(const void *data, uint64_t size, uint8_t out[32]);
    // Null when the host was built without development tools. Borrow the answer until the next call.
    const char *(*console)(purr_unreal_match *match, const char *line, uint32_t mode);
} purr_unreal_api;

// A field across every row, borrowed until the next frame. Its first value may be unaligned.
static inline bool purr_unreal_column(const purr_unreal_api *api, purr_unreal_match *match,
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
