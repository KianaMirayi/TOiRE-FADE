/* The smallest App that uses MIDI in both directions. tools/bench/selftest:
 *   - a SysEx or a 3-byte message that arrives is sent back, so the bench shows it on MIDI out;
 *   - every detent of encoder 2 sends a 14-bit fader move on MIDI channel 1;
 *   - the screen counts what happened. */
#include <resona/platform.h>

static const resona_platform *P;
static unsigned notes, back, turns;
static unsigned fader = 8192;

static void draw(void)
{
    uint16_t *px;
    uint32_t stride;
    resona_ui *ui = P->screen_begin(&px, &stride);
    char line[48];
    ui->clear(ui->ctx, RESONA_RGB(8, 10, 16));
    ui->text(ui->ctx, 10, 12, 3, RESONA_RGB(240, 240, 240), "BENCH SELFTEST");
    P->format(line, sizeof line, "in %u  echo %u  turns %u", notes, back, turns);
    ui->text(ui->ctx, 10, 60, 2, RESONA_RGB(120, 220, 255), line);
    P->format(line, sizeof line, "fader %u", fader);
    ui->text(ui->ctx, 10, 96, 2, RESONA_RGB(255, 180, 80), line);
    P->screen_present(0, 0, 0, 0);
    (void)stride;
    (void)px;
}

static int init(void *state, const resona_platform *p)
{
    (void)state;
    P = p;
    P->input_config(RESONA_INPUT_CUSTOMIZE, RESONA_INPUT_PRESS_ON_DOWN);
    draw();
    return 0;
}

static void send_fader(void)
{
    uint8_t m[3] = {0xE0, (uint8_t)(fader & 0x7F), (uint8_t)((fader >> 7) & 0x7F)};
    P->midi_send(RESONA_MIDI_USB, m, sizeof m);
}

static void event(void *state, const resona_app_event *ev)
{
    (void)state;
    if (ev->kind == RESONA_APP_EV_MIDI) {
        ++notes;
        if (P->midi_send(ev->u.midi.port, ev->u.midi.data, ev->u.midi.len) == RESONA_OK) ++back;
        draw();
    } else if (ev->kind == RESONA_APP_EV_INPUT && ev->u.input.kind == RESONA_EVENT_TURN) {
        int32_t d = ev->u.input.value * 16;
        if (d < 0 && fader < (unsigned)-d) fader = 0;
        else if (d > 0) fader = fader + (unsigned)d > 16383 ? 16383 : fader + (unsigned)d;
        else fader += (unsigned)d;
        ++turns;
        send_fader();
        draw();
    }
}

static void frame(void *state, uint32_t ms)
{
    (void)state;
    (void)ms;
}

static const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    RESONA_APP_ID, RESONA_APP_NAME, RESONA_APP_VERSION,
    0U, 0U,
    init, event, frame,
};

const resona_app *resona_app_get(void)
{
    return &kApp;
}
