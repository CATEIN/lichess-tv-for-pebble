#include <pebble.h>
#include "piece_sets.h"

// --- Pebble 2 Duo (flint) -------------------------------------------------
//
// 144x168 and black & white. The board fills the width (18px squares, so
// "Big" and "Biggest" are the same board and there's no size setting), on
// 1-bit piece sheets ("duo"/"duo_small" from tools/build-piece-sets.py)
// whose pieces carry a white halo so they read on the dithered dark
// squares - see fill_board_square. Anything drawn in a color elsewhere
// falls back to plain black/white there (UI_COLOR).
#if defined(PBL_PLATFORM_FLINT)
#define DUO 1
#define s_piece_set_big_ids      s_piece_set_duo_ids
#define s_piece_set_biggest_ids  s_piece_set_duo_ids
#define s_piece_set_small_ids    s_piece_set_duo_small_ids
#endif
#define UI_COLOR(color, bw) PBL_IF_COLOR_ELSE(color, bw)

#if defined(DUO)
#define BOARD_TOP         24
#else
#define BOARD_TOP         30
#endif
#define STATUS_HEIGHT     26
#define STALE_TIMEOUT_MS  20000
#define STREAM_CHECK_TIMEOUT_MS 6000
#define NUM_PIECE_TYPES   12
#define NUM_CHANNELS      15

// --- Lichess Broadcasts -------------------------------------------------
//
// The channel menu gets one extra row ("Live Broadcasts", row index
// NUM_CHANNELS) that leads to a broadcast list, then a live-game list,
// both populated dynamically over AppMessage by index.js (see
// MESSAGE_KEY_BroadcastIndex / MESSAGE_KEY_GameIndex below) since neither
// list is known at compile time the way the TV channel list is.
#define MAX_BROADCASTS        20
#define MAX_BROADCAST_GAMES   12
#define BROADCAST_ID_LEN      12
#define BROADCAST_NAME_LEN    72
#define BROADCAST_SUB_LEN     64
#define BROADCAST_PLAYER_LEN  32

#define MAX_STREAMERS          20
#define STREAMER_NAME_LEN      24

#define TITLE_NAME_GAP    3
#define NAME_WING_GAP     3
#define WING_ICON_SIZE    14
#if defined(DUO)
#define CLOCK_WIDTH       52   // "1:02:05" is ~47px; leaves the names room on 144px
#else
#define CLOCK_WIDTH       70
#endif
#define ROW_HEIGHT        16

#define TITLE_COLOR       UI_COLOR(GColorFromRGB(0xC5, 0x8C, 0x18), theme_fg_color())
// A flagged clock turns red; there's no red in black & white, where the
// result chip next to the rating says it instead.
#define FLAGGED_COLOR     UI_COLOR(GColorRed, theme_fg_color())

// Head-to-head score badge (small green box) shown to the right of each
// player's rating - see SCORE_BADGE_COLOR / layout_score_badge below.
#define SCORE_BADGE_HEIGHT   14
#define SCORE_BADGE_PAD_X    4
#define SCORE_ELO_GAP        4
#define SCORE_BADGE_COLOR    GColorGreen

// Scrolling ("marquee") status text - used when the status line (channel/
// broadcast name plus "Lichess TV"/"live" etc) is too wide to fit, e.g.
// "Racing Kings" or a long tournament name. Runs a single pass per trigger:
// parked showing the text truncated with an ellipsis -> after a dwell,
// scrolls left until the end of the text is on screen -> pauses there
// briefly -> back to parked/truncated, and stops there. A fresh pass only
// starts again when explicitly (re)triggered - see status_scroll_timer_
// callback for the state machine and refresh_status_scroll_state /
// restart_status_scroll_pass for the trigger points (text actually
// changing - which covers a channel switch or pausing/unpausing, since
// both change the status text - or the board sliding up/down).
#define STATUS_SCROLL_STEP_PX          2
#define STATUS_SCROLL_INTERVAL_MS      40
#define STATUS_SCROLL_PAUSE_AT_END_MS  500
#define STATUS_SCROLL_PAUSE_AT_START_MS 1200
#define STATUS_FONT_KEY                FONT_KEY_GOTHIC_18_BOLD

// Broadcast-list row marquee (see restart_broadcast_row_marquee below) -
// character-granular rather than pixel-granular, so a plain estimate of
// the default menu cell's left/right padding is good enough here.
#define ROW_SCROLL_CHAR_INTERVAL_MS    140
#define BROADCAST_ROW_TEXT_PAD_PX      20

// Shared marquee state machine, used by both the status bar above and the
// broadcast-list row marquee (see broadcast_row_scroll_timer_callback).
typedef enum {
    MARQUEE_PARKED = 0,   // static, showing the truncated/ellipsis view
    MARQUEE_SCROLLING,    // actively scrolling toward the end of the text
    MARQUEE_END_PAUSE     // reached the end, paused there before resetting
} MarqueePhase;

// Small "button feedback" nudge of the board while paused in move-review
// mode (UP/DOWN no longer slide the info panel there, so this stands in as
// a tactile acknowledgement that the press registered). A stronger jitter
// is used for the "hit the end of history" and enter/exit-review cases so
// those stand out from ordinary move-to-move navigation.
#define JITTER_PIXELS_WEAK    3
#define JITTER_PIXELS_STRONG  6
#define JITTER_OUT_MS         70
#define JITTER_BACK_MS        90

// How fast UP/DOWN step through history while held down in paused/review
// mode (see s_up_hold_timer / s_down_hold_timer below). A quick tap has to
// clear HOLD_INITIAL_DELAY_MS before auto-repeat kicks in at all, so an
// ordinary single press only ever moves one step - only a genuine hold
// reaches the faster HOLD_REPEAT_MS pace.
#define HOLD_INITIAL_DELAY_MS  400
#define HOLD_REPEAT_MS         130

#define PERSIST_KEY_THEME               1
#define PERSIST_KEY_SIZE                2
#define PERSIST_KEY_WRIST_FLICK         3
// 4 held the last-move highlight colour, no longer a setting.
#define PERSIST_KEY_INACTIVITY_TIMEOUT  5
#define PERSIST_KEY_ROOT_CHOICE         6
#define PERSIST_KEY_DARK_MODE           7
#define PERSIST_KEY_PIECE_SET           8
// 9 and 10 held an earlier eval bar mode/engine scheme - retired.
#define PERSIST_KEY_EVAL_FLAGS          11
#define PERSIST_KEY_EVAL_ENGINE         12
// 13 held Show Best Move as a plain on/off - retired.
#define PERSIST_KEY_BEST_MOVE_MODE      14
#define PERSIST_KEY_BACKLIGHT           15   // old on/off switch - read once to migrate
#define PERSIST_KEY_BACKLIGHT_LEVEL     16
#define PERSIST_KEY_SIMPLE_STATUS       17
#define PERSIST_KEY_ANIMATE_FLIP        18

// --- Round (gabbro) layout ----------------------------------------------
//
// The Round 2's 260x260 display is a circle, so the largest board that
// fits without losing its corners is ~183px across (260 / sqrt 2). 22px
// squares give a 176px board whose corners sit just inside the circle,
// with its own 24px piece set (resources/images/pieces/gabbro). The board
// size setting doesn't apply there - there's no room for an edge-to-edge
// variant on a round screen. Everything else (status line, player info)
// is laid out centered and inset so it stays inside the circle.
#define ROUND_SQUARE_SIZE      22
#define ROUND_INFO_HEIGHT      88
#define ROUND_STATUS_INSET_X   62   // the circle is only ~140px wide up at the status line
#define ROUND_STATUS_TOP       14
#define ROUND_NAME_MAX_W       120
#define ROUND_INFO_CENTER_GAP  6

// --- Views ----------------------------------------------------------------
//
// DOWN cycles through three views of the live game:
//   VIEW_BOARD       the full-size board under the status line
//   VIEW_INFO        board slid up, both players' info underneath
//   VIEW_EVERYTHING  a smaller board with one player's info above it and
//                    the other's below, so names/ratings/clocks/scores and
//                    the whole board are on screen at once
// Each player's info is its own block (s_black_info_layer /
// s_white_info_layer) so going between VIEW_INFO and VIEW_EVERYTHING can
// glide the upper block up to the top while the board shrinks into place.
// The small board uses its own piece sheets (the "small"/"round_small"
// sizes from tools/build-piece-sets.py), swapped in partway through the
// shrink - see board_layer_update_proc.
#define PLAYER_BLOCK_HEIGHT     34
#define EVERYTHING_GAP          2
#if defined(DUO)
#define EVERYTHING_SQUARE_SIZE  12   // two player blocks leave 96px of 168
#else
#define EVERYTHING_SQUARE_SIZE  PBL_IF_ROUND_ELSE(17, 19)
#endif
#define VIEW_SLIDE_MS           240
#define VIEW_MORPH_MS           230
// Once the board has shrunk into the everything view, the eval bar and
// the engine-lines column slide out from behind it with the same
// overshoot "jitter" as the board/info slide.
#define EVAL_POP_MS             260

typedef enum {
    VIEW_BOARD = 0,
    VIEW_INFO,
    VIEW_EVERYTHING
} ViewMode;

// --- Evaluation bar -------------------------------------------------------
//
// Drawn to the left of the small board in the everything view, with the
// eval itself ("+0.3", "#-2") on a label across its middle. The phone does
// all the work (see "Evaluation bar" in index.js) and sends, per position,
// White's winning chances in permille (MESSAGE_KEY_EvalWhite, -1 = none
// yet) and the label (MESSAGE_KEY_EvalText). Both are also kept with their
// move in the history, so the bar follows along while paused.
//
// The layer is a column EVAL_COLUMN_WIDTH wide - wider than the bar
// itself - so the label has room to stick out either side of the bar.
#define EVAL_BAR_WIDTH        12
#define EVAL_COLUMN_WIDTH     24
#define EVAL_BAR_GAP          4
#define EVAL_LABEL_HEIGHT     16
#define EVAL_TEXT_LEN         6
#define BEST_MOVE_LEN         6    // UCI, e.g. "e7e8q"
#define EVAL_LINES_LEN        40   // "Nf3 +0.3|d4 +0.2|c4 +0.1" (see EvalLines)
#define EVAL_LINES_MAX        3
// Right-hand column of the everything view: the engine's top lines.
#define LINES_COLUMN_WIDTH    PBL_IF_ROUND_ELSE(36, 24)
#define ANALYSIS_TIME_HEIGHT  15   // the time, at the foot of the lines column
// Best-move arrow, and the first line's text in the right-hand column.
#define BEST_MOVE_COLOR       GColorBlueMoon

// Show Best Move setting (MESSAGE_KEY_ShowBestMove). Must match the
// BEST_MOVE_* values in index.js. Independent of the eval bar's per-game
// toggles: the phone keeps looking up evals while either one needs them.
typedef enum {
    BEST_MOVE_OFF = 0,
    BEST_MOVE_ON,
    BEST_MOVE_ANALYSIS_ONLY,   // only in the everything view, next to the eval bar
    NUM_BEST_MOVE_MODES
} BestMoveMode;
#define EVAL_ANIM_INTERVAL_MS 33

// MESSAGE_KEY_EvalBarFlags bits: a global switch plus one per kind of
// game. Must match the EVAL_FLAG_* values in index.js.
#define EVAL_FLAG_ON          1
#define EVAL_FLAG_TV          2
#define EVAL_FLAG_BROADCASTS  4
#define EVAL_FLAG_STREAMERS   8
#define EVAL_FLAG_ALL         15
#define DEFAULT_EVAL_FLAGS    (EVAL_FLAG_ON | EVAL_FLAG_BROADCASTS | EVAL_FLAG_STREAMERS)

// Only the phone uses this (which engine to fall back on when Lichess has
// no eval), but it's set here like every other watch setting.
typedef enum {
    EVAL_ENGINE_PHONE = 0,
    EVAL_ENGINE_CHESS_API,
    EVAL_ENGINE_STOCKFISH_ONLINE,
    NUM_EVAL_ENGINES
} EvalEngine;

// The last move's two squares are always tinted with this (it used to be
// a setting; "Green 2" was the one worth keeping).
#define LAST_MOVE_HIGHLIGHT_COLOR GColorScreaminGreen

typedef enum {
    BOARD_SIZE_BIG = 0,
    BOARD_SIZE_BIGGEST = 1
} BoardSize;

typedef struct {
    const char *name;
    GColor light_color;
    GColor dark_color;
} BoardTheme;

static const BoardTheme s_themes[] = {
    { "Brown",       GColorFromRGB(0xFF, 0xFF, 0xAA), GColorFromRGB(0xAA, 0xAA, 0x55) },
    { "Blue 2",      GColorFromRGB(0xAA, 0xAA, 0xAA), GColorFromRGB(0x55, 0x55, 0xAA) },
    { "Green",       GColorFromRGB(0xFF, 0xFF, 0xAA), GColorFromRGB(0x55, 0xAA, 0x55) },
    { "Olive",       GColorFromRGB(0xAA, 0xAA, 0x55), GColorFromRGB(0x55, 0x55, 0x00) },
    { "Gray",        GColorFromRGB(0xFF, 0xFF, 0xFF), GColorFromRGB(0xAA, 0xAA, 0xAA) },
    { "Purple",      GColorFromRGB(0xAA, 0x55, 0xAA), GColorFromRGB(0x55, 0x00, 0xAA) },
    { "Purple-Diag", GColorFromRGB(0xFF, 0xAA, 0xFF), GColorFromRGB(0xAA, 0x55, 0xAA) },
    { "Leather",     GColorFromRGB(0xFF, 0xAA, 0x55), GColorFromRGB(0xAA, 0x55, 0x00) },
    { "Pink",        GColorFromRGB(0xFF, 0xAA, 0xAA), GColorFromRGB(0xAA, 0x55, 0x55) }
};

#define NUM_THEMES (sizeof(s_themes) / sizeof(s_themes[0]))

static Window     *s_main_window;
static Layer      *s_board_layer;
static Layer      *s_status_layer;
static AppTimer   *s_stale_timer;
static AppTimer   *s_stream_check_timer;
static bool        s_awaiting_stream_check = false;

// Scrolling status text state (see status_layer_update_proc /
// refresh_status_scroll_state). s_status_display is whichever of s_status
// (live) or s_review_status_text (paused) is currently on screen - kept
// separate from both so re-measuring/scrolling never has to guess which
// source is active.
static char      s_status_display[64] = "";
// Status Bar setting (Appearance). Simple, the default, shows just what's
// being watched - "Lichess TV", or the streamer/player/broadcast name -
// with the time on the right; Detailed shows the phone's full status
// ("Blitz \u2022 Lichess TV \u2022 live"). Messages (results, "switching...",
// "feed lost") always show in full.
static bool        s_simple_status = true;
static bool        s_status_display_simple = false;  // what's on screen now
static char        s_time_text[8] = "";
static Layer      *s_analysis_time_layer = NULL;
static int        s_status_text_width = 0;
static int        s_status_scroll_offset = 0;
static bool        s_status_needs_scroll = false;
static MarqueePhase s_status_scroll_phase = MARQUEE_PARKED;
static AppTimer   *s_status_scroll_timer = NULL;

// Inactivity (auto-exit) timeout. 0 minutes means "Off" - no auto-exit.
static AppTimer   *s_inactivity_timer = NULL;
static uint32_t    s_inactivity_timeout_min = 0;

static Layer      *s_eval_bar_layer;
static Layer      *s_black_info_layer;
static Layer      *s_white_info_layer;
static PropertyAnimation *s_black_info_animation = NULL;
static PropertyAnimation *s_white_info_animation = NULL;
static TextLayer  *s_black_title_layer;
static TextLayer  *s_black_name_layer;
static TextLayer  *s_black_elo_layer;
static TextLayer  *s_black_clock_layer;
static Layer      *s_black_wing_layer;
static Layer      *s_black_score_layer;
static TextLayer  *s_white_title_layer;
static TextLayer  *s_white_name_layer;
static TextLayer  *s_white_elo_layer;
static TextLayer  *s_white_clock_layer;
static Layer      *s_white_wing_layer;
static Layer      *s_white_score_layer;

// Root chooser ("Lichess TV" / "Live Broadcasts") - the very first thing
// UP shows until the user has picked one or the other at least once (see
// s_root_choice / perform_up_step). Persisted (PERSIST_KEY_ROOT_CHOICE) so
// it's remembered across app restarts the same way the channel/broadcast
// selection itself is remembered by index.js.
typedef enum {
    ROOT_CHOICE_NONE = 0,
    ROOT_CHOICE_TV = 1,
    ROOT_CHOICE_BROADCAST = 2,
    ROOT_CHOICE_STREAMER = 3
} RootChoice;
static RootChoice s_root_choice = ROOT_CHOICE_NONE;
static Window     *s_root_window;
static MenuLayer  *s_root_menu_layer;

static Window     *s_channel_window;
static MenuLayer  *s_menu_layer;

static Window     *s_broadcast_window;
static MenuLayer  *s_broadcast_menu_layer;
static Window     *s_game_window;
static MenuLayer  *s_game_menu_layer;

static Window     *s_streamer_window;
static MenuLayer  *s_streamer_menu_layer;

static Window     *s_settings_window;
static MenuLayer  *s_settings_menu_layer;
static Window     *s_picker_window;
static MenuLayer  *s_picker_menu_layer;
static Window     *s_eval_settings_window;
static MenuLayer  *s_eval_settings_menu_layer;
static Window     *s_appearance_window;
static MenuLayer  *s_appearance_menu_layer;

// App-wide theme: dark (white text on black) by default, or light. Toggled
// from the Settings row of the root chooser or from the phone's config
// page (MESSAGE_KEY_DarkMode), and persisted on the watch, which is the
// source of truth - see apply_ui_theme / MESSAGE_KEY_SyncSettings.
static bool s_dark_mode = true;

// Whether each clock is currently showing as flagged (red) - kept so a
// theme change can repaint the clocks without losing that.
static bool s_white_flagged = false;
static bool s_black_flagged = false;

static GBitmap *s_piece_bitmaps[NUM_PIECE_TYPES];
static GBitmap *s_piece_sheet;
// The same set at the everything view's smaller size.
static GBitmap *s_small_piece_bitmaps[NUM_PIECE_TYPES];
static GBitmap *s_small_piece_sheet;
static int s_current_piece_set = 0;

// --- Game link QR code ------------------------------------------------------
//
// UP + DOWN together turns the board into a QR code of the game's Lichess
// link (built on the phone - see "Game link QR code" in index.js - and
// kept here as MESSAGE_KEY_GameQr's module bits), for opening the game on
// the phone with its camera. The switch is a Portal-2-style panel flip:
// every square turns edge-on about its vertical axis and comes back round
// showing its slice of the code, each starting QR_SWEEP_STEP_MS after its
// up-left neighbour so the flip sweeps diagonally across the board, with
// a little overshoot as each panel lands. UP + DOWN again, BACK, or a
// plain UP/DOWN press flips it back.
#define QR_MAX_SIZE       41     // modules per side (version 6 - links stay well under this)
#define QR_QUIET_MODULES  2      // white border, in modules
#define QR_FLIP_MS        340    // one panel turning over
#define QR_SWEEP_STEP_MS  45     // delay between neighbouring diagonals
#define QR_TOTAL_MS       (QR_FLIP_MS + 14 * QR_SWEEP_STEP_MS)
static uint8_t    s_qr_size = 0;                    // 0 = no link yet
static uint8_t    s_qr_bits[(QR_MAX_SIZE * QR_MAX_SIZE + 7) / 8];
static bool       s_qr_shown = false;               // where the panels are heading
static Animation *s_qr_animation = NULL;
static int        s_qr_elapsed_ms = QR_TOTAL_MS;    // progress of the current flip
static GBitmap *s_patron_wing_bitmap;

static int s_current_theme_index = 0;
static BoardSize s_current_board_size = BOARD_SIZE_BIG;

static ViewMode s_view_mode = VIEW_BOARD;

static int         s_eval_flags = DEFAULT_EVAL_FLAGS;
static EvalEngine  s_eval_engine = EVAL_ENGINE_PHONE;
static int         s_eval_white = -1;    // latest value from the phone
static char        s_eval_text[EVAL_TEXT_LEN] = "";
static char        s_best_move[BEST_MOVE_LEN] = "";    // for the live position, "" if unknown
static char        s_eval_lines[EVAL_LINES_LEN] = "";
static int         s_eval_depth = 0;
static bool        s_eval_busy = false;   // phone still working on the live position ("...")
static PropertyAnimation *s_eval_bar_pop_animation = NULL;
static PropertyAnimation *s_eval_lines_pop_animation = NULL;
static BestMoveMode s_best_move_mode = BEST_MOVE_ON;

// Backlight setting (top of Settings, also on the phone page): keeps the
// light on while the app is open at Low (~10%), Medium (~40%) or High
// white. There's no brightness API - on watches with a colour backlight
// (Time 2) a grey tint *is* the dimming, since the tint scales the LED
// output. Elsewhere (Round 2) the tint is a no-op, so every level is the
// normal brightness there. The system drops both on app exit and when a
// notification takes over, so apply_backlight() runs again whenever the
// app regains focus. MESSAGE_KEY_Backlight carries the level.
typedef enum {
    BACKLIGHT_OFF = 0,
    BACKLIGHT_LOW,
    BACKLIGHT_MEDIUM,
    BACKLIGHT_HIGH,
    NUM_BACKLIGHT_LEVELS
} BacklightLevel;

static const uint32_t s_backlight_rgb[NUM_BACKLIGHT_LEVELS] = {
    0x000000,
    0x1A1A1A,   // 26/255 per channel  ~ 10%
    0x666666,   // 102/255             ~ 40%
    0xFFFFFF,
};
static const char *const s_backlight_names[NUM_BACKLIGHT_LEVELS] = {
    "Off", "Low", "Medium", "High"
};
static BacklightLevel s_backlight_level = BACKLIGHT_OFF;
static Layer      *s_eval_lines_layer;
static int         s_eval_display = -1;  // what the bar shows, eased toward s_eval_white
static AppTimer   *s_eval_anim_timer = NULL;
// True in VIEW_INFO and VIEW_EVERYTHING - i.e. "not the plain board view",
// which is all most callers (UP/BACK/pause) care about.
static bool s_is_info_visible = false;
static PropertyAnimation *s_board_animation = NULL;

// Move-review mode: entered/exited with a single press of the SELECT
// button. While active, UP/DOWN page through the locally-stored move
// history (see s_move_history below) instead of their normal channel-menu
// / info-panel roles - no round trip to the phone needed - and the clocks
// stop ticking locally since we're looking at a frozen historical position
// rather than the live game.
static bool s_review_mode = false;

// Jitter animation state (see JITTER_* defines above / start_board_jitter).
static PropertyAnimation *s_jitter_animation = NULL;
static int s_jitter_base_x = 0;
static int s_jitter_base_y = 0;

// Auto-repeat timers for holding UP/DOWN in review mode (see HOLD_REPEAT_MS
// and perform_up_step/perform_down_step below). Only ever armed while
// s_review_mode is active - live mode's UP/DOWN presses stay strictly
// one-shot, driven straight off the raw button press with no timer at all.
static AppTimer *s_up_hold_timer = NULL;
static AppTimer *s_down_hold_timer = NULL;

// Pending "is this a hold?" check for DOWN outside review mode - see
// down_long_press_timer_callback.
#define QUICK_SETTINGS_HOLD_MS 500
static AppTimer *s_down_long_press_timer = NULL;
static AppTimer *s_up_long_press_timer = NULL;   // same, for UP -> root menu

static bool s_wrist_flick_enabled = false;
static bool s_board_flipped = false;
// Animate Flip setting (Appearance, on by default): flipping the board turns
// it 180 degrees - every piece swings round the centre to its mirrored
// square, staying upright - instead of jumping.
#define FLIP_ANIM_MS 520
static bool       s_animate_flip = true;
static Animation *s_flip_animation = NULL;
static int32_t    s_flip_progress = ANIMATION_NORMALIZED_MAX;   // eased, 0..MAX

static char s_last_move[8] = "";

// --- Move history / review mode --------------------------------------
//
// The watch itself keeps the last moves so UP/DOWN can page through them
// instantly with no round trip to the phone. Every field here comes from
// data the phone already sends on each live board update (BoardFEN,
// LastMove, CheckSquare, the clocks, ActiveColor) plus one new short move
// label (LastMoveSAN) computed on the phone, where string work is much
// cheaper than it would be here.
//
// Two sizes are involved:
//  - MAX_MOVE_HISTORY (64) is the steady-state size used while live -
//    once full, each new move evicts the oldest one, same as before.
//  - MAX_MOVE_HISTORY_PAUSE_CAP (200) is a higher ceiling that only
//    applies while paused: nothing gets evicted out from under a paused
//    view just because the live game keeps producing moves in the
//    background, all the way up to this cap. The moment you resume, the
//    buffer is trimmed straight back down to the steady-state 64.
//
// Each entry is 142 bytes (135 bytes of char fields + 1 byte alignment
// padding + 6 bytes of int16_t fields), and the buffer is sized for the
// pause cap up front: 200 * 142 = ~27.7KB, versus ~8.9KB for the
// steady-state 64. It's allocated from the heap in init() rather than
// declared as a static array, because an app's code + static data
// (.text + .data + .bss) must fit in 64KB - PebbleProcessInfo stores that
// size in a uint16_t - and this buffer alone would push it over. The heap
// comes out of the same 128KB app budget, so nothing is lost by it.
#if defined(DUO)
// The Duo's 64KB holds the app's code as well as its heap, so it keeps a
// shorter history: 40 moves live, 56 while paused (~8KB). With more, the
// heap left over is too small for the piece set picker's menu.
#define MAX_MOVE_HISTORY            40
#define MAX_MOVE_HISTORY_PAUSE_CAP  56
#else
#define MAX_MOVE_HISTORY            64
#define MAX_MOVE_HISTORY_PAUSE_CAP  200
#endif

typedef struct {
    char board[65];       // board only, no move counters (matches s_board)
    char san[10];          // e.g. "Nf3", "Bxc6", "O-O", "exd8=Q"
    char last_move[8];     // uci form, for last-move-square highlighting
    int16_t clock_secs;    // the clock of whichever side just moved, -1 if unknown
    int16_t check_square;  // board index of the checked king, -1 if none
    char eval_text[EVAL_TEXT_LEN]; // eval label for this position, "" if none (see EvalText)
    char best_move[BEST_MOVE_LEN]; // engine's best move here (UCI), "" if none (see BestMove)
    char eval_lines[EVAL_LINES_LEN]; // engine's top lines here, "" if none (see EvalLines)
    int16_t eval_white;    // eval bar value for this position, -1 if none (see EvalWhite)
} MoveHistoryEntry;

static MoveHistoryEntry *s_move_history; // MAX_MOVE_HISTORY_PAUSE_CAP entries, see init()
static int s_move_history_count = 0;

// Whether the newest history entry is the live position - false when the
// latest board came without a move (a new game's first position), so an
// eval for it isn't filed under the previous game's last move.
static bool s_live_position_in_history = false;

// -1 = no valid entry selected (either not reviewing, or reviewing with an
// empty history); otherwise an index into s_move_history.
static int s_review_index = -1;

// Scratch buffer for whatever's currently shown on the status layer while
// reviewing ("4:37  Kf3  Paused", "Last recorded move!", etc). Kept
// separate from the live s_status buffer (below) so entering/exiting
// review never has to guess at or reconstruct the live text - it's always
// sitting there ready to restore.
static char s_review_status_text[64] = "";

static char s_board[65] =
    "rnbqkbnr"
    "pppppppp"
    "........"
    "........"
    "........"
    "........"
    "PPPPPPPP"
    "RNBQKBNR";

static char s_status[64] = "Connecting to Lichess TV...";

static char s_white_title[8] = "";
static char s_white_name[32] = "White";
static char s_white_rating[16] = "";
static char s_white_clock[16] = "";
static bool s_white_patron = false;
// Head-to-head score vs. the current opponent (e.g. "1", "0.5", "1.5"),
// from Lichess's crosstable API - see index.js fetchCrosstable. Empty
// string means "no score to show" (e.g. first-ever meeting still in
// progress, or the fetch hasn't come back yet).
static char s_white_score[8] = "";

static char s_black_title[8] = "";
static char s_black_name[32] = "Black";
static char s_black_rating[16] = "";
static char s_black_clock[16] = "";
static bool s_black_patron = false;
static char s_black_score[8] = "";

// --- Game result chips ------------------------------------------------------
//
// Once a game is over each player gets a small chip right beside their
// rating: a crown on green for the winner, a red chip saying how the loser
// lost (flag = resigned, clock = out of time, "#" = checkmated, "x" = left
// / never moved, "!" = cheating, "0" = lost, reason unknown), or "=" on grey
// for a draw. From MESSAGE_KEY_GameResult - "<w|b|d>:<Lichess status>",
// "" while the game is still on (see "Game results" in index.js).
#define RESULT_CHIP_SIZE   14
#define RESULT_CHIP_GAP    4
#define RESULT_POP_MS      300
static char s_result_winner = 0;     // 'w', 'b', 'd' (draw), or 0 = no result
static char s_result_how[28] = "";
static Layer *s_white_result_layer;
static Layer *s_black_result_layer;
static PropertyAnimation *s_white_result_animation = NULL;
static PropertyAnimation *s_black_result_animation = NULL;

