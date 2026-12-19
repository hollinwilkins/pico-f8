// Hedgehog crossing: get the hedgehog across two roads to its burrow in the
// hedge. Each burrow reached starts a faster round; three lives.
//
// Controls: arrow keys move one cell; X (or Z) starts the game.
#include <pf8.h>

// ---- layout ------------------------------------------------------------------

#define CELL 8
#define START_X 7
#define START_Y 13
#define HEDGE_ROW 1

// Sprite numbers (game/assets/sprites.png) and flags (flags.txt).
enum {
    SPR_HEDGEHOG = 16, SPR_HOP = 17, SPR_BALL = 18, SPR_HEART = 19,
    SPR_BURROW = 10, SPR_VAN = 32, SPR_CAR = 36, SPR_SCOOTER = 38,
};
enum { FLAG_SOLID = 0 };

enum { CAR, VAN, SCOOTER };

typedef struct lane {
    int row;
    float speed;  // pixels per frame; negative moves left
    int kind;
    int colour;   // body colour for cars and scooters
    int count;    // vehicles in the lane, evenly spaced
} lane;

static const lane lanes[] = {
    {3, 0.45f, CAR, 8, 3},     {4, -0.35f, VAN, 7, 2},   {5, 0.80f, SCOOTER, 12, 2},
    {6, -0.55f, CAR, 9, 3},    {8, 0.30f, VAN, 9, 2},    {9, -0.65f, CAR, 14, 3},
    {10, 0.90f, SCOOTER, 8, 2}, {11, -0.50f, CAR, 11, 3},
};
#define LANES ((int)(sizeof lanes / sizeof lanes[0]))
#define MAX_PER_LANE 3
#define SPAN 160.0f  // vehicles wrap around a strip wider than the screen

// ---- state -------------------------------------------------------------------

enum { TITLE, PLAYING, HIT, HOME, GAME_OVER };

static int state, state_timer;
static float traffic[LANES][MAX_PER_LANE];  // vehicle x positions
static float speed_scale;
static int round_no, score, best, lives, burrow_x;

static int cell_x, cell_y;    // where the hedgehog is (or is hopping to)
static float px, py;          // drawn position in pixels
static int hop;               // frames left in the current hop
static float hop_dx, hop_dy;  // pixels moved per hop frame
static bool facing_left;
static int furthest;          // highest row reached this life

// ---- helpers -------------------------------------------------------------------

static int vehicle_width(int kind) { return kind == VAN ? 16 : 8; }

static void reset_traffic(void)
{
    for (int i = 0; i < LANES; i++)
        for (int v = 0; v < lanes[i].count; v++)
            traffic[i][v] = v * SPAN / lanes[i].count + pf8_rnd(24.0f);
}

static void move_traffic(void)
{
    for (int i = 0; i < LANES; i++)
        for (int v = 0; v < lanes[i].count; v++) {
            float x = traffic[i][v] + lanes[i].speed * speed_scale;
            if (x >= 128.0f + 16.0f) x -= SPAN;
            if (x < -16.0f - (SPAN - 160.0f)) x += SPAN;
            if (x < -16.0f) x += SPAN;
            traffic[i][v] = x;
        }
}

static void place_hedgehog(void)
{
    cell_x = START_X;
    cell_y = START_Y;
    px = (float)(cell_x * CELL);
    py = (float)(cell_y * CELL);
    hop = 0;
    furthest = START_Y;
}

static void new_round(void)
{
    round_no++;
    speed_scale = 1.0f + 0.15f * (float)(round_no - 1);
    burrow_x = 1 + pf8_rnd_int(14);
    place_hedgehog();
}

static void new_game(void)
{
    score = 0;
    lives = 3;
    round_no = 0;
    new_round();
    reset_traffic();
    state = PLAYING;
}

static void set_state(int s)
{
    state = s;
    state_timer = 0;
}

// Decimal digits of n into buf (no libc printf on the console).
static const char *number(int n, char *buf)
{
    char tmp[12];
    int len = 0;
    do {
        tmp[len++] = (char)('0' + n % 10);
        n /= 10;
    } while (n > 0);
    for (int i = 0; i < len; i++) buf[i] = tmp[len - 1 - i];
    buf[len] = 0;
    return buf;
}

static void print_centered(const char *s, int y, int col)
{
    int len = 0;
    while (s[len]) len++;
    pf8g_set_color(col);
    pf8g_print(s, 64 - len * 2, y);
}

// ---- update --------------------------------------------------------------------

static bool hit_by_traffic(void)
{
    int row = (int)pf8_flr((py + CELL / 2) / CELL);
    float left = px + 1.0f, right = px + 6.0f;
    for (int i = 0; i < LANES; i++) {
        if (lanes[i].row != row) continue;
        for (int v = 0; v < lanes[i].count; v++) {
            float x0 = traffic[i][v], x1 = x0 + (float)vehicle_width(lanes[i].kind) - 1.0f;
            if (right >= x0 && left <= x1) return true;
        }
    }
    return false;
}

static void try_move(int dx, int dy)
{
    int nx = cell_x + dx, ny = cell_y + dy;
    if (nx < 0 || nx > 15 || ny < HEDGE_ROW || ny > 15) return;
    bool burrow = ny == HEDGE_ROW && nx == burrow_x;
    if (!burrow && pf8g_fget_bit(pf8g_mget(nx, ny), FLAG_SOLID)) return;
    if (dx) facing_left = dx < 0;
    cell_x = nx;
    cell_y = ny;
    hop = 6;
    hop_dx = (float)(dx * CELL) / 6.0f;
    hop_dy = (float)(dy * CELL) / 6.0f;
}

