/* Animated GIF logos. Shared by the Mac, Windows and Linux apps.
 *
 * logo_gif_decode() turns a GIF file into whole frames as they appear on screen (each frame drawn
 * over the ones before it, with the GIF's own transparency and disposal rules), scaled down so the
 * long side is at most `max_side`. Frames are straight (not premultiplied) RGBA, 8 bits per
 * channel, rows top to bottom, one after another in `rgba`. */
#ifndef DROPOCALYPSE_LOGO_GIF_H
#define DROPOCALYPSE_LOGO_GIF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int width, height;
    int frame_count;
    uint8_t* rgba;      /* frame_count * width * height * 4 bytes */
    int* delays_ms;     /* how long each frame stays up, in milliseconds (at least 20) */
} logo_gif;

/* 1 when `data` starts like a GIF file. */
int logo_is_gif(const uint8_t* data, size_t size);

/* Decodes the whole animation. Stops after `max_frames` frames, or earlier when the frames would
 * need more than `max_bytes` of memory. Returns 1 on success (at least one frame); free the result
 * with logo_gif_free(). */
int logo_gif_decode(const uint8_t* data, size_t size, int max_side, int max_frames, size_t max_bytes,
                    logo_gif* out);
void logo_gif_free(logo_gif* gif);

/* Gets decoded frames ready to show as a logo: clear_mode 1 makes the background transparent (2:
 * also enclosed areas, see logo_background.h), then every frame is cropped to one box around what
 * is visible in any frame, padded by `pad_fraction` of the longer side (room for the glow), and
 * premultiplied. Changes width/height/rgba in place. Returns 1 on success. */
int logo_gif_prepare(logo_gif* gif, int clear_mode, float pad_fraction);

/* The frame showing `ms` milliseconds into the looping animation. */
int logo_gif_frame_at(const int* delays_ms, int frame_count, double ms);

#ifdef __cplusplus
}
#endif

#endif