// True whenever the phone is currently streaming a broadcast (tournament)
// game rather than a plain TV channel - set from MESSAGE_KEY_BroadcastActive
// (see in_recv_handler / index.js sendChannelSwitching). Drives the UP
// button's "show tournament players" behavior in perform_up_step.
static bool s_watching_broadcast = false;

// True whenever the phone is currently streaming a single streamer's
// game rather than a TV channel or broadcast - set from
// MESSAGE_KEY_StreamerActive alongside s_watching_broadcast above (same
// sendChannelSwitching message). Drives perform_up_step's UP-button
// "reopen the streamer list" behavior.
static bool s_watching_streamer = false;
// A player found with "Lookup player" rather than picked from the live
// streamer list (MESSAGE_KEY_StreamerActive == 2). UP then opens the root
// menu, since there's no list of them to go back to.
static bool s_watching_player = false;

static int s_check_square = -1;

static int s_white_clock_secs = -1;
static int s_black_clock_secs = -1;
static char s_active_color = 0;
static AppTimer *s_clock_tick_timer = NULL;

static int s_current_channel_index = 0;

typedef struct {
    const char *key;
    const char *label;
} ChannelDef;

static const ChannelDef s_channels[NUM_CHANNELS] = {
    { "",            "Top Rated" },
    { "bullet",      "Bullet" },
    { "blitz",       "Blitz" },
    { "rapid",       "Rapid" },
    { "classical",   "Classical" },
    { "chess960",    "Chess960" },
    { "crazyhouse",  "Crazyhouse" },
    { "antichess",   "Antichess" },
    { "atomic",      "Atomic" },
    { "horde",       "Horde" },
    { "racingKings", "Racing Kings" },
    { "threeCheck",  "Three-check" },
    { "ultraBullet", "UltraBullet" },
    { "bot",         "Bot" },
    { "computer",    "Computer" },
};

// Broadcast list (populated by MESSAGE_KEY_BroadcastIndex/Id/Name messages,
// terminated by MESSAGE_KEY_BroadcastListDone - see in_recv_handler).
typedef struct {
    char id[BROADCAST_ID_LEN];     // Lichess broadcast round ID
    char name[BROADCAST_NAME_LEN]; // row title (tournament, or section of a grouped event)
    char subtitle[BROADCAST_SUB_LEN]; // round (and event group), may be empty
} BroadcastListEntry;

static BroadcastListEntry s_broadcast_list[MAX_BROADCASTS];
static int  s_broadcast_list_count = 0;
static bool s_broadcast_list_loading = false;

// Marquee for the currently-*selected* row's title on the broadcast list
// screen - tournament names routinely run longer than the screen, and
// unlike the status bar this is a MenuLayer, whose rows are normally
// drawn with the stock menu_cell_basic_draw(). Rather than hand-replicate
// its internal layout/font to pixel-scroll, this reuses the exact same
// draw call and just varies *which characters of the name* it's given
// each tick - advancing a character offset shifts the visible window of
// the string toward the end, and once the tail fits without truncating
// (measured once, up front, when a pass starts - see
// restart_broadcast_row_marquee) that's the same "stop once the end of
// the text is on screen" behavior as the status bar, just character- 
// rather than pixel-granular. Only the selected row scrolls; every other
// row keeps the default single ellipsis-truncated look for free.
static AppTimer     *s_broadcast_row_scroll_timer = NULL;
static MarqueePhase  s_broadcast_row_scroll_phase = MARQUEE_PARKED;
static int           s_broadcast_row_scroll_char_offset = 0;
static int           s_broadcast_row_scroll_max_offset = 0;
static bool          s_broadcast_row_needs_scroll = false;
static int           s_broadcast_row_scroll_row = -1;

// Live-streamer list (populated by MESSAGE_KEY_StreamerIndex/Name
// messages, terminated by MESSAGE_KEY_StreamerListDone). The username
// doubles as both the display label and, sent back via
// MESSAGE_KEY_SelectedStreamer, the lookup key index.js uses to find
// their current game.
typedef struct {
    char name[STREAMER_NAME_LEN];
} StreamerListEntry;

static StreamerListEntry s_streamer_list[MAX_STREAMERS];
static int  s_streamer_list_count = 0;
static bool s_streamer_list_loading = false;
// The streamer list window doubles as the "Lookup player" results list.
static bool s_streamer_list_is_search = false;

// Live-game list for whichever broadcast round was selected (populated by
// MESSAGE_KEY_GameIndex/White/Black messages, terminated by
// MESSAGE_KEY_GameListDone). pgn_index is the game's position among ALL
// (not just live) games in the round's PGN - index.js uses that same
// position to keep identifying this game once the live board stream
// starts, so it has to travel back out as MESSAGE_KEY_SelectedGame as-is.
typedef struct {
    int  pgn_index;
    char white[BROADCAST_PLAYER_LEN];
    char black[BROADCAST_PLAYER_LEN];
} BroadcastGameEntry;

static BroadcastGameEntry s_broadcast_games[MAX_BROADCAST_GAMES];
static int  s_broadcast_games_count = 0;
static bool s_broadcast_games_loading = false;

// Each piece set is ONE sprite sheet resource per board size (6 columns x
// 2 rows: wK wQ wR wB wN wP / bK bQ bR bB bN bP - the same order as
// piece_char_to_index), generated along with piece_sets.h by
// tools/build-piece-sets.py. The 12 pieces are sub-bitmaps that share the
// sheet's pixel data, so only the selected set is ever in memory.
// The piece set picker's rows: every set, except on the Duo, which has the
// subset in s_duo_piece_sets (see DUO_SETS in tools/build-piece-sets.py).
// Its resource tables are indexed by picker row, not by set.
static int picker_piece_set_count(void) {
#if defined(DUO)
    return NUM_DUO_PIECE_SETS;
#else
    return NUM_PIECE_SETS;
#endif
}

static int picker_row_to_piece_set(int row) {
#if defined(DUO)
    return s_duo_piece_sets[row];
#else
    return row;
#endif
}

// A set the Duo doesn't have (picked on the phone, or on another watch)
// falls back to its first row, cburnett.
static int piece_set_to_picker_row(int piece_set) {
#if defined(DUO)
    for (int i = 0; i < NUM_DUO_PIECE_SETS; i++) {
        if (s_duo_piece_sets[i] == piece_set) return i;
    }
    return 0;
#else
    return piece_set;
#endif
}

static uint32_t small_piece_sheet_resource_id(int piece_set) {
#if defined(DUO)
    piece_set = piece_set_to_picker_row(piece_set);
#endif
    return PBL_IF_ROUND_ELSE(s_piece_set_round_small_ids, s_piece_set_small_ids)[piece_set];
}

static uint32_t piece_sheet_resource_id(int piece_set) {
#if defined(DUO)
    piece_set = piece_set_to_picker_row(piece_set);
#endif
#if defined(PBL_ROUND)
    return s_piece_set_round_ids[piece_set];
#else
    return (s_current_board_size == BOARD_SIZE_BIGGEST)
        ? s_piece_set_biggest_ids[piece_set]
        : s_piece_set_big_ids[piece_set];
#endif
}

static void unload_piece_sheet(GBitmap **sheet, GBitmap *pieces[NUM_PIECE_TYPES]) {
    for (int i = 0; i < NUM_PIECE_TYPES; i++) {
        if (pieces[i]) {
            gbitmap_destroy(pieces[i]);
            pieces[i] = NULL;
        }
    }
    if (*sheet) {
        gbitmap_destroy(*sheet);
        *sheet = NULL;
    }
}

// Shared by the board (s_piece_sheet) and the settings piece-set preview
// (s_preview_sheet). Destroys whatever was loaded before, so it's safe to
// call again whenever the set or board size changes.
static void load_piece_sheet(uint32_t resource_id, GBitmap **sheet, GBitmap *pieces[NUM_PIECE_TYPES]) {
    unload_piece_sheet(sheet, pieces);
    *sheet = gbitmap_create_with_resource(resource_id);
    if (!*sheet) return;

    int px = gbitmap_get_bounds(*sheet).size.w / 6;
    for (int i = 0; i < NUM_PIECE_TYPES; i++) {
        pieces[i] = gbitmap_create_as_sub_bitmap(*sheet, GRect((i % 6) * px, (i / 6) * px, px, px));
    }
}

static void load_piece_bitmaps_for_current_size(void) {
    load_piece_sheet(piece_sheet_resource_id(s_current_piece_set), &s_piece_sheet, s_piece_bitmaps);
    load_piece_sheet(small_piece_sheet_resource_id(s_current_piece_set),
        &s_small_piece_sheet, s_small_piece_bitmaps);
}

// Board geometry for the current platform/board size - see the "Round
// (gabbro) layout" notes up top for the round-screen numbers.
static int board_square_size(GRect bounds) {
#if defined(PBL_ROUND)
    return ROUND_SQUARE_SIZE;
#elif defined(DUO)
    return bounds.size.w / 8;
#else
    return (s_current_board_size == BOARD_SIZE_BIGGEST) ? bounds.size.w / 8 : 24;
#endif
}

static int board_rest_top(GRect bounds) {
#if defined(PBL_ROUND)
    return (bounds.size.h - board_square_size(bounds) * 8) / 2;
#else
    return BOARD_TOP;
#endif
}

static int info_panel_height(GRect bounds) {
#if defined(PBL_ROUND)
    return ROUND_INFO_HEIGHT;
#elif defined(DUO)
    return PLAYER_BLOCK_HEIGHT * 2;   // 32% of 168 is too short for both blocks
#else
    return (bounds.size.h * 32) / 100;
#endif
}

static GColor theme_bg_color(void) {
    return s_dark_mode ? GColorBlack : GColorWhite;
}

static GColor theme_fg_color(void) {
    return s_dark_mode ? GColorWhite : GColorBlack;
}

// --- Saving settings ------------------------------------------------------
//
// Setters don't write to flash themselves: they're often called from the
// AppMessage handler (the phone syncing settings), and a flash write there -
// especially one that makes the settings file compact - goes deep enough to
// overflow the Pebble 2 Duo's 2KB app stack. Instead they schedule one save
// shortly after, from a timer (near the bottom of the stack), which also
// coalesces the phone sending the same settings several times. Only keys
// whose value actually changed are written.
static AppTimer *s_settings_save_timer = NULL;
static void save_settings(void);

static void settings_save_timer_callback(void *data) {
    s_settings_save_timer = NULL;
    save_settings();
}

static void schedule_settings_save(void) {
    if (!s_settings_save_timer) {
        s_settings_save_timer = app_timer_register(300, settings_save_timer_callback, NULL);
    }
}

static void persist_int_if_changed(uint32_t key, int value) {
    if (!persist_exists(key) || persist_read_int(key) != value) persist_write_int(key, value);
}

static void persist_bool_if_changed(uint32_t key, bool value) {
    if (!persist_exists(key) || persist_read_bool(key) != value) persist_write_bool(key, value);
}

static void reset_stale_timer(void);
static void reset_inactivity_timer(void);
static int channel_key_to_index(const char *key);
static void apply_player_row_positions(void);
static void set_wrist_flick_enabled(bool enabled);
static void open_broadcast_list(void);
static void open_streamer_list(void);
#if defined(PBL_MICROPHONE)
static void start_player_lookup(void);
#endif
static void open_current_broadcast_game_list(void);
static void refresh_status_scroll_state(void);
static void restart_status_scroll_pass(void);
static void restart_broadcast_row_marquee(void);
// Defined later alongside enter_review_mode/exit_review_mode; shared by the
// SELECT long-press handler and the accelerometer tap handler below.
static void toggle_pause_mode_dir(int jitter_dx);
static void toggle_pause_mode(void);

// Drops a multi-byte UTF-8 character left incomplete at the end of s by a
// fixed-size copy (strncpy into a char array). The watch draws nothing at
// all for invalid UTF-8, so one split accented letter or curly quote would
// otherwise blank a whole line of text. (The phone already cuts text at
// character boundaries - see sendToWatch in index.js - this is the backstop.)
static void utf8_trim_partial(char *s) {
    size_t len = strlen(s);
    size_t start = len;
    while (start > 0 && ((unsigned char)s[start - 1] & 0xC0) == 0x80) start--;  // continuation bytes
    if (start == 0) return;
    unsigned char lead = (unsigned char)s[start - 1];
    size_t need = (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : (lead >= 0xC0) ? 2 : 1;
    if (len - (start - 1) < need) s[start - 1] = '\0';
}

static int piece_char_to_index(char c) {
    switch (c) {
        case 'K': return 0;
        case 'Q': return 1;
        case 'R': return 2;
        case 'B': return 3;
        case 'N': return 4;
        case 'P': return 5;
        case 'k': return 6;
        case 'q': return 7;
        case 'r': return 8;
        case 'b': return 9;
        case 'n': return 10;
        case 'p': return 11;
        default:  return -1;
    }
}

// Ease-out that runs slightly past its target and settles back ("back
// out"). strength_thousandths sets how far: 1200 overshoots ~5% of the
// distance travelled, 1000 ~3.7%.
static int32_t back_out_curve(int32_t progress, int64_t strength_thousandths) {
    int64_t t = progress - ANIMATION_NORMALIZED_MAX;
    int64_t max = ANIMATION_NORMALIZED_MAX;
    int64_t s = strength_thousandths * max / 1000;
    int64_t t2 = (t * t) / max;
    int64_t t3 = (t2 * t) / max;
    int64_t result = max + ((s + max) * t3 / max) + (s * t2 / max);
    return (int32_t)result;
}

static int32_t overshoot_curve(int32_t progress) {
    return back_out_curve(progress, 1200);
}

// The player blocks' little settle as they land above/below the board on
// the way into the everything view (~6px for the one going to the top).
static int32_t settle_curve(int32_t progress) {
    return back_out_curve(progress, 1000);
}

// Everything view geometry: player block, small board, player block,
// centered vertically as one unit.
static int everything_board_pixels(void) {
    return EVERYTHING_SQUARE_SIZE * 8;
}

static int everything_top(GRect bounds) {
    int total = PLAYER_BLOCK_HEIGHT * 2 + EVERYTHING_GAP * 2 + everything_board_pixels();
    return (bounds.size.h - total) / 2;
}

static GRect board_frame_for_view(GRect bounds, ViewMode mode) {
    if (mode == VIEW_EVERYTHING) {
        int px = everything_board_pixels();
        return GRect((bounds.size.w - px) / 2,
            everything_top(bounds) + PLAYER_BLOCK_HEIGHT + EVERYTHING_GAP, px, px);
    }
    int px = board_square_size(bounds) * 8;
    int y = (mode == VIEW_INFO) ? bounds.size.h - info_panel_height(bounds) - px : board_rest_top(bounds);
    return GRect((bounds.size.w - px) / 2, y, px, px);
}

// Slot 0 is the upper player block, slot 1 the lower one. In the board and
// info views both sit in the info panel along the bottom (under the board,
// in the board view); in the everything view they go above and below the
// small board.
static GRect player_block_frame(GRect bounds, ViewMode mode, int slot) {
    int y;
    if (mode == VIEW_EVERYTHING) {
        y = everything_top(bounds) + slot * (PLAYER_BLOCK_HEIGHT + EVERYTHING_GAP * 2 + everything_board_pixels());
    } else {
        y = bounds.size.h - info_panel_height(bounds) + slot * PLAYER_BLOCK_HEIGHT;
    }
    return GRect(0, y, bounds.size.w, PLAYER_BLOCK_HEIGHT);
}

// Black is on top unless the board is flipped, same as the board itself.
static int black_block_slot(void) {
    return s_board_flipped ? 1 : 0;
}

// The everything view normally has no status line - the upper player
// block sits where it would be. While paused there, though, the status
// line is where the move being reviewed ("4:37  Nc6  Paused") shows up,
// so it temporarily takes the upper block's place instead.
// Must match evalEnabledForCurrentStream() in index.js.
static bool eval_bar_enabled(void) {
    if (!(s_eval_flags & EVAL_FLAG_ON)) return false;
    if (s_watching_broadcast) return (s_eval_flags & EVAL_FLAG_BROADCASTS) != 0;
    if (s_watching_streamer) return (s_eval_flags & EVAL_FLAG_STREAMERS) != 0;
    return (s_eval_flags & EVAL_FLAG_TV) != 0;
}

static bool best_move_arrow_visible(void) {
    switch (s_best_move_mode) {
        case BEST_MOVE_ON:            return true;
        case BEST_MOVE_ANALYSIS_ONLY: return s_view_mode == VIEW_EVERYTHING;
        default:                      return false;
    }
}

static void refresh_everything_view_chrome(void) {
    if (!s_status_layer || !s_black_info_layer || !s_white_info_layer) return;

    // The eval bar only appears once the board has finished shrinking into
    // the everything view (board_animation_stopped calls back in here), and
    // goes away as soon as it starts growing back.
    if (s_eval_bar_layer && s_main_window) {
        GRect bounds = layer_get_bounds(window_get_root_layer(s_main_window));
        GRect board = board_frame_for_view(bounds, VIEW_EVERYTHING);
        int column_x = board.origin.x - EVAL_BAR_GAP - EVAL_COLUMN_WIDTH;
        if (column_x < 0) column_x = 0; // emery: the column is the whole left margin
        layer_set_frame(s_eval_bar_layer, GRect(column_x, board.origin.y, EVAL_COLUMN_WIDTH, board.size.h));
        bool show_eval = (s_view_mode == VIEW_EVERYTHING && !s_board_animation && eval_bar_enabled());
        layer_set_hidden(s_eval_bar_layer, !show_eval);
        layer_mark_dirty(s_eval_bar_layer);

        int lines_x = board.origin.x + board.size.w + EVAL_BAR_GAP;
        if (lines_x + LINES_COLUMN_WIDTH > bounds.size.w) lines_x = bounds.size.w - LINES_COLUMN_WIDTH;
        // The time takes the column's last row; the lines stop above it.
        int lines_h = board.size.h - ANALYSIS_TIME_HEIGHT - 2;
        if (s_eval_lines_layer) {
            layer_set_frame(s_eval_lines_layer, GRect(lines_x, board.origin.y, LINES_COLUMN_WIDTH, lines_h));
            layer_set_hidden(s_eval_lines_layer, !show_eval);
            layer_mark_dirty(s_eval_lines_layer);
        }
        if (s_analysis_time_layer) {
            layer_set_frame(s_analysis_time_layer, GRect(lines_x, board.origin.y + board.size.h - ANALYSIS_TIME_HEIGHT,
                LINES_COLUMN_WIDTH, ANALYSIS_TIME_HEIGHT));
            layer_set_hidden(s_analysis_time_layer, !(s_view_mode == VIEW_EVERYTHING && !s_board_animation));
            layer_mark_dirty(s_analysis_time_layer);
        }
    }

    Layer *upper = (black_block_slot() == 0) ? s_black_info_layer : s_white_info_layer;
    Layer *lower = (upper == s_black_info_layer) ? s_white_info_layer : s_black_info_layer;

    if (s_view_mode == VIEW_EVERYTHING) {
        layer_set_hidden(s_status_layer, !s_review_mode);
        layer_set_hidden(upper, s_review_mode);
        layer_set_hidden(lower, false);
    } else if (!PBL_IF_ROUND_ELSE(s_view_mode == VIEW_BOARD, false)) {
        // Outside the everything view both blocks are always showing
        // (except on round in the board view - see board_animation_stopped).
        layer_set_hidden(upper, false);
    }
}

// The animation framework destroys an Animation automatically once it
// finishes playing to completion - manual animation_destroy() is only
// correct for cancelling one early. Without these handlers the
// PropertyAnimation pointers keep pointing at already-freed animations
// after they finish on their own, and the next view change tries to
// destroy those stale handles, producing "Animation <id> does not exist".
static void eval_pop_animation_stopped(Animation *animation, bool finished, void *context) {
    if ((Animation *)s_eval_bar_pop_animation == animation) s_eval_bar_pop_animation = NULL;
    if ((Animation *)s_eval_lines_pop_animation == animation) s_eval_lines_pop_animation = NULL;
}

// Slides layer from dx pixels away (behind the board) to where it already
// is, overshooting slightly on arrival.
static void pop_out_layer(PropertyAnimation **slot, Layer *layer, int dx) {
    if (*slot) {
        animation_destroy((Animation *)*slot);
        *slot = NULL;
    }
    GRect target = layer_get_frame(layer);
    GRect start = GRect(target.origin.x + dx, target.origin.y, target.size.w, target.size.h);
    layer_set_frame(layer, start);
    *slot = property_animation_create_layer_frame(layer, &start, &target);
    Animation *anim = (Animation *)*slot;
    animation_set_duration(anim, EVAL_POP_MS);
    animation_set_custom_curve(anim, overshoot_curve);
    animation_set_handlers(anim, (AnimationHandlers) { .stopped = eval_pop_animation_stopped }, NULL);
    animation_schedule(anim);
}

static void board_animation_stopped(Animation *animation, bool finished, void *context) {
    if ((Animation *)s_board_animation == animation) {
        s_board_animation = NULL;
    }
    // Only act on an animation that actually landed - one cancelled early
    // by a newer view change leaves the follow-up to that newer one.
    if (!finished) return;

    refresh_everything_view_chrome();
    if (s_view_mode == VIEW_EVERYTHING && s_eval_bar_layer && !layer_get_hidden(s_eval_bar_layer)) {
        pop_out_layer(&s_eval_bar_pop_animation, s_eval_bar_layer, EVAL_COLUMN_WIDTH);
        pop_out_layer(&s_eval_lines_pop_animation, s_eval_lines_layer, -LINES_COLUMN_WIDTH);
    }

    if (s_view_mode != VIEW_EVERYTHING && s_status_layer && layer_get_hidden(s_status_layer)) {
        layer_set_hidden(s_status_layer, false);
        restart_status_scroll_pass();
    }
#if defined(PBL_ROUND)
    // On the round screen the resting board doesn't cover the whole info
    // panel, so hide the player blocks once the board is back down.
    if (s_view_mode == VIEW_BOARD) {
        if (s_black_info_layer) layer_set_hidden(s_black_info_layer, true);
        if (s_white_info_layer) layer_set_hidden(s_white_info_layer, true);
    }
#endif
}

static void info_animation_stopped(Animation *animation, bool finished, void *context) {
    if ((Animation *)s_black_info_animation == animation) s_black_info_animation = NULL;
    if ((Animation *)s_white_info_animation == animation) s_white_info_animation = NULL;
}

// Animates layer's frame to target, cancelling whatever animation *slot
// was still running first. The board <-> info slide keeps its original
// quick overshoot; anything involving the everything view is a slightly
// longer ease-in-out, since the board changes size as well as position.
typedef enum {
    MOTION_SLIDE = 0,     // board <-> info: quick, with the overshoot bounce
    MOTION_MORPH,         // anything involving the everything view: smooth ease
    MOTION_MORPH_SETTLE   // player blocks arriving in the everything view: ease + small settle
} ViewMotion;

static void animate_layer_frame(PropertyAnimation **slot, Layer *layer, GRect target,
                                ViewMotion motion, AnimationStoppedHandler stopped) {
    if (*slot) {
        animation_destroy((Animation *)*slot);
        *slot = NULL;
    }
    GRect start = layer_get_frame(layer);
    *slot = property_animation_create_layer_frame(layer, &start, &target);
    Animation *anim = (Animation *)*slot;
    if (motion == MOTION_MORPH) {
        animation_set_duration(anim, VIEW_MORPH_MS);
        animation_set_curve(anim, AnimationCurveEaseInOut);
    } else if (motion == MOTION_MORPH_SETTLE) {
        // A touch longer than the board's morph so the settle has room to show.
        animation_set_duration(anim, VIEW_MORPH_MS + 90);
        animation_set_custom_curve(anim, settle_curve);
    } else {
        animation_set_duration(anim, VIEW_SLIDE_MS);
        animation_set_custom_curve(anim, overshoot_curve);
    }
    animation_set_handlers(anim, (AnimationHandlers) {
        .started = NULL,
        .stopped = stopped,
    }, NULL);
    animation_schedule(anim);
}

static void set_view_mode(ViewMode mode) {
    if (!s_main_window || !s_board_layer) return;

    ViewMode old_mode = s_view_mode;
    bool was_info_visible = s_is_info_visible;
    bool morph = (mode == VIEW_EVERYTHING || old_mode == VIEW_EVERYTHING);
    ViewMotion block_motion = (mode == VIEW_EVERYTHING) ? MOTION_MORPH_SETTLE
                            : morph ? MOTION_MORPH : MOTION_SLIDE;
    s_view_mode = mode;
    s_is_info_visible = (mode != VIEW_BOARD);

    Layer *window_layer = window_get_root_layer(s_main_window);
    GRect bounds = layer_get_bounds(window_layer);

    // The everything view has no room for the status line (the upper
    // player block takes its place) - it comes back once the board has
    // finished growing again, see board_animation_stopped.
    if (mode == VIEW_EVERYTHING && s_status_layer) {
        layer_set_hidden(s_status_layer, true);
    }
#if defined(PBL_ROUND)
    if (mode != VIEW_BOARD) {
        layer_set_hidden(s_black_info_layer, false);
        layer_set_hidden(s_white_info_layer, false);
    }
#endif

    animate_layer_frame(&s_board_animation, s_board_layer,
        board_frame_for_view(bounds, mode), morph ? MOTION_MORPH : MOTION_SLIDE, board_animation_stopped);
    animate_layer_frame(&s_black_info_animation, s_black_info_layer,
        player_block_frame(bounds, mode, black_block_slot()), block_motion, info_animation_stopped);
    animate_layer_frame(&s_white_info_animation, s_white_info_layer,
        player_block_frame(bounds, mode, 1 - black_block_slot()), block_motion, info_animation_stopped);

    if (s_is_info_visible != was_info_visible && mode != VIEW_EVERYTHING) {
        // The board was just slid up (to show player info) or back down
        // (to the board) - either way, give the status text a single
        // fresh pass rather than leaving it wherever it happened to be.
        restart_status_scroll_pass();
    }
    refresh_everything_view_chrome();
}

// Puts both player blocks straight into place for the current view (no
// animation) - for flipping the board, which swaps which player is on top.
static void snap_player_blocks(void) {
    if (!s_main_window || !s_black_info_layer) return;
    GRect bounds = layer_get_bounds(window_get_root_layer(s_main_window));
    PropertyAnimation **anims[] = { &s_black_info_animation, &s_white_info_animation };
    for (unsigned i = 0; i < ARRAY_LENGTH(anims); i++) {
        if (*anims[i]) {
            animation_destroy((Animation *)*anims[i]);
            *anims[i] = NULL;
        }
    }
    layer_set_frame(s_black_info_layer, player_block_frame(bounds, s_view_mode, black_block_slot()));
    layer_set_frame(s_white_info_layer, player_block_frame(bounds, s_view_mode, 1 - black_block_slot()));
    refresh_everything_view_chrome();
}

static void update_board_layout(void) {
    if (!s_main_window || !s_board_layer) return;
    set_view_mode(s_view_mode);
    layer_mark_dirty(s_board_layer);
}

static bool parse_square(const char *s, int *out_idx) {
    if (!s || s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8') {
        return false;
    }
    int col = s[0] - 'a';
    int row = 8 - (s[1] - '0');
    *out_idx = row * 8 + col;
    return true;
}

static bool get_last_move_squares(const char *last_move, int *from_idx, int *to_idx) {
    if (!last_move || strlen(last_move) < 4) return false;
    if (!parse_square(last_move, from_idx)) return false;
    if (!parse_square(last_move + 2, to_idx)) return false;
    return true;
}

// Centre of board square idx (0 = a8) in board-layer coordinates.
static GPoint board_square_center(int idx, int sq_size) {
    int display = s_board_flipped ? (63 - idx) : idx;
    return GPoint((display % 8) * sq_size + sq_size / 2, (display / 8) * sq_size + sq_size / 2);
}

// Lichess-style arrow from one square's centre to the other's: a thick
// shaft and a filled triangular head whose tip sits on the target centre.
// Drawn after the squares but before the pieces, since Pebble can't blend
// a translucent arrow over them the way Lichess does.
static int32_t isqrt32(int32_t n) {
    int32_t root = 0;
    while ((root + 1) * (root + 1) <= n) root++;
    return root;
}

static void draw_best_move_arrow(GContext *ctx, int sq_size, int from_idx, int to_idx) {
    GPoint from = board_square_center(from_idx, sq_size);
    GPoint to = board_square_center(to_idx, sq_size);
    int32_t dx = to.x - from.x, dy = to.y - from.y;
    int32_t len = isqrt32(dx * dx + dy * dy);
    if (len == 0) return;

    int head_len = sq_size * 55 / 100;
    int head_half = sq_size * 32 / 100;
    int shaft_w = sq_size / 4;
    if (shaft_w < 3) shaft_w = 3;

    // Direction (dx, dy)/len scaled by each length - plain integer maths.
    GPoint base = GPoint(to.x - dx * head_len / len, to.y - dy * head_len / len);
    int16_t px = -dy * head_half / len, py = dx * head_half / len; // perpendicular

    GPoint head[3] = {
        to,
        GPoint(base.x + px, base.y + py),
        GPoint(base.x - px, base.y - py),
    };
    GPathInfo info = { .num_points = 3, .points = head };
    GPath *path = gpath_create(&info);

#if defined(PBL_BW)
    // Black on a white outline, so it reads over both square patterns.
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_context_set_stroke_width(ctx, shaft_w + 2);
    graphics_draw_line(ctx, from, base);
    if (path) {
        graphics_context_set_stroke_width(ctx, 3);
        gpath_draw_outline(ctx, path);
    }
#endif
    graphics_context_set_stroke_color(ctx, UI_COLOR(BEST_MOVE_COLOR, GColorBlack));
    graphics_context_set_stroke_width(ctx, shaft_w);
    graphics_draw_line(ctx, from, base);

    if (path) {
        graphics_context_set_fill_color(ctx, UI_COLOR(BEST_MOVE_COLOR, GColorBlack));
        gpath_draw_filled(ctx, path);
        gpath_destroy(path);
    }
}

static bool qr_module_dark(int row, int col) {
    if (row < 0 || col < 0 || row >= s_qr_size || col >= s_qr_size) return false;
    int bit = row * s_qr_size + col;
    return (s_qr_bits[bit >> 3] & (0x80 >> (bit & 7))) != 0;
}

// Ease-out with a slight overshoot, in thousandths: 0 -> ~1080 -> 1000.
static int32_t qr_flip_ease(int32_t p) {
    int64_t t = p - 1000;                     // -1000..0
    const int64_t c1 = 1000;                  // overshoot amount
    const int64_t c3 = c1 + 1000;
    return (int32_t)(1000 + c3 * t * t / 1000 * t / 1000000 + c1 * t * t / 1000000);
}

// Where one board square's panel is in its turn, as a trig angle: 0 =
// chess side up, TRIG_MAX_ANGLE / 2 = QR side up (overshooting slightly
// either way on arrival).
static int32_t qr_square_angle(int screen_row, int screen_col) {
    int local = s_qr_elapsed_ms - (screen_row + screen_col) * QR_SWEEP_STEP_MS;
    int32_t p = (local <= 0) ? 0 : (local >= QR_FLIP_MS) ? 1000 : local * 1000 / QR_FLIP_MS;
    int32_t eased = qr_flip_ease(p);
    int32_t half_turn = TRIG_MAX_ANGLE / 2;
    return s_qr_shown ? (half_turn * eased / 1000) : (half_turn - half_turn * eased / 1000);
}

// Draws the part of the QR code that falls inside square, squeezed
// horizontally about its centre by scale (TRIG_MAX_RATIO = full width).
static void draw_qr_face(GContext *ctx, GRect square, int board_px, int32_t scale) {
    int total = s_qr_size + 2 * QR_QUIET_MODULES;
    int module = board_px / total;
    if (module < 1) module = 1;
    int origin = (board_px - module * total) / 2 + QR_QUIET_MODULES * module;
    int cx = square.origin.x + square.size.w / 2;

    int panel_w = square.size.w * scale / TRIG_MAX_RATIO;
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, GRect(cx - panel_w / 2, square.origin.y, panel_w, square.size.h), 0, GCornerNone);

    graphics_context_set_fill_color(ctx, GColorBlack);
    int first_row = (square.origin.y - origin) / module - 1;
    int last_row = (square.origin.y + square.size.h - origin) / module + 1;
    int first_col = (square.origin.x - origin) / module - 1;
    int last_col = (square.origin.x + square.size.w - origin) / module + 1;
    for (int r = first_row; r <= last_row; r++) {
        for (int c = first_col; c <= last_col; c++) {
            if (!qr_module_dark(r, c)) continue;
            // This module's pixels, clipped to the square...
            int x0 = origin + c * module, x1 = x0 + module;
            int y0 = origin + r * module, y1 = y0 + module;
            if (x0 < square.origin.x) x0 = square.origin.x;
            if (y0 < square.origin.y) y0 = square.origin.y;
            if (x1 > square.origin.x + square.size.w) x1 = square.origin.x + square.size.w;
            if (y1 > square.origin.y + square.size.h) y1 = square.origin.y + square.size.h;
            if (x0 >= x1 || y0 >= y1) continue;
            // ...squeezed toward the panel's centre line.
            int sx0 = cx + (x0 - cx) * scale / TRIG_MAX_RATIO;
            int sx1 = cx + (x1 - cx) * scale / TRIG_MAX_RATIO;
            if (sx1 <= sx0) continue;
            graphics_fill_rect(ctx, GRect(sx0, y0, sx1 - sx0, y1 - y0), 0, GCornerNone);
        }
    }
}

