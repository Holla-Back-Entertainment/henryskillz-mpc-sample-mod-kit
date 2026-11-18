// Self-check for ctrl-hook.c's parser, remote SysEx and (HS_CTRLMODE only) hold timer.
//   kit build:   cc -Wall -Wextra -Werror -o /tmp/th test-ctrl-hook.c -ldl -lpthread && /tmp/th
//   HS card:     add -DHS_CTRLMODE (the SHIFT + encoder hold then closes the app once)
// HOLDS = kills a held SHIFT + encoder causes: 1 with controller mode, 0 in the kit.
#include <assert.h>
#include <signal.h>
#include <stdio.h>
static int kills;
#define kill(p, s) (kills++)
#define HOLD_MS 40
#ifdef HS_CTRLMODE
#define HOLDS 1
#else
#define HOLDS 0
#endif
#include "ctrl-hook.c"

static void wait_ms(int ms) { struct timespec t = {0, ms * 1000000L}; nanosleep(&t, NULL); }

// Feed one byte per call, like the app does; every byte must reach the app.
static void run(const unsigned char *in, int n) {
    for (int i = 0; i < n; i++) { unsigned char b = in[i]; assert(filter(&b, 1) == 1 && b == in[i]); }
}

int main(void) {
    const unsigned char plain[] = {0x90, 111, 127, 0x80, 111, 0};               // encoder press alone
    run(plain, 6); wait_ms(80); assert(kills == 0);
    const unsigned char tap[] = {0x90, 49, 127, 0x90, 111, 127, 0x80, 111, 0};  // SHIFT + quick encoder tap: stock job
    run(tap, 9); wait_ms(80); assert(kills == 0);
    const unsigned char letgo[] = {0x90, 111, 127, 0x80, 49, 0};                // press, SHIFT let go before the hold
    run(letgo, 6); wait_ms(80); assert(kills == 0);
    const unsigned char rel[] = {0x80, 111, 0};
    run(rel, 3);
    const unsigned char hold[] = {0x90, 49, 127, 0x90, 111, 127};               // SHIFT + encoder held
    run(hold, 6); wait_ms(10); assert(kills == 0); wait_ms(80); assert(kills == HOLDS);
    run(rel, 3); run(hold + 3, 3); wait_ms(80); assert(kills == HOLDS);             // fires only once
    const unsigned char fad[] = {0xB0, 20, 64, 16, 3, 20, 70};                  // fader, K1, fader: running status
    unsigned before = hs_fader_moves;
    run(fad, 7); assert(hs_fader_value == 70 && hs_fader_moves == before + 2);
    const unsigned char nrs[] = {0x90, 49, 0, 49, 127};                          // SHIFT up then down, running status
    run(nrs, 5); assert(shift == 1);
    // remote: SysEx -> queued panel bytes -> read by the app one byte per call
    const unsigned char on[] = {0xF0, 0x7D, 0x48, 0x53, 1, 82, 127, 0xF7}, off[] = {0xF0, 0x7D, 0x48, 0x53, 2, 82, 0xF7};
    const unsigned char other[] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};
    assert(remote_sysex(on, 8) && remote_sysex(off, 7) && !remote_sysex(other, 6));
    unsigned char got[6]; for (int i = 0; i < 6; i++) assert(take(got + i, 1) == 1);
    const unsigned char want[] = {0x90, 82, 127, 0x80, 82, 0};
    assert(!memcmp(got, want, 6)); assert(take(got, 1) == 0);
    const unsigned char pad[] = {0xF0, 0x7D, 0x48, 0x53, 4, 0x19, 37, 100, 0xF7}, prog[] = {0xF0, 0x7D, 0x48, 0x53, 4, 0x40, 5, 0, 0xF7};
    assert(remote_sysex(pad, 9) && remote_sysex(prog, 9));       // prog (C0) is ours but refused
    for (int i = 0; i < 3; i++) assert(take(got + i, 1) == 1);
    const unsigned char wantpad[] = {0x99, 37, 100}; assert(!memcmp(got, wantpad, 3)); assert(take(got, 1) == 0);
    puts(HOLDS ? "ctrl-hook (HS_CTRLMODE): all checks pass" : "ctrl-hook: all checks pass"); return 0;
}
