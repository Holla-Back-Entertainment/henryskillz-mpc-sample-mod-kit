// ctrl-hook.so (HS Remote, control): preloaded into the MPC app by the patched qol-run.sh, only when
// autorun/hs/remote.on is on the card. It passes every panel byte through unchanged and adds:
//
// Remote (HS Remote app): a SysEx F0 7D 48 53 <cmd> <a> [<b>] F7 arriving on any MIDI input the app reads
// through the ALSA sequencer (USB-C gadget, DIN) is turned into panel bytes the app reads as if the
// button was pressed. 01 nn vv = note on, 02 nn = note off, 03 cc vv = CC (7D = non-commercial ID),
// 04 ss d1 d2 = any 3-byte channel message with status ss|80 (pads are 99/89: channel 10).
// The app waits on the panel with poll(), so the panel's poll set gets an extra eventfd that wakes it.
//
// Hooks alsa-lib's snd_rawmidi_open / _read / _tread / _poll_descriptors* and snd_seq_event_input.
//
// Controller mode (HS_CTRLMODE builds only, NOT in the kit): holding SHIFT + encoder press for HOLD_MS
// asks the launcher for a Push 2 session and closes the app. The kit's launcher has no such session, so
// the kit builds without HS_CTRLMODE and a SHIFT + encoder hold keeps its stock job.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <fcntl.h>
#include <pthread.h>
#include <poll.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define REQUEST "/run/ctrlmode.request"
#define SHIFT_NOTE 49
#define ENC_PRESS_NOTE 111
#ifndef HOLD_MS
#define HOLD_MS 1500
#endif

typedef struct _snd_rawmidi snd_rawmidi_t;
static snd_rawmidi_t *panel;
static int shift, enc;
static unsigned hold_gen;                   // bumped on every SHIFT/encoder change: cancels a pending hold

static void logf_(const char *fmt, const char *s) {
    FILE *f = fopen("/tmp/ctrl-hook.log", "a");
    if (f) { fprintf(f, fmt, s); fputc('\n', f); fclose(f); }
}

// Card number of "Control Surface" from /proc/asound/cards (lines " N [Surface        ]: ...").
static int surface_card(void) {
    FILE *f = fopen("/proc/asound/cards", "r"); char l[256]; int n, card = -1;
    if (!f) return -1;
    while (fgets(l, sizeof l, f)) if (sscanf(l, " %d [", &n) == 1 && strstr(l, "Control Surface")) { card = n; break; }
    fclose(f);
    return card;
}

static int is_panel_name(const char *name) {
    if (!name) return 0;
    if (strstr(name, "Surface")) return 1;
    int card; return sscanf(name, "hw:%d", &card) == 1 && card == surface_card();
}

int snd_rawmidi_open(snd_rawmidi_t **in, snd_rawmidi_t **out, const char *name, int mode) {
    static int (*real)(snd_rawmidi_t **, snd_rawmidi_t **, const char *, int);
    if (!real) real = (int (*)(snd_rawmidi_t **, snd_rawmidi_t **, const char *, int))dlsym(RTLD_NEXT, "snd_rawmidi_open");
    int r = real(in, out, name, mode);
    logf_("open %s", name ? name : "(null)");
    if (r == 0 && in && *in && is_panel_name(name)) { panel = *in; logf_("panel input = %s", name); }
    return r;
}

// The app reads the panel ONE BYTE per call (tread, seen in the lab), so this is a passive byte-stream
// parser: it follows SHIFT, the encoder press and the fader, and passes every byte on unchanged.
static unsigned char st, d1; static int nd;

// The fader's position, for effects that read it through weak references (none in the kit yet).
// Only observed: CC20 still reaches the app unchanged.
#define FADER_CC 20
volatile int hs_fader_value = -1;
volatile unsigned hs_fader_moves;