static void update_playing(void)
{
    if (hop > 0) {
        px += hop_dx;
        py += hop_dy;
        if (--hop == 0) {
            px = (float)(cell_x * CELL);  // land exactly on the cell
            py = (float)(cell_y * CELL);
            if (cell_y < furthest) {
                score += 10 * (furthest - cell_y);
                furthest = cell_y;
            }
            if (cell_y == HEDGE_ROW) {
                score += 50 + 10 * round_no;
                set_state(HOME);
                return;
            }
        }
    } else if (pf8_btnp(PF8_LEFT, 0)) try_move(-1, 0);
    else if (pf8_btnp(PF8_RIGHT, 0)) try_move(1, 0);
    else if (pf8_btnp(PF8_UP, 0)) try_move(0, -1);
    else if (pf8_btnp(PF8_DOWN, 0)) try_move(0, 1);

    if (hit_by_traffic()) set_state(HIT);
}

void pf8_init(void)
{
    speed_scale = 1.0f;
    reset_traffic();
    place_hedgehog();
    set_state(TITLE);
}

void pf8_update(void)
{
    state_timer++;
    move_traffic();
    switch (state) {
    case TITLE:
    case GAME_OVER:
        if (state_timer > 30 && (pf8_btnp(PF8_X, 0) || pf8_btnp(PF8_O, 0))) new_game();
        break;
    case PLAYING:
        update_playing();
        break;
    case HIT:
        if (state_timer >= 60) {
            if (--lives == 0) {
                if (score > best) best = score;
                set_state(GAME_OVER);
            } else {
                place_hedgehog();
                set_state(PLAYING);
            }
        }
        break;
    case HOME:
        if (state_timer >= 45) {
            new_round();
            set_state(PLAYING);
        }
        break;
    }
}

// ---- draw ----------------------------------------------------------------------

static void draw_traffic(void)
{
    for (int i = 0; i < LANES; i++) {
        const lane *l = &lanes[i];
        bool left = l->speed < 0;
        for (int v = 0; v < l->count; v++) {
            int x = (int)pf8_flr(traffic[i][v]), y = l->row * CELL;
            if (l->kind == VAN) {
                pf8g_pal(7, l->colour, PF8G_PAL_DRAW);
                pf8g_spr(&(pf8g_spr_desc){.n = SPR_VAN, .x = x, .y = y, .w = 2, .flip_x = left});
                pf8g_pal(7, 7, PF8G_PAL_DRAW);
            } else {
                pf8g_pal(8, l->colour, PF8G_PAL_DRAW);
                int n = l->kind == CAR ? SPR_CAR : SPR_SCOOTER;
                pf8g_spr(&(pf8g_spr_desc){.n = n, .x = x, .y = y, .flip_x = left});
                pf8g_pal(8, 8, PF8G_PAL_DRAW);
            }
        }
    }
}

static void draw_hud(void)
{
    char buf[12];
    pf8g_set_color(1);
    pf8g_rectfill(0, 0, 127, 7);
    pf8g_set_color(6);
    pf8g_print("Score", 2, 1);
    pf8g_print("Round", 54, 1);
    pf8g_set_color(7);
    pf8g_print(number(score, buf), 24, 1);
    pf8g_print(number(round_no, buf), 76, 1);
    for (int i = 0; i < lives; i++) pf8g_spr(&(pf8g_spr_desc){.n = SPR_HEART, .x = 119 - i * 9, .y = 0});
}

static void draw_hedgehog(void)
{
    int x = (int)pf8_flr(px), y = (int)pf8_flr(py);
    if (state == HIT) {
        if ((state_timer / 4) % 2 == 0) pf8g_spr(&(pf8g_spr_desc){.n = SPR_BALL, .x = x, .y = y});
        return;
    }
    int n = hop > 0 ? SPR_HOP : SPR_HEDGEHOG;
    pf8g_spr(&(pf8g_spr_desc){.n = n, .x = x, .y = y, .flip_x = facing_left});
}

static void draw_panel(int y0, int y1)
{
    pf8g_set_color(1);
    pf8g_rectfill(12, y0, 115, y1);
    pf8g_set_color(6);
    pf8g_rect(12, y0, 115, y1);
}

void pf8_draw(void)
{
    char buf[12];
    pf8g_cls(0);
    pf8g_map(&(pf8g_map_desc){.cel_w = 16, .cel_h = 16});
    pf8g_spr(&(pf8g_spr_desc){.n = SPR_BURROW, .x = burrow_x * CELL, .y = HEDGE_ROW * CELL});
    draw_traffic();

    if (state == TITLE) {
        draw_panel(36, 84);
        print_centered("Hedgehog Crossing", 42, 10);
        pf8g_spr(&(pf8g_spr_desc){.n = SPR_HEDGEHOG, .x = 60, .y = 52});
        print_centered("Arrows move", 64, 6);
        if ((state_timer / 20) % 2 == 0) print_centered("Press X to start", 74, 7);
        return;
    }

    draw_hedgehog();
    draw_hud();

    if (state == HOME) print_centered("Home!", 60, 10);
    if (state == GAME_OVER) {
        draw_panel(40, 82);
        print_centered("Game over", 46, 8);
        pf8g_set_color(6);
        pf8g_print("Score", 40, 56);
        pf8g_print("Best", 40, 64);
        pf8g_set_color(7);
        pf8g_print(number(score, buf), 72, 56);
        pf8g_print(number(best, buf), 72, 64);
        if ((state_timer / 20) % 2 == 0) print_centered("Press X", 74, 7);
    }
}
