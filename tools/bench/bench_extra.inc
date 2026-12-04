/* ---- bench entry points (desktop only, appended to the model copy) -------------------- */
extern int bench_midi_open(const char *, const char *);
extern int bench_midi_in_poll(uint8_t *, uint32_t);
extern void bench_midi_close(void);

RESONA_EXPORT int resona_bench_open(const char *out_match, const char *in_match)
{
    return bench_midi_open(out_match, in_match);
}
RESONA_EXPORT void resona_bench_close(void)
{
    bench_midi_close();
}
/* One incoming message, delivered the way the Box delivers it. */
RESONA_EXPORT int resona_bench_midi(uint32_t port, const uint8_t *data, uint32_t n)
{
    if (!data || !n || n > RESONA_APP_MIDI_EVENT_MAX_BYTES || port > RESONA_MIDI_UART || app_stopped) return RESONA_ERR_ARG;
    resona_app_event ev = {0};
    ev.kind = RESONA_APP_EV_MIDI;
    ev.time_ms = now_ms;
    ev.u.midi.port = port;
    ev.u.midi.len = n;
    ev.u.midi.data = data;
    post(&ev);
    drain();
    return RESONA_OK;
}
/* Raw press/release of an encoder: what RESONA_APP_EV_KEY carries. */
RESONA_EXPORT void resona_bench_key(uint32_t key, uint32_t down)
{
    resona_app_event ev = {0};
    if (app_stopped) return;
    ev.kind = RESONA_APP_EV_KEY;
    ev.time_ms = now_ms;
    ev.u.key.key = key;
    ev.u.key.down = down;
    post(&ev);
    drain();
}
/* Move whatever the MIDI input port collected into the App's queue. */
RESONA_EXPORT int resona_bench_pump(void)
{
    uint8_t buf[RESONA_APP_MIDI_EVENT_MAX_BYTES];
    int n, count = 0;
    while ((n = bench_midi_in_poll(buf, sizeof buf)) > 0) {
        if (resona_bench_midi(RESONA_MIDI_USB, buf, (uint32_t)n) == RESONA_OK) ++count;
    }
    return count;
}
RESONA_EXPORT int resona_bench_stopped(void)
{
    return app_stopped;
}
