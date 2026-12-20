// pf8-run: the console daemon (milestone 5). Loads a .pf8 cart into the
// console in the PL, starts it, shows it on the screen, and passes the
// keyboard to it until the game ends. Run as root on the KV260 with the
// board design loaded (sudo xmutil loadapp pf8). docs/console-on-board.md
// explains it.
//
//   pf8-run [options] <cart.pf8>
//
//   --keyboard dev   the keyboard's evdev device (default: the first
//                    /dev/input/by-id/*-event-kbd, which is the KVM's)
//   --seed n         the game's random seed (default: from the clock)
//   --replay log     instead of the keyboard, M1's input log (tests/replays/),
//                    one frame at a time, with the log's seed
//   --stop n         with --replay: stop once frame n has been drawn, and
//                    keep it on the screen
//   --hold s         at the end, wait s seconds before putting the console
//                    back (with --stop: how long the frame stays)
//   --stay           at the end, leave the game's last frame on the screen
//
// Esc ends the game; so does Ctrl-C or the game exiting. Then the console is
// held, Linux's console comes back on the screen, and pf8-run prints how
// many frames ran. The game's debug text is printed as it comes.
//
// Keys, as on the desktop (desktop/window.c): arrows; Z, C or N for O; X, V
// or M for X. While the game runs the keyboard is grabbed: its keys go only
// to the game, not to Linux's console.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "pf8_board.h"
#include "pf8cart.h"

#define RAM_BYTES (128 * 1024)
#define CART_BYTES (128 * 1024)

static volatile sig_atomic_t stop_now;
static void on_signal(int sig)
{
    (void)sig;
    stop_now = 1;
}

static void usage(void)
{
    fputs("usage: pf8-run [--keyboard dev] [--seed n] [--replay log [--stop n]] [--hold s] [--stay] <cart.pf8>\n",
          stderr);
    exit(2);
}

static unsigned char *load_file(const char *path, size_t *n, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(1);
    }
    unsigned char *d = malloc(max + 1);
    if (!d) exit(1);
    *n = fread(d, 1, max + 1, f);
    fclose(f);
    if (*n > max) {
        fprintf(stderr, "pf8-run: %s is bigger than %zu bytes\n", path, max);
        exit(1);
    }
    return d;
}

static uint32_t word_at(const unsigned char *d, size_t n, size_t i)
{
    uint32_t w = 0;
    for (size_t k = 0; k < 4; k++)
        if (i + k < n) w |= (uint32_t)d[i + k] << (8 * k);
    return w;
}

// Print whatever debug text the game has written.
static void pump_text(volatile uint32_t *r)
{
    int any = 0;
    for (;;) {
        uint32_t t = pf8b_rd(r, PF8B_TEXT);
        if (!(t & 0x100)) break;
        putchar(t & 0xFF);
        any = 1;
    }
    if (any) fflush(stdout);
}

// ---- the keyboard --------------------------------------------------------------
// The first /dev/input/by-id entry ending in -event-kbd.
static char *find_keyboard(void)
{
    const char *dir = "/dev/input/by-id";
    DIR *d = opendir(dir);
    if (!d) return NULL;
    struct dirent *e;
    char *found = NULL;
    while ((e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n > 10 && !strcmp(e->d_name + n - 10, "-event-kbd")) {
            found = malloc(strlen(dir) + n + 2);
            sprintf(found, "%s/%s", dir, e->d_name);
            break;
        }
    }
    closedir(d);
    return found;
}

// PICO-8's button bits: 0 left, 1 right, 2 up, 3 down, 4 O, 5 X.
static int key_button(int code)
{
    switch (code) {
    case KEY_LEFT: return 0;
    case KEY_RIGHT: return 1;
    case KEY_UP: return 2;
    case KEY_DOWN: return 3;
    case KEY_Z: case KEY_C: case KEY_N: return 4;
    case KEY_X: case KEY_V: case KEY_M: return 5;
    default: return -1;
    }
}