// The chess side of a turning panel: its colour, squeezed, with the centre
// slice of its piece (gbitmap_set_bounds crops the sub-bitmap in place).
typedef enum {
    SQUARE_LIGHT = 0,
    SQUARE_DARK,
    SQUARE_LAST_MOVE,
    SQUARE_CHECK
} SquareKind;

static SquareKind square_kind(bool light, bool highlighted, bool check) {
    return check ? SQUARE_CHECK : highlighted ? SQUARE_LAST_MOVE : light ? SQUARE_LIGHT : SQUARE_DARK;
}

#if defined(PBL_BW)
// 8x8 1-bit tiles that graphics_draw_bitmap_in_rect repeats across a
// square: a 50% checker for dark squares and a sparse 25% dot grid for the
// last move's squares, so that stands apart from both light and dark.
// Square sizes are even, so the patterns line up from square to square.
static GBitmap *s_pattern_dark;
static GBitmap *s_pattern_last_move;

static GBitmap *create_pattern(bool (*black_at)(int x, int y)) {
    GBitmap *bmp = gbitmap_create_blank(GSize(8, 8), GBitmapFormat1Bit);
    if (!bmp) return NULL;
    uint8_t *data = gbitmap_get_data(bmp);
    int stride = gbitmap_get_bytes_per_row(bmp);
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            // 1-bit rows are LSB-first; a set bit is white.
            if (!black_at(x, y)) data[y * stride + x / 8] |= (1 << (x % 8));
        }
    }
    return bmp;
}

static bool checker_black(int x, int y) { return ((x + y) & 1) == 0; }
static bool dots_black(int x, int y) { return (x & 1) == 0 && (y & 1) == 0; }

static void create_board_patterns(void) {
    s_pattern_dark = create_pattern(checker_black);
    s_pattern_last_move = create_pattern(dots_black);
}

static void destroy_board_patterns(void) {
    gbitmap_destroy(s_pattern_dark);
    gbitmap_destroy(s_pattern_last_move);
    s_pattern_dark = s_pattern_last_move = NULL;
}
#endif

// One board square's background. theme is ignored in black & white, where
// the kinds are patterns instead (a check is solid black - the king's
// white halo keeps it visible).
static void fill_board_square(GContext *ctx, GRect rect, SquareKind kind, const BoardTheme *theme) {
#if defined(PBL_COLOR)
    GColor color = (kind == SQUARE_CHECK) ? GColorRed
                 : (kind == SQUARE_LAST_MOVE) ? LAST_MOVE_HIGHLIGHT_COLOR
                 : (kind == SQUARE_LIGHT) ? theme->light_color : theme->dark_color;
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, rect, 0, GCornerNone);
#else
    graphics_context_set_fill_color(ctx, (kind == SQUARE_CHECK) ? GColorBlack : GColorWhite);
    graphics_fill_rect(ctx, rect, 0, GCornerNone);
    GBitmap *pattern = (kind == SQUARE_DARK) ? s_pattern_dark
                     : (kind == SQUARE_LAST_MOVE) ? s_pattern_last_move : NULL;
    if (pattern && rect.size.w > 0) {
        graphics_context_set_compositing_mode(ctx, GCompOpAssign);
        graphics_draw_bitmap_in_rect(ctx, pattern, rect);
        graphics_context_set_compositing_mode(ctx, GCompOpSet);
    }
#endif
}

static void draw_chess_face(GContext *ctx, GRect square, SquareKind kind, GBitmap *piece, int32_t scale) {
    int cx = square.origin.x + square.size.w / 2;
    int panel_w = square.size.w * scale / TRIG_MAX_RATIO;
    fill_board_square(ctx, GRect(cx - panel_w / 2, square.origin.y, panel_w, square.size.h), kind,
        &s_themes[s_current_theme_index]);
    if (!piece) return;

    GRect full = gbitmap_get_bounds(piece);
    int visible_w = full.size.w * scale / TRIG_MAX_RATIO;
    if (visible_w <= 0) return;
    GRect cropped = GRect(full.origin.x + (full.size.w - visible_w) / 2, full.origin.y, visible_w, full.size.h);
    gbitmap_set_bounds(piece, cropped);
    graphics_draw_bitmap_in_rect(ctx, piece, GRect(cx - visible_w / 2,
        square.origin.y + (square.size.h - full.size.h) / 2, visible_w, full.size.h));
    gbitmap_set_bounds(piece, full);
}

// --- Loading spinner ------------------------------------------------------
//
// While switching channels or (re)connecting to Lichess, a piece from the
// current set spins about its vertical axis in a card over the board. Each
// turn swaps to the next piece when the old one is edge-on, so by the time
// a turn completes it's showing a different piece: K, Q, R, B, N, P,
// alternating white and black. The spin is drawn one source column at a
// time - graphics_draw_bitmap_in_rect tiles a 1px-wide bitmap across a
// wider rect, which stretches it, and skipping columns squeezes it - so it
// works for every bitmap format, including the Duo's 1-bit sheets.
#define LOADER_FRAME_MS    40
#define LOADER_TURN_MS     1000   // one full 360
#define LOADER_HOLD_MS     300    // facing forward between turns
#define LOADER_TIMEOUT_MS  45000  // never spin forever if nothing answers
#define LOADER_PIECE_COUNT 6

static bool      s_loading = false;
static AppTimer *s_loader_timer = NULL;
static uint32_t  s_loader_started_ms = 0;

static uint32_t now_ms(void) {
    time_t secs;
    uint16_t ms;
    time_ms(&secs, &ms);
    return (uint32_t)secs * 1000u + ms;
}

static void loader_timer_callback(void *data) {
    s_loader_timer = NULL;
    if (!s_loading) return;
    if (now_ms() - s_loader_started_ms > LOADER_TIMEOUT_MS) {
        s_loading = false;
    } else {
        s_loader_timer = app_timer_register(LOADER_FRAME_MS, loader_timer_callback, NULL);
    }
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void start_loading(void) {
    if (!s_loading) {
        s_loading = true;
        s_loader_started_ms = now_ms();
    }
    if (!s_loader_timer) {
        s_loader_timer = app_timer_register(LOADER_FRAME_MS, loader_timer_callback, NULL);
    }
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void stop_loading(void) {
    if (!s_loading) return;
    s_loading = false;
    if (s_loader_timer) {
        app_timer_cancel(s_loader_timer);
        s_loader_timer = NULL;
    }
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

// Sheet index (wK wQ wR wB wN wP / bK ...) for the n-th piece shown.
static int loader_piece_index(uint32_t n) {
    int type = (int)(n % LOADER_PIECE_COUNT);
    return type + ((n % 2) ? 6 : 0);
}

static void __attribute__((noinline)) draw_loader(GContext *ctx, GRect bounds, const BoardTheme *theme) {
    GBitmap *probe = s_piece_bitmaps[0];
    if (!s_piece_sheet || !probe) return;
    int px = gbitmap_get_bounds(probe).size.w;

    uint32_t elapsed = now_ms() - s_loader_started_ms;
    uint32_t cycle = LOADER_HOLD_MS + LOADER_TURN_MS;
    uint32_t turn = elapsed / cycle;
    uint32_t t = elapsed % cycle;

    int32_t angle = 0;
    if (t >= LOADER_HOLD_MS) {
        // Smoothstep ease in and out over the turn, in 1/1024ths.
        int32_t p = (int32_t)((t - LOADER_HOLD_MS) * 1024 / LOADER_TURN_MS);
        int32_t eased = p * p * (3 * 1024 - 2 * p) / (1024 * 1024);
        angle = TRIG_MAX_ANGLE * eased / 1024;
    }
    // Swap pieces at the first edge-on moment, so the back of the card and
    // the last quarter of the turn already show the next piece.
    bool swapped = angle >= TRIG_MAX_ANGLE / 4;
    GBitmap *piece = s_piece_bitmaps[loader_piece_index(turn + (swapped ? 1 : 0))];
    if (!piece) return;

    int32_t cosine = cos_lookup(angle);
    bool mirrored = cosine < 0;
    if (mirrored) cosine = -cosine;
    int width = (int)(px * cosine / TRIG_MAX_RATIO);

    int pad = px / 3 + 2;
    int card = px + pad * 2;
    GRect card_rect = GRect(bounds.size.w / 2 - card / 2, bounds.size.h / 2 - card / 2, card, card);
#if defined(PBL_COLOR)
    GColor fill = theme->light_color;
    GColor border = theme->dark_color;
#else
    GColor fill = GColorWhite;
    GColor border = GColorBlack;
#endif
    // Drop shadow, then a 2px border, so the card stands off the board.
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, GRect(card_rect.origin.x + 2, card_rect.origin.y + 3, card, card), 6, GCornersAll);
    graphics_context_set_fill_color(ctx, border);
    graphics_fill_rect(ctx, card_rect, 6, GCornersAll);
    graphics_context_set_fill_color(ctx, fill);
    graphics_fill_rect(ctx, grect_inset(card_rect, GEdgeInsets(2)), 4, GCornersAll);

    if (width < 1) return;
    GRect src = gbitmap_get_bounds(piece);
    GBitmap *strip = gbitmap_create_as_sub_bitmap(s_piece_sheet,
        GRect(src.origin.x, src.origin.y, 1, src.size.h));
    if (!strip) return;

    int left = card_rect.origin.x + card / 2 - width / 2;
    int top = card_rect.origin.y + pad;
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    for (int dx = 0; dx < width; dx++) {
        int sx = dx * src.size.w / width;
        if (mirrored) sx = src.size.w - 1 - sx;
        gbitmap_set_bounds(strip, GRect(src.origin.x + sx, src.origin.y, 1, src.size.h));
        graphics_draw_bitmap_in_rect(ctx, strip, GRect(left + dx, top, 1, src.size.h));
    }
    gbitmap_destroy(strip);
}

// One frame of the flip: plain squares (a half turn keeps every square's
// colour), then each piece rotated about the board's centre from where it
// was before the flip (the mirrored square) towards its new square.
static void __attribute__((noinline)) draw_flipping_board(GContext *ctx, GRect bounds, int sq_size,
        GBitmap **pieces, const char *board, const BoardTheme *theme) {
    for (int rank = 0; rank < 8; rank++) {
        for (int file = 0; file < 8; file++) {
            fill_board_square(ctx, GRect(file * sq_size, rank * sq_size, sq_size, sq_size),
                ((rank + file) % 2 == 0) ? SQUARE_LIGHT : SQUARE_DARK, theme);
        }
    }

    int32_t angle = (int32_t)((int64_t)(TRIG_MAX_ANGLE / 2) * s_flip_progress / ANIMATION_NORMALIZED_MAX);
    // Corners would swing off the board at 45 and 135 degrees, so the turn
    // pulls everything in towards the centre (to 1/sqrt(2) at those angles).
    int32_t pull = TRIG_MAX_RATIO - (int32_t)((int64_t)sin_lookup(angle * 2) * 293 / 1000);
    if (pull > TRIG_MAX_RATIO) pull = TRIG_MAX_RATIO;
    int32_t c = (int32_t)((int64_t)cos_lookup(angle) * pull / TRIG_MAX_RATIO);
    int32_t sn = (int32_t)((int64_t)sin_lookup(angle) * pull / TRIG_MAX_RATIO);
    int half = sq_size * 4;   // the board's centre, in layer coordinates

    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    for (int rank = 0; rank < 8; rank++) {
        for (int file = 0; file < 8; file++) {
            int idx = s_board_flipped ? (63 - (rank * 8 + file)) : (rank * 8 + file);
            int pidx = piece_char_to_index(board[idx]);
            if (pidx < 0 || !pieces[pidx]) continue;

            // Centre of the square this piece occupied before the flip,
            // relative to the board's centre, then turned by angle.
            int ox = (7 - file) * sq_size + sq_size / 2 - half;
            int oy = (7 - rank) * sq_size + sq_size / 2 - half;
            int x = half + (int)((ox * c - oy * sn) / TRIG_MAX_RATIO);
            int y = half + (int)((ox * sn + oy * c) / TRIG_MAX_RATIO);

            GRect bmp = gbitmap_get_bounds(pieces[pidx]);
            graphics_draw_bitmap_in_rect(ctx, pieces[pidx],
                GRect(x - bmp.size.w / 2, y - bmp.size.h / 2, bmp.size.w, bmp.size.h));
        }
    }
}

static void board_layer_update_proc(Layer *layer, GContext *ctx) {
    graphics_context_set_compositing_mode(ctx, GCompOpSet);

    GRect bounds = layer_get_bounds(layer);
    int sq_size = bounds.size.w / 8;

    // While the board grows/shrinks between the everything view and the
    // others, switch to the small pieces once the squares are closer to
    // the small size than the full one.
    int full_sq = board_square_size(layer_get_bounds(window_get_root_layer(layer_get_window(layer))));
    GBitmap **pieces = (sq_size * 2 < full_sq + EVERYTHING_SQUARE_SIZE)
        ? s_small_piece_bitmaps : s_piece_bitmaps;

    BoardTheme current_theme = s_themes[s_current_theme_index];

    // While reviewing a historical position, paint from that move's own
    // snapshot (board/check-square/last-move/best move) instead of the live
    // game state, which keeps advancing in the background.
    bool reviewing = s_review_mode && s_review_index >= 0 && s_review_index < s_move_history_count;
    MoveHistoryEntry *entry = reviewing ? &s_move_history[s_review_index] : NULL;

    const char *active_board = entry ? entry->board : s_board;
    int active_check_square = entry ? entry->check_square : s_check_square;
    const char *active_last_move = entry ? entry->last_move : s_last_move;
    const char *active_best_move = entry ? entry->best_move : s_best_move;

    int hl_from = -1, hl_to = -1;
    bool show_highlight = get_last_move_squares(active_last_move, &hl_from, &hl_to);

    if (s_flip_animation && !s_qr_shown && !s_qr_animation) {
        draw_flipping_board(ctx, bounds, sq_size, pieces, active_board, &current_theme);
        if (s_loading) draw_loader(ctx, bounds, &current_theme);
        return;
    }

    if (s_qr_size && (s_qr_shown || s_qr_animation)) {
        if (!s_qr_animation) {
            // Settled on the QR side: one white sheet with the code on it.
            graphics_context_set_fill_color(ctx, GColorWhite);
            graphics_fill_rect(ctx, bounds, 0, GCornerNone);
            for (int rank = 0; rank < 8; rank++) {
                for (int file = 0; file < 8; file++) {
                    draw_qr_face(ctx, GRect(file * sq_size, rank * sq_size, sq_size, sq_size),
                        bounds.size.w, TRIG_MAX_RATIO);
                }
            }
            return;
        }
        // Mid-flip: each square is a panel at its own angle, over black.
        graphics_context_set_fill_color(ctx, GColorBlack);
        graphics_fill_rect(ctx, bounds, 0, GCornerNone);
        for (int rank = 0; rank < 8; rank++) {
            for (int file = 0; file < 8; file++) {
                int idx = s_board_flipped ? (63 - (rank * 8 + file)) : (rank * 8 + file);
                GRect square = GRect(file * sq_size, rank * sq_size, sq_size, sq_size);
                int32_t cosine = cos_lookup(qr_square_angle(rank, file));
                int32_t scale = (cosine < 0) ? -cosine : cosine;
                if (cosine < 0) {
                    draw_qr_face(ctx, square, bounds.size.w, scale);
                } else {
                    bool light_square = ((rank + file) % 2 == 0);
                    bool is_highlighted = show_highlight && (idx == hl_from || idx == hl_to);
                    SquareKind kind = square_kind(light_square, is_highlighted, idx == active_check_square);
                    int pidx = piece_char_to_index(active_board[idx]);
                    draw_chess_face(ctx, square, kind, (pidx >= 0) ? pieces[pidx] : NULL, scale);
                }
            }
        }
        return;
    }

    for (int rank = 0; rank < 8; rank++) {
        for (int file = 0; file < 8; file++) {
            int idx = s_board_flipped ? (63 - (rank * 8 + file)) : (rank * 8 + file);
            bool light_square = ((rank + file) % 2 == 0);
            bool is_highlighted = show_highlight && (idx == hl_from || idx == hl_to);
            bool is_check = (idx == active_check_square);

            fill_board_square(ctx, GRect(file * sq_size, rank * sq_size, sq_size, sq_size),
                square_kind(light_square, is_highlighted, is_check), &current_theme);
        }
    }

    int best_from = -1, best_to = -1;
    if (best_move_arrow_visible() &&
        get_last_move_squares(active_best_move, &best_from, &best_to)) {
        draw_best_move_arrow(ctx, sq_size, best_from, best_to);
    }

    for (int rank = 0; rank < 8; rank++) {
        for (int file = 0; file < 8; file++) {
            int idx = s_board_flipped ? (63 - (rank * 8 + file)) : (rank * 8 + file);
            int pidx = piece_char_to_index(active_board[idx]);
            if (pidx < 0 || !pieces[pidx]) {
                continue;
            }

            GRect bmp_bounds = gbitmap_get_bounds(pieces[pidx]);
            GRect piece_rect = GRect(
                file * sq_size + (sq_size - bmp_bounds.size.w) / 2,
                rank * sq_size + (sq_size - bmp_bounds.size.h) / 2,
                bmp_bounds.size.w, bmp_bounds.size.h);
            graphics_draw_bitmap_in_rect(ctx, pieces[pidx], piece_rect);
        }
    }

    if (s_loading) draw_loader(ctx, bounds, &current_theme);
}

// Draws s_status_display centered/clipped-with-ellipsis while parked
// (whether it fits outright, or is too wide and waiting for its next
// pass), or scrolling/paused left across the screen while a pass is in
// progress - see refresh_status_scroll_state (starts the loop whenever
// the text changes) and restart_status_scroll_pass (re-starts it on
// returning to the board after navigating away).
static void status_layer_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);

    // The layer only repaints its own bounds each frame - explicitly clear
    // them first so a previous, wider scroll frame never leaves stray
    // pixels behind.
    graphics_context_set_fill_color(ctx, theme_bg_color());
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);

    GFont font = fonts_get_system_font(STATUS_FONT_KEY);
    graphics_context_set_text_color(ctx, theme_fg_color());

    if (s_status_display_simple) {
        GSize time_size = graphics_text_layout_get_content_size(s_time_text, font,
            GRect(0, 0, bounds.size.w, bounds.size.h), GTextOverflowModeFill, GTextAlignmentRight);
        int pad = PBL_IF_ROUND_ELSE(0, 4);
        int time_w = time_size.w + 2;
        graphics_draw_text(ctx, s_time_text, font,
            GRect(bounds.size.w - pad - time_w, 0, time_w, bounds.size.h),
            GTextOverflowModeFill, GTextAlignmentRight, NULL);
        graphics_draw_text(ctx, s_status_display, font,
            GRect(pad, 0, bounds.size.w - pad * 2 - time_w - 6, bounds.size.h),
            GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
        return;
    }

    if (s_status_needs_scroll &&
        (s_status_scroll_phase == MARQUEE_SCROLLING || s_status_scroll_phase == MARQUEE_END_PAUSE)) {
        graphics_draw_text(ctx, s_status_display, font,
            GRect(-s_status_scroll_offset, 0, s_status_text_width + 4, bounds.size.h),
            GTextOverflowModeFill, GTextAlignmentLeft, NULL);
        return;
    }

    // Parked - either it fits outright, or it's too wide and waiting out
    // its dwell before the next pass; GTextOverflowModeTrailingEllipsis
    // handles both identically (a plain clipped draw when it fits, an
    // automatic "..." truncation when it doesn't), e.g. "super long piece
    // of text information" parks as "super long piece of tex...".
    graphics_draw_text(ctx, s_status_display, font, bounds,
        GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

// Drives the parked(truncated) -> scrolling -> paused-at-end -> parked...
// loop, one step/phase-transition at a time.
static void status_scroll_timer_callback(void *data) {
    s_status_scroll_timer = NULL;
    if (!s_status_needs_scroll || !s_status_layer) return;

    if (s_status_scroll_phase == MARQUEE_PARKED) {
        // Dwell over - start scrolling from the beginning.
        s_status_scroll_phase = MARQUEE_SCROLLING;
        s_status_scroll_offset = 0;
        layer_mark_dirty(s_status_layer);
        s_status_scroll_timer = app_timer_register(STATUS_SCROLL_INTERVAL_MS, status_scroll_timer_callback, NULL);
        return;
    }

    if (s_status_scroll_phase == MARQUEE_END_PAUSE) {
        // Pause at the end is over. Land on the truncated/ellipsis resting
        // view and stop - no more scrolling until refresh_status_scroll_state
        // (the text actually changed) or restart_status_scroll_pass (board
        // slid up/down, or paused/unpaused - both change the status text,
        // which triggers the former) explicitly kicks off another pass.
        s_status_scroll_phase = MARQUEE_PARKED;
        s_status_scroll_offset = 0;
        layer_mark_dirty(s_status_layer);
        return;
    }

    // MARQUEE_SCROLLING: advance one step toward the end of the text.
    GRect bounds = layer_get_bounds(s_status_layer);
    int max_offset = s_status_text_width - bounds.size.w;
    if (max_offset < 0) max_offset = 0;

    s_status_scroll_offset += STATUS_SCROLL_STEP_PX;
    if (s_status_scroll_offset >= max_offset) {
        s_status_scroll_offset = max_offset;
        s_status_scroll_phase = MARQUEE_END_PAUSE;
        layer_mark_dirty(s_status_layer);
        s_status_scroll_timer = app_timer_register(STATUS_SCROLL_PAUSE_AT_END_MS, status_scroll_timer_callback, NULL);
        return;
    }

    layer_mark_dirty(s_status_layer);
    s_status_scroll_timer = app_timer_register(STATUS_SCROLL_INTERVAL_MS, status_scroll_timer_callback, NULL);
}

// Re-measures s_status_display against the status layer's width and kicks
// off a fresh parked-truncated -> scroll -> pause loop if it doesn't fit.
// Called any time the displayed text changes (apply_status_display) -
// cheap enough to do unconditionally.
static void refresh_status_scroll_state(void) {
    if (!s_status_layer) return;

    GRect bounds = layer_get_bounds(s_status_layer);
    GFont font = fonts_get_system_font(STATUS_FONT_KEY);

    GSize sz = graphics_text_layout_get_content_size(s_status_display, font,
        GRect(0, 0, 2000, bounds.size.h), GTextOverflowModeFill, GTextAlignmentLeft);
    s_status_text_width = sz.w;
    s_status_needs_scroll = !s_status_display_simple && (s_status_text_width > bounds.size.w);
    s_status_scroll_offset = 0;
    s_status_scroll_phase = MARQUEE_PARKED;

    if (s_status_scroll_timer) {
        app_timer_cancel(s_status_scroll_timer);
        s_status_scroll_timer = NULL;
    }
    if (s_status_needs_scroll) {
        s_status_scroll_timer = app_timer_register(STATUS_SCROLL_PAUSE_AT_START_MS, status_scroll_timer_callback, NULL);
    }

    layer_mark_dirty(s_status_layer);
}

// Re-arms the loop from the beginning without re-measuring anything - used
// when the board reappears after the user slid it away to look at player
// names/info (slide_board), so they get a fresh look at the full status
// text rather than it staying parked mid-loop.
static void restart_status_scroll_pass(void) {
    if (!s_status_needs_scroll || !s_status_layer) return;

    s_status_scroll_offset = 0;
    s_status_scroll_phase = MARQUEE_PARKED;
    if (s_status_scroll_timer) {
        app_timer_cancel(s_status_scroll_timer);
        s_status_scroll_timer = NULL;
    }
    s_status_scroll_timer = app_timer_register(STATUS_SCROLL_PAUSE_AT_START_MS, status_scroll_timer_callback, NULL);
    layer_mark_dirty(s_status_layer);
}

static void apply_status_display_as(const char *text, bool simple) {
    // The status text gets re-set on every board update (a move, a clock
    // tick's worth of keepalive, etc.) even though the string itself is
    // usually unchanged (e.g. "Blitz \u2022 Lichess TV \u2022 live"). Only
    // touch the scroll state when the text actually changed, so a scroll
    // pass in progress isn't constantly restarted from the beginning by
    // board updates that have nothing to do with the status line.
    if (simple == s_status_display_simple &&
        strncmp(s_status_display, text, sizeof(s_status_display) - 1) == 0) {
        return;
    }
    s_status_display_simple = simple;
    strncpy(s_status_display, text, sizeof(s_status_display) - 1);
    s_status_display[sizeof(s_status_display) - 1] = '\0';
    utf8_trim_partial(s_status_display);
    refresh_status_scroll_state();
}

static void apply_status_display(const char *text) {
    apply_status_display_as(text, false);
}

// The Simple status bar's title for a live status line - "<label> \u2022
// <Lichess TV|Broadcast|Streamer|Player> \u2022 ..." - or false for anything
// else (a result, "switching...", "feed lost"), which shows in full.
static bool simple_status_title(const char *status, char *out, size_t out_len) {
    static const char sep[] = " \u2022 ";
    const char *first = strstr(status, sep);
    if (!first) return false;
    const char *mode = first + strlen(sep);
    const char *mode_end = strstr(mode, sep);
    size_t mode_len = mode_end ? (size_t)(mode_end - mode) : strlen(mode);

    if (mode_len == 10 && strncmp(mode, "Lichess TV", 10) == 0) {
        strncpy(out, "Lichess TV", out_len - 1);
    } else if ((mode_len == 9 && strncmp(mode, "Broadcast", 9) == 0) ||
               (mode_len == 8 && strncmp(mode, "Streamer", 8) == 0) ||
               (mode_len == 6 && strncmp(mode, "Player", 6) == 0)) {
        size_t n = (size_t)(first - status);
        if (n > out_len - 1) n = out_len - 1;
        memcpy(out, status, n);
        out[n] = '\0';
        return n > 0;
    } else {
        return false;
    }
    out[out_len - 1] = '\0';
    return true;
}

static void update_status_text(void) {
    char title[48];
    if (s_simple_status && simple_status_title(s_status, title, sizeof(title))) {
        apply_status_display_as(title, true);
    } else {
        apply_status_display_as(s_status, false);
    }
}

static void update_time_text(void) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(s_time_text, sizeof(s_time_text), clock_is_24h_style() ? "%H:%M" : "%I:%M", t);
    if (!clock_is_24h_style() && s_time_text[0] == '0') {
        memmove(s_time_text, s_time_text + 1, strlen(s_time_text));
    }
}

static void minute_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
    update_time_text();
    if (s_status_layer && s_status_display_simple) layer_mark_dirty(s_status_layer);
    if (s_analysis_time_layer) layer_mark_dirty(s_analysis_time_layer);
}

