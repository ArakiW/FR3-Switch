/* Native Nintendo Switch replacement for Windows DirectShow \modules5\graphics\pc\playmov.c.
 * Cleanly skips .wmv/.avi intro movies on Horizon OS so Ford Racing 3 boots straight
 * through the splash screens into the Main Menu without touching Windows COM/DirectShow. */

#include <stdint.h>

extern void fr3_switch_log(const char *fmt, ...);
extern void fr3_deko_play_boot_splash_3s(void);

static int s_boot_splash_shown = 0;

typedef struct
{
	unsigned char b;
	unsigned char g;
	unsigned char r;
	unsigned char a;
} FR3_RGB_COLOUR;

int data_58d098 = 0;
int movie_volume_set = 0;
float movie_volume = 1.0f;

void func_426210(void)
{
}

int func_4262a0(char *filename, int loop)
{
	if (!s_boot_splash_shown)
	{
		s_boot_splash_shown = 1;
		fr3_deko_play_boot_splash_3s();
	}
	fr3_switch_log("[MOVIE] Skipping Windows WMV/AVI stream '%s' (loop=%d)",
		filename ? filename : "(null)", loop);
	return 0;
}

void func_426500(void) {}
void func_426570(void) {}
void func_426750(void) {}
int func_426d10(void) { return 0; }

int func_427260(float x1, float y1, float x2, float y2, FR3_RGB_COLOUR colour)
{
	(void)x1; (void)y1; (void)x2; (void)y2; (void)colour;
	return 0;
}

void func_427570(float time, float length)
{
	(void)time; (void)length;
}

void func_427630(float volume)
{
	movie_volume = volume;
	movie_volume_set = 1;
}

void set_movie_volume(float volume) { func_427630(volume); }
void release_movie(void) {}
void shutdown_movies(void) {}
void movie_device_restored(void) {}
