/*
 * 1a: load a WAV from the Ultimate's SD card into the REU and play it on
 * Ultimate Audio. No networking.
 *
 * Keep string literals lowercase: cc65 turns uppercase into PETSCII graphics.
 */
#include <conio.h>
#include <stdio.h>
#include <ultimate.h>

#define WAV_PATH "/sd/facey64/hello.wav"

static ultimate_audio_voice voice;

static int check(const char *step, uint8_t err)
{
    printf("%s: %s\n", step, ultimate_strerror(err));
    return err == ULTIMATE_OK;
}

int main(void)
{
    char key;

    clrscr();
    printf("facey64 1a\n\n");

    if (!check("command interface", ultimate_init()))
        return 1;
    if (!ultimate_reu_available()) {
        printf("no reu: enable it in the f2 menu\n");
        return 1;
    }
    if (!check("ultimate audio", ultimate_audio_init()))
        return 1;
    if (!check("load wav", ultimate_audio_load_wav(WAV_PATH, 0UL, &voice)))
        return 1;

    voice.channel = 0;
    voice.volume = UA_VOLUME_MAX;
    voice.pan = UA_PAN_CENTER;

    printf("\nspace = play, q = quit\n");
    while ((key = cgetc()) != 'q') {
        if (key != ' ')
            continue;
        /* configure stops the channel first, so this also restarts it */
        if (check("configure", ultimate_audio_configure(&voice)))
            check("play", ultimate_audio_start(voice.channel, voice.flags));
    }

    ultimate_audio_stop(voice.channel);
    return 0;
}