int main(int argc, char **argv)
{
    const char *cart_path = NULL, *kbd_path = NULL, *replay_path = NULL;
    long stop_at = -1;
    double hold = 0;
    int stay = 0, have_seed = 0;
    uint32_t seed = 0;
    for (int i = 1; i < argc; i++) {
        int more = i + 1 < argc;
        if (!strcmp(argv[i], "--keyboard") && more) kbd_path = argv[++i];
        else if (!strcmp(argv[i], "--seed") && more) seed = (uint32_t)strtoul(argv[++i], NULL, 0), have_seed = 1;
        else if (!strcmp(argv[i], "--replay") && more) replay_path = argv[++i];
        else if (!strcmp(argv[i], "--stop") && more) stop_at = atol(argv[++i]);
        else if (!strcmp(argv[i], "--hold") && more) hold = atof(argv[++i]);
        else if (!strcmp(argv[i], "--stay")) stay = 1;
        else if (!cart_path && argv[i][0] != '-') cart_path = argv[i];
        else usage();
    }
    if (!cart_path || (stop_at >= 0 && !replay_path)) usage();

    // ---- the cart, and what goes into program RAM ----
    size_t cart_n;
    unsigned char *cart = load_file(cart_path, &cart_n, CART_BYTES);
    if (cart_n < 4 || memcmp(cart, "PF8", 4)) {
        fprintf(stderr, "pf8-run: %s is not a .pf8 cart\n", cart_path);
        return 1;
    }
    const char *err = pf8cart_check_loadable(cart, cart_n);
    if (err) {
        fprintf(stderr, "pf8-run: %s: cart refused: %s\n", cart_path, err);
        return 1;
    }
    static unsigned char image[RAM_BYTES];
    for (uint32_t i = 0; i < pf8cart_section_count(cart); i++) {
        pf8cart_section s = pf8cart_section_at(cart, i);
        if (s.type == PF8CART_CODE) memcpy(image + s.load_addr, cart + s.offset, s.size);
    }

    // ---- the input: a recording, or the keyboard ----
    unsigned char *replay = NULL;
    size_t replay_n = 0;
    int kbd = -1;
    if (replay_path) {
        replay = load_file(replay_path, &replay_n, 1 << 24);
        if (replay_n < 12 || memcmp(replay, "PF8I", 4)) {
            fprintf(stderr, "pf8-run: %s is not an input log\n", replay_path);
            return 1;
        }
        if (!have_seed) seed = word_at(replay, replay_n, 8), have_seed = 1;
    } else {
        char *found = kbd_path ? NULL : find_keyboard();
        if (!kbd_path) kbd_path = found;
        if (!kbd_path) {
            fputs("pf8-run: no keyboard found in /dev/input/by-id (give one with --keyboard)\n", stderr);
            return 1;
        }
        kbd = open(kbd_path, O_RDONLY | O_NONBLOCK);
        if (kbd < 0) {
            perror(kbd_path);
            return 1;
        }
    }
    if (!have_seed) seed = (uint32_t)time(NULL) ^ (uint32_t)getpid() << 16;

    // ---- load and start ----
    volatile uint32_t *r = pf8b_open();
    if (!(pf8b_rd(r, PF8B_STATUS) & PF8B_STATUS_LOCKED)) {
        fputs("pf8-run: the pixel clock is not locked\n", stderr);
        return 1;
    }
    const uint32_t base = PF8B_CONTROL_VIDEO_ON | PF8B_CONTROL_FROM_CPU | (replay ? PF8B_CONTROL_REPLAY : 0);
    // Hold everything; the CPU is "running" for the first write so that its
    // reset falls, then held for loading (pf8_board_core.sv). TICK_LIMIT and
    // BUTTONS keep whatever the last game left in them, so set them before
    // the console leaves reset: otherwise a tick can slip through first.
    pf8b_wr(r, PF8B_CONTROL, base | PF8B_CONTROL_GPU_RESET | PF8B_CONTROL_RUN);
    pf8b_wr(r, PF8B_CONTROL, base | PF8B_CONTROL_GPU_RESET);
    pf8b_wr(r, PF8B_TICK_LIMIT, 0);
    pf8b_wr(r, PF8B_BUTTONS, 0);
    pf8b_wr(r, PF8B_CONTROL, base);
    double t_load = pf8b_now();
    pf8b_wr(r, PF8B_LOAD_ADDR, 0);
    for (size_t i = 0; i < RAM_BYTES; i += 4) pf8b_wr(r, PF8B_LOAD_DATA, word_at(image, RAM_BYTES, i));
    pf8b_wr(r, PF8B_LOAD_ADDR, 0x8000);
    for (size_t i = 0; i < cart_n; i += 4) pf8b_wr(r, PF8B_LOAD_DATA, word_at(cart, cart_n, i));
    pf8b_wr(r, PF8B_SEED, seed);
    pf8b_wr(r, PF8B_BOOT_ADDR, pf8cart_entry(cart));
    if (pf8b_rd(r, PF8B_LOAD_ADDR) != 0x8000 + (cart_n + 3) / 4) {
        fputs("pf8-run: loading went wrong (LOAD_ADDR did not reach the end of the cart)\n", stderr);
        return 1;
    }
    printf("pf8-run: %s loaded in %.0f ms (%zu bytes); seed 0x%08x\n", cart_path, (pf8b_now() - t_load) * 1e3,
           cart_n, seed);
    if (replay && pf8b_rd(r, PF8B_FRAME) != 0) {
        fprintf(stderr, "pf8-run: FRAME is %u before the start, not 0\n", pf8b_rd(r, PF8B_FRAME));
        return 1;
    }
    if (!pf8b_is_live() && !pf8b_live()) return 1;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    if (kbd >= 0 && ioctl(kbd, EVIOCGRAB, 1) < 0) perror("pf8-run: grabbing the keyboard");
    // Key events stamped by the monotonic clock, the one pf8b_now reads, so
    // the time from a key to the screen can be measured (M5-I4).
    int clock_id = CLOCK_MONOTONIC;
    if (kbd >= 0 && ioctl(kbd, EVIOCSCLOCKID, &clock_id) < 0) perror("pf8-run: the keyboard's clock");
    uint32_t f0 = pf8b_rd(r, PF8B_FRAME);
    double t0 = pf8b_now(), t_watch = t0;
    pf8b_wr(r, PF8B_CONTROL, base | PF8B_CONTROL_RUN);
    if (kbd >= 0) puts("pf8-run: playing; Esc ends the game");
    fflush(stdout);

    // ---- run ----
    int held_keys[KEY_MAX + 1] = {0};
    long k = 0;               // replay: the frame whose buttons go in next
    int stopped = 0;          // replay: --stop reached
    uint32_t exit_word = 0;
    double stop_until = 0, t_stopped = 0;
    // Replay: how long the game took over each frame, from seeing the tick
    // to seeing its FLIP done (so a little more than the game's own time).
    uint32_t tick_c = 0;
    double draw_total = 0, draw_worst = 0;
    long worst_k = 0, slow = 0;
    // Keyboard: for each key press, the time from the key event to BUTTONS
    // written, and to the frame that first saw it going on screen (M5-I4).
    // A press written while FRAME is f is latched at tick f + 1. The game
    // then draws that frame: the next FLIP after the tick is its frame
    // (FLIPS need not equal FRAME: a tick that came while the game was
    // starting up was skipped). It is on screen once GPU_SHOWN reaches that
    // FLIP's number. While a press is followed, the loop does not sleep, so
    // each step is seen within microseconds.
    enum { PENDING = 16 };
    double pend_t[PENDING];
    uint32_t pend_tick[PENDING], pend_base[PENDING], pend_flip[PENDING];
    int pend_state[PENDING];   // 0 waiting for the tick, 1 for the FLIP, 2 for the screen
    int npend = 0;
    long presses = 0;
    double lat_total = 0, lat_min = 1e9, lat_max = 0, write_total = 0;
    while (!stop_now) {
        pump_text(r);
        exit_word = pf8b_rd(r, PF8B_EXIT);
        if (exit_word & PF8B_EXITED) break;
        if (pf8b_now() - t_watch > 0.5) {
            t_watch = pf8b_now();
            if (pf8b_went_live() && !pf8b_still_ours()) {
                puts("pf8-run: the display driver took the screen back: switching to live video again");
                pf8b_live();
            }
        }
        if (replay) {
            if (stopped) {
                if (hold > 0 && pf8b_now() > stop_until) break;
                usleep(10000);
                continue;
            }
            // Once the game has drawn frame k (it flips once a frame, so
            // GPU_FLIPS reaches k), frame k's buttons, then allow tick k + 1
            // (milestone 5, 4.6). Waiting for the drawing too means a slow
            // frame cannot lose a tick, however slow.
            uint32_t now_frame = pf8b_rd(r, PF8B_FRAME);
            if (now_frame == (uint32_t)k && k > 0 && !tick_c) tick_c = pf8b_rd(r, PF8B_CYCLES);
            if (now_frame == (uint32_t)k && pf8b_rd(r, PF8B_GPU_FLIPS) >= (uint32_t)k) {
                if (k > 0) {
                    double ms = (uint32_t)(pf8b_rd(r, PF8B_CYCLES) - tick_c) / 100e3;
                    draw_total += ms;
                    if (ms > draw_worst) draw_worst = ms, worst_k = k;
                    if (ms > 16.0) slow++;
                    tick_c = 0;
                }
                if (stop_at >= 0 && k == stop_at) {
                    // The frame is drawn; wait for it to be on the screen.
                    uint32_t flips = pf8b_rd(r, PF8B_GPU_FLIPS);
                    while (pf8b_rd(r, PF8B_GPU_SHOWN) != flips && !stop_now) usleep(1000);
                    printf("pf8-run: stopped after %ld frames; on screen: the GPU's frame %u "
                           "(index %u in the desktop's --record-frames file)\n",
                           k, flips, flips - 1);
                    fflush(stdout);
                    stopped = 1;
                    t_stopped = pf8b_now();
                    stop_until = t_stopped + hold;
                    if (hold <= 0) stop_until = 1e300;
                    continue;
                }
                size_t at = 12 + (size_t)k;
                pf8b_wr(r, PF8B_BUTTONS, at < replay_n ? replay[at] : 0);
                pf8b_wr(r, PF8B_TICK_LIMIT, (uint32_t)k + 1);
                k++;
            }
            if (12 + (size_t)k > replay_n + 60 && stop_at < 0) break;   // a second past the end of the log
            usleep(500);
            continue;
        }
        // The keyboard. BUTTONS holds the keys down now; PRESSED adds each
        // press until the next tick, so a press shorter than a frame still
        // counts (milestone 5, 4.5).
        if (npend) {
            uint32_t frame = pf8b_rd(r, PF8B_FRAME), flips = pf8b_rd(r, PF8B_GPU_FLIPS);
            uint32_t shown = pf8b_rd(r, PF8B_GPU_SHOWN);
            double now = pf8b_now();
            int keep = 0;
            for (int i = 0; i < npend; i++) {
                if (pend_state[i] == 0 && (int32_t)(frame - pend_tick[i]) >= 0) pend_base[i] = flips, pend_state[i] = 1;
                else if (pend_state[i] == 1 && flips != pend_base[i]) pend_flip[i] = flips, pend_state[i] = 2;
                if (pend_state[i] == 2 && (int32_t)(shown - pend_flip[i]) >= 0) {
                    double ms = (now - pend_t[i]) * 1e3;
                    lat_total += ms;
                    if (ms < lat_min) lat_min = ms;
                    if (ms > lat_max) lat_max = ms;
                    presses++;
                    continue;
                }
                pend_t[keep] = pend_t[i];
                pend_tick[keep] = pend_tick[i];
                pend_base[keep] = pend_base[i];
                pend_flip[keep] = pend_flip[i];
                pend_state[keep++] = pend_state[i];
            }
            npend = keep;
        }
        struct pollfd pfd = {.fd = kbd, .events = POLLIN};
        if (poll(&pfd, 1, npend ? 0 : 5) < 0 && errno != EINTR) break;
        struct input_event ev[64];
        ssize_t got = read(kbd, ev, sizeof ev);
        if (got < 0 && errno != EAGAIN && errno != EINTR) {
            perror("pf8-run: the keyboard");
            break;
        }
        int changed = 0, quit = 0;
        uint32_t pressed = 0;
        double first_press = 0;
        for (ssize_t i = 0; got > 0 && i < got / (ssize_t)sizeof ev[0]; i++) {
            if (ev[i].type != EV_KEY || ev[i].code > KEY_MAX || ev[i].value == 2) continue;
            if (ev[i].code == KEY_ESC && ev[i].value == 1) quit = 1;
            held_keys[ev[i].code] = ev[i].value;
            int b = key_button(ev[i].code);
            if (b < 0) continue;
            changed = 1;
            if (ev[i].value == 1) {
                if (!pressed) first_press = ev[i].input_event_sec + ev[i].input_event_usec * 1e-6;
                pressed |= 1u << b;
            }
        }
        if (quit) break;
        if (changed) {
            uint32_t held = 0;
            for (int c = 0; c <= KEY_MAX; c++)
                if (held_keys[c] && key_button(c) >= 0) held |= 1u << key_button(c);
            if (pressed) pf8b_wr(r, PF8B_PRESSED, pressed);
            pf8b_wr(r, PF8B_BUTTONS, held);
            if (pressed && npend < PENDING) {
                write_total += pf8b_now() - first_press;
                pend_t[npend] = first_press;
                pend_tick[npend] = pf8b_rd(r, PF8B_FRAME) + 1;
                pend_state[npend++] = 0;
            }
        }
    }

    // ---- the end ----
    uint32_t frames = pf8b_rd(r, PF8B_FRAME) - f0;
    double secs = (stopped ? t_stopped : pf8b_now()) - t0;
    pf8b_wr(r, PF8B_CONTROL, PF8B_CONTROL_VIDEO_ON | PF8B_CONTROL_FROM_CPU);   // the CPU held
    pump_text(r);
    if (kbd >= 0) {
        ioctl(kbd, EVIOCGRAB, 0);
        close(kbd);
    }
    printf("pf8-run: %u frames in %.2f s (%.2f a second)", frames, secs, secs > 0 ? frames / secs : 0.0);
    if (exit_word & PF8B_EXITED) printf("; the game exited with code %u", exit_word & ~PF8B_EXITED);
    uint32_t bad = pf8b_rd(r, PF8B_BAD_ACCESS), lost = pf8b_rd(r, PF8B_TEXT_DROPPED);
    if (bad) printf("; %u bad accesses", bad);
    if (lost) printf("; %u characters of text lost", lost);
    putchar('\n');
    if (replay && k > 1)
        printf("pf8-run: each frame, from its tick to its FLIP done: mean %.2f ms, worst %.2f ms (frame %ld); "
               "%ld over 16 ms\n", draw_total / (k - 1), draw_worst, worst_k, slow);
    if (presses)
        printf("pf8-run: %ld key presses; from the key event to BUTTONS written: mean %.2f ms; "
               "to its frame going on screen: mean %.1f ms, %.1f to %.1f ms\n",
               presses, write_total / presses * 1e3, lat_total / presses, lat_min, lat_max);
    if (!replay && hold > 0) usleep((useconds_t)(hold * 1e6));
    if (!stay && !pf8b_restore()) return 1;
    return bad ? 3 : 0;
}