static void set_simple_status(bool simple) {
    s_simple_status = simple;
    schedule_settings_save();
    update_status_text();
}

static void stream_check_timeout_callback(void *data) {
    s_stream_check_timer = NULL;
    if (!s_awaiting_stream_check) return;
    s_awaiting_stream_check = false;
    snprintf(s_status, sizeof(s_status), "TV feed lost, retrying...");
    if (!s_review_mode) update_status_text();
    start_loading();
    reset_stale_timer();
}

static void stale_timer_callback(void *data) {
    s_stale_timer = NULL;

    s_awaiting_stream_check = true;
    snprintf(s_status, sizeof(s_status), "Checking stream...");
    if (!s_review_mode) update_status_text();

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_uint8(iter, MESSAGE_KEY_CheckStream, 1);
        app_message_outbox_send();
    }

    if (s_stream_check_timer) {
        app_timer_cancel(s_stream_check_timer);
    }
    s_stream_check_timer = app_timer_register(STREAM_CHECK_TIMEOUT_MS, stream_check_timeout_callback, NULL);
}

static void reset_stale_timer(void) {
    if (s_stale_timer) {
        app_timer_cancel(s_stale_timer);
    }
    s_stale_timer = app_timer_register(STALE_TIMEOUT_MS, stale_timer_callback, NULL);
}

// Fires when the user hasn't pressed a button for s_inactivity_timeout_min
// minutes. Popping every window off the stack is the standard way to fully
// exit a Pebble app back to the watchface (saves battery on the always-on
// display / keeps the watch from being stuck showing a stale board).
static void inactivity_timeout_callback(void *data) {
    s_inactivity_timer = NULL;
    window_stack_pop_all(true);
}

// Called on every button press so the countdown restarts from zero, and
// whenever the timeout setting itself changes. A timeout of 0 minutes means
// "Off" - no timer is scheduled and any pending one is cancelled.
static void reset_inactivity_timer(void) {
    if (s_inactivity_timer) {
        app_timer_cancel(s_inactivity_timer);
        s_inactivity_timer = NULL;
    }
    if (s_inactivity_timeout_min > 0) {
        uint32_t timeout_ms = s_inactivity_timeout_min * 60u * 1000u;
        s_inactivity_timer = app_timer_register(timeout_ms, inactivity_timeout_callback, NULL);
    }
}

static void format_clock(int seconds, char *buf, size_t len) {
    if (seconds < 0) {
        buf[0] = '\0';
        return;
    }
    int h = seconds / 3600;
    int m = (seconds % 3600) / 60;
    int s = seconds % 60;
    if (h > 0) {
        snprintf(buf, len, "%d:%02d:%02d", h, m, s);
    } else {
        snprintf(buf, len, "%d:%02d", m, s);
    }
}

static void update_clock_layers(void) {
    format_clock(s_white_clock_secs, s_white_clock, sizeof(s_white_clock));
    if (s_white_clock_layer) text_layer_set_text(s_white_clock_layer, s_white_clock);

    format_clock(s_black_clock_secs, s_black_clock, sizeof(s_black_clock));
    if (s_black_clock_layer) text_layer_set_text(s_black_clock_layer, s_black_clock);
}

static void clock_tick_callback(void *data) {
    s_clock_tick_timer = NULL;

    if (s_review_mode) return;

    if (s_active_color == 'w' && s_white_clock_secs > 0) {
        s_white_clock_secs--;
    } else if (s_active_color == 'b' && s_black_clock_secs > 0) {
        s_black_clock_secs--;
    }
    update_clock_layers();

    if (s_active_color == 'w' || s_active_color == 'b') {
        s_clock_tick_timer = app_timer_register(1000, clock_tick_callback, NULL);
    }
}

static void restart_clock_tick(void) {
    if (s_clock_tick_timer) {
        app_timer_cancel(s_clock_tick_timer);
        s_clock_tick_timer = NULL;
    }
    if (s_review_mode) return;
    if (s_active_color == 'w' || s_active_color == 'b') {
        s_clock_tick_timer = app_timer_register(1000, clock_tick_callback, NULL);
    }
}

// Draws a small rounded, green-filled box with the player's head-to-head
// score centered inside (e.g. "1", "0.5", "1.5"). Which player's score to
// draw is determined by pointer identity against the two score layers -
// same trick used by wing_layer_update_proc, just per-side instead of
// shared, since the text itself differs between the two.
static void score_badge_update_proc(Layer *layer, GContext *ctx) {
    const char *text = (layer == s_white_score_layer) ? s_white_score : s_black_score;
    if (text[0] == '\0') return;

    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, UI_COLOR(SCORE_BADGE_COLOR, theme_fg_color()));
    graphics_fill_rect(ctx, bounds, 2, GCornersAll);

    graphics_context_set_text_color(ctx, UI_COLOR(GColorBlack, theme_bg_color()));
    // GOTHIC_14_BOLD carries a few pixels of built-in leading above the
    // glyphs' actual ink, so a text box whose center matches the badge's
    // center still renders with visibly more green above the digits than
    // below. Shifting the box up compensates for that leading so the
    // digits themselves - not just the box - end up centered in the badge.
    graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
        GRect(0, -3, bounds.size.w, bounds.size.h + 2), GTextOverflowModeFill,
        GTextAlignmentCenter, NULL);
}

// Positions/sizes a score badge at the start of the row (before the
// rating, "score elo" left to right), hiding it entirely when there's no
// score to show. Returns the x where the rating text should start - 4
// (the row's usual left margin) when there's no badge, or just past the
// badge plus a gap when there is. Called before laying out the rating
// text itself so the two never overlap.
static int score_badge_width(const char *score_text) {
    if (score_text[0] == '\0') return 0;
    GFont badge_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    GSize score_sz = graphics_text_layout_get_content_size(score_text, badge_font,
        GRect(0, 0, 60, 14), GTextOverflowModeFill, GTextAlignmentCenter);
    return score_sz.w + SCORE_BADGE_PAD_X * 2;
}

static int layout_score_badge(Layer *badge_layer, const char *score_text, int y) {
    if (!s_main_window || !badge_layer) return 4;

    if (score_text[0] == '\0') {
        layer_set_hidden(badge_layer, true);
        return 4;
    }

    int badge_w = score_badge_width(score_text);

    layer_set_frame(badge_layer, GRect(4, y, badge_w, SCORE_BADGE_HEIGHT));
    layer_set_hidden(badge_layer, false);
    layer_mark_dirty(badge_layer);

    return 4 + badge_w + SCORE_ELO_GAP;
}

static void layout_player_row(TextLayer *title_layer, TextLayer *name_layer, Layer *wing_layer,
                               const char *title_text, const char *name_text, bool patron, int y) {
    if (!s_main_window) return;
    Layer *window_layer = window_get_root_layer(s_main_window);
    GRect bounds = layer_get_bounds(window_layer);
    GFont bold_font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

    int current_x = 4;

#if defined(PBL_ROUND)
    // Centered rather than left-aligned - the left edge of a row this far
    // down is outside the circle. Measure the whole row first so it can be
    // centered as one unit.
    int round_title_w = 0;
    if (title_text[0] != '\0') {
        round_title_w = graphics_text_layout_get_content_size(title_text, bold_font,
            GRect(0, 0, 60, ROW_HEIGHT), GTextOverflowModeFill, GTextAlignmentLeft).w + TITLE_NAME_GAP;
    }
    int round_name_w = graphics_text_layout_get_content_size(name_text, bold_font,
        GRect(0, 0, 1000, ROW_HEIGHT), GTextOverflowModeFill, GTextAlignmentLeft).w;
    if (round_name_w > ROUND_NAME_MAX_W) round_name_w = ROUND_NAME_MAX_W;
    int round_row_w = (patron ? WING_ICON_SIZE + NAME_WING_GAP : 0) + round_title_w + round_name_w;
    current_x = (bounds.size.w - round_row_w) / 2;
#endif

    if (wing_layer) {
        if (patron) {
            layer_set_frame(wing_layer, GRect(current_x, y + 1, WING_ICON_SIZE, WING_ICON_SIZE));
            layer_set_hidden(wing_layer, false);
            current_x += WING_ICON_SIZE + NAME_WING_GAP;
        } else {
            layer_set_hidden(wing_layer, true);
        }
    }

    int title_w = 0;
    if (title_text[0] != '\0') {
        GSize sz = graphics_text_layout_get_content_size(title_text, bold_font,
            GRect(0, 0, 60, ROW_HEIGHT), GTextOverflowModeFill, GTextAlignmentLeft);
        title_w = sz.w;
    }
    layer_set_frame(text_layer_get_layer(title_layer), GRect(current_x, y, title_w, ROW_HEIGHT));
    if (title_w > 0) {
        current_x += title_w + TITLE_NAME_GAP;
    }

#if defined(PBL_ROUND)
    int max_name_w = round_name_w + 2;
#else
    int max_name_w = bounds.size.w - CLOCK_WIDTH - current_x - 2;
    if (max_name_w < 0) max_name_w = 0;
#endif
    layer_set_frame(text_layer_get_layer(name_layer), GRect(current_x, y, max_name_w, ROW_HEIGHT));
}

#if defined(PBL_ROUND)
// Round-screen second row for one player: "[score] rating | clock", split
// either side of the screen's center line so it stays inside the circle.
// The rating is right-aligned up to the center and the clock left-aligned
// from it, so the clock ticking (and changing width) never moves anything.
static void layout_round_sub_row(Layer *badge_layer, const char *score_text,
                                 TextLayer *elo_layer, const char *elo_text,
                                 TextLayer *clock_layer, Layer *result_layer, int y, int width) {
    int center_x = width / 2;
    int elo_right = center_x - ROUND_INFO_CENTER_GAP;

    layer_set_frame(text_layer_get_layer(elo_layer), GRect(elo_right - 60, y, 60, 14));
    // GOTHIC_18_BOLD sits a few pixels lower in its box than GOTHIC_14, so
    // nudge the clock up to share the rating's baseline.
    layer_set_frame(text_layer_get_layer(clock_layer),
        GRect(center_x + ROUND_INFO_CENTER_GAP, y - 3, CLOCK_WIDTH, 20));

    int elo_w = 0;
    if (elo_text[0] != '\0') {
        elo_w = graphics_text_layout_get_content_size(elo_text, fonts_get_system_font(FONT_KEY_GOTHIC_14),
            GRect(0, 0, 60, 14), GTextOverflowModeFill, GTextAlignmentLeft).w + SCORE_ELO_GAP;
    }
    int left_x = elo_right - elo_w; // the row grows leftwards from the centre line

    int badge_w = score_badge_width(score_text);
    if (badge_w == 0) {
        layer_set_hidden(badge_layer, true);
    } else {
        left_x -= badge_w;
        layer_set_frame(badge_layer, GRect(left_x, y, badge_w, SCORE_BADGE_HEIGHT));
        layer_set_hidden(badge_layer, false);
        layer_mark_dirty(badge_layer);
        left_x -= SCORE_ELO_GAP;
    }
    layer_set_frame(result_layer, GRect(left_x - RESULT_CHIP_SIZE, y, RESULT_CHIP_SIZE, RESULT_CHIP_SIZE));
}
#endif

static void apply_player_row_positions(void) {
    if (!s_main_window) return;
    Layer *window_layer = window_get_root_layer(s_main_window);
    GRect bounds = layer_get_bounds(window_layer);

    // Positions within each player's own block - see player_block_frame
    // for where the blocks themselves go.
    int black_y = 2;
    int white_y = 2;

    layout_player_row(s_black_title_layer, s_black_name_layer, s_black_wing_layer,
        s_black_title, s_black_name, s_black_patron, black_y);
    layout_player_row(s_white_title_layer, s_white_name_layer, s_white_wing_layer,
        s_white_title, s_white_name, s_white_patron, white_y);

#if defined(PBL_ROUND)
    layout_round_sub_row(s_black_score_layer, s_black_score, s_black_elo_layer, s_black_rating,
        s_black_clock_layer, s_black_result_layer, black_y + 16, bounds.size.w);
    layout_round_sub_row(s_white_score_layer, s_white_score, s_white_elo_layer, s_white_rating,
        s_white_clock_layer, s_white_result_layer, white_y + 16, bounds.size.w);
    return;
#endif

    int black_elo_x = layout_score_badge(s_black_score_layer, s_black_score, black_y + 16);
    layer_set_frame(text_layer_get_layer(s_black_elo_layer),
        GRect(black_elo_x, black_y + 16, bounds.size.w - CLOCK_WIDTH - 4 - black_elo_x, 14));
    layer_set_frame(text_layer_get_layer(s_black_clock_layer),
        GRect(bounds.size.w - CLOCK_WIDTH - 4, black_y, CLOCK_WIDTH, 20));

    int white_elo_x = layout_score_badge(s_white_score_layer, s_white_score, white_y + 16);
    layer_set_frame(text_layer_get_layer(s_white_elo_layer),
        GRect(white_elo_x, white_y + 16, bounds.size.w - CLOCK_WIDTH - 4 - white_elo_x, 14));
    layer_set_frame(text_layer_get_layer(s_white_clock_layer),
        GRect(bounds.size.w - CLOCK_WIDTH - 4, white_y, CLOCK_WIDTH, 20));

    // Result chips go just after each rating's text.
    GFont elo_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);
    int black_chip_x = black_elo_x + graphics_text_layout_get_content_size(s_black_rating, elo_font,
        GRect(0, 0, 100, 14), GTextOverflowModeFill, GTextAlignmentLeft).w + RESULT_CHIP_GAP;
    int white_chip_x = white_elo_x + graphics_text_layout_get_content_size(s_white_rating, elo_font,
        GRect(0, 0, 100, 14), GTextOverflowModeFill, GTextAlignmentLeft).w + RESULT_CHIP_GAP;
    layer_set_frame(s_black_result_layer, GRect(black_chip_x, black_y + 16, RESULT_CHIP_SIZE, RESULT_CHIP_SIZE));
    layer_set_frame(s_white_result_layer, GRect(white_chip_x, white_y + 16, RESULT_CHIP_SIZE, RESULT_CHIP_SIZE));
}