#ifdef HS_CTRLMODE
static void fire(void) {
    static int fired;
    if (fired) return;
    fired = 1;
    int fd = open(REQUEST, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
    logf_("%s", "SHIFT+encoder held: controller mode requested, closing app");
    kill(getpid(), SIGTERM);
}

static void *hold_wait(void *arg) {
    unsigned gen = (unsigned)(uintptr_t)arg;
    struct timespec t = {HOLD_MS / 1000, (HOLD_MS % 1000) * 1000000L};
    nanosleep(&t, NULL);
    if (__atomic_load_n(&hold_gen, __ATOMIC_ACQUIRE) == gen) fire();   // nothing changed: still held
    return NULL;
}

static void start_hold(unsigned gen) {
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, hold_wait, (void *)(uintptr_t)gen)) logf_("%s", "hold: no thread");
    pthread_attr_destroy(&a);
}
#endif

static void track(unsigned char c) {
    if (c >= 0xF8) return;                                       // realtime bytes keep running status
    if (c & 0x80) { st = c; nd = 0; return; }
    if (st < 0x80 || st >= 0xF0 || (st & 0xE0) == 0xC0) return;  // sysex/common, 1-byte program/pressure
    if (nd == 0) { d1 = c; nd = 1; return; }
    nd = 0;                                                      // complete; running status keeps st
    if ((st == 0x90 || st == 0x80) && (d1 == SHIFT_NOTE || d1 == ENC_PRESS_NOTE)) {
        int on = st == 0x90 && c;
        if (d1 == SHIFT_NOTE) shift = on; else enc = on;
        unsigned gen = __atomic_add_fetch(&hold_gen, 1, __ATOMIC_ACQ_REL);
#ifdef HS_CTRLMODE
        if (shift && enc) start_hold(gen);
#else
        (void)gen;
#endif
    }
    if ((st & 0xF0) == 0xB0 && d1 == FADER_CC) { hs_fader_value = c; hs_fader_moves++; }
}

static ssize_t filter(unsigned char *b, ssize_t n) {
    for (ssize_t i = 0; i < n; i++) track(b[i]);
    return n;
}

// ---- remote: injected panel bytes ----
static pthread_mutex_t qlock = PTHREAD_MUTEX_INITIALIZER;
static unsigned char q[256]; static unsigned qh, qt;   // ring; full = drop (ponytail: 85 messages deep)
static int efd = -1;

static void wake_fd(void) { if (efd < 0) efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); }

static void inject(const unsigned char *m, int n) {
    pthread_mutex_lock(&qlock);
    for (int i = 0; i < n && (unsigned char)(qt + 1) != qh; i++) q[qt] = m[i], qt = (unsigned char)(qt + 1);
    pthread_mutex_unlock(&qlock);
    uint64_t one = 1; if (efd >= 0 && write(efd, &one, 8) < 0) logf_("%s", "remote: wake failed");
}

static ssize_t take(unsigned char *b, size_t size) {    // queued bytes, at most size; resets the eventfd when empty
    ssize_t o = 0;
    pthread_mutex_lock(&qlock);
    while ((size_t)o < size && qh != qt) b[o++] = q[qh], qh = (unsigned char)(qh + 1);
    if (qh == qt && efd >= 0) { uint64_t v; if (read(efd, &v, 8) < 0) { /* already reset */ } }
    pthread_mutex_unlock(&qlock);
    return o;
}

// Parse one remote SysEx (whole message, F0..F7). Returns 1 if it was ours.
static int remote_sysex(const unsigned char *m, unsigned n) {
    if (n < 7 || m[0] != 0xF0 || m[1] != 0x7D || m[2] != 0x48 || m[3] != 0x53 || m[n - 1] != 0xF7) return 0;
    unsigned char out[3]; int k = 0;
    if (m[4] == 1 && n >= 8) { out[0] = 0x90; out[1] = m[5]; out[2] = m[6]; k = 3; }
    else if (m[4] == 2)      { out[0] = 0x80; out[1] = m[5]; out[2] = 0;    k = 3; }
    else if (m[4] == 3 && n >= 8) { out[0] = 0xB0; out[1] = m[5]; out[2] = m[6]; k = 3; }
    else if (m[4] == 4 && n >= 9 && (m[5] & 0x70) != 0x40 && (m[5] & 0x70) != 0x50 && m[5] < 0x70) {  // no Cx/Dx (2-byte), no Fx
        out[0] = m[5] | 0x80; out[1] = m[6]; out[2] = m[7]; k = 3;
    }
    if (k) inject(out, k);
    return 1;
}

