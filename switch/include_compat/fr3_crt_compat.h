/* Force-included (-include) CRT compatibility header for FR3 game C files.
 * Includes <wchar.h> FIRST so standard declarations are parsed cleanly before redirecting
 * wchar_t string calls to 16-bit UTF-16LE (-fshort-wchar) implementations.
 */
#ifndef FR3_CRT_COMPAT_H
#define FR3_CRT_COMPAT_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

extern FILE *fr3_switch_fopen(const char *filename, const char *mode);
extern int fr3_switch_unlink(const char *filename);
extern int fr3_switch_rename(const char *oldname, const char *newname);
#define fopen  fr3_switch_fopen
#define unlink fr3_switch_unlink
#define rename fr3_switch_rename

extern char *fr3_strlwr(char *s);
extern char *fr3_strupr(char *s);
#ifndef strlwr
#define strlwr fr3_strlwr
#endif
#ifndef strupr
#define strupr fr3_strupr
#endif
extern int fr3_vswprintf16(uint16_t *buf, size_t count, const uint16_t *fmt, va_list ap);
#define vswprintf(b, n, f, a) fr3_vswprintf16((uint16_t *)(b), (n), (const uint16_t *)(f), (a))

extern int fr3_stricmp(const char *a, const char *b);
extern int fr3_strnicmp(const char *a, const char *b, size_t n);
#ifndef stricmp
#define stricmp fr3_stricmp
#endif
#ifndef strcmpi
#define strcmpi fr3_stricmp
#endif
#ifndef strnicmp
#define strnicmp fr3_strnicmp
#endif

extern size_t fr3_wcslen16(const uint16_t *s);
extern int fr3_wcscmp16(const uint16_t *a, const uint16_t *b);
extern int fr3_wcsncmp16(const uint16_t *a, const uint16_t *b, size_t n);
extern uint16_t *fr3_wcscpy16(uint16_t *dst, const uint16_t *src);
extern uint16_t *fr3_wcsncpy16(uint16_t *dst, const uint16_t *src, size_t n);
extern uint16_t *fr3_wcscat16(uint16_t *dst, const uint16_t *src);
extern uint16_t *fr3_wcschr16(const uint16_t *s, uint16_t c);
extern uint16_t *fr3_wcsstr16(const uint16_t *haystack, const uint16_t *needle);

#define wcslen(s)          fr3_wcslen16((const uint16_t *)(s))
#define wcscmp(a, b)       fr3_wcscmp16((const uint16_t *)(a), (const uint16_t *)(b))
#define wcsncmp(a, b, n)   fr3_wcsncmp16((const uint16_t *)(a), (const uint16_t *)(b), (n))
#define wcscpy(d, s)       ((wchar_t *)fr3_wcscpy16((uint16_t *)(d), (const uint16_t *)(s)))
#define wcsncpy(d, s, n)   ((wchar_t *)fr3_wcsncpy16((uint16_t *)(d), (const uint16_t *)(s), (n)))
#define wcscat(d, s)       ((wchar_t *)fr3_wcscat16((uint16_t *)(d), (const uint16_t *)(s)))
#define wcschr(s, c)       ((wchar_t *)fr3_wcschr16((const uint16_t *)(s), (uint16_t)(c)))
#define wcsstr(h, n)       ((wchar_t *)fr3_wcsstr16((const uint16_t *)(h), (const uint16_t *)(n)))
#define wcscoll(a, b)      fr3_wcscmp16((const uint16_t *)(a), (const uint16_t *)(b))

/* Non-struct-pointer scalar/void prototypes missing from a few upstream files */
extern int calculate_save_game_memory_card_blocks_required(int save_type);
extern int get_font_type(void);
extern int func_47c850(void);
extern void reset_scene_shadows(void);
extern void clear_competition(int driver_profile_index);
extern void suppress_debug_log_timing_info(int flag);
extern int get_gameflow_current_ui_module_type(void);
extern void reset_replay_players(void);
extern void decrement_replay_frame_count(void);
extern void remove_character_handler(void);
extern void move_event_to_head(void (*function)(void));
extern void set_back_event_function_ptr(void (*function_ptr)());

#endif /* FR3_CRT_COMPAT_H */