// Flips the board (same effect as SELECT double-click) - fires on a
// detected wrist-flick tap gesture while set_wrist_flick_enabled(true) has
// this subscribed via accel_tap_service_subscribe.
static void flip_animation_update(Animation *animation, const AnimationProgress progress) {
    s_flip_progress = progress;
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void flip_animation_stopped(Animation *animation, bool finished, void *context) {
    if (s_flip_animation == animation) {
        s_flip_animation = NULL;
        s_flip_progress = ANIMATION_NORMALIZED_MAX;
        if (s_board_layer) layer_mark_dirty(s_board_layer);
    }
}

static const AnimationImplementation s_flip_animation_impl = { .update = flip_animation_update };

// SELECT double-click and the wrist flick both land here.
static void flip_board(void) {
    s_board_flipped = !s_board_flipped;
    apply_player_row_positions();
    snap_player_blocks();

    if (s_flip_animation) {
        // Flipped again mid-turn: start a fresh turn towards the new side.
        Animation *old = s_flip_animation;
        s_flip_animation = NULL;
        animation_destroy(old);
    }
    if (s_animate_flip && !s_qr_shown && !s_qr_animation) {
        s_flip_progress = 0;
        s_flip_animation = animation_create();
        animation_set_duration(s_flip_animation, FLIP_ANIM_MS);
        animation_set_curve(s_flip_animation, AnimationCurveEaseInOut);
        animation_set_implementation(s_flip_animation, &s_flip_animation_impl);
        animation_set_handlers(s_flip_animation, (AnimationHandlers) { .stopped = flip_animation_stopped }, NULL);
        animation_schedule(s_flip_animation);
    }
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void accel_tap_handler(AccelAxisType axis, int32_t direction) {
    reset_inactivity_timer();
    flip_board();
}

static void set_wrist_flick_enabled(bool enabled) {
    if (enabled == s_wrist_flick_enabled) return;
    s_wrist_flick_enabled = enabled;
    schedule_settings_save();
    if (enabled) {
        accel_tap_service_subscribe(accel_tap_handler);
    } else {
        accel_tap_service_unsubscribe();
        if (s_board_flipped) {
            s_board_flipped = false;
            apply_player_row_positions();
            snap_player_blocks();
            layer_mark_dirty(s_board_layer);
        }
    }
}

static void wing_layer_update_proc(Layer *layer, GContext *ctx) {
    if (!s_patron_wing_bitmap) return;
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    graphics_draw_bitmap_in_rect(ctx, s_patron_wing_bitmap, layer_get_bounds(layer));
}

// Adjusts an in-progress review position after the oldest history entry
// gets dropped (see push_move_history): every remaining index just moved
// down by one. push_move_history guarantees this is never called with
// s_review_index == 0 (that case is handled by refusing to evict instead),
// so a plain decrement is always correct here.
static void shift_review_index_for_trim(void) {
    if (s_review_index > 0) {
        s_review_index--;
    }
}

static void push_move_history(const char *board64, const char *san, const char *last_move,
                               int clock_secs, int check_square) {
    // Live: steady-state cap, evict the oldest as usual. Paused: allow
    // growth all the way up to the higher pause cap instead, so nothing
    // gets evicted out from under a paused view just because the live
    // game keeps going in the background.
    if (!s_move_history) return; // allocation failed in init() - no history then
    int effective_cap = s_review_mode ? MAX_MOVE_HISTORY_PAUSE_CAP : MAX_MOVE_HISTORY;

    if (s_move_history_count == effective_cap) {
        if (s_review_mode && s_review_index == 0) {
            // We'd have to evict the exact entry currently on screen. Never
            // silently swap what the user is looking at - just stop
            // recording further live moves until they resume (an
            // extreme-length pause well past the cap, in practice).
            return;
        }
        memmove(&s_move_history[0], &s_move_history[1], sizeof(MoveHistoryEntry) * (effective_cap - 1));
        s_move_history_count--;
        if (s_review_mode) shift_review_index_for_trim();
    }

    MoveHistoryEntry *e = &s_move_history[s_move_history_count++];
    strncpy(e->board, board64, 64);
    e->board[64] = '\0';
    strncpy(e->san, san, sizeof(e->san) - 1);
    e->san[sizeof(e->san) - 1] = '\0';
    strncpy(e->last_move, last_move ? last_move : "", sizeof(e->last_move) - 1);
    e->last_move[sizeof(e->last_move) - 1] = '\0';
    e->clock_secs = (int16_t)clock_secs;
    e->check_square = (int16_t)check_square;
    e->eval_white = -1;
    e->eval_text[0] = '\0';
    e->best_move[0] = '\0';
    e->eval_lines[0] = '\0';
}

// Note: the history buffer is intentionally NEVER cleared just because a
// new game starts (channel switch, or the next featured game on the same
// channel). It simply keeps accumulating moves and, once full, rolls the
// oldest ones off exactly like any other overflow - so pausing right as a
// game ends never leaves you looking at an empty "No moves yet" screen.

// --- App theme (dark / light) ------------------------------------------

static void style_menu_layer(MenuLayer *menu_layer) {
    if (!menu_layer) return;
    if (s_dark_mode) {
        menu_layer_set_normal_colors(menu_layer, GColorBlack, GColorWhite);
        menu_layer_set_highlight_colors(menu_layer, GColorWhite, GColorBlack);
    } else {
        menu_layer_set_normal_colors(menu_layer, GColorWhite, GColorBlack);
        menu_layer_set_highlight_colors(menu_layer, GColorBlack, GColorWhite);
    }
    layer_mark_dirty(menu_layer_get_layer(menu_layer));
}

// Repaints everything theme-dependent that already exists - safe to call
// at any time, since every layer pointer is NULL while its window is
// unloaded (new layers pick the theme up as they're created instead).
static void apply_ui_theme(void) {
    GColor bg = theme_bg_color();
    GColor fg = theme_fg_color();

    Window *windows[] = { s_main_window, s_root_window, s_channel_window, s_broadcast_window,
                          s_streamer_window, s_game_window, s_settings_window, s_picker_window,
                          s_eval_settings_window, s_appearance_window };
    for (unsigned i = 0; i < ARRAY_LENGTH(windows); i++) {
        if (windows[i]) window_set_background_color(windows[i], bg);
    }

    TextLayer *text_layers[] = { s_black_name_layer, s_black_elo_layer,
                                 s_white_name_layer, s_white_elo_layer };
    for (unsigned i = 0; i < ARRAY_LENGTH(text_layers); i++) {
        if (text_layers[i]) text_layer_set_text_color(text_layers[i], fg);
    }
    if (s_white_clock_layer) text_layer_set_text_color(s_white_clock_layer, s_white_flagged ? FLAGGED_COLOR : fg);
    if (s_black_clock_layer) text_layer_set_text_color(s_black_clock_layer, s_black_flagged ? FLAGGED_COLOR : fg);
    if (s_black_title_layer) text_layer_set_text_color(s_black_title_layer, TITLE_COLOR);
    if (s_white_title_layer) text_layer_set_text_color(s_white_title_layer, TITLE_COLOR);
    if (s_status_layer) layer_mark_dirty(s_status_layer);

    MenuLayer *menu_layers[] = { s_root_menu_layer, s_menu_layer, s_broadcast_menu_layer,
                                 s_streamer_menu_layer, s_game_menu_layer, s_settings_menu_layer,
                                 s_picker_menu_layer, s_eval_settings_menu_layer, s_appearance_menu_layer };
    for (unsigned i = 0; i < ARRAY_LENGTH(menu_layers); i++) {
        style_menu_layer(menu_layers[i]);
    }
}

// --- Game result chip drawing ----------------------------------------------

static void draw_chip_glyph(GContext *ctx, const char *glyph) {
    graphics_draw_text(ctx, glyph, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
        GRect(0, -3, RESULT_CHIP_SIZE, RESULT_CHIP_SIZE + 4), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void draw_chip_path(GContext *ctx, GPoint *points, uint32_t count) {
    GPathInfo info = { .num_points = count, .points = points };
    GPath *path = gpath_create(&info);
    if (!path) return;
    gpath_draw_filled(ctx, path);
    gpath_destroy(path);
}

static void result_chip_update_proc(Layer *layer, GContext *ctx) {
    if (!s_result_winner || strcmp(s_result_how, "aborted") == 0) return;
    char me = (layer == s_white_result_layer) ? 'w' : 'b';
    bool draw = (s_result_winner == 'd');
    bool won = (s_result_winner == me);

    GRect bounds = layer_get_bounds(layer);
#if defined(PBL_COLOR)
    graphics_context_set_fill_color(ctx, draw ? GColorDarkGray : won ? GColorIslamicGreen : GColorDarkCandyAppleRed);
    GColor glyph = GColorWhite;
#else
    // The glyph alone tells win (crown) from loss/draw in black & white.
    graphics_context_set_fill_color(ctx, theme_fg_color());
    GColor glyph = theme_bg_color();
#endif
    graphics_fill_rect(ctx, bounds, 3, GCornersAll);

    graphics_context_set_fill_color(ctx, glyph);
    graphics_context_set_stroke_color(ctx, glyph);
    graphics_context_set_text_color(ctx, glyph);
    graphics_context_set_stroke_width(ctx, 1);

    if (draw) {
        draw_chip_glyph(ctx, "=");
    } else if (won) {
        GPoint crown[] = { {2, 11}, {2, 4}, {5, 7}, {7, 2}, {9, 7}, {12, 4}, {12, 11} };
        draw_chip_path(ctx, crown, ARRAY_LENGTH(crown));
    } else if (strcmp(s_result_how, "resign") == 0) {
        graphics_fill_rect(ctx, GRect(3, 2, 2, 11), 0, GCornerNone);      // pole
        GPoint flag[] = { {5, 2}, {12, 5}, {5, 8} };
        draw_chip_path(ctx, flag, ARRAY_LENGTH(flag));
    } else if (strcmp(s_result_how, "outoftime") == 0) {
        graphics_draw_circle(ctx, GPoint(7, 7), 5);
        graphics_draw_line(ctx, GPoint(7, 7), GPoint(7, 4));
        graphics_draw_line(ctx, GPoint(7, 7), GPoint(9, 8));
    } else if (strcmp(s_result_how, "mate") == 0) {
        draw_chip_glyph(ctx, "#");
    } else if (strcmp(s_result_how, "timeout") == 0 || strcmp(s_result_how, "noStart") == 0) {
        draw_chip_glyph(ctx, "x");
    } else if (strcmp(s_result_how, "cheat") == 0) {
        draw_chip_glyph(ctx, "!");
    } else {
        draw_chip_glyph(ctx, "0");
    }
}

static void result_animation_stopped(Animation *animation, bool finished, void *context) {
    if ((Animation *)s_white_result_animation == animation) s_white_result_animation = NULL;
    if ((Animation *)s_black_result_animation == animation) s_black_result_animation = NULL;
}

// Same overshoot "pop" the eval bar uses, sliding in from the rating.
static void pop_result_chip(PropertyAnimation **slot, Layer *layer) {
    if (*slot) {
        animation_destroy((Animation *)*slot);
        *slot = NULL;
    }
    GRect target = layer_get_frame(layer);
    GRect start = GRect(target.origin.x - 10, target.origin.y, target.size.w, target.size.h);
    *slot = property_animation_create_layer_frame(layer, &start, &target);
    Animation *anim = (Animation *)*slot;
    animation_set_duration(anim, RESULT_POP_MS);
    animation_set_custom_curve(anim, overshoot_curve);
    animation_set_handlers(anim, (AnimationHandlers) { .stopped = result_animation_stopped }, NULL);
    animation_schedule(anim);
}

static void set_game_result(const char *value) {
    char winner = (value && (value[0] == 'w' || value[0] == 'b' || value[0] == 'd')) ? value[0] : 0;
    bool appeared = (winner && !s_result_winner);
    s_result_winner = winner;
    const char *colon = winner ? strchr(value, ':') : NULL;
    strncpy(s_result_how, colon ? colon + 1 : "", sizeof(s_result_how) - 1);
    s_result_how[sizeof(s_result_how) - 1] = '\0';

    if (!s_white_result_layer || !s_black_result_layer) return;
    bool show = winner && strcmp(s_result_how, "aborted") != 0;
    layer_set_hidden(s_white_result_layer, !show);
    layer_set_hidden(s_black_result_layer, !show);
    layer_mark_dirty(s_white_result_layer);
    layer_mark_dirty(s_black_result_layer);
    if (show && appeared) {
        apply_player_row_positions();
        pop_result_chip(&s_white_result_animation, s_white_result_layer);
        pop_result_chip(&s_black_result_animation, s_black_result_layer);
    }
}

// --- Evaluation bar drawing ---------------------------------------------

static void eval_bar_update_proc(Layer *layer, GContext *ctx) {
    GRect column = layer_get_bounds(layer);
    GRect bounds = GRect((column.size.w - EVAL_BAR_WIDTH) / 2, 0, EVAL_BAR_WIDTH, column.size.h);

    // While paused, show the eval of the move being reviewed.
    int value = s_eval_display;
    const char *text = s_eval_busy ? "..." : s_eval_text;
    if (s_review_mode && s_review_index >= 0 && s_review_index < s_move_history_count) {
        value = s_move_history[s_review_index].eval_white;
        text = s_move_history[s_review_index].eval_text;
    }

    // Black & white has no gray: the frame is the text color, and the
    // centre mark and label are drawn in whatever contrasts with them.
    GColor frame = UI_COLOR(GColorDarkGray, theme_fg_color());
    graphics_context_set_fill_color(ctx, frame);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    GRect inner = grect_inset(bounds, GEdgeInsets(1));
    graphics_context_set_fill_color(ctx, (value >= 0) ? GColorBlack : theme_bg_color());
    graphics_fill_rect(ctx, inner, 0, GCornerNone);

    if (value >= 0) {
        // White's share grows from White's side of the board - the bottom,
        // or the top when the board is flipped.
        int white_h = (inner.size.h * value + 500) / 1000;
        int white_y = s_board_flipped ? inner.origin.y : inner.origin.y + inner.size.h - white_h;
        graphics_context_set_fill_color(ctx, GColorWhite);
        graphics_fill_rect(ctx, GRect(inner.origin.x, white_y, inner.size.w, white_h), 0, GCornerNone);
    }

    // Center (0.0) mark.
    int mid_y = inner.origin.y + inner.size.h / 2;
#if defined(PBL_COLOR)
    graphics_context_set_fill_color(ctx, GColorDarkGray);
#else
    bool mid_on_white = false;
    if (value >= 0) {
        int white_h = (inner.size.h * value + 500) / 1000;
        int white_y = s_board_flipped ? inner.origin.y : inner.origin.y + inner.size.h - white_h;
        mid_on_white = (mid_y >= white_y && mid_y < white_y + white_h);
    } else {
        mid_on_white = gcolor_equal(theme_bg_color(), GColorWhite);
    }
    graphics_context_set_fill_color(ctx, mid_on_white ? GColorBlack : GColorWhite);
#endif
    graphics_fill_rect(ctx, GRect(inner.origin.x, mid_y, inner.size.w, 1), 0, GCornerNone);

    if (text[0] == '\0' || (value < 0 && !s_eval_busy)) return;

    // The eval on a small label across the middle, as wide as the whole
    // column at most - dropping a leading "+" if that's what it takes to
    // fit (the bar's own white share already says who's better).
    GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    GRect measure = GRect(0, 0, 100, EVAL_LABEL_HEIGHT);
    int text_w = graphics_text_layout_get_content_size(text, font, measure,
        GTextOverflowModeFill, GTextAlignmentCenter).w;
    if (text_w + 4 > column.size.w && text[0] == '+') {
        text++;
        text_w = graphics_text_layout_get_content_size(text, font, measure,
            GTextOverflowModeFill, GTextAlignmentCenter).w;
    }
    int label_w = text_w + 4;
    if (label_w > column.size.w) label_w = column.size.w;
    GRect label = GRect((column.size.w - label_w) / 2, mid_y - EVAL_LABEL_HEIGHT / 2, label_w, EVAL_LABEL_HEIGHT);
    graphics_context_set_fill_color(ctx, frame);
    graphics_fill_rect(ctx, label, 3, GCornersAll);
    graphics_context_set_text_color(ctx, UI_COLOR(GColorWhite, theme_bg_color()));
    // GOTHIC_14_BOLD's glyphs sit low in their box - nudge up to center.
    graphics_draw_text(ctx, text, font, GRect(label.origin.x - 2, label.origin.y - 3, label.size.w + 4, label.size.h + 3),
        GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Draws the first font from bold -> regular -> tiny that fits text into
// width, centred, and returns the height used.
static int draw_fitted_text(GContext *ctx, const char *text, int y, int width, bool bold) {
    const char *keys[3] = {
        bold ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_14, FONT_KEY_GOTHIC_09
    };
    for (int i = 0; i < 3; i++) {
        GFont font = fonts_get_system_font(keys[i]);
        GSize size = graphics_text_layout_get_content_size(text, font, GRect(0, 0, 200, 20),
            GTextOverflowModeFill, GTextAlignmentCenter);
        if (size.w <= width || i == 2) {
            int h = (i == 2) ? 11 : 15;
            graphics_draw_text(ctx, text, font, GRect(-2, y - ((i == 2) ? 1 : 3), width + 4, h + 4),
                GTextOverflowModeFill, GTextAlignmentCenter, NULL);
            return h;
        }
    }
    return 0;
}

// The engine's top lines down the right of the small board: each line's
// first move, its eval underneath, and the search depth at the bottom.
// The best line's move is in the arrow's colour while the arrow is on.
static void eval_lines_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    const char *lines = s_eval_lines;
    int depth = s_eval_depth;
    bool reviewing = s_review_mode && s_review_index >= 0 && s_review_index < s_move_history_count;
    if (reviewing) {
        lines = s_move_history[s_review_index].eval_lines;
        depth = 0; // not kept per move
    }

    GColor dim = UI_COLOR(s_dark_mode ? GColorLightGray : GColorDarkGray, theme_fg_color());
    if (lines[0] == '\0') {
        if (s_eval_busy && !reviewing) {
            graphics_context_set_text_color(ctx, dim);
            draw_fitted_text(ctx, "...", 0, bounds.size.w, true);
        }
        return;
    }
    char buf[EVAL_LINES_LEN];
    strncpy(buf, lines, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    int y = 0;
    char *cursor = buf;
    // Stop at the last line that fits above the depth - the Duo's 96px
    // column only has room for two.
    int bottom = bounds.size.h - (depth > 0 ? 15 : 0);
    for (int i = 0; i < EVAL_LINES_MAX && cursor && *cursor && y + 30 <= bottom; i++) {
        char *next = strchr(cursor, '|');
        if (next) *next++ = '\0';
        char *space = strrchr(cursor, ' ');
        const char *score = "";
        if (space) { *space = '\0'; score = space + 1; }

        graphics_context_set_text_color(ctx, (i == 0 && s_best_move_mode != BEST_MOVE_OFF)
            ? UI_COLOR(s_dark_mode ? GColorPictonBlue : BEST_MOVE_COLOR, theme_fg_color()) : theme_fg_color());
        y += draw_fitted_text(ctx, cursor, y, bounds.size.w, true);
        graphics_context_set_text_color(ctx, dim);
        y += draw_fitted_text(ctx, score, y, bounds.size.w, false) + 6;
        cursor = next;
    }

    if (depth > 0) {
        char depth_buf[12];
        snprintf(depth_buf, sizeof(depth_buf), "d%d", depth);
        graphics_context_set_text_color(ctx, dim);
        draw_fitted_text(ctx, depth_buf, bounds.size.h - 15, bounds.size.w, false);
    }
}

// The current time at the foot of the analysis view's right-hand column,
// under the engine lines (shown whether or not evals are on).
static void analysis_time_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_text_color(ctx, theme_fg_color());
    draw_fitted_text(ctx, s_time_text, 0, bounds.size.w, true);
}

// Eases s_eval_display toward s_eval_white a quarter of the remaining
// distance per frame, so each new eval slides the bar rather than jumping.
static void eval_anim_timer_callback(void *data) {
    s_eval_anim_timer = NULL;
    int diff = s_eval_white - s_eval_display;
    if (diff >= -3 && diff <= 3) {
        s_eval_display = s_eval_white;
    } else {
        s_eval_display += diff / 4;
        s_eval_anim_timer = app_timer_register(EVAL_ANIM_INTERVAL_MS, eval_anim_timer_callback, NULL);
    }
    if (s_eval_bar_layer) layer_mark_dirty(s_eval_bar_layer);
}

static void set_live_eval(int value, const char *text, const char *best_move,
                          const char *lines, int depth) {
    if (value < -1 || value > 1000) value = -1;
    s_eval_white = value;
    strncpy(s_eval_text, (value >= 0 && text) ? text : "", sizeof(s_eval_text) - 1);
    s_eval_text[sizeof(s_eval_text) - 1] = '\0';
    strncpy(s_best_move, (value >= 0 && best_move) ? best_move : "", sizeof(s_best_move) - 1);
    s_best_move[sizeof(s_best_move) - 1] = '\0';
    strncpy(s_eval_lines, (value >= 0 && lines) ? lines : "", sizeof(s_eval_lines) - 1);
    s_eval_lines[sizeof(s_eval_lines) - 1] = '\0';
    s_eval_depth = (value >= 0) ? depth : 0;
    if (s_eval_lines_layer) layer_mark_dirty(s_eval_lines_layer);
    if (s_board_layer) layer_mark_dirty(s_board_layer); // best-move arrow
    if (value < 0) {
        s_eval_display = -1;
    } else if (s_eval_display < 0) {
        s_eval_display = 500; // first eval of a game slides out from the middle
    }
    if (s_live_position_in_history && s_move_history_count > 0) {
        MoveHistoryEntry *latest = &s_move_history[s_move_history_count - 1];
        latest->eval_white = (int16_t)value;
        strncpy(latest->eval_text, s_eval_text, sizeof(latest->eval_text));
        strncpy(latest->best_move, s_best_move, sizeof(latest->best_move));
        strncpy(latest->eval_lines, s_eval_lines, sizeof(latest->eval_lines));
    }
    if (!s_eval_anim_timer) {
        s_eval_anim_timer = app_timer_register(EVAL_ANIM_INTERVAL_MS, eval_anim_timer_callback, NULL);
    }
}

// --- Settings (shared by the watch Settings menu and the phone) --------
//
// The watch is the source of truth for every setting it can edit itself:
// each setter persists immediately, and the phone only keeps a mirror for
// its config page - refreshed from send_settings_to_phone() whenever the
// watch changes something, and on startup (MESSAGE_KEY_SyncSettings).

static const char *const s_eval_engine_names[NUM_EVAL_ENGINES] = {
    "On phone", "chess-api.com", "stockfish.online"
};

static void send_settings_to_phone(void) {
    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
    dict_write_uint8(iter, MESSAGE_KEY_DarkMode, s_dark_mode ? 1 : 0);
    dict_write_int32(iter, MESSAGE_KEY_BoardTheme, s_current_theme_index);
    dict_write_int32(iter, MESSAGE_KEY_BoardSize, (int32_t)s_current_board_size);
    dict_write_uint8(iter, MESSAGE_KEY_WristFlickEnabled, s_wrist_flick_enabled ? 1 : 0);
    dict_write_int32(iter, MESSAGE_KEY_PieceSet, s_current_piece_set);
    dict_write_int32(iter, MESSAGE_KEY_EvalBarFlags, (int32_t)s_eval_flags);
    dict_write_int32(iter, MESSAGE_KEY_EvalEngine, (int32_t)s_eval_engine);
    dict_write_int32(iter, MESSAGE_KEY_ShowBestMove, (int32_t)s_best_move_mode);
    dict_write_int32(iter, MESSAGE_KEY_Backlight, (int32_t)s_backlight_level);
    app_message_outbox_send();
}

static void set_dark_mode(bool dark) {
    s_dark_mode = dark;
    schedule_settings_save();
    apply_ui_theme();
}

static void set_board_theme(int index) {
    if (index < 0 || index >= (int)NUM_THEMES) index = 0;
    s_current_theme_index = index;
    schedule_settings_save();
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void set_board_size(BoardSize size) {
    if (size != BOARD_SIZE_BIG && size != BOARD_SIZE_BIGGEST) size = BOARD_SIZE_BIG;
    if (size != s_current_board_size) {
        s_current_board_size = size;
        schedule_settings_save();
        load_piece_bitmaps_for_current_size();
    }
    update_board_layout();
}

static const char *const s_best_move_mode_names[NUM_BEST_MOVE_MODES] = {
    "Off", "On", "Analysis View Only"
};

static void apply_backlight(void) {
    if (s_backlight_level != BACKLIGHT_OFF) {
        light_set_color_rgb888(s_backlight_rgb[s_backlight_level]);
        light_enable(true);
    } else {
        light_enable(false);
        light_set_system_color();
    }
}

static void set_backlight_level(int level) {
    if (level < 0 || level >= NUM_BACKLIGHT_LEVELS) level = BACKLIGHT_OFF;
    s_backlight_level = (BacklightLevel)level;
    schedule_settings_save();
    apply_backlight();
}

static void app_focus_handler(bool in_focus) {
    if (in_focus && s_backlight_level != BACKLIGHT_OFF) apply_backlight();
}

static void set_best_move_mode(int mode) {
    if (mode < 0 || mode >= NUM_BEST_MOVE_MODES) mode = BEST_MOVE_ON;
    s_best_move_mode = (BestMoveMode)mode;
    schedule_settings_save();
    if (s_board_layer) layer_mark_dirty(s_board_layer);
    if (s_eval_lines_layer) layer_mark_dirty(s_eval_lines_layer);
}

static void set_eval_flags(int flags) {
    if (flags < 0 || flags > EVAL_FLAG_ALL) flags = DEFAULT_EVAL_FLAGS;
    s_eval_flags = flags;
    schedule_settings_save();
    refresh_everything_view_chrome();
}

static void set_eval_engine(int engine) {
    if (engine < 0 || engine >= NUM_EVAL_ENGINES) engine = EVAL_ENGINE_PHONE;
    s_eval_engine = (EvalEngine)engine;
    schedule_settings_save();
}

static void set_piece_set(int index) {
    if (index < 0 || index >= NUM_PIECE_SETS) index = 0;
    if (index == s_current_piece_set && s_piece_sheet) return;
    s_current_piece_set = index;
    schedule_settings_save();
    load_piece_bitmaps_for_current_size();
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void set_qr_shown(bool show); // see "Game link QR code"

static void in_recv_handler(DictionaryIterator *iter, void *context) {
    Tuple *board_tuple = dict_find(iter, MESSAGE_KEY_BoardFEN);
    Tuple *status_tuple = dict_find(iter, MESSAGE_KEY_StatusText);
    Tuple *theme_tuple = dict_find(iter, MESSAGE_KEY_BoardTheme);
    Tuple *size_tuple = dict_find(iter, MESSAGE_KEY_BoardSize);

    Tuple *wtitle_tuple = dict_find(iter, MESSAGE_KEY_WhiteTitle);
    Tuple *wname_tuple = dict_find(iter, MESSAGE_KEY_WhiteName);
    Tuple *welo_tuple = dict_find(iter, MESSAGE_KEY_WhiteRating);
    Tuple *wscore_tuple = dict_find(iter, MESSAGE_KEY_WhiteScore);
    Tuple *wclocksecs_tuple = dict_find(iter, MESSAGE_KEY_WhiteClockSecs);
    Tuple *wpatron_tuple = dict_find(iter, MESSAGE_KEY_WhitePatron);
    Tuple *btitle_tuple = dict_find(iter, MESSAGE_KEY_BlackTitle);
    Tuple *bname_tuple = dict_find(iter, MESSAGE_KEY_BlackName);
    Tuple *belo_tuple = dict_find(iter, MESSAGE_KEY_BlackRating);
    Tuple *bscore_tuple = dict_find(iter, MESSAGE_KEY_BlackScore);
    Tuple *bclocksecs_tuple = dict_find(iter, MESSAGE_KEY_BlackClockSecs);
    Tuple *bpatron_tuple = dict_find(iter, MESSAGE_KEY_BlackPatron);
    Tuple *active_tuple = dict_find(iter, MESSAGE_KEY_ActiveColor);
    Tuple *broadcast_active_tuple = dict_find(iter, MESSAGE_KEY_BroadcastActive);
    Tuple *streamer_active_tuple = dict_find(iter, MESSAGE_KEY_StreamerActive);

    Tuple *stream_alive_tuple = dict_find(iter, MESSAGE_KEY_StreamAlive);
    Tuple *last_move_tuple = dict_find(iter, MESSAGE_KEY_LastMove);
    Tuple *wristflick_tuple = dict_find(iter, MESSAGE_KEY_WristFlickEnabled);
    Tuple *inactivity_tuple = dict_find(iter, MESSAGE_KEY_InactivityTimeoutMin);

    if (board_tuple) {
        const char *incoming = board_tuple->value->cstring;
        if (strlen(incoming) == 64) {
            stop_loading();
            if (memcmp(s_board, incoming, 64) != 0) {
                // The engine's suggestions were for the old position - drop
                // them until the phone's eval for this one arrives.
                s_best_move[0] = '\0';
                s_eval_lines[0] = '\0';
                s_eval_depth = 0;
                if (s_eval_lines_layer) layer_mark_dirty(s_eval_lines_layer);
            }
            memcpy(s_board, incoming, 64);
            s_board[64] = '\0';
            if (!s_review_mode) layer_mark_dirty(s_board_layer);
        }
    }

    if (status_tuple) {
        strncpy(s_status, status_tuple->value->cstring, sizeof(s_status) - 1);
        s_status[sizeof(s_status) - 1] = '\0';
        utf8_trim_partial(s_status);
        if (!s_review_mode) update_status_text();
    }

    if (theme_tuple) {
        set_board_theme(theme_tuple->value->int32);
    }

    if (size_tuple) {
        set_board_size((BoardSize)size_tuple->value->int32);
    }

    Tuple *piece_set_tuple = dict_find(iter, MESSAGE_KEY_PieceSet);
    if (piece_set_tuple) {
        set_piece_set(piece_set_tuple->value->int32);
    }

    bool white_row_changed = false;
    bool black_row_changed = false;

    if (wtitle_tuple) { strncpy(s_white_title, wtitle_tuple->value->cstring, sizeof(s_white_title) - 1); s_white_title[sizeof(s_white_title) - 1] = '\0'; utf8_trim_partial(s_white_title); text_layer_set_text(s_white_title_layer, s_white_title); white_row_changed = true; }
    if (wname_tuple) { strncpy(s_white_name, wname_tuple->value->cstring, sizeof(s_white_name) - 1); s_white_name[sizeof(s_white_name) - 1] = '\0'; utf8_trim_partial(s_white_name); text_layer_set_text(s_white_name_layer, s_white_name); white_row_changed = true; }
    if (welo_tuple) { strncpy(s_white_rating, welo_tuple->value->cstring, sizeof(s_white_rating) - 1); s_white_rating[sizeof(s_white_rating) - 1] = '\0'; utf8_trim_partial(s_white_rating); text_layer_set_text(s_white_elo_layer, s_white_rating); white_row_changed = true; }
    if (wscore_tuple) { strncpy(s_white_score, wscore_tuple->value->cstring, sizeof(s_white_score) - 1); s_white_score[sizeof(s_white_score) - 1] = '\0'; utf8_trim_partial(s_white_score); white_row_changed = true; }
    if (wpatron_tuple) { s_white_patron = (wpatron_tuple->value->int32 != 0); white_row_changed = true; }

    if (btitle_tuple) { strncpy(s_black_title, btitle_tuple->value->cstring, sizeof(s_black_title) - 1); s_black_title[sizeof(s_black_title) - 1] = '\0'; utf8_trim_partial(s_black_title); text_layer_set_text(s_black_title_layer, s_black_title); black_row_changed = true; }
    if (bname_tuple) { strncpy(s_black_name, bname_tuple->value->cstring, sizeof(s_black_name) - 1); s_black_name[sizeof(s_black_name) - 1] = '\0'; utf8_trim_partial(s_black_name); text_layer_set_text(s_black_name_layer, s_black_name); black_row_changed = true; }
    if (belo_tuple) { strncpy(s_black_rating, belo_tuple->value->cstring, sizeof(s_black_rating) - 1); s_black_rating[sizeof(s_black_rating) - 1] = '\0'; utf8_trim_partial(s_black_rating); text_layer_set_text(s_black_elo_layer, s_black_rating); black_row_changed = true; }
    if (bscore_tuple) { strncpy(s_black_score, bscore_tuple->value->cstring, sizeof(s_black_score) - 1); s_black_score[sizeof(s_black_score) - 1] = '\0'; utf8_trim_partial(s_black_score); black_row_changed = true; }
    if (bpatron_tuple) { s_black_patron = (bpatron_tuple->value->int32 != 0); black_row_changed = true; }

    // apply_player_row_positions repositions title/name/wing/elo/clock/score
    // together (and respects the current board-flip state), so route ANY
    // row change - name, rating, or score - through it rather than
    // repositioning pieces individually.
    if (white_row_changed || black_row_changed) {
        apply_player_row_positions();
    }

    if (broadcast_active_tuple) {
        s_watching_broadcast = (broadcast_active_tuple->value->int32 != 0);
        refresh_everything_view_chrome(); // eval bar may be broadcast-only
    }
    if (streamer_active_tuple) {
        s_watching_streamer = (streamer_active_tuple->value->int32 != 0);
        s_watching_player = (streamer_active_tuple->value->int32 == 2);
        refresh_everything_view_chrome();
    }

    Tuple *loading_tuple = dict_find(iter, MESSAGE_KEY_Loading);
    if (loading_tuple) {
        if (loading_tuple->value->int32 != 0) start_loading();
        else stop_loading();
    }

    bool clock_state_changed = false;
    if (wclocksecs_tuple) { s_white_clock_secs = wclocksecs_tuple->value->int32; clock_state_changed = true; }
    if (bclocksecs_tuple) { s_black_clock_secs = bclocksecs_tuple->value->int32; clock_state_changed = true; }
    if (active_tuple) {
        const char *ac = active_tuple->value->cstring;
        s_active_color = (ac && ac[0]) ? ac[0] : 0;
        clock_state_changed = true;
    }
    if (clock_state_changed && !s_review_mode) {
        update_clock_layers();
        restart_clock_tick();
    }

    if (last_move_tuple) {
        strncpy(s_last_move, last_move_tuple->value->cstring, sizeof(s_last_move) - 1);
        s_last_move[sizeof(s_last_move) - 1] = '\0';
        if (!s_review_mode) layer_mark_dirty(s_board_layer);
    }


    if (wristflick_tuple) {
        set_wrist_flick_enabled(wristflick_tuple->value->int32 != 0);
    }

    if (inactivity_tuple) {
        int mins = inactivity_tuple->value->int32;
        if (mins < 0) mins = 0;
        s_inactivity_timeout_min = (uint32_t)mins;
        reset_inactivity_timer();
    }

    if (stream_alive_tuple) {
        if (s_stream_check_timer) {
            app_timer_cancel(s_stream_check_timer);
            s_stream_check_timer = NULL;
        }
        s_awaiting_stream_check = false;
        if (stream_alive_tuple->value->int32 == 0) {
            snprintf(s_status, sizeof(s_status), "TV feed lost, retrying...");
            if (!s_review_mode) update_status_text();
            start_loading();
        }
    }

    Tuple *selected_tuple = dict_find(iter, MESSAGE_KEY_SelectedChannel);
    if (selected_tuple) {
        int idx = channel_key_to_index(selected_tuple->value->cstring);
        if (idx >= 0) {
            s_current_channel_index = idx;
        }
    }

    Tuple *check_tuple = dict_find(iter, MESSAGE_KEY_CheckSquare);
    if (check_tuple) {
        s_check_square = check_tuple->value->int32;
        if (!s_review_mode) layer_mark_dirty(s_board_layer);
    }

    Tuple *qr_tuple = dict_find(iter, MESSAGE_KEY_GameQr);
    if (qr_tuple && qr_tuple->length >= 1) {
        const uint8_t *qr_data = (const uint8_t *)qr_tuple->value;
        uint8_t size = qr_data[0];
        int needed = 1 + (size * size + 7) / 8;
        if (size > 0 && size <= QR_MAX_SIZE && qr_tuple->length >= needed) {
            s_qr_size = size;
            memcpy(s_qr_bits, qr_data + 1, needed - 1);
        } else {
            s_qr_size = 0;
            if (s_qr_shown) set_qr_shown(false);
        }
        if (s_board_layer) layer_mark_dirty(s_board_layer);
    }

    Tuple *result_tuple = dict_find(iter, MESSAGE_KEY_GameResult);
    if (result_tuple) {
        set_game_result(result_tuple->value->cstring);
    }

    Tuple *wflag_tuple = dict_find(iter, MESSAGE_KEY_WhiteFlagged);
    Tuple *bflag_tuple = dict_find(iter, MESSAGE_KEY_BlackFlagged);

    if (wflag_tuple && !s_review_mode) {
        s_white_flagged = (wflag_tuple->value->int32 != 0);
        text_layer_set_text_color(s_white_clock_layer, s_white_flagged ? FLAGGED_COLOR : theme_fg_color());
    }
    if (bflag_tuple && !s_review_mode) {
        s_black_flagged = (bflag_tuple->value->int32 != 0);
        text_layer_set_text_color(s_black_clock_layer, s_black_flagged ? FLAGGED_COLOR : theme_fg_color());
    }

    Tuple *dark_mode_tuple = dict_find(iter, MESSAGE_KEY_DarkMode);
    if (dark_mode_tuple) {
        set_dark_mode(dark_mode_tuple->value->int32 != 0);
    }

    // The phone asks for these on startup instead of pushing its own
    // copies, since the watch's Settings menu may have changed them since.
    if (dict_find(iter, MESSAGE_KEY_SyncSettings)) {
        send_settings_to_phone();
    }

    // Broadcast list entries arrive one MenuIndex at a time (see
    // fetchBroadcastList in index.js) so index.js can stream results in as
    // they're parsed rather than building one giant message; the final
    // MESSAGE_KEY_BroadcastListDone message carries the authoritative
    // count so a dropped item doesn't leave a stale trailing entry.
    Tuple *bidx_tuple = dict_find(iter, MESSAGE_KEY_BroadcastIndex);
    if (bidx_tuple) {
        int idx = bidx_tuple->value->int32;
        Tuple *bid_tuple = dict_find(iter, MESSAGE_KEY_BroadcastId);
        Tuple *bname_tuple = dict_find(iter, MESSAGE_KEY_BroadcastName);
        Tuple *bsub_tuple = dict_find(iter, MESSAGE_KEY_BroadcastSubtitle);
        if (idx >= 0 && idx < MAX_BROADCASTS && bid_tuple && bname_tuple) {
            BroadcastListEntry *e = &s_broadcast_list[idx];
            strncpy(e->id, bid_tuple->value->cstring, sizeof(e->id) - 1);
            e->id[sizeof(e->id) - 1] = '\0';
            strncpy(e->name, bname_tuple->value->cstring, sizeof(e->name) - 1);
            e->name[sizeof(e->name) - 1] = '\0';
            utf8_trim_partial(e->name);
            strncpy(e->subtitle, bsub_tuple ? bsub_tuple->value->cstring : "", sizeof(e->subtitle) - 1);
            e->subtitle[sizeof(e->subtitle) - 1] = '\0';
            utf8_trim_partial(e->subtitle);
            if (idx + 1 > s_broadcast_list_count) s_broadcast_list_count = idx + 1;
            if (s_broadcast_menu_layer) {
                menu_layer_reload_data(s_broadcast_menu_layer);
                restart_broadcast_row_marquee();
            }
        }
    }

    Tuple *bdone_tuple = dict_find(iter, MESSAGE_KEY_BroadcastListDone);
    if (bdone_tuple) {
        Tuple *bcount_tuple = dict_find(iter, MESSAGE_KEY_BroadcastCount);
        if (bcount_tuple) {
            int count = bcount_tuple->value->int32;
            if (count < 0) count = 0;
            if (count > MAX_BROADCASTS) count = MAX_BROADCASTS;
            s_broadcast_list_count = count;
        }
        s_broadcast_list_loading = false;
        if (s_broadcast_menu_layer) {
            menu_layer_reload_data(s_broadcast_menu_layer);
            restart_broadcast_row_marquee();
        }
    }

    // Streamer list entries - same streamed-in-one-at-a-time pattern as
    // the broadcast list above (see fetchStreamerList in index.js).
    Tuple *sidx_tuple = dict_find(iter, MESSAGE_KEY_StreamerIndex);
    if (sidx_tuple) {
        int idx = sidx_tuple->value->int32;
        Tuple *sname_tuple = dict_find(iter, MESSAGE_KEY_StreamerName);
        if (idx >= 0 && idx < MAX_STREAMERS && sname_tuple) {
            StreamerListEntry *e = &s_streamer_list[idx];
            strncpy(e->name, sname_tuple->value->cstring, sizeof(e->name) - 1);
            e->name[sizeof(e->name) - 1] = '\0';
            if (idx + 1 > s_streamer_list_count) s_streamer_list_count = idx + 1;
            if (s_streamer_menu_layer) menu_layer_reload_data(s_streamer_menu_layer);
        }
    }

    Tuple *sdone_tuple = dict_find(iter, MESSAGE_KEY_StreamerListDone);
    if (sdone_tuple) {
        Tuple *scount_tuple = dict_find(iter, MESSAGE_KEY_StreamerCount);
        if (scount_tuple) {
            int count = scount_tuple->value->int32;
            if (count < 0) count = 0;
            if (count > MAX_STREAMERS) count = MAX_STREAMERS;
            s_streamer_list_count = count;
        }
        s_streamer_list_loading = false;
        if (s_streamer_menu_layer) menu_layer_reload_data(s_streamer_menu_layer);
    }

    // Live-game entries for the selected round, same streamed-in pattern.
    Tuple *gidx_tuple = dict_find(iter, MESSAGE_KEY_GameIndex);
    if (gidx_tuple) {
        Tuple *gwhite_tuple = dict_find(iter, MESSAGE_KEY_GameWhite);
        Tuple *gblack_tuple = dict_find(iter, MESSAGE_KEY_GameBlack);
        if (s_broadcast_games_count < MAX_BROADCAST_GAMES && gwhite_tuple && gblack_tuple) {
            BroadcastGameEntry *e = &s_broadcast_games[s_broadcast_games_count];
            e->pgn_index = gidx_tuple->value->int32;
            strncpy(e->white, gwhite_tuple->value->cstring, sizeof(e->white) - 1);
            e->white[sizeof(e->white) - 1] = '\0';
            utf8_trim_partial(e->white);
            strncpy(e->black, gblack_tuple->value->cstring, sizeof(e->black) - 1);
            e->black[sizeof(e->black) - 1] = '\0';
            utf8_trim_partial(e->black);
            s_broadcast_games_count++;
            if (s_game_menu_layer) menu_layer_reload_data(s_game_menu_layer);
        }
    }

    Tuple *gdone_tuple = dict_find(iter, MESSAGE_KEY_GameListDone);
    if (gdone_tuple) {
        s_broadcast_games_loading = false;
        if (s_game_menu_layer) menu_layer_reload_data(s_game_menu_layer);
    }

    Tuple *san_tuple = dict_find(iter, MESSAGE_KEY_LastMoveSAN);
    if (san_tuple && board_tuple) {
        // The mover is whichever side ISN'T "to move next" - s_active_color
        // was just updated above (from active_tuple, if present this
        // message) to reflect that.
        int mover_clock_secs = -1;
        if (s_active_color == 'w') mover_clock_secs = s_black_clock_secs;
        else if (s_active_color == 'b') mover_clock_secs = s_white_clock_secs;

        push_move_history(s_board, san_tuple->value->cstring, s_last_move,
            mover_clock_secs, s_check_square);
        s_live_position_in_history = true;
    } else if (board_tuple) {
        s_live_position_in_history = false;
    }

    // After the board/history handling above: the phone always sends a
    // position's eval after the position itself.
    Tuple *eval_tuple = dict_find(iter, MESSAGE_KEY_EvalWhite);
    if (eval_tuple) {
        Tuple *eval_text_tuple = dict_find(iter, MESSAGE_KEY_EvalText);
        Tuple *best_move_tuple = dict_find(iter, MESSAGE_KEY_BestMove);
        Tuple *eval_lines_tuple = dict_find(iter, MESSAGE_KEY_EvalLines);
        Tuple *eval_depth_tuple = dict_find(iter, MESSAGE_KEY_EvalDepth);
        set_live_eval(eval_tuple->value->int32,
            eval_text_tuple ? eval_text_tuple->value->cstring : "",
            best_move_tuple ? best_move_tuple->value->cstring : "",
            eval_lines_tuple ? eval_lines_tuple->value->cstring : "",
            eval_depth_tuple ? eval_depth_tuple->value->int32 : 0);
    }
    // After EvalWhite above - eval messages carry EvalBusy: 0 too.
    Tuple *eval_busy_tuple = dict_find(iter, MESSAGE_KEY_EvalBusy);
    if (eval_busy_tuple) {
        s_eval_busy = (eval_busy_tuple->value->int32 != 0);
        if (s_eval_bar_layer) layer_mark_dirty(s_eval_bar_layer);
        if (s_eval_lines_layer) layer_mark_dirty(s_eval_lines_layer);
    }
    Tuple *backlight_tuple = dict_find(iter, MESSAGE_KEY_Backlight);
    if (backlight_tuple) {
        set_backlight_level(backlight_tuple->value->int32);
    }
    Tuple *show_best_move_tuple = dict_find(iter, MESSAGE_KEY_ShowBestMove);
    if (show_best_move_tuple) {
        set_best_move_mode(show_best_move_tuple->value->int32);
    }
    Tuple *eval_flags_tuple = dict_find(iter, MESSAGE_KEY_EvalBarFlags);
    if (eval_flags_tuple) {
        set_eval_flags(eval_flags_tuple->value->int32);
    }
    Tuple *eval_engine_tuple = dict_find(iter, MESSAGE_KEY_EvalEngine);
    if (eval_engine_tuple) {
        set_eval_engine(eval_engine_tuple->value->int32);
    }

    reset_stale_timer();
}

static void in_dropped_handler(AppMessageResult reason, void *context) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage dropped, reason: %d", (int)reason);
}

// Plain TV channel list - reached only via the root chooser now (see
// root_menu_select_callback / perform_up_step), not via an inline row of
// its own.
static uint16_t menu_get_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return NUM_CHANNELS;
}

static void menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    menu_cell_basic_draw(ctx, cell_layer, s_channels[cell_index->row].label, NULL, NULL);
}

static int channel_key_to_index(const char *key) {
    for (int i = 0; i < NUM_CHANNELS; i++) {
        if (strcmp(s_channels[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

// Picking a channel should drop all the way back to the board, skipping
// both this window AND the root chooser beneath it - so remove the
// chooser from the stack first (a no-op if it isn't there, e.g. when this
// window was reached via the up-arrow skip-path in perform_up_step, which
// pushes the chooser hidden underneath rather than never pushing it).
static void menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();

    const char *key = s_channels[cell_index->row].key;
    const char *label = s_channels[cell_index->row].label;

    s_current_channel_index = cell_index->row;

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_cstring(iter, MESSAGE_KEY_SelectedChannel, key);
        app_message_outbox_send();
    }

    snprintf(s_status, sizeof(s_status), "%s \u2022 switching...", label);
    update_status_text();
    start_loading();

    window_stack_remove(s_root_window, false);
    window_stack_pop(true);
}

// --- Root chooser window ("Lichess TV" / "Live Broadcasts" / "Streamers") -

typedef enum {
    ROOT_ROW_TV,
    ROOT_ROW_BROADCASTS,
    ROOT_ROW_STREAMERS,
#if defined(PBL_MICROPHONE)
    ROOT_ROW_LOOKUP_PLAYER,
#endif
    ROOT_ROW_SETTINGS,
    ROOT_ROW_COUNT
} RootRow;

static uint16_t root_menu_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return ROOT_ROW_COUNT;
}

static void root_menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    const char *label = "Settings";
    if (cell_index->row == ROOT_ROW_TV) label = "Lichess TV";
    else if (cell_index->row == ROOT_ROW_BROADCASTS) label = "Live Broadcasts";
    else if (cell_index->row == ROOT_ROW_STREAMERS) label = "Streamers";
#if defined(PBL_MICROPHONE)
    else if (cell_index->row == ROOT_ROW_LOOKUP_PLAYER) label = "Lookup player";
#endif
    menu_cell_basic_draw(ctx, cell_layer, label, NULL, NULL);
}

static void root_menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    if (cell_index->row == ROOT_ROW_TV) {
        s_root_choice = ROOT_CHOICE_TV;
        window_stack_push(s_channel_window, true);
    } else if (cell_index->row == ROOT_ROW_BROADCASTS) {
        s_root_choice = ROOT_CHOICE_BROADCAST;
        open_broadcast_list();
    } else if (cell_index->row == ROOT_ROW_STREAMERS) {
        s_root_choice = ROOT_CHOICE_STREAMER;
        open_streamer_list();
#if defined(PBL_MICROPHONE)
    } else if (cell_index->row == ROOT_ROW_LOOKUP_PLAYER) {
        // Not a root choice either: there's no list to reopen with UP.
        start_player_lookup();
#endif
    } else {
        // Not a "root choice" - UP should keep going straight to whichever
        // list the user last browsed, not to Settings.
        window_stack_push(s_settings_window, true);
    }
}

static void root_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    s_root_menu_layer = menu_layer_create(bounds);
    menu_layer_set_callbacks(s_root_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = root_menu_num_rows_callback,
        .draw_row = root_menu_draw_row_callback,
        .select_click = root_menu_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_root_menu_layer, window);
    style_menu_layer(s_root_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_root_menu_layer));
}

static void root_window_unload(Window *window) {
    menu_layer_destroy(s_root_menu_layer);
    s_root_menu_layer = NULL;
}

// --- Piece set / board theme picker -------------------------------------
//
// One list window shared by both pickers, with a preview strip - six board
// squares in the board theme with a few pieces on them - so you can see a
// set/theme before choosing it. For the piece-set picker that's the
// highlighted set (loaded on demand into s_preview_sheet, one set at a
// time) on the current board theme; for the board-theme picker it's the
// current pieces on the highlighted theme.
//
// Round: the highlighted row grows to hold the strip (round menus
// re-measure row heights as the selection moves). Rect: menus there don't
// re-measure, and forcing it with menu_layer_reload_data() from
// selection_changed crashes the app, so the strip instead sits in its own
// layer pinned under the list.

typedef enum {
    PICKER_PIECE_SET = 0,
    PICKER_BOARD_THEME
} PickerMode;

#define PICKER_ROW_HEIGHT           44
#define PICKER_SELECTED_ROW_HEIGHT  62
#define PICKER_PREVIEW_SQUARE       24
#define PICKER_PREVIEW_COUNT        6
#define PICKER_PREVIEW_STRIP_HEIGHT (PICKER_PREVIEW_SQUARE + 8)

static PickerMode s_picker_mode = PICKER_PIECE_SET;
static GBitmap   *s_preview_sheet;
static GBitmap   *s_preview_pieces[NUM_PIECE_TYPES];
static int        s_preview_set = -1;
#if defined(PBL_RECT)
static Layer     *s_picker_preview_layer;
#endif

// White king/queen/knight, black king/queen/knight (piece_char_to_index).
static const int s_preview_piece_indices[PICKER_PREVIEW_COUNT] = { 0, 1, 4, 6, 7, 10 };

static uint16_t picker_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return (uint16_t)((s_picker_mode == PICKER_PIECE_SET) ? picker_piece_set_count() : (int)NUM_THEMES);
}

// Draws the strip for list row `row`, centered horizontally, with its
// squares' top edge at y.
static void picker_draw_preview(GContext *ctx, int width, int y, int row) {
    GBitmap **pieces = s_piece_bitmaps;
    BoardTheme theme = s_themes[s_current_theme_index];

    if (s_picker_mode == PICKER_PIECE_SET) {
        // Only one row's preview is ever drawn, so loading here (rather
        // than tracking selection changes) keeps exactly one preview set
        // in memory at a time.
        if (s_preview_set != row) {
            load_piece_sheet(piece_sheet_resource_id(picker_row_to_piece_set(row)), &s_preview_sheet, s_preview_pieces);
            s_preview_set = row;
        }
        pieces = s_preview_pieces;
    } else {
        theme = s_themes[row];
    }

    int sq = PICKER_PREVIEW_SQUARE;
    int x0 = (width - sq * PICKER_PREVIEW_COUNT) / 2;

    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    for (int i = 0; i < PICKER_PREVIEW_COUNT; i++) {
        GRect square = GRect(x0 + i * sq, y, sq, sq);
        fill_board_square(ctx, square, (i % 2 == 0) ? SQUARE_LIGHT : SQUARE_DARK, &theme);

        GBitmap *piece = pieces[s_preview_piece_indices[i]];
        if (!piece) continue;
        GSize size = gbitmap_get_bounds(piece).size;
        graphics_draw_bitmap_in_rect(ctx, piece, GRect(square.origin.x + (sq - size.w) / 2,
            square.origin.y + (sq - size.h) / 2, size.w, size.h));
    }
}

static const char *picker_row_name(int row) {
    return (s_picker_mode == PICKER_PIECE_SET) ? s_piece_set_names[picker_row_to_piece_set(row)] : s_themes[row].name;
}

#if defined(PBL_ROUND)
static int16_t picker_cell_height_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    return menu_layer_is_index_selected(menu_layer, cell_index)
        ? PICKER_SELECTED_ROW_HEIGHT : PICKER_ROW_HEIGHT;
}