int snd_rawmidi_poll_descriptors_count(snd_rawmidi_t *rm) {
    static int (*real)(snd_rawmidi_t *);
    if (!real) real = (int (*)(snd_rawmidi_t *))dlsym(RTLD_NEXT, "snd_rawmidi_poll_descriptors_count");
    int n = real(rm);
    return rm == panel && n >= 0 ? n + 1 : n;
}

int snd_rawmidi_poll_descriptors(snd_rawmidi_t *rm, struct pollfd *pfds, unsigned int space) {
    static int (*real)(snd_rawmidi_t *, struct pollfd *, unsigned int);
    if (!real) real = (int (*)(snd_rawmidi_t *, struct pollfd *, unsigned int))dlsym(RTLD_NEXT, "snd_rawmidi_poll_descriptors");
    int n = real(rm, pfds, space);
    if (rm != panel || n < 0 || (unsigned)n >= space) return n;
    wake_fd(); if (efd < 0) return n;
    pfds[n].fd = efd; pfds[n].events = POLLIN; pfds[n].revents = 0;
    logf_("%s", "remote: wake fd added to panel poll set");
    return n + 1;
}

int snd_rawmidi_poll_descriptors_revents(snd_rawmidi_t *rm, struct pollfd *pfds, unsigned int nfds, unsigned short *revents) {
    static int (*real)(snd_rawmidi_t *, struct pollfd *, unsigned int, unsigned short *);
    if (!real) real = (int (*)(snd_rawmidi_t *, struct pollfd *, unsigned int, unsigned short *))dlsym(RTLD_NEXT, "snd_rawmidi_poll_descriptors_revents");
    if (rm != panel || nfds < 2) return real(rm, pfds, nfds, revents);
    unsigned short r = 0;                    // alsa-lib only accepts one fd: fold ours in
    for (unsigned i = 0; i < nfds; i++) r |= pfds[i].revents;
    *revents = r;
    return 0;
}

// The sequencer side: the app reads USB/DIN MIDI as seq events. Ours are SysEx (type 130), data.ext at 16.
typedef struct _snd_seq snd_seq_t;
int snd_seq_event_input(snd_seq_t *seq, void **ev) {
    static int (*real)(snd_seq_t *, void **);
    if (!real) real = (int (*)(snd_seq_t *, void **))dlsym(RTLD_NEXT, "snd_seq_event_input");
    int r = real(seq, ev);
    if (r >= 0 && ev && *ev && ((unsigned char *)*ev)[0] == 130) {
        unsigned len; const unsigned char *p; memcpy(&len, (char *)*ev + 16, 4); memcpy(&p, (char *)*ev + 20, sizeof p);
        if (p && len < 64 && remote_sysex(p, len)) logf_("%s", "remote: sysex in");
    }
    return r;
}

ssize_t snd_rawmidi_read(snd_rawmidi_t *rm, void *buf, size_t size) {
    static ssize_t (*real)(snd_rawmidi_t *, void *, size_t);
    if (!real) real = (ssize_t (*)(snd_rawmidi_t *, void *, size_t))dlsym(RTLD_NEXT, "snd_rawmidi_read");
    if (rm == panel) { ssize_t k = take(buf, size); if (k > 0) return filter(buf, k); }
    ssize_t r = real(rm, buf, size);
    if (rm != panel || r <= 0) return r;
    return filter(buf, r);
}

ssize_t snd_rawmidi_tread(snd_rawmidi_t *rm, struct timespec *ts, void *buf, size_t size) {
    static ssize_t (*real)(snd_rawmidi_t *, struct timespec *, void *, size_t);
    if (!real) real = (ssize_t (*)(snd_rawmidi_t *, struct timespec *, void *, size_t))dlsym(RTLD_NEXT, "snd_rawmidi_tread");
    if (rm == panel) {
        ssize_t k = take(buf, size);
        if (k > 0) { if (ts) clock_gettime(CLOCK_MONOTONIC, ts); return filter(buf, k); }
    }
    ssize_t r = real(rm, ts, buf, size);
    if (rm != panel || r <= 0) return r;
    return filter(buf, r);
}
