/* Making a logo's plain background transparent. Shared by the Mac, Windows and Linux apps (the
 * phone page in page.html does the same in JavaScript before it uploads).
 *
 * Images are straight (not premultiplied) RGBA, 8 bits per channel, rows top to bottom. */
#ifndef DROPOCALYPSE_LOGO_BACKGROUND_H
#define DROPOCALYPSE_LOGO_BACKGROUND_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when more than a sliver of the image is already see-through (then there's nothing to ask). */
int logo_has_transparency(const uint8_t* rgba, int width, int height);

/* Finds the most common color around the edge and clears it, flooding in from the edge through
 * pixels close to it (following gentle gradients and shadows), with soft edges. With `holes`,
 * areas inside the picture that match the background (inside an O or an A) are cleared too.
 * `dst` may be the same buffer as `src`. */
void logo_remove_background(const uint8_t* src, uint8_t* dst, int width, int height, int holes);

/* The same for every frame of an animation (frames one after another, each width*height*4
 * bytes). The first frame decides the background color and every frame loses that same color. */
void logo_remove_background_frames(const uint8_t* src, uint8_t* dst, int width, int height, int frames, int holes);

/* A PNG file of the image (stored, not compressed, so it needs no zlib). Free it with
 * logo_free(). Returns NULL on failure. */
uint8_t* logo_encode_png(const uint8_t* rgba, int width, int height, size_t* size);
void logo_free(void* p);

#ifdef __cplusplus
}
#endif

#endif