static void picker_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    const char *name = picker_row_name(cell_index->row);
    if (!menu_cell_layer_is_highlighted(cell_layer)) {
        menu_cell_basic_draw(ctx, cell_layer, name, NULL, NULL);
        return;
    }

    // The menu has already set the highlight text color on ctx.
    GRect bounds = layer_get_bounds(cell_layer);
    graphics_draw_text(ctx, name, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
        GRect(0, -4, bounds.size.w, 28), GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    picker_draw_preview(ctx, bounds.size.w, bounds.size.h - PICKER_PREVIEW_SQUARE - 6, cell_index->row);
}
#else
static void picker_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    menu_cell_basic_draw(ctx, cell_layer, picker_row_name(cell_index->row), NULL, NULL);
}

static void picker_preview_layer_update_proc(Layer *layer, GContext *ctx) {
    GRect bounds = layer_get_bounds(layer);
    graphics_context_set_fill_color(ctx, theme_bg_color());
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);
    if (!s_picker_menu_layer) return;
    MenuIndex sel = menu_layer_get_selected_index(s_picker_menu_layer);
    picker_draw_preview(ctx, bounds.size.w, (bounds.size.h - PICKER_PREVIEW_SQUARE) / 2, sel.row);
}

static void picker_selection_changed_callback(MenuLayer *menu_layer, MenuIndex new_index, MenuIndex old_index, void *data) {
    if (s_picker_preview_layer) layer_mark_dirty(s_picker_preview_layer);
}
#endif

static void picker_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    if (s_picker_mode == PICKER_PIECE_SET) {
        set_piece_set(picker_row_to_piece_set(cell_index->row));
    } else {
        set_board_theme(cell_index->row);
    }
    send_settings_to_phone();
    window_stack_pop(true);
}

static void picker_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);
    GRect menu_bounds = bounds;
#if defined(PBL_RECT)
    menu_bounds.size.h -= PICKER_PREVIEW_STRIP_HEIGHT;
#endif

    s_picker_menu_layer = menu_layer_create(menu_bounds);
    menu_layer_set_callbacks(s_picker_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = picker_num_rows_callback,
        .draw_row = picker_draw_row_callback,
        .select_click = picker_select_callback,
#if defined(PBL_ROUND)
        .get_cell_height = picker_cell_height_callback,
#else
        .selection_changed = picker_selection_changed_callback,
#endif
    });
    menu_layer_set_click_config_onto_window(s_picker_menu_layer, window);
    style_menu_layer(s_picker_menu_layer);
    int current = (s_picker_mode == PICKER_PIECE_SET)
        ? piece_set_to_picker_row(s_current_piece_set) : s_current_theme_index;
    menu_layer_set_selected_index(s_picker_menu_layer,
        (MenuIndex) { .row = current, .section = 0 }, MenuRowAlignCenter, false);
    layer_add_child(window_layer, menu_layer_get_layer(s_picker_menu_layer));

#if defined(PBL_RECT)
    s_picker_preview_layer = layer_create(GRect(0, menu_bounds.size.h, bounds.size.w, PICKER_PREVIEW_STRIP_HEIGHT));
    layer_set_update_proc(s_picker_preview_layer, picker_preview_layer_update_proc);
    layer_add_child(window_layer, s_picker_preview_layer);
#endif
}

static void picker_window_unload(Window *window) {
#if defined(PBL_RECT)
    layer_destroy(s_picker_preview_layer);
    s_picker_preview_layer = NULL;
#endif
    menu_layer_destroy(s_picker_menu_layer);
    s_picker_menu_layer = NULL;
    unload_piece_sheet(&s_preview_sheet, s_preview_pieces);
    s_preview_set = -1;
}

static void open_picker(PickerMode mode) {
    s_picker_mode = mode;
    window_stack_push(s_picker_window, true);
}

// --- Eval bar settings window --------------------------------------------
//
// Reached from the "Eval Bar" row of Settings: the global switch, one
// toggle per kind of game, and which engine the phone falls back on.

typedef enum {
    EVAL_ROW_ON = 0,
    EVAL_ROW_TV,
    EVAL_ROW_BROADCASTS,
    EVAL_ROW_STREAMERS,
    EVAL_ROW_ENGINE,
    NUM_EVAL_ROWS
} EvalSettingsRow;

// "Off", or which games it's on for, e.g. "Broadcasts, Streamers".
// Appends src to the string in buf (len bytes in all), cutting it short
// rather than overflowing. Menu rows build their subtitles with this
// instead of snprintf: a menu cell is drawn deep in the system's call
// stack, and newlib's snprintf needs enough stack on top of that to
// overflow the Pebble 2 Duo's (the app faulted opening Settings there).
static void append_str(char *buf, size_t len, const char *src) {
    size_t used = strlen(buf);
    if (used + 1 >= len) return;
    strncat(buf, src, len - used - 1);
}

static void eval_bar_summary(char *buf, size_t len) {
    buf[0] = '\0';
    if (!(s_eval_flags & EVAL_FLAG_ON)) {
        append_str(buf, len, "Off");
        return;
    }
    int kinds = s_eval_flags & (EVAL_FLAG_TV | EVAL_FLAG_BROADCASTS | EVAL_FLAG_STREAMERS);
    if (kinds == (EVAL_FLAG_TV | EVAL_FLAG_BROADCASTS | EVAL_FLAG_STREAMERS)) {
        append_str(buf, len, "All games");
        return;
    }
    if (kinds == 0) {
        append_str(buf, len, "No games selected");
        return;
    }
    if (kinds & EVAL_FLAG_TV) append_str(buf, len, "TV");
    if ((kinds & EVAL_FLAG_TV) && (kinds & ~EVAL_FLAG_TV)) append_str(buf, len, ", ");
    if (kinds & EVAL_FLAG_BROADCASTS) append_str(buf, len, "Broadcasts");
    if ((kinds & EVAL_FLAG_BROADCASTS) && (kinds & EVAL_FLAG_STREAMERS)) append_str(buf, len, ", ");
    if (kinds & EVAL_FLAG_STREAMERS) append_str(buf, len, "Streamers");
}

static int eval_row_flag(EvalSettingsRow row) {
    switch (row) {
        case EVAL_ROW_ON:         return EVAL_FLAG_ON;
        case EVAL_ROW_TV:         return EVAL_FLAG_TV;
        case EVAL_ROW_BROADCASTS: return EVAL_FLAG_BROADCASTS;
        case EVAL_ROW_STREAMERS:  return EVAL_FLAG_STREAMERS;
        default:                  return 0;
    }
}

static uint16_t eval_settings_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return NUM_EVAL_ROWS;
}

static void eval_settings_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    static const char *const labels[NUM_EVAL_ROWS] = {
        "Eval Bar", "Lichess TV", "Broadcasts", "Streamers", "Engine"
    };
    EvalSettingsRow row = (EvalSettingsRow)cell_index->row;
    const char *value;
    if (row == EVAL_ROW_ENGINE) {
        value = s_eval_engine_names[s_eval_engine];
    } else if (row != EVAL_ROW_ON && !(s_eval_flags & EVAL_FLAG_ON)) {
        // Per-game toggles keep their own value but don't apply while the
        // whole bar is off - say so rather than showing a misleading "On".
        value = (s_eval_flags & eval_row_flag(row)) ? "On (bar off)" : "Off";
    } else {
        value = (s_eval_flags & eval_row_flag(row)) ? "On" : "Off";
    }
    menu_cell_basic_draw(ctx, cell_layer, labels[row], value, NULL);
}

static void eval_settings_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    EvalSettingsRow row = (EvalSettingsRow)cell_index->row;
    if (row == EVAL_ROW_ENGINE) {
        set_eval_engine((s_eval_engine + 1) % NUM_EVAL_ENGINES);
    } else {
        set_eval_flags(s_eval_flags ^ eval_row_flag(row));
    }
    send_settings_to_phone();
    menu_layer_reload_data(menu_layer);
}

static void eval_settings_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    s_eval_settings_menu_layer = menu_layer_create(layer_get_bounds(window_layer));
    menu_layer_set_callbacks(s_eval_settings_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = eval_settings_num_rows_callback,
        .draw_row = eval_settings_draw_row_callback,
        .select_click = eval_settings_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_eval_settings_menu_layer, window);
    style_menu_layer(s_eval_settings_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_eval_settings_menu_layer));
}

static void eval_settings_window_unload(Window *window) {
    menu_layer_destroy(s_eval_settings_menu_layer);
    s_eval_settings_menu_layer = NULL;
}

// --- Appearance window ----------------------------------------------------

typedef enum {
    APPEARANCE_ROW_THEME = 0,
    APPEARANCE_ROW_STATUS_BAR,
    APPEARANCE_ROW_ANIMATE_FLIP,
    APPEARANCE_ROW_PIECE_SET,
#if defined(PBL_COLOR)
    // Board themes are colors - nothing to pick between in black & white.
    APPEARANCE_ROW_BOARD_THEME,
#endif
#if defined(PBL_RECT) && !defined(DUO)
    // No board size choice on round screens - see "Round (gabbro) layout" -
    // or on the Duo, whose one board already fills the width.
    APPEARANCE_ROW_BOARD_SIZE,
#endif
    NUM_APPEARANCE_ROWS
} AppearanceRow;

static uint16_t appearance_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return NUM_APPEARANCE_ROWS;
}

static void appearance_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    const char *label = "";
    const char *value = "";
    switch ((AppearanceRow)cell_index->row) {
        case APPEARANCE_ROW_THEME:
            label = "Theme";
            value = s_dark_mode ? "Dark" : "Light";
            break;
        case APPEARANCE_ROW_STATUS_BAR:
            label = "Status Bar";
            value = s_simple_status ? "Simple (name + time)" : "Detailed";
            break;
        case APPEARANCE_ROW_ANIMATE_FLIP:
            label = "Animate Flip";
            value = s_animate_flip ? "On" : "Off";
            break;
        case APPEARANCE_ROW_PIECE_SET:
            label = "Piece Set";
            // The set actually shown (the Duo falls back to cburnett).
            value = s_piece_set_names[picker_row_to_piece_set(piece_set_to_picker_row(s_current_piece_set))];
            break;
#if defined(PBL_COLOR)
        case APPEARANCE_ROW_BOARD_THEME:
            label = "Board Theme";
            value = s_themes[s_current_theme_index].name;
            break;
#endif
#if defined(PBL_RECT) && !defined(DUO)
        case APPEARANCE_ROW_BOARD_SIZE:
            label = "Board Size";
            value = (s_current_board_size == BOARD_SIZE_BIGGEST) ? "Biggest (Edge to Edge)" : "Big";
            break;
#endif
        default:
            break;
    }
    menu_cell_basic_draw(ctx, cell_layer, label, value, NULL);
}

static void appearance_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    switch ((AppearanceRow)cell_index->row) {
        case APPEARANCE_ROW_THEME:
            set_dark_mode(!s_dark_mode);
            break;
        case APPEARANCE_ROW_STATUS_BAR:
            set_simple_status(!s_simple_status);
            break;
        case APPEARANCE_ROW_ANIMATE_FLIP:
            s_animate_flip = !s_animate_flip;
            schedule_settings_save();
            break;
        case APPEARANCE_ROW_PIECE_SET:
            open_picker(PICKER_PIECE_SET);
            return;
#if defined(PBL_COLOR)
        case APPEARANCE_ROW_BOARD_THEME:
            open_picker(PICKER_BOARD_THEME);
            return;
#endif
#if defined(PBL_RECT) && !defined(DUO)
        case APPEARANCE_ROW_BOARD_SIZE:
            set_board_size((s_current_board_size == BOARD_SIZE_BIGGEST) ? BOARD_SIZE_BIG : BOARD_SIZE_BIGGEST);
            break;
#endif
        default:
            return;
    }
    send_settings_to_phone();
    menu_layer_reload_data(menu_layer);
}

static void appearance_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    s_appearance_menu_layer = menu_layer_create(layer_get_bounds(window_layer));
    menu_layer_set_callbacks(s_appearance_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = appearance_num_rows_callback,
        .draw_row = appearance_draw_row_callback,
        .select_click = appearance_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_appearance_menu_layer, window);
    style_menu_layer(s_appearance_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_appearance_menu_layer));
}

static void appearance_window_unload(Window *window) {
    menu_layer_destroy(s_appearance_menu_layer);
    s_appearance_menu_layer = NULL;
}

// --- Settings window ----------------------------------------------------

typedef enum {
    SETTINGS_ROW_BACKLIGHT = 0,   // first, for quick on/off
    SETTINGS_ROW_APPEARANCE,
    SETTINGS_ROW_EVAL_BAR,
    SETTINGS_ROW_BEST_MOVE,
    SETTINGS_ROW_WRIST_FLICK,
    NUM_SETTINGS_ROWS
} SettingsRow;

static uint16_t settings_menu_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return NUM_SETTINGS_ROWS;
}

static void settings_menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    const char *label = "";
    const char *value = "";
    static char summary[40];   // static: menu rows draw deep in the stack
    switch ((SettingsRow)cell_index->row) {
        case SETTINGS_ROW_BACKLIGHT:
            label = "Backlight";
            value = s_backlight_names[s_backlight_level];
            break;
        case SETTINGS_ROW_APPEARANCE:
            label = "Appearance";
            summary[0] = '\0';
            append_str(summary, sizeof(summary), s_dark_mode ? "Dark, " : "Light, ");
            append_str(summary, sizeof(summary), s_piece_set_names[s_current_piece_set]);
            value = summary;
            break;
        case SETTINGS_ROW_EVAL_BAR:
            label = "Eval Bar";
            eval_bar_summary(summary, sizeof(summary));
            value = summary;
            break;
        case SETTINGS_ROW_BEST_MOVE:
            label = "Show Best Move";
            value = s_best_move_mode_names[s_best_move_mode];
            break;
        case SETTINGS_ROW_WRIST_FLICK:
            label = "Wrist Flick to Flip";
            value = s_wrist_flick_enabled ? "On" : "Off";
            break;
        default:
            break;
    }
    menu_cell_basic_draw(ctx, cell_layer, label, value, NULL);
}

static void settings_menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    switch ((SettingsRow)cell_index->row) {
        case SETTINGS_ROW_BACKLIGHT:
            set_backlight_level((s_backlight_level + 1) % NUM_BACKLIGHT_LEVELS);
            break;
        case SETTINGS_ROW_APPEARANCE:
            window_stack_push(s_appearance_window, true);
            return;
        case SETTINGS_ROW_EVAL_BAR:
            window_stack_push(s_eval_settings_window, true);
            return;
        case SETTINGS_ROW_BEST_MOVE:
            set_best_move_mode((s_best_move_mode + 1) % NUM_BEST_MOVE_MODES);
            break;
        case SETTINGS_ROW_WRIST_FLICK:
            set_wrist_flick_enabled(!s_wrist_flick_enabled);
            break;
        default:
            return;
    }
    send_settings_to_phone();
    menu_layer_reload_data(menu_layer);
}

static void settings_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    s_settings_menu_layer = menu_layer_create(bounds);
    menu_layer_set_callbacks(s_settings_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = settings_menu_num_rows_callback,
        .draw_row = settings_menu_draw_row_callback,
        .select_click = settings_menu_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_settings_menu_layer, window);
    style_menu_layer(s_settings_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_settings_menu_layer));
}

static void settings_window_unload(Window *window) {
    menu_layer_destroy(s_settings_menu_layer);
    s_settings_menu_layer = NULL;
}

static void channel_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    s_menu_layer = menu_layer_create(bounds);
    menu_layer_set_callbacks(s_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = menu_get_num_rows_callback,
        .draw_row = menu_draw_row_callback,
        .select_click = menu_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_menu_layer, window);
    style_menu_layer(s_menu_layer);
    menu_layer_set_selected_index(s_menu_layer,
        (MenuIndex) { .row = s_current_channel_index, .section = 0 },
        MenuRowAlignCenter, false);
    layer_add_child(window_layer, menu_layer_get_layer(s_menu_layer));
}

static void channel_window_unload(Window *window) {
    menu_layer_destroy(s_menu_layer);
    s_menu_layer = NULL;
}

// --- Broadcast list window ----------------------------------------------

// Sends MESSAGE_KEY_EnterBroadcastMode so index.js fetches
// https://lichess.org/api/broadcast, then pushes the (initially empty/
// "Loading...") broadcast list window - entries stream in afterwards via
// in_recv_handler as MESSAGE_KEY_BroadcastIndex/Id/Name messages.
static void open_broadcast_list(void) {
    s_broadcast_list_count = 0;
    s_broadcast_list_loading = true;
    if (s_broadcast_menu_layer) menu_layer_reload_data(s_broadcast_menu_layer);

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_uint8(iter, MESSAGE_KEY_EnterBroadcastMode, 1);
        app_message_outbox_send();
    }

    window_stack_push(s_broadcast_window, true);
}

// Reopens the live-game list (see s_game_window below) for whichever
// broadcast round is currently being watched, without making the user
// browse there by hand - this is what the UP button uses while
// s_watching_broadcast is true (see perform_up_step). It still rebuilds
// the same navigation chain the normal browse flow would have (root
// chooser -> Live Broadcasts list -> this round's games) underneath the
// game list, hidden, so BACK retraces it properly instead of dropping
// straight to the board.
//
// index.js already remembers the current round ID, so this just asks it
// to re-run fetchBroadcastList()/fetchRoundGames() via
// MESSAGE_KEY_EnterBroadcastMode/ShowTournamentPlayers rather than the
// watch needing to track/send the round ID itself. Both go out in a
// single message (rather than two separate outbox transactions) since the
// outbox buffer can only hold one transaction at a time.
static void open_current_broadcast_game_list(void) {
    s_root_choice = ROOT_CHOICE_BROADCAST;
    window_stack_push(s_root_window, false);

    s_broadcast_list_count = 0;
    s_broadcast_list_loading = true;
    if (s_broadcast_menu_layer) menu_layer_reload_data(s_broadcast_menu_layer);
    window_stack_push(s_broadcast_window, false);

    s_broadcast_games_count = 0;
    s_broadcast_games_loading = true;
    if (s_game_menu_layer) menu_layer_reload_data(s_game_menu_layer);

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_uint8(iter, MESSAGE_KEY_EnterBroadcastMode, 1);
        dict_write_uint8(iter, MESSAGE_KEY_ShowTournamentPlayers, 1);
        app_message_outbox_send();
    }

    window_stack_push(s_game_window, true);
}

static uint16_t broadcast_menu_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    // Always at least one row so there's somewhere to show "Loading..."
    // or "No live broadcasts" while/if the real list is empty.
    return (s_broadcast_list_count > 0) ? (uint16_t)s_broadcast_list_count : 1;
}

static void broadcast_menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    if (s_broadcast_list_count == 0) {
        menu_cell_basic_draw(ctx, cell_layer,
            s_broadcast_list_loading ? "Loading Broadcasts..." : "No live broadcasts", NULL, NULL);
        return;
    }

    const char *name = s_broadcast_list[cell_index->row].name;
    const char *subtitle = s_broadcast_list[cell_index->row].subtitle[0]
        ? s_broadcast_list[cell_index->row].subtitle : NULL;

    // Only the currently-selected row (tracked by restart_broadcast_row_
    // marquee/broadcast_row_scroll_timer_callback) ever has a nonzero
    // offset, so every other row falls straight through to the normal,
    // full-name draw - which self-truncates with "..." via the stock
    // menu_cell_basic_draw() if it's too long to fit, same as before.
    if (cell_index->row == s_broadcast_row_scroll_row &&
        s_broadcast_row_needs_scroll && s_broadcast_row_scroll_char_offset > 0 &&
        s_broadcast_row_scroll_char_offset < (int)strlen(name)) {
        menu_cell_basic_draw(ctx, cell_layer, name + s_broadcast_row_scroll_char_offset, subtitle, NULL);
        return;
    }

    menu_cell_basic_draw(ctx, cell_layer, name, subtitle, NULL);
}

// Drives the same parked(truncated) -> scrolling -> paused-at-end ->
// parked... loop as the status bar (status_scroll_timer_callback), but in
// terms of a character offset into the selected row's name rather than a
// pixel offset - see restart_broadcast_row_marquee for how a pass starts
// and s_broadcast_row_scroll_max_offset for where it stops.
static void broadcast_row_scroll_timer_callback(void *data) {
    s_broadcast_row_scroll_timer = NULL;
    if (!s_broadcast_row_needs_scroll || !s_broadcast_menu_layer) return;

    // The selection may have moved on since this timer was scheduled;
    // selection_changed already restarts the marquee for the new row, so
    // just bail rather than animating the wrong one.
    MenuIndex sel = menu_layer_get_selected_index(s_broadcast_menu_layer);
    if ((int)sel.row != s_broadcast_row_scroll_row) return;

    if (s_broadcast_row_scroll_phase == MARQUEE_PARKED) {
        s_broadcast_row_scroll_phase = MARQUEE_SCROLLING;
        s_broadcast_row_scroll_char_offset = 0;
        layer_mark_dirty(menu_layer_get_layer(s_broadcast_menu_layer));
        s_broadcast_row_scroll_timer = app_timer_register(ROW_SCROLL_CHAR_INTERVAL_MS, broadcast_row_scroll_timer_callback, NULL);
        return;
    }

    if (s_broadcast_row_scroll_phase == MARQUEE_END_PAUSE) {
        // Land on the truncated/ellipsis resting view and stop - a fresh
        // pass only starts again via restart_broadcast_row_marquee (new
        // list data, or the selection actually moving to a different
        // row).
        s_broadcast_row_scroll_phase = MARQUEE_PARKED;
        s_broadcast_row_scroll_char_offset = 0;
        layer_mark_dirty(menu_layer_get_layer(s_broadcast_menu_layer));
        return;
    }

    // MARQUEE_SCROLLING
    s_broadcast_row_scroll_char_offset++;
    if (s_broadcast_row_scroll_char_offset >= s_broadcast_row_scroll_max_offset) {
        s_broadcast_row_scroll_char_offset = s_broadcast_row_scroll_max_offset;
        s_broadcast_row_scroll_phase = MARQUEE_END_PAUSE;
        layer_mark_dirty(menu_layer_get_layer(s_broadcast_menu_layer));
        s_broadcast_row_scroll_timer = app_timer_register(STATUS_SCROLL_PAUSE_AT_END_MS, broadcast_row_scroll_timer_callback, NULL);
        return;
    }

    layer_mark_dirty(menu_layer_get_layer(s_broadcast_menu_layer));
    s_broadcast_row_scroll_timer = app_timer_register(ROW_SCROLL_CHAR_INTERVAL_MS, broadcast_row_scroll_timer_callback, NULL);
}

// (Re)starts the marquee loop for whichever row is currently selected -
// called on window load, whenever new list data arrives (a row's name may
// have just been filled in), and on selection_changed. Measures the
// selected row's name against the menu's width using the same font the
// status bar marquee uses (a reasonable stand-in for the stock cell
// font - this is a character-granular approximation, not pixel-perfect,
// which is fine for deciding "does this need to scroll at all" and
// "how many leading characters until the tail fits").
static void restart_broadcast_row_marquee(void) {
    if (s_broadcast_row_scroll_timer) {
        app_timer_cancel(s_broadcast_row_scroll_timer);
        s_broadcast_row_scroll_timer = NULL;
    }
    s_broadcast_row_scroll_char_offset = 0;
    s_broadcast_row_scroll_phase = MARQUEE_PARKED;
    s_broadcast_row_needs_scroll = false;
    s_broadcast_row_scroll_row = -1;

    if (!s_broadcast_menu_layer || s_broadcast_list_count == 0) return;

    MenuIndex sel = menu_layer_get_selected_index(s_broadcast_menu_layer);
    if ((int)sel.row >= s_broadcast_list_count) return;
    s_broadcast_row_scroll_row = sel.row;

    const char *name = s_broadcast_list[sel.row].name;
    int avail_w = layer_get_bounds(menu_layer_get_layer(s_broadcast_menu_layer)).size.w - BROADCAST_ROW_TEXT_PAD_PX;
    if (avail_w < 10) avail_w = 10;
    GFont font = fonts_get_system_font(STATUS_FONT_KEY);

    GSize full_size = graphics_text_layout_get_content_size(name, font,
        GRect(0, 0, 2000, 40), GTextOverflowModeFill, GTextAlignmentLeft);
    if (full_size.w <= avail_w) return; // fits outright - default draw is enough

    s_broadcast_row_needs_scroll = true;

    int len = strlen(name);
    int cut;
    for (cut = 0; cut < len; cut++) {
        GSize sz = graphics_text_layout_get_content_size(name + cut, font,
            GRect(0, 0, 2000, 40), GTextOverflowModeFill, GTextAlignmentLeft);
        if (sz.w <= avail_w) break;
    }
    s_broadcast_row_scroll_max_offset = cut;

    layer_mark_dirty(menu_layer_get_layer(s_broadcast_menu_layer));
    s_broadcast_row_scroll_timer = app_timer_register(STATUS_SCROLL_PAUSE_AT_START_MS, broadcast_row_scroll_timer_callback, NULL);
}

static void broadcast_menu_selection_changed_callback(MenuLayer *menu_layer, MenuIndex new_index, MenuIndex old_index, void *data) {
    restart_broadcast_row_marquee();
}

// Sends MESSAGE_KEY_SelectedBroadcast (the chosen round's ID) so index.js
// fetches that round's PGN and reports back its still-live games, then
// pushes the (initially empty/"Loading...") game list window.
static void broadcast_menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    if (s_broadcast_list_count == 0) return;

    s_broadcast_games_count = 0;
    s_broadcast_games_loading = true;
    if (s_game_menu_layer) menu_layer_reload_data(s_game_menu_layer);

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_cstring(iter, MESSAGE_KEY_SelectedBroadcast, s_broadcast_list[cell_index->row].id);
        app_message_outbox_send();
    }

    window_stack_push(s_game_window, true);
}

static void broadcast_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    s_broadcast_menu_layer = menu_layer_create(bounds);
    menu_layer_set_callbacks(s_broadcast_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = broadcast_menu_num_rows_callback,
        .draw_row = broadcast_menu_draw_row_callback,
        .select_click = broadcast_menu_select_callback,
        .selection_changed = broadcast_menu_selection_changed_callback,
    });
    menu_layer_set_click_config_onto_window(s_broadcast_menu_layer, window);
    style_menu_layer(s_broadcast_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_broadcast_menu_layer));

    restart_broadcast_row_marquee();
}

static void broadcast_window_unload(Window *window) {
    if (s_broadcast_row_scroll_timer) {
        app_timer_cancel(s_broadcast_row_scroll_timer);
        s_broadcast_row_scroll_timer = NULL;
    }
    s_broadcast_row_scroll_row = -1;
    menu_layer_destroy(s_broadcast_menu_layer);
    s_broadcast_menu_layer = NULL;
}


// --- Streamer list window -------------------------------------------------

// Sends MESSAGE_KEY_EnterStreamerMode so index.js fetches
// https://lichess.org/api/streamer/live, then pushes the (initially
// empty/"Loading...") streamer list window - entries stream in
// afterwards via in_recv_handler as MESSAGE_KEY_StreamerIndex/Name
// messages, mirroring open_broadcast_list above.
static void open_streamer_list(void) {
    s_streamer_list_is_search = false;
    s_streamer_list_count = 0;
    s_streamer_list_loading = true;
    if (s_streamer_menu_layer) menu_layer_reload_data(s_streamer_menu_layer);

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_uint8(iter, MESSAGE_KEY_EnterStreamerMode, 1);
        app_message_outbox_send();
    }

    window_stack_push(s_streamer_window, true);
}

// Reopens the streamer list without making the user browse there by
// hand - this is what the UP button uses while s_watching_streamer is
// true (see perform_up_step), the streamer-mode equivalent of
// open_current_broadcast_game_list above. Unlike that function there's
// no third "games" level to rebuild underneath - a streamer only has one
// current game - so this just retraces root chooser -> streamer list.
static void open_current_streamer_list(void) {
    s_root_choice = ROOT_CHOICE_STREAMER;
    window_stack_push(s_root_window, false);
    open_streamer_list();
}

// --- Lookup player (voice) ------------------------------------------------
//
// Dictates a name, sends it as MESSAGE_KEY_PlayerSearch, and shows the
// matches index.js finds (Lichess's player autocomplete) in the streamer
// list window. Picking one watches that player's current game, and keeps
// following them into their next games, like a streamer.
#if defined(PBL_MICROPHONE)
static DictationSession *s_dictation_session = NULL;
static char s_player_query[48];

static void open_player_search(const char *query) {
    s_streamer_list_is_search = true;
    s_streamer_list_count = 0;
    s_streamer_list_loading = true;
    if (s_streamer_menu_layer) menu_layer_reload_data(s_streamer_menu_layer);

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_cstring(iter, MESSAGE_KEY_PlayerSearch, query);
        app_message_outbox_send();
    }

    window_stack_push(s_streamer_window, true);
}

static void dictation_callback(DictationSession *session, DictationSessionStatus status,
                               char *transcription, void *context) {
    if (status != DictationSessionStatusSuccess || !transcription || !transcription[0]) return;
    strncpy(s_player_query, transcription, sizeof(s_player_query) - 1);
    s_player_query[sizeof(s_player_query) - 1] = '\0';
    open_player_search(s_player_query);
}

static void start_player_lookup(void) {
    if (!s_dictation_session) {
        s_dictation_session = dictation_session_create(sizeof(s_player_query), dictation_callback, NULL);
        if (!s_dictation_session) return;
        // Names aren't sentences - skip the "did you mean this?" screen.
        dictation_session_enable_confirmation(s_dictation_session, false);
    }
    dictation_session_start(s_dictation_session);
}
#endif

static uint16_t streamer_menu_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    // Always at least one row so there's somewhere to show "Loading..."
    // or "No streamers live" while/if the real list is empty.
    return (s_streamer_list_count > 0) ? (uint16_t)s_streamer_list_count : 1;
}

static void streamer_menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    if (s_streamer_list_count == 0) {
        const char *empty_text;
        if (s_streamer_list_is_search) {
            empty_text = s_streamer_list_loading ? "Searching..." : "No players found";
        } else {
            empty_text = s_streamer_list_loading ? "Loading Streamers..." : "No streamers live";
        }
        menu_cell_basic_draw(ctx, cell_layer, empty_text, NULL, NULL);
        return;
    }
    menu_cell_basic_draw(ctx, cell_layer, s_streamer_list[cell_index->row].name, NULL, NULL);
}

// Sends MESSAGE_KEY_SelectedStreamer (the chosen streamer's username) so
// index.js looks up their current game and, if they're actually playing
// one right now, connects the board to it - then drops straight back to
// the board, same as picking a broadcast game (there's no games sub-list
// to show first, since a streamer only has one current game).
static void streamer_menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    if (s_streamer_list_count == 0) return;
    // Defensive: cell_index->row could in principle be stale relative to
    // s_streamer_list_count if the list shrank between render and this
    // click (e.g. a StreamerListDone with a smaller StreamerCount landed
    // mid-scroll), and MAX_STREAMERS bounds the array itself either way.
    if (cell_index->row >= s_streamer_list_count ||
        cell_index->row >= MAX_STREAMERS) {
        return;
    }

    StreamerListEntry *e = &s_streamer_list[cell_index->row];

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        // Search results go back as an index: their rows carry the
        // player's title too ("GM Name"), which isn't part of the username.
        if (s_streamer_list_is_search) {
            dict_write_int32(iter, MESSAGE_KEY_SelectedPlayer, cell_index->row);
        } else {
            dict_write_cstring(iter, MESSAGE_KEY_SelectedStreamer, e->name);
        }
        app_message_outbox_send();
    }

    snprintf(s_status, sizeof(s_status), "%s \u2022 connecting...", e->name);
    update_status_text();
    start_loading();

    // s_streamer_window is the currently-active top window (this click
    // handler is running inside it) - unlike s_channel_window/s_root_window
    // below, which are buried underneath it on the stack, it must NOT be
    // removed by name here. Explicitly removing the window whose own
    // click callback is still on the call stack crashes the app; the
    // window_stack_pop(true) below already pops whatever's currently on
    // top (i.e. this window) once the buried ones are gone, exactly like
    // game_menu_select_callback pops game_window implicitly rather than
    // removing it by name.
    window_stack_remove(s_channel_window, false);
    window_stack_remove(s_root_window, false);
    window_stack_pop(true);
}

static void streamer_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    s_streamer_menu_layer = menu_layer_create(bounds);
    menu_layer_set_callbacks(s_streamer_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = streamer_menu_num_rows_callback,
        .draw_row = streamer_menu_draw_row_callback,
        .select_click = streamer_menu_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_streamer_menu_layer, window);
    style_menu_layer(s_streamer_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_streamer_menu_layer));
}

static void streamer_window_unload(Window *window) {
    menu_layer_destroy(s_streamer_menu_layer);
    s_streamer_menu_layer = NULL;
}

// --- Broadcast game (live-game) list window ------------------------------

static uint16_t game_menu_num_rows_callback(MenuLayer *menu_layer, uint16_t section_index, void *data) {
    return (s_broadcast_games_count > 0) ? (uint16_t)s_broadcast_games_count : 1;
}

static void game_menu_draw_row_callback(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index, void *data) {
    if (s_broadcast_games_count == 0) {
        menu_cell_basic_draw(ctx, cell_layer,
            s_broadcast_games_loading ? "Loading Games..." : "No live games", NULL, NULL);
        return;
    }
    BroadcastGameEntry *e = &s_broadcast_games[cell_index->row];
    menu_cell_basic_draw(ctx, cell_layer, e->white, e->black, NULL);
}

// Sends MESSAGE_KEY_SelectedGame (that game's position in the round PGN)
// so index.js switches the live stream over to broadcast mode and starts
// following that game, then drops straight back to the board - removing
// s_broadcast_window, s_channel_window, AND s_root_window from underneath
// (not just the immediate parent) so the stack ends up as just
// [main_window], identical to the end state after a TV channel pick.
// s_channel_window is included defensively - it's not normally in the
// stack along this path anymore, but removal is a harmless no-op if it
// isn't present.
static void game_menu_select_callback(MenuLayer *menu_layer, MenuIndex *cell_index, void *data) {
    reset_inactivity_timer();
    if (s_broadcast_games_count == 0) return;

    BroadcastGameEntry *e = &s_broadcast_games[cell_index->row];

    DictionaryIterator *iter;
    if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
        dict_write_int32(iter, MESSAGE_KEY_SelectedGame, e->pgn_index);
        app_message_outbox_send();
    }

    snprintf(s_status, sizeof(s_status), "%s \u2013 %s \u2022 connecting...", e->white, e->black);
    update_status_text();
    start_loading();

    window_stack_remove(s_broadcast_window, false);
    window_stack_remove(s_channel_window, false);
    window_stack_remove(s_root_window, false);
    window_stack_pop(true);
}

static void game_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    s_game_menu_layer = menu_layer_create(bounds);
    menu_layer_set_callbacks(s_game_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = game_menu_num_rows_callback,
        .draw_row = game_menu_draw_row_callback,
        .select_click = game_menu_select_callback,
    });
    menu_layer_set_click_config_onto_window(s_game_menu_layer, window);
    style_menu_layer(s_game_menu_layer);
    layer_add_child(window_layer, menu_layer_get_layer(s_game_menu_layer));
}

static void game_window_unload(Window *window) {
    menu_layer_destroy(s_game_menu_layer);
    s_game_menu_layer = NULL;
}

static void jitter_back_stopped(Animation *animation, bool finished, void *context) {
    if ((Animation *)s_jitter_animation == animation) {
        s_jitter_animation = NULL;
    }
}

// Second leg of the jitter: slide back to the original resting position.
static void jitter_out_stopped(Animation *animation, bool finished, void *context) {
    if (!s_board_layer) return;

    GRect out_frame = layer_get_frame(s_board_layer);
    GRect back_frame = GRect(s_jitter_base_x, s_jitter_base_y, out_frame.size.w, out_frame.size.h);

    s_jitter_animation = property_animation_create_layer_frame(s_board_layer, &out_frame, &back_frame);
    Animation *anim = (Animation *)s_jitter_animation;
    animation_set_duration(anim, JITTER_BACK_MS);
    animation_set_handlers(anim, (AnimationHandlers) {
        .started = NULL,
        .stopped = jitter_back_stopped,
    }, NULL);
    animation_schedule(anim);
}

// A tiny nudge of the board (delta_x horizontally, delta_y vertically) and
// back, used as button-press feedback while paused in review mode. Ignores
// the press if a jitter is already mid-flight rather than stacking offsets.
static void start_board_jitter(int delta_x, int delta_y) {
    if (!s_main_window || !s_board_layer) return;
    if (s_jitter_animation) return;

    GRect start_frame = layer_get_frame(s_board_layer);
    s_jitter_base_x = start_frame.origin.x;
    s_jitter_base_y = start_frame.origin.y;
    GRect out_frame = GRect(start_frame.origin.x + delta_x, start_frame.origin.y + delta_y,
        start_frame.size.w, start_frame.size.h);

    s_jitter_animation = property_animation_create_layer_frame(s_board_layer, &start_frame, &out_frame);
    Animation *anim = (Animation *)s_jitter_animation;
    animation_set_duration(anim, JITTER_OUT_MS);
    animation_set_handlers(anim, (AnimationHandlers) {
        .started = NULL,
        .stopped = jitter_out_stopped,
    }, NULL);
    animation_schedule(anim);
}

// Puts arbitrary text on the status layer without touching the live
// s_status buffer (so the live text is always intact and ready to restore
// the moment review mode exits). text_layer_set_text keeps a pointer, not
// a copy, so the backing buffer has to be static.
static void set_review_status(const char *text) {
    strncpy(s_review_status_text, text, sizeof(s_review_status_text) - 1);
    s_review_status_text[sizeof(s_review_status_text) - 1] = '\0';
    apply_status_display(s_review_status_text);
}

// Renders s_move_history[s_review_index]: "<mover's clock>  <move>  Paused"
// up top, plus that move's board (with its own check-square/last-move
// highlighting, independent of whatever the live game looks like right
// now).
static void render_review_entry(void) {
    if (s_move_history_count == 0 || s_review_index < 0) {
        set_review_status("No moves yet");
        return;
    }

    MoveHistoryEntry *entry = &s_move_history[s_review_index];

    char clock_buf[16];
    format_clock(entry->clock_secs, clock_buf, sizeof(clock_buf));

    char buf[64];
    snprintf(buf, sizeof(buf), "%s  %s  Paused", clock_buf, entry->san);
    set_review_status(buf);

    layer_mark_dirty(s_board_layer);
    if (s_eval_bar_layer) layer_mark_dirty(s_eval_bar_layer);
    if (s_eval_lines_layer) layer_mark_dirty(s_eval_lines_layer);
}

static void enter_review_mode(void) {
    s_review_mode = true;
    if (s_clock_tick_timer) {
        app_timer_cancel(s_clock_tick_timer);
        s_clock_tick_timer = NULL;
    }
    s_review_index = (s_move_history_count > 0) ? (s_move_history_count - 1) : -1;
    render_review_entry();
    refresh_everything_view_chrome();
}

// Snaps straight back to the live position using the state that's been
// kept up to date in the background the whole time (see in_recv_handler) -
// no phone round trip needed to "catch up".
// Snaps straight back to the live position using the state that's been
// kept up to date in the background the whole time (see in_recv_handler) -
// no phone round trip needed to "catch up". If a new game started while we
// were paused, this is also the moment its stale move history (from the
// game we were actually reviewing) finally gets cleared out - not before,
// since only the user gets to decide when to stop looking at it.
static void exit_review_mode(void) {
    s_review_mode = false;
    s_review_index = -1;
    if (s_up_hold_timer) {
        app_timer_cancel(s_up_hold_timer);
        s_up_hold_timer = NULL;
    }
    if (s_down_hold_timer) {
        app_timer_cancel(s_down_hold_timer);
        s_down_hold_timer = NULL;
    }
    // Drop back down to the steady-state cap now that we're tracking live
    // again, discarding whatever extra history piled up while paused.
    if (s_move_history_count > MAX_MOVE_HISTORY) {
        int excess = s_move_history_count - MAX_MOVE_HISTORY;
        memmove(&s_move_history[0], &s_move_history[excess], sizeof(MoveHistoryEntry) * MAX_MOVE_HISTORY);
        s_move_history_count = MAX_MOVE_HISTORY;
    }
    update_status_text();
    update_clock_layers();
    restart_clock_tick();
    layer_mark_dirty(s_board_layer);
    refresh_everything_view_chrome();
}

// One step of UP's action, shared by the initial press and every
// auto-repeat tick while held (see main_up_raw_down_handler below).
// The short tap confirming a hold registered (same as the pause toggle).
static void hold_feedback_vibe(void) {
    static const uint32_t s_hold_vibe_segments[] = { 25 };
    vibes_enqueue_custom_pattern((VibePattern) {
        .durations = s_hold_vibe_segments,
        .num_segments = ARRAY_LENGTH(s_hold_vibe_segments)
    });
}

static void qr_animation_update(Animation *animation, const AnimationProgress progress) {
    s_qr_elapsed_ms = (int)((int64_t)progress * QR_TOTAL_MS / ANIMATION_NORMALIZED_MAX);
    if (s_board_layer) layer_mark_dirty(s_board_layer);
}

static void qr_animation_stopped(Animation *animation, bool finished, void *context) {
    if (s_qr_animation == animation) {
        s_qr_animation = NULL;
        s_qr_elapsed_ms = QR_TOTAL_MS;
        if (s_board_layer) layer_mark_dirty(s_board_layer);
    }
}

static const AnimationImplementation s_qr_animation_impl = { .update = qr_animation_update };

// Flips the board to the QR code (show) or back to the game. Restarts the
// sweep from the corner if a flip was already under way.
static void set_qr_shown(bool show) {
    if (show == s_qr_shown) return;
    s_qr_shown = show;
    if (s_qr_animation) {
        Animation *old = s_qr_animation;
        s_qr_animation = NULL;
        animation_destroy(old);
    }
    s_qr_elapsed_ms = 0;
    s_qr_animation = animation_create();
    animation_set_duration(s_qr_animation, QR_TOTAL_MS);
    animation_set_curve(s_qr_animation, AnimationCurveLinear);
    animation_set_implementation(s_qr_animation, &s_qr_animation_impl);
    animation_set_handlers(s_qr_animation, (AnimationHandlers) { .stopped = qr_animation_stopped }, NULL);
    animation_schedule(s_qr_animation);
}

static void toggle_qr(void) {
    reset_inactivity_timer();
    if (s_review_mode) return;
    if (!s_qr_shown && s_qr_size == 0) {
        // No link for this game yet - a shake says "nothing to show".
        start_board_jitter(JITTER_PIXELS_STRONG, 0);
        return;
    }
    hold_feedback_vibe();
    set_qr_shown(!s_qr_shown);
}

static void perform_up_step(void) {
    reset_inactivity_timer();
    if (s_qr_shown) {
        toggle_qr();
    } else if (s_review_mode) {
        if (s_review_index >= 0 && s_review_index < s_move_history_count - 1) {
            start_board_jitter(0, -JITTER_PIXELS_WEAK);
            s_review_index++;
            render_review_entry();
        } else if (s_review_index >= 0) {
            start_board_jitter(0, -JITTER_PIXELS_STRONG);
            set_review_status("Current move!");
        }
    } else if (s_view_mode == VIEW_INFO) {
        set_view_mode(VIEW_BOARD);
    // The board and everything views both continue below: UP opens the
    // channel/game list over them, and BACK returns to the view unchanged.
    } else if (s_watching_broadcast) {
        open_current_broadcast_game_list();
    } else if (s_watching_player) {
        window_stack_push(s_root_window, true);
    } else if (s_watching_streamer) {
        open_current_streamer_list();
    } else if (s_root_choice == ROOT_CHOICE_NONE) {
        window_stack_push(s_root_window, true);
    } else if (s_root_choice == ROOT_CHOICE_TV) {
        // Push the chooser hidden underneath (no animation) so BACK from
        // the channel list still lands on it, per the user having already
        // picked "Lichess TV" once before.
        window_stack_push(s_root_window, false);
        window_stack_push(s_channel_window, true);
    } else if (s_root_choice == ROOT_CHOICE_STREAMER) {
        window_stack_push(s_root_window, false);
        open_streamer_list();
    } else {
        window_stack_push(s_root_window, false);
        open_broadcast_list();
    }
}

static void perform_down_step(void) {
    reset_inactivity_timer();
    if (s_qr_shown) {
        toggle_qr();
    } else if (s_review_mode) {
        if (s_review_index > 0) {
            start_board_jitter(0, JITTER_PIXELS_WEAK);
            s_review_index--;
            render_review_entry();
        } else if (s_review_index == 0) {
            start_board_jitter(0, JITTER_PIXELS_STRONG);
            set_review_status("Last recorded move!");
        }
    } else if (s_view_mode == VIEW_BOARD) {
        set_view_mode(VIEW_INFO);
    } else if (s_view_mode == VIEW_INFO) {
        set_view_mode(VIEW_EVERYTHING);
    } else {
        set_view_mode(VIEW_BOARD);
    }
}

static void up_hold_timer_callback(void *data) {
    s_up_hold_timer = NULL;
    // Mode may have changed (or the game may have reset) mid-hold; bail
    // rather than keep firing.
    if (!s_review_mode) return;

    perform_up_step();

    // Stop once we've reached the newest recorded move - no point
    // repeating "Current move!" over and over while still held.
    if (s_review_index < 0 || s_review_index >= s_move_history_count - 1) return;
    s_up_hold_timer = app_timer_register(HOLD_REPEAT_MS, up_hold_timer_callback, NULL);
}

static void down_hold_timer_callback(void *data) {
    s_down_hold_timer = NULL;
    if (!s_review_mode) return;

    perform_down_step();

    if (s_review_index <= 0) return;
    s_down_hold_timer = app_timer_register(HOLD_REPEAT_MS, down_hold_timer_callback, NULL);
}

// Raw click handlers (rather than window_single_click_subscribe) so we get
// a real, separate "released" callback to cancel the repeat timer with -
// no click-type detection or built-in delay involved either way.
static void up_long_press_timer_callback(void *data); // defined with the DOWN hold below

static void main_up_raw_down_handler(ClickRecognizerRef recognizer, void *context) {
    if (!s_review_mode && s_down_long_press_timer) {
        // DOWN is still held (not yet acted on): UP + DOWN together.
        app_timer_cancel(s_down_long_press_timer);
        s_down_long_press_timer = NULL;
        toggle_qr();
        return;
    }
    if (!s_review_mode) {
        // Live: act on release, like DOWN, so a hold can open the root menu.
        reset_inactivity_timer();
        if (s_up_long_press_timer) app_timer_cancel(s_up_long_press_timer);
        s_up_long_press_timer = app_timer_register(QUICK_SETTINGS_HOLD_MS,
            up_long_press_timer_callback, NULL);
        return;
    }
    perform_up_step();
    if (!s_up_hold_timer && s_review_index >= 0 && s_review_index < s_move_history_count - 1) {
        s_up_hold_timer = app_timer_register(HOLD_INITIAL_DELAY_MS, up_hold_timer_callback, NULL);
    }
}

static void main_up_raw_up_handler(ClickRecognizerRef recognizer, void *context) {
    if (s_up_hold_timer) {
        app_timer_cancel(s_up_hold_timer);
        s_up_hold_timer = NULL;
    }
    if (s_up_long_press_timer) {
        // Released before the hold threshold - an ordinary press.
        app_timer_cancel(s_up_long_press_timer);
        s_up_long_press_timer = NULL;
        perform_up_step();
    }
}

// Holding DOWN (outside review mode) jumps straight to the Settings menu.
// It's pushed directly on top of the board window - not via the root
// chooser - so BACK from Settings lands right back on whichever board view
// (board / info / everything) was showing, which is left untouched.
static void down_long_press_timer_callback(void *data) {
    s_down_long_press_timer = NULL;
    reset_inactivity_timer();
    hold_feedback_vibe();
    window_stack_push(s_settings_window, true);

}

// Holding UP (outside review mode) jumps to the root chooser (Lichess TV /
// Live Broadcasts / Streamers / Settings) instead of whichever list UP
// normally reopens. Pushed straight over the board, so BACK returns to it.
static void up_long_press_timer_callback(void *data) {
    s_up_long_press_timer = NULL;
    reset_inactivity_timer();
    hold_feedback_vibe();
    window_stack_push(s_root_window, true);
}

static void main_down_raw_down_handler(ClickRecognizerRef recognizer, void *context) {
    if (!s_review_mode && s_up_long_press_timer) {
        // UP is still held (not yet acted on): UP + DOWN together.
        app_timer_cancel(s_up_long_press_timer);
        s_up_long_press_timer = NULL;
        toggle_qr();
        return;
    }
    if (!s_review_mode) {
        // Live: act on release instead of press, so a hold can become the
        // quick switch to Settings without first changing the view.
        reset_inactivity_timer();
        if (s_down_long_press_timer) app_timer_cancel(s_down_long_press_timer);
        s_down_long_press_timer = app_timer_register(QUICK_SETTINGS_HOLD_MS,
            down_long_press_timer_callback, NULL);
        return;
    }
    perform_down_step();
    if (!s_down_hold_timer && s_review_index > 0) {
        s_down_hold_timer = app_timer_register(HOLD_INITIAL_DELAY_MS, down_hold_timer_callback, NULL);
    }
}

static void main_down_raw_up_handler(ClickRecognizerRef recognizer, void *context) {
    if (s_down_hold_timer) {
        app_timer_cancel(s_down_hold_timer);
        s_down_hold_timer = NULL;
    }
    if (s_down_long_press_timer) {
        // Released before the hold threshold - an ordinary press.
        app_timer_cancel(s_down_long_press_timer);
        s_down_long_press_timer = NULL;
        perform_down_step();
    }
}

static void main_back_click_handler(ClickRecognizerRef recognizer, void *context) {
    if (s_qr_shown) {
        toggle_qr();
    } else if (s_review_mode) {
        // Exiting pause via BACK jitters toward the opposite side from
        // SELECT's enter/exit jitter, so the feedback direction matches
        // which button was actually pressed.
        toggle_pause_mode_dir(JITTER_PIXELS_STRONG);
    } else if (s_is_info_visible) {
        reset_inactivity_timer();
        set_view_mode(VIEW_BOARD);
    } else {
        reset_inactivity_timer();
        window_stack_pop(true);
    }
}

// Fires when SELECT has been held for the long-click threshold - toggles
// move-review ("pause") mode. Since this is driven by hold *duration*
// rather than a second tap, it doesn't need to wait around after release
// the way double-click detection does, so committing to the hold still
// feels immediate at the moment it triggers.
// Toggles move-review ("pause") mode, jittering the board horizontally by
// jitter_dx as button-press feedback. Shared by the SELECT long-press
// handler, the accelerometer tap handler (accel_tap_handler above), and the
// BACK button's "exit pause" path - jitter_dx lets each caller pick which
// side the board nudges toward, e.g. so BACK's exit jitters the opposite
// way from SELECT's enter/exit, keeping the feedback visually distinct per
// button.
static void toggle_pause_mode_dir(int jitter_dx) {
    // Only guard the "entering" transition - exiting pause (BACK, or
    // SELECT long-press while already paused) must always be allowed
    // regardless of what's on screen. The info view's whole point is
    // the info panel UP/DOWN slides away, so pausing is off there; the
    // everything view shows the board and players together, so pausing
    // works there just like on the plain board (UP/DOWN then step through
    // moves until unpaused, instead of switching views).
    if (!s_review_mode && (s_view_mode == VIEW_INFO || s_qr_shown)) {
        return;
    }
    reset_inactivity_timer();
    // Pebble's vibration motor is on/off only (no intensity control in the
    // SDK) - this custom pattern is a shorter pulse than the built-in
    // vibes_short_pulse(), about as light a tap as the hardware allows.
    static const uint32_t s_pause_vibe_segments[] = { 25 };
    VibePattern pause_vibe_pattern = {
        .durations = s_pause_vibe_segments,
        .num_segments = ARRAY_LENGTH(s_pause_vibe_segments)
    };
    vibes_enqueue_custom_pattern(pause_vibe_pattern);
    start_board_jitter(jitter_dx, 0);
    if (s_review_mode) {
        exit_review_mode();
    } else {
        enter_review_mode();
    }
}

// Default-direction toggle (jitters toward the SELECT side) - used by the
// SELECT long-press handler and the accelerometer tap handler.
static void toggle_pause_mode(void) {
    toggle_pause_mode_dir(-JITTER_PIXELS_STRONG);
}

static void main_select_long_click_handler(ClickRecognizerRef recognizer, void *context) {
    toggle_pause_mode();
}

static void main_select_double_click_handler(ClickRecognizerRef recognizer, void *context) {
    reset_inactivity_timer();
    flip_board();
}

static void main_click_config_provider(void *context) {
    // Raw (not window_single_click_subscribe) so we get real press/release
    // callbacks: needed to drive the hold-to-repeat behavior in review
    // mode. Outside review mode these still fire exactly once per press,
    // same as a plain single click did.
    // UP and DOWN outside review mode fire on release instead, so that
    // holding them can open the root menu / Settings (see
    // up_long_press_timer_callback / down_long_press_timer_callback).
    window_raw_click_subscribe(BUTTON_ID_UP, main_up_raw_down_handler, main_up_raw_up_handler, NULL);
    window_raw_click_subscribe(BUTTON_ID_DOWN, main_down_raw_down_handler, main_down_raw_up_handler, NULL);
    window_single_click_subscribe(BUTTON_ID_BACK, main_back_click_handler);
    // SELECT has no plain single-click handler: hold to pause/resume
    // review mode, double-tap to flip the board. Neither one competes with
    // a single-click's release-based firing, so there's no artificial
    // "wait and see" delay on either gesture.
    window_long_click_subscribe(BUTTON_ID_SELECT, 500, main_select_long_click_handler, NULL);
    window_multi_click_subscribe(BUTTON_ID_SELECT, 2, 0, 0, true, main_select_double_click_handler);
}

static void main_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

#if defined(PBL_ROUND)
    s_status_layer = layer_create(GRect(ROUND_STATUS_INSET_X, ROUND_STATUS_TOP,
        bounds.size.w - ROUND_STATUS_INSET_X * 2, STATUS_HEIGHT));
#else
    s_status_layer = layer_create(GRect(0, 2, bounds.size.w, STATUS_HEIGHT));
#endif
    layer_set_update_proc(s_status_layer, status_layer_update_proc);
    layer_add_child(window_layer, s_status_layer);
    update_status_text();

    // Added before the board so the board covers them in the board view.
    s_black_info_layer = layer_create(player_block_frame(bounds, s_view_mode, black_block_slot()));
    layer_add_child(window_layer, s_black_info_layer);
    s_white_info_layer = layer_create(player_block_frame(bounds, s_view_mode, 1 - black_block_slot()));
    layer_add_child(window_layer, s_white_info_layer);
#if defined(PBL_ROUND)
    layer_set_hidden(s_black_info_layer, s_view_mode == VIEW_BOARD);
    layer_set_hidden(s_white_info_layer, s_view_mode == VIEW_BOARD);
#endif
    if (s_view_mode == VIEW_EVERYTHING) layer_set_hidden(s_status_layer, true);

    s_black_title_layer = text_layer_create(GRect(4, 2, 0, ROW_HEIGHT));
    text_layer_set_background_color(s_black_title_layer, GColorClear);
    text_layer_set_font(s_black_title_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
    text_layer_set_text_color(s_black_title_layer, TITLE_COLOR);
    text_layer_set_text_alignment(s_black_title_layer, GTextAlignmentLeft);
    text_layer_set_text(s_black_title_layer, s_black_title);
    layer_add_child(s_black_info_layer, text_layer_get_layer(s_black_title_layer));

    s_black_name_layer = text_layer_create(GRect(4, 2, 0, ROW_HEIGHT));
    text_layer_set_background_color(s_black_name_layer, GColorClear);
    text_layer_set_font(s_black_name_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
    text_layer_set_text_alignment(s_black_name_layer, GTextAlignmentLeft);
    text_layer_set_overflow_mode(s_black_name_layer, GTextOverflowModeTrailingEllipsis);
    text_layer_set_text(s_black_name_layer, s_black_name);
    layer_add_child(s_black_info_layer, text_layer_get_layer(s_black_name_layer));

    s_black_wing_layer = layer_create(GRect(4, 2, WING_ICON_SIZE, WING_ICON_SIZE));
    layer_set_update_proc(s_black_wing_layer, wing_layer_update_proc);
    layer_set_hidden(s_black_wing_layer, true);
    layer_add_child(s_black_info_layer, s_black_wing_layer);

    s_black_score_layer = layer_create(GRect(4, 18, 0, SCORE_BADGE_HEIGHT));
    layer_set_update_proc(s_black_score_layer, score_badge_update_proc);
    layer_set_hidden(s_black_score_layer, true);
    layer_add_child(s_black_info_layer, s_black_score_layer);

    s_black_result_layer = layer_create(GRect(0, 18, RESULT_CHIP_SIZE, RESULT_CHIP_SIZE));
    layer_set_update_proc(s_black_result_layer, result_chip_update_proc);
    layer_set_hidden(s_black_result_layer, !s_result_winner);
    layer_add_child(s_black_info_layer, s_black_result_layer);

    s_black_clock_layer = text_layer_create(GRect(bounds.size.w - CLOCK_WIDTH - 4, 2, CLOCK_WIDTH, 20));
    text_layer_set_background_color(s_black_clock_layer, GColorClear);
    text_layer_set_font(s_black_clock_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
    text_layer_set_text_alignment(s_black_clock_layer, PBL_IF_ROUND_ELSE(GTextAlignmentLeft, GTextAlignmentRight));
    text_layer_set_text(s_black_clock_layer, s_black_clock);
    layer_add_child(s_black_info_layer, text_layer_get_layer(s_black_clock_layer));

    s_black_elo_layer = text_layer_create(GRect(4, 18, bounds.size.w - CLOCK_WIDTH - 8, 14));
    text_layer_set_background_color(s_black_elo_layer, GColorClear);
    text_layer_set_font(s_black_elo_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
    text_layer_set_text_alignment(s_black_elo_layer, PBL_IF_ROUND_ELSE(GTextAlignmentRight, GTextAlignmentLeft));
    text_layer_set_text(s_black_elo_layer, s_black_rating);
    layer_add_child(s_black_info_layer, text_layer_get_layer(s_black_elo_layer));

    s_white_title_layer = text_layer_create(GRect(4, 36, 0, ROW_HEIGHT));
    text_layer_set_background_color(s_white_title_layer, GColorClear);
    text_layer_set_font(s_white_title_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
    text_layer_set_text_color(s_white_title_layer, TITLE_COLOR);
    text_layer_set_text_alignment(s_white_title_layer, GTextAlignmentLeft);
    text_layer_set_text(s_white_title_layer, s_white_title);
    layer_add_child(s_white_info_layer, text_layer_get_layer(s_white_title_layer));

    s_white_name_layer = text_layer_create(GRect(4, 36, 0, ROW_HEIGHT));
    text_layer_set_background_color(s_white_name_layer, GColorClear);
    text_layer_set_font(s_white_name_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
    text_layer_set_text_alignment(s_white_name_layer, GTextAlignmentLeft);
    text_layer_set_overflow_mode(s_white_name_layer, GTextOverflowModeTrailingEllipsis);
    text_layer_set_text(s_white_name_layer, s_white_name);
    layer_add_child(s_white_info_layer, text_layer_get_layer(s_white_name_layer));

    s_white_wing_layer = layer_create(GRect(4, 36, WING_ICON_SIZE, WING_ICON_SIZE));
    layer_set_update_proc(s_white_wing_layer, wing_layer_update_proc);
    layer_set_hidden(s_white_wing_layer, true);
    layer_add_child(s_white_info_layer, s_white_wing_layer);

    s_white_score_layer = layer_create(GRect(4, 52, 0, SCORE_BADGE_HEIGHT));
    layer_set_update_proc(s_white_score_layer, score_badge_update_proc);
    layer_set_hidden(s_white_score_layer, true);
    layer_add_child(s_white_info_layer, s_white_score_layer);

    s_white_result_layer = layer_create(GRect(0, 18, RESULT_CHIP_SIZE, RESULT_CHIP_SIZE));
    layer_set_update_proc(s_white_result_layer, result_chip_update_proc);
    layer_set_hidden(s_white_result_layer, !s_result_winner);
    layer_add_child(s_white_info_layer, s_white_result_layer);

    s_white_clock_layer = text_layer_create(GRect(bounds.size.w - CLOCK_WIDTH - 4, 36, CLOCK_WIDTH, 20));
    text_layer_set_background_color(s_white_clock_layer, GColorClear);
    text_layer_set_font(s_white_clock_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
    text_layer_set_text_alignment(s_white_clock_layer, PBL_IF_ROUND_ELSE(GTextAlignmentLeft, GTextAlignmentRight));
    text_layer_set_text(s_white_clock_layer, s_white_clock);
    layer_add_child(s_white_info_layer, text_layer_get_layer(s_white_clock_layer));

    s_white_elo_layer = text_layer_create(GRect(4, 52, bounds.size.w - CLOCK_WIDTH - 8, 14));
    text_layer_set_background_color(s_white_elo_layer, GColorClear);
    text_layer_set_font(s_white_elo_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
    text_layer_set_text_alignment(s_white_elo_layer, PBL_IF_ROUND_ELSE(GTextAlignmentRight, GTextAlignmentLeft));
    text_layer_set_text(s_white_elo_layer, s_white_rating);
    layer_add_child(s_white_info_layer, text_layer_get_layer(s_white_elo_layer));

    // Before the board, so they can slide out from behind it (pop_out_layer).
    s_eval_bar_layer = layer_create(GRect(0, 0, EVAL_COLUMN_WIDTH, 0)); // placed by refresh_everything_view_chrome
    layer_set_update_proc(s_eval_bar_layer, eval_bar_update_proc);
    layer_set_hidden(s_eval_bar_layer, true);
    layer_add_child(window_layer, s_eval_bar_layer);

    s_eval_lines_layer = layer_create(GRect(0, 0, LINES_COLUMN_WIDTH, 0)); // placed by refresh_everything_view_chrome
    layer_set_update_proc(s_eval_lines_layer, eval_lines_update_proc);
    layer_set_hidden(s_eval_lines_layer, true);
    layer_add_child(window_layer, s_eval_lines_layer);

    s_analysis_time_layer = layer_create(GRect(0, 0, LINES_COLUMN_WIDTH, 0)); // placed by refresh_everything_view_chrome
    layer_set_update_proc(s_analysis_time_layer, analysis_time_update_proc);
    layer_set_hidden(s_analysis_time_layer, true);
    layer_add_child(window_layer, s_analysis_time_layer);

    s_board_layer = layer_create(board_frame_for_view(bounds, s_view_mode));
    layer_set_update_proc(s_board_layer, board_layer_update_proc);
    layer_add_child(window_layer, s_board_layer);


    apply_player_row_positions();
    apply_ui_theme();
    update_board_layout();
}

static void main_window_unload(Window *window) {
    if (s_status_scroll_timer) {
        app_timer_cancel(s_status_scroll_timer);
        s_status_scroll_timer = NULL;
    }

    layer_destroy(s_board_layer);
    layer_destroy(s_status_layer);

    text_layer_destroy(s_black_title_layer);
    text_layer_destroy(s_black_name_layer);
    text_layer_destroy(s_black_elo_layer);
    text_layer_destroy(s_black_clock_layer);
    layer_destroy(s_black_wing_layer);
    layer_destroy(s_black_score_layer);
    text_layer_destroy(s_white_title_layer);
    text_layer_destroy(s_white_name_layer);
    text_layer_destroy(s_white_elo_layer);
    text_layer_destroy(s_white_clock_layer);
    layer_destroy(s_white_wing_layer);
    layer_destroy(s_white_score_layer);
    layer_destroy(s_white_result_layer);
    layer_destroy(s_black_result_layer);
    s_white_result_layer = NULL;
    s_black_result_layer = NULL;
    layer_destroy(s_eval_bar_layer);
    s_eval_bar_layer = NULL;
    layer_destroy(s_eval_lines_layer);
    layer_destroy(s_analysis_time_layer);
    s_analysis_time_layer = NULL;
    s_eval_lines_layer = NULL;
    layer_destroy(s_black_info_layer);
    layer_destroy(s_white_info_layer);
    s_black_info_layer = NULL;
    s_white_info_layer = NULL;
}

// noinline (and deinit's): inlined into main, their locals would sit under
// the event loop for the app's whole life - ~180 bytes the Pebble 2 Duo's
// 2KB app stack can't spare (drawing a menu row's text goes ~1.8KB deep).
static void __attribute__((noinline)) init(void) {
    s_move_history = malloc(sizeof(MoveHistoryEntry) * MAX_MOVE_HISTORY_PAUSE_CAP);
#if defined(PBL_BW)
    create_board_patterns();
#endif
    if (persist_exists(PERSIST_KEY_THEME)) {
        s_current_theme_index = persist_read_int(PERSIST_KEY_THEME);
        if (s_current_theme_index < 0 || s_current_theme_index >= (int)NUM_THEMES) {
            s_current_theme_index = 0;
        }
    }

    if (persist_exists(PERSIST_KEY_SIZE)) {
        s_current_board_size = (BoardSize)persist_read_int(PERSIST_KEY_SIZE);
    }

    bool wrist_flick_enabled = false;
    if (persist_exists(PERSIST_KEY_WRIST_FLICK)) {
        wrist_flick_enabled = persist_read_bool(PERSIST_KEY_WRIST_FLICK);
    }

    if (persist_exists(PERSIST_KEY_INACTIVITY_TIMEOUT)) {
        int mins = persist_read_int(PERSIST_KEY_INACTIVITY_TIMEOUT);
        s_inactivity_timeout_min = (mins > 0) ? (uint32_t)mins : 0;
    }

    if (persist_exists(PERSIST_KEY_DARK_MODE)) {
        s_dark_mode = persist_read_bool(PERSIST_KEY_DARK_MODE);
    }
    if (persist_exists(PERSIST_KEY_SIMPLE_STATUS)) {
        s_simple_status = persist_read_bool(PERSIST_KEY_SIMPLE_STATUS);
    }
    if (persist_exists(PERSIST_KEY_ANIMATE_FLIP)) {
        s_animate_flip = persist_read_bool(PERSIST_KEY_ANIMATE_FLIP);
    }
    update_time_text();

    if (persist_exists(PERSIST_KEY_BACKLIGHT_LEVEL)) {
        int level = persist_read_int(PERSIST_KEY_BACKLIGHT_LEVEL);
        s_backlight_level = (level >= 0 && level < NUM_BACKLIGHT_LEVELS) ? (BacklightLevel)level : BACKLIGHT_OFF;
    } else if (persist_exists(PERSIST_KEY_BACKLIGHT)) {
        // The old on/off switch's "on" was today's Low.
        s_backlight_level = persist_read_bool(PERSIST_KEY_BACKLIGHT) ? BACKLIGHT_LOW : BACKLIGHT_OFF;
        persist_delete(PERSIST_KEY_BACKLIGHT);
        persist_write_int(PERSIST_KEY_BACKLIGHT_LEVEL, s_backlight_level);
    }

    if (persist_exists(PERSIST_KEY_BEST_MOVE_MODE)) {
        int mode = persist_read_int(PERSIST_KEY_BEST_MOVE_MODE);
        s_best_move_mode = (mode >= 0 && mode < NUM_BEST_MOVE_MODES) ? (BestMoveMode)mode : BEST_MOVE_ON;
    }

    if (persist_exists(PERSIST_KEY_EVAL_FLAGS)) {
        int flags = persist_read_int(PERSIST_KEY_EVAL_FLAGS);
        s_eval_flags = (flags >= 0 && flags <= EVAL_FLAG_ALL) ? flags : DEFAULT_EVAL_FLAGS;
    }

    if (persist_exists(PERSIST_KEY_EVAL_ENGINE)) {
        int engine = persist_read_int(PERSIST_KEY_EVAL_ENGINE);
        s_eval_engine = (engine >= 0 && engine < NUM_EVAL_ENGINES) ? (EvalEngine)engine : EVAL_ENGINE_PHONE;
    }

    if (persist_exists(PERSIST_KEY_PIECE_SET)) {
        s_current_piece_set = persist_read_int(PERSIST_KEY_PIECE_SET);
        if (s_current_piece_set < 0 || s_current_piece_set >= NUM_PIECE_SETS) {
            s_current_piece_set = 0;
        }
    }

    if (persist_exists(PERSIST_KEY_ROOT_CHOICE)) {
        int choice = persist_read_int(PERSIST_KEY_ROOT_CHOICE);
        if (choice == ROOT_CHOICE_TV || choice == ROOT_CHOICE_BROADCAST ||
            choice == ROOT_CHOICE_STREAMER) {
            s_root_choice = (RootChoice)choice;
        }
    }

    load_piece_bitmaps_for_current_size();
    s_patron_wing_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_PATRON_WING);

    s_main_window = window_create();
    window_set_click_config_provider(s_main_window, main_click_config_provider);
    window_set_window_handlers(s_main_window, (WindowHandlers) {
        .load = main_window_load,
        .unload = main_window_unload,
    });

    s_root_window = window_create();
    window_set_window_handlers(s_root_window, (WindowHandlers) {
        .load = root_window_load,
        .unload = root_window_unload,
    });

    s_channel_window = window_create();
    window_set_window_handlers(s_channel_window, (WindowHandlers) {
        .load = channel_window_load,
        .unload = channel_window_unload,
    });

    s_broadcast_window = window_create();
    window_set_window_handlers(s_broadcast_window, (WindowHandlers) {
        .load = broadcast_window_load,
        .unload = broadcast_window_unload,
    });

    s_streamer_window = window_create();
    window_set_window_handlers(s_streamer_window, (WindowHandlers) {
        .load = streamer_window_load,
        .unload = streamer_window_unload,
    });

    s_game_window = window_create();
    window_set_window_handlers(s_game_window, (WindowHandlers) {
        .load = game_window_load,
        .unload = game_window_unload,
    });

    s_settings_window = window_create();
    window_set_window_handlers(s_settings_window, (WindowHandlers) {
        .load = settings_window_load,
        .unload = settings_window_unload,
    });

    s_picker_window = window_create();
    window_set_window_handlers(s_picker_window, (WindowHandlers) {
        .load = picker_window_load,
        .unload = picker_window_unload,
    });

    s_appearance_window = window_create();
    window_set_window_handlers(s_appearance_window, (WindowHandlers) {
        .load = appearance_window_load,
        .unload = appearance_window_unload,
    });

    s_eval_settings_window = window_create();
    window_set_window_handlers(s_eval_settings_window, (WindowHandlers) {
        .load = eval_settings_window_load,
        .unload = eval_settings_window_unload,
    });

    app_message_register_inbox_received(in_recv_handler);
    app_message_register_inbox_dropped(in_dropped_handler);
#if defined(DUO)
    // The maximum (~8KB each way) doesn't fit in the Duo's heap, and the
    // phone's messages are a few hundred bytes - every string is cut to
    // the watch's limits first (sendToWatch in index.js).
    AppMessageResult open_result = app_message_open(2048, 512);
#else
    AppMessageResult open_result = app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum());
#endif
    if (open_result != APP_MSG_OK) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "app_message_open failed: %d (heap free %d)", (int)open_result, (int)heap_bytes_free());
    }

    reset_stale_timer();
    set_wrist_flick_enabled(wrist_flick_enabled);
    reset_inactivity_timer();

    window_stack_push(s_main_window, true);
    start_loading();   // until the phone's first board arrives

    app_focus_service_subscribe(app_focus_handler);
    tick_timer_service_subscribe(MINUTE_UNIT, minute_tick_handler);
    apply_backlight();
}

static void save_settings(void) {
    persist_int_if_changed(PERSIST_KEY_THEME, s_current_theme_index);
    persist_int_if_changed(PERSIST_KEY_SIZE, s_current_board_size);
    persist_bool_if_changed(PERSIST_KEY_WRIST_FLICK, s_wrist_flick_enabled);
    persist_int_if_changed(PERSIST_KEY_INACTIVITY_TIMEOUT, (int)s_inactivity_timeout_min);
    persist_int_if_changed(PERSIST_KEY_ROOT_CHOICE, (int)s_root_choice);
    persist_bool_if_changed(PERSIST_KEY_DARK_MODE, s_dark_mode);
    persist_bool_if_changed(PERSIST_KEY_SIMPLE_STATUS, s_simple_status);
    persist_bool_if_changed(PERSIST_KEY_ANIMATE_FLIP, s_animate_flip);
    persist_int_if_changed(PERSIST_KEY_PIECE_SET, s_current_piece_set);
    persist_int_if_changed(PERSIST_KEY_EVAL_FLAGS, s_eval_flags);
    persist_int_if_changed(PERSIST_KEY_EVAL_ENGINE, s_eval_engine);
    persist_int_if_changed(PERSIST_KEY_BEST_MOVE_MODE, s_best_move_mode);
    persist_int_if_changed(PERSIST_KEY_BACKLIGHT_LEVEL, s_backlight_level);
}

static void __attribute__((noinline)) deinit(void) {
    app_focus_service_unsubscribe();
    tick_timer_service_unsubscribe();
    if (s_loader_timer) app_timer_cancel(s_loader_timer);
#if defined(PBL_MICROPHONE)
    if (s_dictation_session) dictation_session_destroy(s_dictation_session);
#endif
#if defined(PBL_BW)
    destroy_board_patterns();
#endif
    if (s_backlight_level != BACKLIGHT_OFF) {
        light_enable(false);
        light_set_system_color();
    }
    if (s_settings_save_timer) {
        app_timer_cancel(s_settings_save_timer);
        s_settings_save_timer = NULL;
    }
    save_settings();

    if (s_wrist_flick_enabled) {
        accel_tap_service_unsubscribe();
    }
    if (s_stale_timer) {
        app_timer_cancel(s_stale_timer);
    }
    if (s_stream_check_timer) {
        app_timer_cancel(s_stream_check_timer);
    }
    if (s_clock_tick_timer) {
        app_timer_cancel(s_clock_tick_timer);
    }
    if (s_inactivity_timer) {
        app_timer_cancel(s_inactivity_timer);
    }
    if (s_up_hold_timer) {
        app_timer_cancel(s_up_hold_timer);
    }
    if (s_down_hold_timer) {
        app_timer_cancel(s_down_hold_timer);
    }
    if (s_down_long_press_timer) {
        app_timer_cancel(s_down_long_press_timer);
    }
    if (s_up_long_press_timer) {
        app_timer_cancel(s_up_long_press_timer);
    }
    if (s_eval_anim_timer) {
        app_timer_cancel(s_eval_anim_timer);
    }
    if (s_eval_bar_pop_animation) {
        animation_destroy((Animation *)s_eval_bar_pop_animation);
    }
    if (s_white_result_animation) {
        animation_destroy((Animation *)s_white_result_animation);
    }
    if (s_black_result_animation) {
        animation_destroy((Animation *)s_black_result_animation);
    }
    if (s_eval_lines_pop_animation) {
        animation_destroy((Animation *)s_eval_lines_pop_animation);
    }
    if (s_board_animation) {
        animation_destroy((Animation*)s_board_animation);
    }
    if (s_flip_animation) {
        Animation *flip = s_flip_animation;
        s_flip_animation = NULL;
        animation_destroy(flip);
    }
    if (s_qr_animation) {
        animation_destroy(s_qr_animation);
    }
    if (s_black_info_animation) {
        animation_destroy((Animation*)s_black_info_animation);
    }
    if (s_white_info_animation) {
        animation_destroy((Animation*)s_white_info_animation);
    }
    unload_piece_sheet(&s_piece_sheet, s_piece_bitmaps);
    unload_piece_sheet(&s_small_piece_sheet, s_small_piece_bitmaps);
    if (s_patron_wing_bitmap) {
        gbitmap_destroy(s_patron_wing_bitmap);
    }
    window_destroy(s_eval_settings_window);
    window_destroy(s_appearance_window);
    window_destroy(s_picker_window);
    window_destroy(s_settings_window);
    window_destroy(s_game_window);
    window_destroy(s_broadcast_window);
    window_destroy(s_streamer_window);
    window_destroy(s_channel_window);
    window_destroy(s_root_window);
    window_destroy(s_main_window);
    free(s_move_history);
}

int main(void) {
    init();
    app_event_loop();
    deinit();
}