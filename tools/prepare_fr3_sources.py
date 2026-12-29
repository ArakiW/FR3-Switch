#!/usr/bin/env python3
"""Prepare sanitized, LP64-verified copy of upstream/fr3-re/src for AArch64 Switch builds.

Leaves upstream/fr3-re/ 100% untouched so 'git pull' never has merge conflicts!
"""
import argparse
import re
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
sys.path.insert(0, str(Path(__file__).resolve().parent))
from lp64_unify import unify_file_structs

LINE_DIRECTIVE_RE = re.compile(r'^(\s*#\s*line\s+\d+\s+")([^"]+)(")', re.M)

# Hardcoded ILP32 hex sizes in entity *_creat.c files -> sizeof(ENTITY_DATA_STRUCT)
ENTITY_SIZEOF_FIXES = {
    "unnamed/bo_creat.c": ("0x88", "sizeof(BONUS_ENTITY)"),
    "unnamed/dr_creat.c": ("0x40", "sizeof(DRIVER_ENTITY)"),
    "unnamed/gh_creat.c": ("0x8ee8", "sizeof(GHOST_ENTITY)"),
    "unnamed/gp_creat.c": ("0x368", "sizeof(GAMEPLAY_ENTITY)"),
    "unnamed/sc_creat.c": ("0x14", "sizeof(SECTOR_ENTITY)"),
    "unnamed/tk_creat.c": ("0x40", "sizeof(TRACK_ENTITY)"),
    "unnamed/tm_creat.c": ("0x30", "sizeof(TEAM_ENTITY)"),
    "unnamed/tr_creat.c": ("0x48", "sizeof(TRIGS_ENTITY)"),
    "unnamed/up_creat.c": ("0x18", "sizeof(UPDATE_ENTITY)"),
    "unnamed/wo_creat.c": ("0x4c", "sizeof(WORLD_ENTITY)"),
}


def sanitize_text(rel: str, text: str) -> Tuple[str, int]:
    # 1. Normalize line endings
    text = text.replace("\r\n", "\n")

    # 2. Escape backslashes in #line directives -> forward slashes (prevents GCC \u errors)
    text = LINE_DIRECTIVE_RE.sub(lambda m: m.group(1) + m.group(2).replace("\\", "/") + m.group(3), text)

    # 3. Strip Watcom-only #pragma aux directives
    text = re.sub(r"^(\s*#\s*pragma\s+aux\b.*)$", r"/* \1 */", text, flags=re.M)

    # 3b. LP64 fix: Win32 *(unsigned long *)& reinterprets 4-byte RGB_COLOUR / float / IPv4 as 32-bit DWORD!
    # On AArch64 LP64 sizeof(unsigned long)==8, which reads/writes 4 bytes past RGB_COLOUR/float!
    text = text.replace("*(unsigned long *)&", "*(unsigned int *)&")
    text = text.replace("*(unsigned long *)host->h_addr_list[0]", "*(unsigned int *)host->h_addr_list[0]")

    # 4. LP64 Win32/COM scalar widths (preserve exact 32-bit DWORD/LONG/ULONG/HRESULT on AArch64!)
    if rel == "include/windows.h":
        text = "#include <stdint.h>\n#include <stddef.h>\n" + text
        text = text.replace("#define WINAPI __stdcall", "#define WINAPI")
        text = text.replace("#define CALLBACK __stdcall", "#define CALLBACK")
        text = text.replace("#define PASCAL __stdcall", "#define PASCAL")
        text = text.replace("typedef unsigned long DWORD;", "typedef uint32_t DWORD;")
        text = text.replace("typedef long LONG;", "typedef int32_t LONG;")
        text = text.replace("typedef unsigned int WPARAM;", "typedef uintptr_t WPARAM;")
        text = text.replace("typedef long LPARAM;", "typedef intptr_t LPARAM;")
        text = text.replace("typedef long LRESULT;", "typedef intptr_t LRESULT;")
        text = text.replace("#define LOWORD(l) ((WORD)(l))", "#define LOWORD(l) ((WORD)((uintptr_t)(l) & 0xFFFFu))")
        text = text.replace("#define HIWORD(l) ((WORD)(((DWORD)(l) >> 16) & 0xFFFF))", "#define HIWORD(l) ((WORD)(((uintptr_t)(l) >> 16) & 0xFFFFu))")
        text = text.replace("#define MAKEINTRESOURCE(i) ((LPSTR)((DWORD)((WORD)(i))))", "#define MAKEINTRESOURCE(i) ((LPSTR)(uintptr_t)((WORD)(i)))")
        text = text.replace("#define INVALID_HANDLE_VALUE ((HANDLE)-1)", "#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)")
    elif rel == "include/":
        pass
    elif rel.startswith("include/"):
        text = text.replace("typedef long HRESULT;", "typedef int32_t HRESULT;")
        text = text.replace("typedef unsigned long ULONG;", "typedef uint32_t ULONG;")

    # 4b. Fix D3DCAPS9 & D3DVIEWPORT9 in d3d.c and HRESULT/ULONG in getdxver.c
    if rel == "modules5/graphics/pc/d3d.c":
        text = text.replace("unsigned long DevCaps;", "unsigned int DevCaps;")
        text = text.replace("unsigned long MaxTextureWidth;", "unsigned int MaxTextureWidth;")
        text = text.replace("unsigned long MaxTextureHeight;", "unsigned int MaxTextureHeight;")
        text = text.replace("unsigned long X;", "unsigned int X;")
        text = text.replace("unsigned long Y;", "unsigned int Y;")
        text = text.replace("unsigned long Width;", "unsigned int Width;")
        text = text.replace("unsigned long Height;", "unsigned int Height;")
    elif rel == "unnamed/getdxver.c":
        text = text.replace("typedef long HRESULT;", "typedef int32_t HRESULT;")
        text = text.replace("typedef unsigned long ULONG;", "typedef uint32_t ULONG;")
    elif rel == "unnamed/frametime.c":
        text = text.replace("int check;", "int check = 1;")
    elif rel == "unnamed/debug.c":
        text = "extern void fr3_switch_log(const char *fmt, ...);\n" + text
        text = text.replace("while (p > file && *p != '\\\\')", "while (p > file && *p != '\\\\' && *p != '/')")
        text = text.replace("if (*p == '\\\\')", "if (*p == '\\\\' || *p == '/')")
        text = text.replace(
            "format_debug_line(message, line);\n\tif (debug_log_enabled)",
            "format_debug_line(message, line);\n\tfr3_switch_log(\"[FR3-FATAL] %s\", line);\n\tif (debug_log_enabled)",
        )
        text = text.replace(
            "format_debug_line(message, line);\n\tfp = fopen(debug_log_filename, \"a\");",
            "format_debug_line(message, line);\n\tfr3_switch_log(\"[FR3-DBG] %s\", line);\n\tfp = fopen(debug_log_filename, \"a\");",
        )

    # 5. Upstream prototype & duplicate-BSS fixes
    if rel == "include/entity.h":
        text = text.replace(
            "extern ENTITY *get_free_entity(void);",
            "/* patched to match all 15 callers: extern ENTITY *get_free_entity(int type); */",
        )
        text = text.replace(
            "#endif",
            "extern ENTITY *get_entity_last_child(ENTITY *parent, LIST_TYPES type);\n"
            "extern int get_entity_list_size(ENTITY *en, LIST_TYPES type);\n"
            "extern ENTITY *get_director_entity(ENTITY *session, int player_index);\n"
            "#endif",
        )
    elif rel == "include/ui_object.h":
        text = "#include <stdint.h>\n" + text
        text = text.replace("int item_number;\n\tint item_number2;", "intptr_t item_number;\n\tintptr_t item_number2;")
        text = text.replace("typedef void (*UI_OBJECT_NOTIFY_FUNCTION)(UI_OBJECT *obj, int state);",
                            "typedef void (*UI_OBJECT_NOTIFY_FUNCTION)(UI_OBJECT *obj, intptr_t state);")
        text = text.replace("typedef int (*CALL_UI_OBJECT_FUNCTION)(UI_OBJECT *obj, int state);",
                            "typedef int (*CALL_UI_OBJECT_FUNCTION)(UI_OBJECT *obj, intptr_t state);")
        text = text.replace("extern int call_ui_object_time_function(UI_OBJECT *obj, int state);",
                            "extern int call_ui_object_time_function(UI_OBJECT *obj, intptr_t state);")
        text = text.replace("typedef int (*GET_UI_OBJECT_INT_FUNCTION)(UI_OBJECT *obj);",
                            "typedef int (*GET_UI_OBJECT_INT_FUNCTION)(UI_OBJECT *obj);\ntypedef void (*SET_UI_OBJECT_INTPTR_FUNCTION)(UI_OBJECT *obj, intptr_t value);\ntypedef intptr_t (*GET_UI_OBJECT_INTPTR_FUNCTION)(UI_OBJECT *obj);")
        text = text.replace("extern SET_UI_OBJECT_INT_FUNCTION fn_set_ui_object_item_number[];",
                            "extern SET_UI_OBJECT_INTPTR_FUNCTION fn_set_ui_object_item_number[];")
        text = text.replace("extern GET_UI_OBJECT_INT_FUNCTION fn_get_ui_object_item_number[];",
                            "extern GET_UI_OBJECT_INTPTR_FUNCTION fn_get_ui_object_item_number[];")
        text = text.replace("extern SET_UI_OBJECT_INT_FUNCTION fn_set_ui_object_item_number2[];",
                            "extern SET_UI_OBJECT_INTPTR_FUNCTION fn_set_ui_object_item_number2[];")
        text = text.replace("extern GET_UI_OBJECT_INT_FUNCTION fn_get_ui_object_item_number2[];",
                            "extern GET_UI_OBJECT_INTPTR_FUNCTION fn_get_ui_object_item_number2[];")
        text = text.replace(
            "#endif",
            "extern UI_OBJECT *get_screen_ui_object(wchar_t *id);\n"
            "extern UI_OBJECT *get_ui_default_object(int type);\n"
            "extern void set_ui_selected_object(UI_OBJECT *obj);\n"
            "extern void reset_ui_object(UI_OBJECT *obj);\n"
            "extern void delete_ui_object_from_parents_list(UI_OBJECT *obj);\n"
            "extern void insert_ui_object_into_parents_list(UI_OBJECT *obj, UI_OBJECT *parent, UI_OBJECT *prev);\n"
            "extern void internal_reset_time_values(UI_OBJECT *obj);\n"
            "extern void set_ui_object_horizontal_connection(UI_OBJECT *o1, UI_OBJECT *o2);\n"
            "#endif",
        )
    elif rel == "include/translat.h":
        text = text.replace(
            "#endif",
            "extern wchar_t *get_text_with_number(int type, int number);\n#endif",
        )
    elif rel == "include/ev_stack.h":
        text = text.replace(
            "#endif",
            "extern void *get_event_stack_head(void);\n#endif",
        )
    elif rel == "include/flares.h":
        text = text.replace(
            "typedef struct\n{\n\tchar unknown[12];\n} CAR_LIGHT_SLOT;",
            'typedef struct\n{\n\tvoid *unknown[3];\n} CAR_LIGHT_SLOT;\n_Static_assert(sizeof(CAR_LIGHT_SLOT) == 24, "LP64 CAR_LIGHT_SLOT == sizeof(CAR_LIGHT)");',
            1,
        )
    elif rel == "include/soundeff.h":
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0x40];\n\tVECTOR position;\n} TRACK_OBJECT;",
            'typedef struct\n{\n\tchar data_0[0x44];\n\tVECTOR position;\n} TRACK_OBJECT;\n_Static_assert(__builtin_offsetof(TRACK_OBJECT, position) == 0x44, "LP64 TRACK_OBJECT.position == OBJECT_3D_INSTANCE.vp.position");',
            1,
        )
        text = text.replace(
            "typedef struct\n{\n\tint type;\n\tTRACK_OBJECT *object;\n\tchar data_8[0x20];\n} TRACK_ANIMATING_OBJECT;",
            'typedef struct\n{\n\tint type;\n\tTRACK_OBJECT *object;\n\tchar data_10[0x28];\n} TRACK_ANIMATING_OBJECT;\n_Static_assert(sizeof(TRACK_ANIMATING_OBJECT) == 0x38, "LP64 TRACK_ANIMATING_OBJECT == trackdb.h");',
            1,
        )
    elif rel == "include/vector.h":
        text = text.replace(
            "#endif",
            "extern void vector_xyz_normalise_function(VECTOR *result, VECTOR *v);\n"
            "extern void vector_xyz_cross_product_function(VECTOR *result, VECTOR *v1, VECTOR *v2);\n"
            "#endif",
        )
    elif rel == "include/control.h":
        text = text.replace(
            "#endif",
            "extern void set_control_object_option(CONTROL_OBJECT *control, int option, int value);\n#endif",
        )
    elif rel == "include/3denvset.h":
        pass  # 3dview.c and 3dscene.c declare setup_environment_lights_in_scene(ENV_3D *) locally
    elif rel == "include/winmain.h":
        text = text.replace(
            "#endif",
            "extern void add_character_handler(LRESULT (*handler)(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam));\n#endif",
        )
    elif rel == "include/screen.h":
        text = text.replace("extern int main_screen;", "extern void *main_screen;")
        text = text.replace("extern int func_417f90(void);", "extern void *func_417f90(void);")
        text = text.replace("extern int get_screen_width(int screen);", "extern int get_screen_width(void *screen);")
        text = text.replace("extern int get_screen_height(int screen);", "extern int get_screen_height(void *screen);")
    elif rel in ("fr3/source/app3d/app3d.c", "fr3/source/ui/ui_scrns/ui_rewrd.c", "fr3/source/ui/ui_scrns/ui_troph.c"):
        text = text.replace("extern int main_screen;", "extern void *main_screen;")
        text = text.replace("extern void func_417f70(int screen);", "extern void func_417f70(void *screen);")
        text = text.replace("extern int func_417f70(int screen);", "extern int func_417f70(void *screen);")
        if rel == "fr3/source/app3d/app3d.c":
            text = text.replace("\tint size;\n\tint unknown_18;\n} LIST_REQUEST;", "\tvoid *size;\n\tvoid *unknown_18;\n} LIST_REQUEST;")
            text = text.replace("extern int get_scene_approximation_number(int object, float distance);",
                                "extern int get_scene_approximation_number(void *object, float distance);")
            text = text.replace("extern int func_4386b0(int id);", "extern void *func_4386b0(int id);")
            text = text.replace("extern int get_object_3d_opaque_texture_list(INSTANCE_3D *instance, int id, int *count);",
                                "extern void *get_object_3d_opaque_texture_list(INSTANCE_3D *instance, int id, int *count);")
            text = text.replace("extern int get_object_3d_translucent_texture_list(INSTANCE_3D *instance, int id, int *count);",
                                "extern void *get_object_3d_translucent_texture_list(INSTANCE_3D *instance, int id, int *count);")
            text = text.replace("extern int get_object_3d_shadow_texture_list(INSTANCE_3D *instance, int id, int *count);",
                                "extern void *get_object_3d_shadow_texture_list(INSTANCE_3D *instance, int id, int *count);")
            text = text.replace("extern int get_object_3d_shadow_bounding_box(int id);",
                                "extern void *get_object_3d_shadow_bounding_box(int id);")
            text = text.replace("extern int get_3d_shadow_texture(int x);",
                                "extern void *get_3d_shadow_texture(int x);")
            text = text.replace("\t\t\tint object;\n\t\t\tint size;\n\n\t\t\tinsert_object_into_3d_scene",
                                "\t\t\tvoid *object;\n\t\t\tint size;\n\n\t\t\tinsert_object_into_3d_scene")
    elif rel == "include/app3d.h":
        text = text.replace("\tINSTANCE_3D *inst3d;\n\tint unknown_4;", "\tINSTANCE_3D *inst3d;\n\tvoid *unknown_4;")
    elif rel == "include/gameflow.h":
        text = "#include <stddef.h>\n" + text
        text = text.replace("extern int get_driver_profile_high_score_name(void);",
                            "extern wchar_t *get_driver_profile_high_score_name(void);")
    elif rel == "include/guid.h":
        text = text.replace("unsigned long Data1;", "unsigned int Data1;")
    elif rel == "include/winsock2.h":
        text = text.replace("unsigned long s_addr;", "unsigned int s_addr;")
        text = text.replace("unsigned long iiFlags;", "unsigned int iiFlags;")
        text = text.replace("unsigned long *returned,", "unsigned int *returned,")
    elif rel == "fr3/source/entity/people/director/dt_creat.c":
        text = text.replace("#include <director.h>", "#include <director.h>\n#include <3dcamera.h>")
        text = text.replace("db->camera_data + index * 0x68", "db->camera_data + index * sizeof(OBJECT_3D_CAMERA)")
    elif rel == "fr3/source/database/db_track.c":
        text = text.replace("return get_database_track_surface_info_data(*(int *)(func_49c790() + 0x64));",
                            "return get_database_track_surface_info_data(((DATABASE_TRACK *)(func_49c790() + sizeof(LINKED_LIST_ELEMENT)))->default_track_surface);")
        text = text.replace(
            "\tchar unknown[0xf0];\n\tint number_of_textures;\n\tchar unknown_f4[0x14];\n\tchar **texture_names;\n} TRACK_OBJECT_DATABASE;",
            "\tchar unknown[0x194];\n\tint number_of_textures;\n\tchar unknown_198[0x28];\n\tchar **texture_names;\n} TRACK_OBJECT_DATABASE;\n"
            "_Static_assert(__builtin_offsetof(TRACK_OBJECT_DATABASE, number_of_textures) == 0x194, \"LP64 TRACK_OBJECT_DATABASE.number_of_textures\");\n"
            "_Static_assert(__builtin_offsetof(TRACK_OBJECT_DATABASE, texture_names) == 0x1c0, \"LP64 TRACK_OBJECT_DATABASE.texture_names\");",
        )
    elif rel in ("fr3/source/entity/mobile/vehicle/car/cr_creat.c", "unnamed/cr_ai.c", "unnamed/ghost.c"):
        text = text.replace("#include <db_track.h>", "#include <linklist.h>\n#include <db_track.h>")
        text = text.replace("(func_49c790() + 0x20)", "(func_49c790() + sizeof(LINKED_LIST_ELEMENT))")
        if rel == "fr3/source/entity/mobile/vehicle/car/cr_creat.c":
            old_cw = """typedef struct
{
\tchar data_0[0x9c];
\tCAR_WHEEL *wheels;
} CAR_WHEELS;"""
            new_cw = """typedef struct
{
\tchar data_0[0xc0];
\tCAR_WHEEL *wheels;
} CAR_WHEELS;
_Static_assert(__builtin_offsetof(CAR_WHEELS, wheels) == 0xc0, "LP64 CAR_WHEELS.wheels");"""
            if old_cw not in text:
                raise RuntimeError("Failed to patch LP64 CAR_WHEELS in cr_creat.c")
            text = text.replace(old_cw, new_cw, 1)
    elif rel == "unnamed/obj438.c":
        text = text.replace("#include <gameflow.h>", "#include <linklist.h>\n#include <db_track.h>\n#include <gameflow.h>")
        text = text.replace("extern void insert_highscore_into_highscore_table(int a, int b, int c, int d, int e);",
                            "extern void insert_highscore_into_highscore_table(TRACK_HIGHSCORES *a, wchar_t *b, int c, int d, int e);")
        text = text.replace("data = func_49c790() + 0x20;",
                            "data = func_49c790() + sizeof(LINKED_LIST_ELEMENT);")
        text = text.replace("int b = get_driver_profile_high_score_name();\n\t\t\tint a = *(int *)(data + 0x50);",
                            "wchar_t *b = get_driver_profile_high_score_name();\n\t\t\tTRACK_HIGHSCORES *a = ((DATABASE_TRACK *)data)->highscores;")
    elif rel == "fr3/source/model/model.c":
        text = text.replace('#include "../database/surface.h"',
                            '#include "../database/surface.h"\n#include <db_track.h>\n'
                            'extern float fr3_input_get_analog_steer(void);\n'
                            'extern int fr3_input_is_dpad_steering(void);\n'
                            'extern float fr3_input_get_analog_accel(void);\n'
                            'extern float fr3_input_get_analog_brake(void);')
        text = text.replace("#define CAMERA_FOV(en) (*(float *)((char *)(en)->data + 0x10c))",
                            "#define CAMERA_FOV(en) (((CAMERA_ENTITY *)(en)->data)->field_of_view)")
        text = text.replace("surface = *(int *)((char *)(func_49c790() + 1) + 0x54);",
                            "surface = ((DATABASE_TRACK *)(func_49c790() + 1))->terrain_type;")
        text = text.replace("func_42ad50", "FUN_0042ad50")
        text = text.replace("func_42ae00", "FUN_0042ae00")
        text = text.replace("func_42ae70", "FUN_0042ae70")
        # Upstream model.c swapped CAR_STATE o32 +0x298 (control, named 'sound') and +0x2a0 (body, named 'control'):
        # model_aerodynamics_system casts (DATABASE_BODY *)car->control (+0x2b8), proving +0x2b8 is body and +0x2a8 is control!
        old_ctrl_load = "current_model.control_data = (DATABASE_CONTROL *)car->control;"
        new_ctrl_load = "current_model.control_data = (DATABASE_CONTROL *)car->sound;"
        if old_ctrl_load not in text:
            raise RuntimeError("Failed to patch CAR_STATE control_data slot (+0x2a8) in model.c")
        text = text.replace(old_ctrl_load, new_ctrl_load, 1)
        old_pedal = "\ttemp_accelerator_position = MAX(car_model->combined_accelerator_brake_position, car_model->seperate_accelerator_position);"
        new_pedal = (
            "\tif (CAR_DATA(car_model)->control_type == CONTROL_TYPE_PLAYER && replay->mode != REPLAY_MODE_PLAYING)\n"
            "\t{\n"
            "\t\tcar_model->seperate_accelerator_position = fr3_input_get_analog_accel();\n"
            "\t\tcar_model->seperate_brake_position = fr3_input_get_analog_brake();\n"
            "\t}\n"
            "\ttemp_accelerator_position = MAX(car_model->combined_accelerator_brake_position, car_model->seperate_accelerator_position);"
        )
        if old_pedal not in text:
            raise RuntimeError("Failed to patch Switch Right-Stick analog pedal hook in model.c")
        text = text.replace(old_pedal, new_pedal, 1)
        old_steer_q = "\t\t\tsteering_position = car_model->steering_position;\n\t\t\tsteering_position = steering_position * 127.0f;"
        new_steer_q = (
            "\t\t\tif (CAR_DATA(car_model)->control_type == CONTROL_TYPE_PLAYER && !fr3_input_is_dpad_steering())\n"
            "\t\t\t{\n"
            "\t\t\t\tfloat sw_steer = fr3_input_get_analog_steer();\n"
            "\t\t\t\tif (sw_steer != 0.0f && current_model.control_data != NULL)\n"
            "\t\t\t\t\tcar_model->steering_position = CLAMP(get_model_joypad_steering_input(current_model.control_data, sw_steer), -1.0f, 1.0f);\n"
            "\t\t\t\telse\n"
            "\t\t\t\t\tcar_model->steering_position = 0.0f;\n"
            "\t\t\t}\n"
            "\t\t\tsteering_position = car_model->steering_position;\n"
            "\t\t\tsteering_position = steering_position * 127.0f;"
        )
        if old_steer_q not in text:
            raise RuntimeError("Failed to patch Switch analog/gyro steering hook in model.c")
        text = text.replace(old_steer_q, new_steer_q, 1)
    elif rel == "unnamed/dt_updt.c":
        text = text.replace("int data_b4 = ((CAMERA_ENTITY *)camera->data)->data_b4;",
                            "void *data_b4 = ((CAMERA_ENTITY *)camera->data)->data_b4;")
    elif rel == "unnamed/3dscene.c":
        text = text.replace("#include <3denvset.h>", "#include <3denvset.h>\nextern void setup_environment_lights_in_scene(ENV_3D *env);", 1)
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0xd8];\n} SCENE_SHADOW;",
            'typedef struct\n{\n\tvoid *data_0[0xe8 / 8];\n} SCENE_SHADOW;\n_Static_assert(sizeof(SCENE_SHADOW) == 0xe8, "LP64 SCENE_SHADOW == TEXTURE_PROJECTOR");',
            1,
        )
    elif rel == "unnamed/psdwrite.c":
        text = text.replace("extern int func_417fa0(int screen);", "extern int func_417fa0(void *screen);")
        text = text.replace("extern unsigned char *func_417fb0(int screen);", "extern unsigned char *func_417fb0(void *screen);")
        text = text.replace("extern char *func_417fb0(int screen);", "extern char *func_417fb0(void *screen);")
        text = text.replace("extern int func_417fa0(int ", "extern int func_417fa0(void *")
        text = text.replace("extern unsigned char *func_417fb0(int ", "extern unsigned char *func_417fb0(void *")
        text = text.replace("extern char *func_417fb0(int ", "extern char *func_417fb0(void *")
        text = text.replace("extern void *func_417fb0(int ", "extern void *func_417fb0(void *")
    elif rel == "fr3/source/misc/timeaccl.c":
        text = "extern unsigned int get_time_in_tenths_of_milliseconds(void);\n" + text
    elif rel == "unnamed/bootscr.c":
        text = "extern void set_global_input_event(int a, int b, void *c, int d, int e);\n" + text
    elif rel == "unnamed/winmain.c":
        text = "extern int fr3_win32_is_quitting(void);\n" + text
        text = text.replace(
            "void exit_application(void)\n{\n\tSendMessageA(main_window, WM_USER, quit_message_id, 0);\n\tSleep(INFINITE);\n}",
            "void exit_application(void)\n{\n\tif (fr3_win32_is_quitting()) return;\n\tSendMessageA(main_window, WM_USER, quit_message_id, 0);\n\tSleep(INFINITE);\n}",
            1,
        )
    elif rel == "modules5/3d/3dscene.c" or rel == "modules5/3d/3denvset.c":
        pass
    elif rel == "fr3/source/project.c":
        text = text.replace("extern void func_417f70(int screen);", "extern void func_417f70(void *screen);")
    elif rel == "fr3/source/ui/ui_scrns/ui_keybd.c":
        text = "extern void add_character_handler(void *handler);\n" + text
    elif rel == "modules5/graphics/pc/textsys.c":
        # LP64 fix: textsys_state_11 / textsys_state_10 hold SCREEN* pointers (64-bit!)
        # and func_424030 returns SCREEN->texture (canonical LP64 offset 0x20, NOT int p[7]!)
        text = "#include <stdint.h>\n" + text
        text = text.replace("int textsys_state_11;", "void *textsys_state_11;")
        text = text.replace("int textsys_state_10;", "void *textsys_state_10;")
        text = text.replace("textsys_state_11 = (int)create_texture_map", "textsys_state_11 = create_texture_map")
        text = text.replace("textsys_state_10 = (int)create_texture_map", "textsys_state_10 = create_texture_map")
        text = text.replace("*(unsigned char *)(textsys_state_11 + 0xb)", "*((unsigned char *)textsys_state_11 + 0xb)")
        text = text.replace("*(unsigned char *)(textsys_state_10 + 0xb)", "*((unsigned char *)textsys_state_10 + 0xb)")
        text = text.replace(
            "int func_424030(int *p)\n{\n\tif (p)\n\t\treturn p[7];\n\treturn p;\n}",
            "void *func_424030(void *p)\n{\n\tif (p)\n\t\treturn *(void **)((char *)p + 0x20);\n\treturn NULL;\n}",
        )
    elif rel == "modules5/graphics/pc/psdread.c":
        text = text.replace("free_file_memory(", "free_file_memory(")
    elif rel == "modules5/input/pc/event.c":
        pass
    elif rel == "modules5/system/pc/files.c":
        text = text.replace('#include "../../../zlib/zlib.h"', '#include <zlib.h>')
        text = text.replace("z_stream stream;", "z_stream stream; memset(&stream, 0, sizeof(stream));")
        text = text.replace("mfp->file_current = (int)data;", "mfp->file_current = (intptr_t)data;")
        text = text.replace("mfp->file_start = (int)data;", "mfp->file_start = (intptr_t)data;")
    elif rel == "unnamed/pcstubs.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("#define HEADER(p) ((ALIGNED_HEADER *)((unsigned int)(p) - sizeof(ALIGNED_HEADER)))",
                            "#define HEADER(p) ((ALIGNED_HEADER *)((uintptr_t)(p) - sizeof(ALIGNED_HEADER)))")
        text = text.replace("p = (char *)(((unsigned int)p + (align - 1)) & -align);",
                            "p = (char *)(((uintptr_t)p + (uintptr_t)(align - 1)) & ~(uintptr_t)(align - 1));")
    elif rel == "modules5/track/trackqd.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("#define ALIGN_4(p) ((float *)(((unsigned int)(p) + 3) & ~3))",
                            "#define ALIGN_4(p) ((float *)(((uintptr_t)(p) + 3u) & ~(uintptr_t)3u))")
        old_qt_structs = """typedef struct
{
\tint data_0;
\tobject_3d_id_number object;
} QUADTREE_OBJECT;

/* trackdb.h's TRACK_SECTOR */
typedef struct
{
\tint data_0;
\tQUADTREE_OBJECT *base_object;
\tchar data_8[0x28];
\tvoid *moveable_objects;
\tQUADTREE *quadtree;
} QUADTREE_SECTOR;"""
        new_qt_structs = """typedef struct
{
\tvoid *parent;
\tobject_3d_id_number object;
} QUADTREE_OBJECT;
_Static_assert(__builtin_offsetof(QUADTREE_OBJECT, object) == 0x08, "LP64 QUADTREE_OBJECT.object");

/* trackdb.h's TRACK_SECTOR (LP64 exact layout) */
typedef struct
{
\tint data_0;
\tQUADTREE_OBJECT *base_object;
\tchar data_10[0x40];
\tvoid *moveable_objects;
\tQUADTREE *quadtree;
\tvoid *light_areas;
\tvoid *lights;
} QUADTREE_SECTOR;
_Static_assert(__builtin_offsetof(QUADTREE_SECTOR, base_object) == 0x08, "LP64 QUADTREE_SECTOR.base_object");
_Static_assert(__builtin_offsetof(QUADTREE_SECTOR, moveable_objects) == 0x50, "LP64 QUADTREE_SECTOR.moveable_objects");
_Static_assert(__builtin_offsetof(QUADTREE_SECTOR, quadtree) == 0x58, "LP64 QUADTREE_SECTOR.quadtree");
_Static_assert(sizeof(QUADTREE_SECTOR) == 0x70, "LP64 QUADTREE_SECTOR sizeof");"""
        if old_qt_structs not in text:
            raise RuntimeError("Failed to patch LP64 QUADTREE_OBJECT/QUADTREE_SECTOR in trackqd.c")
        text = text.replace(old_qt_structs, new_qt_structs, 1)
    elif rel == "fr3/source/app3d/wheeleff.c":
        text = text.replace("#include <gameflow.h>", "#include <gameflow.h>\n#include <ent_data.h>")
        old_we = """typedef struct TYREMARK_STRUCT
{
\tchar data_0[0x54];
\tRGB_COLOUR colour;
} TYREMARK;

typedef struct TERRAIN_CACHE_STRUCT
{
\tchar data_0[0x24];
\tfloat height;
\tVECTOR normal;
} TERRAIN_CACHE;

typedef struct
{
\tchar data_0[0x14];
\tvoid *tyremark_list;
} TRACK_SECTOR;

typedef struct
{
\tchar data_0[0x30];
\tfloat width;
} TYRE_DATA;"""
        new_we = """typedef struct TYREMARK_STRUCT
{
\tchar data_0[0x64];
\tRGB_COLOUR colour;
} TYREMARK;
_Static_assert(__builtin_offsetof(TYREMARK, colour) == 0x64, "LP64 TYREMARK.colour");

typedef struct TERRAIN_CACHE_STRUCT
{
\tchar data_0[0x3c];
\tfloat height;
\tVECTOR normal;
} TERRAIN_CACHE;
_Static_assert(__builtin_offsetof(TERRAIN_CACHE, height) == 0x3c, "LP64 TERRAIN_CACHE.height");
_Static_assert(__builtin_offsetof(TERRAIN_CACHE, normal) == 0x40, "LP64 TERRAIN_CACHE.normal");

typedef struct
{
\tchar data_0[0x20];
\tvoid *tyremark_list;
} TRACK_SECTOR;
_Static_assert(__builtin_offsetof(TRACK_SECTOR, tyremark_list) == 0x20, "LP64 TRACK_SECTOR.tyremark_list");

typedef struct
{
\tchar data_0[0x38];
\tfloat width;
} TYRE_DATA;
_Static_assert(__builtin_offsetof(TYRE_DATA, width) == 0x38, "LP64 TYRE_DATA.width == DATABASE_TYRE.width");"""
        if old_we not in text:
            raise RuntimeError("Failed to patch LP64 structs in wheeleff.c")
        text = text.replace(old_we, new_we, 1)
        old_we_mw = """typedef struct
{
\tchar data_0[0x98];
\tfloat ground_height;
\tchar data_9c[0x60];
\tunsigned char collision;
\tchar data_fd[3];
\tWHEEL_CONTACT *contact;
\tchar data_104[8];
} MODEL_WHEEL;

typedef struct
{
\tchar data_0[0x1ac];
\tvoid *sound;
\tTYRE_DATA *tyres[3];\t\t/* front at 1, rear at 2 */
} CAR_PARTS;"""
        new_we_mw = """typedef struct
{
\tchar data_0[0xa8];
\tfloat ground_height;
\tchar data_ac[0x54];
\tunsigned char collision;
\tchar data_101[7];
\tWHEEL_CONTACT *contact;
\tchar data_110[8];
} MODEL_WHEEL;
_Static_assert(__builtin_offsetof(MODEL_WHEEL, ground_height) == 0xa8, "LP64 MODEL_WHEEL.ground_height");
_Static_assert(__builtin_offsetof(MODEL_WHEEL, collision) == 0x100, "LP64 MODEL_WHEEL.collision");
_Static_assert(__builtin_offsetof(MODEL_WHEEL, contact) == 0x108, "LP64 MODEL_WHEEL.contact");
_Static_assert(sizeof(MODEL_WHEEL) == 0x118, "LP64 MODEL_WHEEL sizeof");

typedef struct
{
\tchar data_0[0x1b0];
\tvoid *sound;
\tchar data_1b8[0x18];
\tTYRE_DATA *tyres[3];\t\t/* front at 1 (0x1d8), rear at 2 (0x1e0) */
} CAR_PARTS;
_Static_assert(__builtin_offsetof(CAR_PARTS, sound) == 0x1b0, "LP64 CAR_PARTS.sound");
_Static_assert(__builtin_offsetof(CAR_PARTS, tyres) == 0x1d0, "LP64 CAR_PARTS.tyres");"""
        if old_we_mw not in text:
            raise RuntimeError("Failed to patch MODEL_WHEEL/CAR_PARTS in wheeleff.c")
        text = text.replace(old_we_mw, new_we_mw, 1)
        old_we_ce = """typedef struct
{
\tstruct
\t{
\t\tstruct
\t\t{
\t\t\tchar data_0[0x10];
\t\t\tVECTOR position;
\t\t} *object;
\t} *part;
\tchar data_4[0x18];
} CAR_WHEEL_PART;

/* known members of a car's data (CAR_ENTITY in ent_data.h) */
typedef struct
{
\tchar data_0[0x14];
\tVIEWPOINT viewpoint;
\tchar data_54[0x2c];
\tint data_80;
\tchar data_84[0x3c];
\tCAR_MODEL_STATE *model;
\tINSTANCE_3D *instance;
\tobject_3d_id_number object_id;
\tchar data_cc[0x13c];
\tCAR_PARTS *parts;
\tchar data_20c[0x74];
\tWHEEL_EFFECT_DATA *wheel_effects;
\tchar data_284[4];
\tCAR_WHEEL_PART wheel_parts[NUMBER_OF_WHEELS];
} CAR_EFFECT_ENTITY;"""
        new_we_ce = """typedef struct
{
\tint data_0;
\tstruct
\t{
\t\tstruct
\t\t{
\t\t\tchar data_0[0x18];
\t\t\tVECTOR position;
\t\t} *object;
\t} *part;
\tvoid *data_rest[5];
} CAR_WHEEL_PART;
_Static_assert(sizeof(CAR_WHEEL_PART) == 0x38, "LP64 CAR_WHEEL_PART sizeof");"""
        if old_we_ce not in text:
            raise RuntimeError("Failed to patch CAR_EFFECT_ENTITY in wheeleff.c")
        text = text.replace(old_we_ce, new_we_ce, 1)
        text = text.replace("\tCAR_EFFECT_ENTITY *raw;", "\tCAR_ENTITY *raw;")
        text = text.replace("((CAR_EFFECT_ENTITY *)car_en->data)->model;", "(CAR_MODEL_STATE *)((CAR_ENTITY *)car_en->data)->data_c0;")
        text = text.replace("((CAR_EFFECT_ENTITY *)car->model->en->data)->parts->sound;", "((CAR_PARTS *)((CAR_ENTITY *)car->model->en->data)->data_208)->sound;")
        text = text.replace("&raw->wheel_effects[count];", "&((WHEEL_EFFECT_DATA *)raw->wheel_effects)[count];")
        text = text.replace("&raw->wheel_parts[count].part->object->position", "&((CAR_WHEEL_PART *)&raw->data_284[count])->part->object->position")
        text = text.replace("((CAR_EFFECT_ENTITY *)car_en->data)->parts->tyres[axle];", "((CAR_PARTS *)((CAR_ENTITY *)car_en->data)->data_208)->tyres[axle];")
        text = text.replace("((CAR_EFFECT_ENTITY *)current_wheel->en->data)->data_80", "((CAR_ENTITY *)current_wheel->en->data)->visibility_flags")
        text = text.replace("((CAR_EFFECT_ENTITY *)en->data)->instance;", "(INSTANCE_3D *)((CAR_ENTITY *)en->data)->instance;")
        text = text.replace("((CAR_EFFECT_ENTITY *)car->model->en->data)->object_id", "((CAR_ENTITY *)car->model->en->data)->object_id")
    elif rel == "unnamed/dt_sub.c":
        old_dts = """typedef struct
{
\tchar data_0[0x70];
\tunsigned int data_70_0 : 1;
} SUBJECT_OBJECT;

/* A car as a director subject; known members only. */
typedef struct
{
\tchar data_0[0x14];
\tVIEWPOINT viewpoint;
\tchar data_54[0x70];
\tSUBJECT_OBJECT *data_c4;
\tint object_id;
\tchar data_cc[0x50];
\tint data_11c;
\tchar data_120[0xd4];
\tint data_1f4;
} SUBJECT_CAR;

typedef struct
{
\tchar data_0[0x28];
\tint player_index;
} SUBJECT_DRIVER;

/* A director camera; known members only. */
typedef struct
{
\tchar data_0[0xc];
\tint sub_type;
\tchar data_10[0xb0];
\tint data_c0;
\tint data_c4;
\tint data_c8;
} SUBJECT_CAMERA;"""
        new_dts = """typedef struct
{
\tchar data_0[0x74];
\tunsigned int data_70_0 : 1;
} SUBJECT_OBJECT;
typedef CAR_ENTITY SUBJECT_CAR;
typedef DRIVER_ENTITY SUBJECT_DRIVER;
typedef CAMERA_ENTITY SUBJECT_CAMERA;"""
        if old_dts not in text:
            raise RuntimeError("Failed to patch LP64 structs in dt_sub.c")
        text = text.replace(old_dts, new_dts, 1)
        text = text.replace("((SUBJECT_CAR *)car->data)->data_11c", "((CAR_ENTITY *)car->data)->control_type")
        text = text.replace("((SUBJECT_CAR *)car->data)->data_c4->data_70_0", "((SUBJECT_OBJECT *)((CAR_ENTITY *)car->data)->instance)->data_70_0")
    elif rel == "fr3/source/entity/gameplay/gamemode/raceline.c":
        text = text.replace(
            "typedef struct\n{\n\tchar unknown_0[0x4c];\n\tfloat width;\n\tfloat unknown_50;\n\tfloat length;\n} CAR_SIZE;",
            'typedef struct\n{\n\tchar unknown_0[0x60];\n\tfloat width;\n\tfloat unknown_64;\n\tfloat length;\n} CAR_SIZE;\n_Static_assert(__builtin_offsetof(CAR_SIZE, width) == 0x60, "LP64 CAR_SIZE.width");\n_Static_assert(__builtin_offsetof(CAR_SIZE, length) == 0x68, "LP64 CAR_SIZE.length");',
            1,
        )
    elif rel in ("fr3/source/unlock/reward.c", "fr3/source/appnet/appnet.c"):
        text = "#include <stdint.h>\n" + text
        text = text.replace("((void *)((unsigned int)(element) + sizeof(LINKED_LIST_ELEMENT)))",
                            "((void *)((uintptr_t)(element) + sizeof(LINKED_LIST_ELEMENT)))")
    elif rel == "unnamed/line16.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("((unsigned short *)(pitch * y + (int)bits))[x]",
                            "((unsigned short *)((uintptr_t)bits + (uintptr_t)(pitch * y)))[x]")
    elif rel == "include/ent_data.h":
        text = "#include <stdint.h>\n" + text
        text = text.replace("\tint data_60;\n\tint data_64;", "\tintptr_t data_60;\n\tint data_64;")
        text = text.replace("\tchar data_6c[0xc];\n\tint data_78;", "\tchar data_6c[0xc];\n\tvoid *data_78;")
        # Fix MOUNTING_ENTITY: inherits from MOBILE_ENTITY (LIST_LINK update_link @ 0x00, 0x18B on LP64, not 0x0c!)
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0xc];\n\tint sub_type;\n\tchar data_10[0x4];\n\tVIEWPOINT viewpoint;\n\tVECTOR velocity;\n\tfloat total_interpolant;\n\tfloat interpolant;\n\tchar data_6c[0x1c];\n\tLIST_LINK camera_mounting_link;",
            "typedef struct\n{\n\tLIST_LINK update_link;\n\tint sub_type;\n\tchar data_10[0x4];\n\tVIEWPOINT viewpoint;\n\tVECTOR velocity;\n\tfloat total_interpolant;\n\tfloat interpolant;\n\tchar data_6c[0x1c];\n\tLIST_LINK camera_mounting_link;",
            1,
        )
        # Fix CAR_CONTROL_STRUCT (alias of CAR_MODEL): offset 0x00 is 8B RIGID_BODY *physics, NOT 4B data_0[0x4]!
        text = text.replace(
            "typedef struct CAR_CONTROL_STRUCT\n{\n\tchar data_0[0x4];\n\tunsigned char data_4_0 : 7;\n\tunsigned char data_4_7 : 1;\n\tchar data_5[0xc];\n\tunsigned char data_11;\n\tunsigned char data_12;\n\tchar data_13[0x25];\n\tfloat data_38;\n\tchar data_3c[0x38];\n\tfloat boost;\n\tchar data_78[0x6c];\n\tfloat data_e4;\n\tfloat data_e8;\n} CAR_CONTROL;",
            'typedef struct CAR_CONTROL_STRUCT\n{\n\tchar data_0[0x8];\n\tunsigned char data_4_0 : 7;\n\tunsigned char data_4_7 : 1;\n\tchar data_5[0xc];\n\tunsigned char data_11;\n\tunsigned char data_12;\n\tchar data_13[0x25];\n\tfloat data_38;\n\tchar data_3c[0x38];\n\tfloat boost;\n\tchar data_78[0x6c];\n\tfloat data_e4;\n\tfloat data_e8;\n} CAR_CONTROL;\n_Static_assert(__builtin_offsetof(CAR_CONTROL, boost) == 0x78, "LP64 CAR_CONTROL.boost == CAR_MODEL.nitro");\n_Static_assert(__builtin_offsetof(CAR_CONTROL, data_e4) == 0xe8, "LP64 CAR_CONTROL.data_e4 == CAR_MODEL.speed");',
            1,
        )
        # Unify GAMEPLAY_ENTITY with gameplay.c's GAMEPLAY on LP64 (prevents 430-byte heap overflow
        # and aligns BOTH gameplay_ai_function_ptr [ILP32 0x360 == GAMEPLAY.gameplay_function_ptr_360,
        # used by ai_init.c & ai_ig.c] AND gameplay_bonus_function_ptr [ILP32 0x358 == GAMEPLAY.gameplay_ai_function_ptr,
        # used by seconds.c & MESSAGE_TYPE_GAMEPLAY_AI]!).
        text = text.replace(
            "typedef struct\n{\n\tLIST_LINK gameplay_link;\n\tLIST_LINK update_link;\n\tchar data_18[0x348];\n\tvoid *gameplay_ai_function_ptr;\n\tchar data_364[0x4];\n} GAMEPLAY_ENTITY;",
            "typedef struct\n{\n\tLIST_LINK gameplay_link;\n\tLIST_LINK update_link;\n\tint gameplay_message_list_counter;\n\tstruct\n\t{\n\t\tmessage_types message;\n\t\tENTITY *sender;\n\t\tENTITY *target;\n\t\tfloat force;\n\t} gameplay_message_list[50];\n\tvoid *gameplay_end_race_function_ptr;\n\tvoid *gameplay_per_frame_function_ptr;\n\tvoid *gameplay_end_of_messages_function_ptr;\n\tvoid *gameplay_per_lap_function_ptr;\n\tvoid *gameplay_per_checkpoint_function_ptr;\n\tvoid *gameplay_drafting_function_ptr;\n\tvoid *gameplay_per_car_collision_function_ptr;\n\tvoid *gameplay_bonus_function_ptr;\n\tvoid *gameplay_per_obstacle_collision_function_ptr;\n\tvoid *gameplay_ai_function_ptr;\n\tvoid *gameplay_function_ptr_364;\n} GAMEPLAY_ENTITY;",
        )
    elif rel == "fr3/source/entity/gameplay/gameplay.c":
        text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>")
        text = text.replace(
            "typedef struct GAMEPLAY\n{\n\tchar list[0x18];",
            "typedef struct GAMEPLAY\n{\n\tLIST_LINK gameplay_link;\n\tLIST_LINK update_link;",
        )
        text = text.replace(
            "} GAMEPLAY;",
            "} GAMEPLAY;\n"
            "_Static_assert(sizeof(GAMEPLAY) == sizeof(GAMEPLAY_ENTITY), \"LP64 sizeof mismatch: GAMEPLAY vs GAMEPLAY_ENTITY\");\n"
            "_Static_assert(__builtin_offsetof(GAMEPLAY, gameplay_ai_function_ptr) == __builtin_offsetof(GAMEPLAY_ENTITY, gameplay_bonus_function_ptr), \"LP64 offset mismatch: GAMEPLAY.gameplay_ai_function_ptr (0x358) vs GAMEPLAY_ENTITY.gameplay_bonus_function_ptr\");\n"
            "_Static_assert(__builtin_offsetof(GAMEPLAY, gameplay_function_ptr_360) == __builtin_offsetof(GAMEPLAY_ENTITY, gameplay_ai_function_ptr), \"LP64 offset mismatch: GAMEPLAY.gameplay_function_ptr_360 (0x360) vs GAMEPLAY_ENTITY.gameplay_ai_function_ptr\");",
        )
        # Fix LP64 message-list zeroing (sizeof(GAMEPLAY_MESSAGE) is 32 bytes on LP64, not sizeof(int)==4)
        text = text.replace(
            "memset(raw->gameplay_message_list, 0, process_loop * sizeof(int));",
            "memset(raw->gameplay_message_list, 0, process_loop * sizeof(GAMEPLAY_MESSAGE));",
        )
        text = text.replace(
            "memset(raw->gameplay_message_list, 0, MAX_GAMEPLAY_MESSAGES * sizeof(int));",
            "memset(raw->gameplay_message_list, 0, sizeof(raw->gameplay_message_list));",
        )
        # Ensure switching out of Seconds Out / Drafting / Relay clears all callbacks cleanly
        text = text.replace(
            "\tset_gameplay_per_car_collision_function_ptr(NULL);\n\tset_gameplay_function_ptr_364(NULL);",
            "\tset_gameplay_per_car_collision_function_ptr(NULL);\n\tset_gameplay_ai_function_ptr(NULL);\n\tset_gameplay_per_obstacle_collision_function_ptr(NULL);\n\tset_gameplay_function_ptr_364(NULL);",
        )
    elif rel == "include/trackdb.h":
        # 1. Move TRACK_LIGHT definition ABOVE TRACK_SECTOR and add trailing `TRACK_LIGHT *lights;` to TRACK_SECTOR.
        text = text.replace(
            "/* a light in the scenery that has a flare */\ntypedef struct\n{\n\tfloat x;\n\tfloat y;\n\tfloat z;\n\tfloat data_c;\n} TRACK_LIGHT;\n\n",
            "",
        )
        text = text.replace(
            "typedef struct TRACK_SECTOR TRACK_SECTOR;",
            "/* a light in the scenery that has a flare */\ntypedef struct\n{\n\tfloat x;\n\tfloat y;\n\tfloat z;\n\tfloat data_c;\n} TRACK_LIGHT;\n\ntypedef struct TRACK_SECTOR TRACK_SECTOR;",
        )
        text = text.replace(
            "\tvoid *quadtree;\n\tTRACK_LIGHT_AREA *light_areas;\n};",
            "\tvoid *quadtree;\n\tTRACK_LIGHT_AREA *light_areas;\n\tTRACK_LIGHT *lights;\n};",
        )
        # 2. Fix TRACK_OBJECT_CAMERA.camera from void* (8B) to object_3d_id_number (4B).
        text = text.replace(
            "typedef struct\n{\n\tvoid *camera;\n\tint data_4;\n} TRACK_OBJECT_CAMERA;",
            "typedef struct\n{\n\tobject_3d_id_number camera;\n\tint data_4;\n} TRACK_OBJECT_CAMERA;",
        )
        # 3. Split conflated TRACK_OBJECT_3D_DATABASE into TRACK_OBJECT_3D_DATABASE (OBJECT_3D_DATABASE)
        #    and TRACK_OBJECT_3D_SCENE (OBJECT_3D_SCENE) so lp64_unify aligns both cleanly!
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[8];\n\tshort number_of_placements;\n\tchar data_a[6];\n\tunsigned char number_of_cameras;\n\tchar data_11[0x17];\n\tTRACK_COVERAGE_MESH *coverage_meshes;\n\tTRACK_OBJECT_CAMERA *cameras;\n\tTRACK_OBJECT_PLACEMENT *placements;\n\tchar data_34[0x88];\n\tint number_of_objects;\n\tchar data_c0[0x38];\n\tvoid **textures;\n} TRACK_OBJECT_3D_DATABASE;",
            "typedef struct\n{\n\tchar data_0[0x28];\n\tTRACK_COVERAGE_MESH *coverage_meshes;\n\tchar data_2c[0x90];\n\tint number_of_objects;\n\tchar data_c0[0x38];\n\tvoid **textures;\n} TRACK_OBJECT_3D_DATABASE;\n\n"
            "typedef struct\n{\n\tchar data_0[8];\n\tshort number_of_placements;\n\tchar data_a[6];\n\tunsigned char number_of_cameras;\n\tchar data_11[0x1b];\n\tTRACK_OBJECT_CAMERA *cameras;\n\tTRACK_OBJECT_PLACEMENT *placements;\n} TRACK_OBJECT_3D_SCENE;",
        )
        text = text.replace(
            "\tTRACK_OBJECT_3D_DATABASE *base_scene;\n\tTRACK_OBJECT_3D_DATABASE *reflection_scene;\n\tTRACK_OBJECT_3D_DATABASE *objects_scene;\n\tTRACK_OBJECT_3D_DATABASE *animations_scene;",
            "\tTRACK_OBJECT_3D_SCENE *base_scene;\n\tTRACK_OBJECT_3D_SCENE *reflection_scene;\n\tTRACK_OBJECT_3D_SCENE *objects_scene;\n\tTRACK_OBJECT_3D_SCENE *animations_scene;",
        )
    elif rel == "modules5/track/trackutl.c":
        text = text.replace(
            "extern char *get_object_3d_camera_name_from_id(void *camera);",
            "extern char *get_object_3d_camera_name_from_id(object_3d_id_number camera);",
        )
        text = text.replace(
            "((TRACK_OBJECT_3D_DATABASE *)track_data.particles.scene)",
            "((TRACK_OBJECT_3D_SCENE *)track_data.particles.scene)",
        )
    elif rel == "unnamed/at469790.c":
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0x20];\n\tint data_20;\n\tchar data_24[0x18];\n\tint data_3c;\n} ITEM_469790;\n\ntypedef struct\n{\n\tITEM_469790 *item;\n\tint data_4;\n} ENTRY_469790;",
            "typedef struct\n{\n\tTRACK_SECTOR *item;\n\tfloat distance;\n} ENTRY_469790;",
        )
        text = text.replace("extern void func_447a00(int a, int b);", "extern void func_447a00(int a, void *b);")
        text = text.replace(
            "func_447a00(entries[i].item->data_20, entries[i].item->data_3c);",
            "func_447a00(entries[i].item->data_20, entries[i].item->lights);",
        )
    elif rel == "unnamed/obj514.c":
        text = text.replace("#include <flag582ab0.h>", "#include <flag582ab0.h>\n#include <entity.h>\n#include <ent_data.h>")
        text = text.replace("typedef ENTITY_514 *(*GET_DATA_FN)(ENTITY_514 *en, int list_type);\nextern GET_DATA_FN data_8de910[];",
                            "/* data_8de910 == &fn_get_entity_parent[0][4] */")
        text = text.replace("DATA_68 *da = (DATA_68 *)ea->data;\n\tDATA_68 *db = (DATA_68 *)eb->data;\n\n\treturn da->field_68 > db->field_68;",
                            "CAR_ENTITY *da = (CAR_ENTITY *)ea->data;\n\tCAR_ENTITY *db = (CAR_ENTITY *)eb->data;\n\n\treturn da->interpolant > db->interpolant;")
        text = text.replace("((ENTITY_DATA *)ea->data)->field_1f4", "((CAR_ENTITY *)ea->data)->data_1f4")
        text = text.replace("((ENTITY_DATA *)eb->data)->field_1f4", "((CAR_ENTITY *)eb->data)->data_1f4")
        text = text.replace("((ENTITY_DATA *)ea->data)->field_1d8", "((CAR_ENTITY *)ea->data)->position")
        text = text.replace("((ENTITY_DATA *)eb->data)->field_1d8", "((CAR_ENTITY *)eb->data)->position")
        text = text.replace("((ENTITY_DATA *)ea->data)->field_64", "((CAR_ENTITY *)ea->data)->total_interpolant")
        text = text.replace("((ENTITY_DATA *)eb->data)->field_64", "((CAR_ENTITY *)eb->data)->total_interpolant")
        text = text.replace("ENTITY_514 *xa = data_8de910[ea->type * 34](ea, 4);\n\tENTITY_514 *xb = data_8de910[eb->type * 34](eb, 4);\n\tint va = ((ENTITY_DATA *)xa->data)->field_28;\n\tint vb = ((ENTITY_DATA *)xb->data)->field_28;",
                            "ENTITY *xa = fn_get_entity_parent[ea->type][4]((ENTITY *)ea, 4);\n\tENTITY *xb = fn_get_entity_parent[eb->type][4]((ENTITY *)eb, 4);\n\tint va = ((DRIVER_ENTITY *)xa->data)->player_index;\n\tint vb = ((DRIVER_ENTITY *)xb->data)->player_index;")
        text = text.replace("DATA_28 *da = (DATA_28 *)ea->data;\n\tDATA_28 *db = (DATA_28 *)eb->data;\n\n\treturn da->field_28 < db->field_28;",
                            "TRIGS_ENTITY *da = (TRIGS_ENTITY *)ea->data;\n\tTRIGS_ENTITY *db = (TRIGS_ENTITY *)eb->data;\n\n\treturn da->interpolant < db->interpolant;")
    elif rel in ("unnamed/up_creat.c", "unnamed/up_dstry.c", "unnamed/up_init.c"):
        text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>")
        text = text.replace("memset((char *)en->data + 0x14, 0, 0x4);", "((UPDATE_ENTITY *)en->data)->sub_type = 0;")
        text = text.replace("FIELD(en->data, 0x14, int)", "((UPDATE_ENTITY *)en->data)->sub_type")
    elif rel == "unnamed/tm_funcs.c":
        text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>")
        text = text.replace("FIELD(en->data, 0x2c, int)", "(*(int *)((TEAM_ENTITY *)en->data)->data_2c)")
    elif rel == "unnamed/inputrec.c":
        text = text.replace("#include <debug.h>", "#include <debug.h>\n#include <entity.h>\n#include <ent_data.h>")
        text = text.replace("INPUT_ENTITY *entity;", "ENTITY *entity;")
        text = text.replace("car_model->physics_data->entity->data->state",
                            "((CAR_ENTITY *)car_model->physics_data->entity->data)->control_type")
    elif rel == "unnamed/phy_cons.c":
        text = text.replace("#include <matrix.h>", "#include <matrix.h>\n#include <entity.h>\n#include <ent_data.h>")
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0x34];\n\tfloat data_34;\n} PHYSICS_BODY_SHAPE;",
            'typedef struct\n{\n\tchar data_0[0x48];\n\tfloat data_34;\n} PHYSICS_BODY_SHAPE;\n_Static_assert(__builtin_offsetof(PHYSICS_BODY_SHAPE, data_34) == 0x48, "LP64 PHYSICS_BODY_SHAPE.data_34");',
            1,
        )
        text = text.replace("PHYSICS_BODY_LINK *link;", "ENTITY *link;")
        text = text.replace("body_a->link->owner->data->shape",
                            "((PHYSICS_BODY_DATA *)((CAR_ENTITY *)body_a->link->data)->data_208)->shape")
    elif rel == "unnamed/ob_updt.c":
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0x70];\n\tunsigned char data_70_0 : 1;\n} OBSTACLE_OBJECT;",
            "typedef struct\n{\n\tchar data_0[0x74];\n\tunsigned char data_70_0 : 1;\n} OBSTACLE_OBJECT;",
            1,
        )
        text = text.replace(
            "\t\tchar data_0[0x10];\n\t\tVIEWPOINT vp;\n\t} *instance;\n} OBSTACLE_TRACK_OBJECT;",
            "\t\tchar data_0[0x14];\n\t\tVIEWPOINT vp;\n\t} *instance;\n} OBSTACLE_TRACK_OBJECT;",
            1,
        )
        text = text.replace(
            "struct DATABASE_BODY\n{\n\tchar data_0[0x4c];\n\tVECTOR size;\n};",
            'struct DATABASE_BODY\n{\n\tchar data_0[0x60];\n\tVECTOR size;\n};\n_Static_assert(__builtin_offsetof(struct DATABASE_BODY, size) == 0x60, "LP64 DATABASE_BODY.size");',
            1,
        )
        text = text.replace("extern PHYSICS_OBJECT data_8ecfa8[];", "extern PHYSICS_OBJECT car_states[];")
        text = text.replace("data_8ecfa8[", "car_states[")
    elif rel == "unnamed/ob_ents.c":
        text = text.replace(
            "\tOBJECT_3D_ID sub_object_id;\n\tint data_10[3];\n} TRACK_OBJECT;",
            '\tOBJECT_3D_ID sub_object_id;\n\tvoid *data_10[3];\n} TRACK_OBJECT;\n_Static_assert(sizeof(TRACK_OBJECT) == 0x30, "LP64 TRACK_OBJECT == TRACK_MOVEABLE_OBJECT");',
            1,
        )
    elif rel == "unnamed/ob_creat.c":
        text = text.replace("#include <ent_data.h>", "#include <ent_data.h>\n#include <app3d.h>", 1)
        text = text.replace("*(int *)(object + 4)", "((INSTANCE_3D *)object)->id")
        text = text.replace("(VIEWPOINT *)(object + 0x10)", "&((INSTANCE_3D *)object)->vp")
    elif rel == "unnamed/ob_init.c":
        text = "#include <stddef.h>\n" + text
        text = text.replace(
            "\tchar *raw;\n\n\tset_entity_list_no_parent_on_insert_flag(0);\n\traw = en->data;\n\tmemset(raw + 0xa8, 0, 0x88);\n\tmemset(raw + 0xc, 0, 0x70);",
            "\tOBSTACLE_ENTITY *raw;\n\n\tset_entity_list_no_parent_on_insert_flag(0);\n\traw = en->data;\n\tmemset((char *)raw + offsetof(OBSTACLE_ENTITY, obstacle_gameplay_link) + sizeof(LIST_LINK), 0, sizeof(OBSTACLE_ENTITY) - (offsetof(OBSTACLE_ENTITY, obstacle_gameplay_link) + sizeof(LIST_LINK)));\n\tmemset(&raw->sub_type, 0, offsetof(OBSTACLE_ENTITY, fragment_root) - offsetof(OBSTACLE_ENTITY, sub_type));",
            1,
        )
    elif rel == "unnamed/mo_init.c":
        text = "#include <stddef.h>\n" + text
        text = text.replace(
            "\tmemset(&raw->scale, 0, 0x3c);\n\tmemset(&raw->sub_type, 0, 0x70);",
            "\tmemset(&raw->scale, 0, sizeof(MOUNTING_ENTITY) - offsetof(MOUNTING_ENTITY, scale));\n\tmemset(&raw->sub_type, 0, offsetof(MOUNTING_ENTITY, camera_mounting_link) - offsetof(MOUNTING_ENTITY, sub_type));",
            1,
        )
    elif rel == "fr3/source/entity/mobile/camera/ca_init.c":
        text = "#include <stddef.h>\n" + text
        text = text.replace(
            "\tmemset(&raw->data_a8, 0, 0xcc);\n\tmemset(&raw->sub_type, 0, 0x70);",
            "\tmemset(&raw->data_a8, 0, sizeof(CAMERA_ENTITY) - offsetof(CAMERA_ENTITY, data_a8));\n\tmemset(&raw->sub_type, 0, offsetof(CAMERA_ENTITY, camera_mounting_root) - offsetof(CAMERA_ENTITY, sub_type));",
            1,
        )
    elif rel == "fr3/source/entity/mobile/soundeff/se_init.c":
        text = text.replace(
            "\tmemset(&raw->data_88, 0, 0x8);\n\tmemset(&raw->sub_type, 0, 0x70);",
            "\tmemset(&raw->data_88, 0, sizeof(SOUND_EFFECT_ENTITY) - offsetof(SOUND_EFFECT_ENTITY, data_88));\n\tmemset(&raw->sub_type, 0, offsetof(SOUND_EFFECT_ENTITY, session_sound_effect_link) - offsetof(SOUND_EFFECT_ENTITY, sub_type));",
            1,
        )
    elif rel == "fr3/source/entity/mobile/vehicle/car/cr_init.c":
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0xc];\n\tENTITY *car_en;\n} CONTROL_OWNER;",
            'typedef struct\n{\n\tchar data_0[0x10];\n\tENTITY *car_en;\n} CONTROL_OWNER;\n_Static_assert(__builtin_offsetof(CONTROL_OWNER, car_en) == 0x10, "LP64 CONTROL_OWNER.car_en == CAR_MODEL.en");',
            1,
        )
        text = text.replace(
            "\tmemset(&raw->sub_type, 0, 0x70);",
            "\tmemset(&raw->sub_type, 0, offsetof(CAR_ENTITY, visibility_flags) - offsetof(CAR_ENTITY, sub_type));",
            1,
        )
    elif rel == "unnamed/dr_init.c":
        text = "#include <stddef.h>\n" + text
        text = text.replace(
            "\tmemset(&raw->reverse_time, 0, 0x20);",
            "\tmemset(&raw->reverse_time, 0, sizeof(DRIVER_ENTITY) - offsetof(DRIVER_ENTITY, reverse_time));",
            1,
        )
    elif rel == "unnamed/gh_init.c":
        text = text.replace(
            "\tmemset(&raw->object, 0, 0x8e3c);\n\tmemset(&raw->sub_type, 0, 0x70);",
            "\tmemset(&raw->object, 0, sizeof(GHOST_ENTITY) - offsetof(GHOST_ENTITY, object));\n\tmemset(&raw->sub_type, 0, offsetof(GHOST_ENTITY, director_active_subject_link) - offsetof(GHOST_ENTITY, sub_type));",
            1,
        )
    elif rel == "fr3/source/entity/general/world/wo_init.c":
        text = "#include <stddef.h>\n" + text
        text = text.replace(
            "\tmemset((char *)en->data + 0x20, 0, 0x2c);",
            "\tmemset(&((WORLD_ENTITY *)en->data)->driver_rating_score, 0, sizeof(WORLD_ENTITY) - offsetof(WORLD_ENTITY, driver_rating_score));",
            1,
        )
    elif rel == "unnamed/bo_init.c":
        text = "#include <stddef.h>\n" + text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(
            "\tmemset((char *)en->data + 0x18, 0, 0x70);",
            "\tmemset(&((BONUS_ENTITY *)en->data)->bonus_type, 0, sizeof(BONUS_ENTITY) - offsetof(BONUS_ENTITY, bonus_type));",
            1,
        )
    elif rel == "unnamed/gp_init.c":
        text = "#include <stddef.h>\n" + text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(
            "\tmemset((char *)en->data + 0x18, 0, 0x350);",
            "\tmemset(&((GAMEPLAY_ENTITY *)en->data)->gameplay_message_list_counter, 0, sizeof(GAMEPLAY_ENTITY) - offsetof(GAMEPLAY_ENTITY, gameplay_message_list_counter));",
            1,
        )
    elif rel == "unnamed/tk_init.c":
        text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(
            "\tmemset((char *)en->data + 0x38, 0, 0x8);",
            "\tmemset(((TRACK_ENTITY *)en->data)->data_38, 0, sizeof(((TRACK_ENTITY *)en->data)->data_38));",
            1,
        )
    elif rel == "unnamed/tm_init.c":
        text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(
            "\tmemset((char *)en->data + 0x2c, 0, 0x4);",
            "\tmemset(((TEAM_ENTITY *)en->data)->data_2c, 0, sizeof(((TEAM_ENTITY *)en->data)->data_2c));",
            1,
        )
    elif rel == "unnamed/tr_init.c":
        text = "#include <stddef.h>\n" + text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(
            "\tmemset((char *)en->data + 0x18, 0, 0x30);",
            "\tmemset(((TRIGS_ENTITY *)en->data)->data_18, 0, sizeof(TRIGS_ENTITY) - offsetof(TRIGS_ENTITY, data_18));",
            1,
        )
    elif rel == "unnamed/sc_init.c":
        text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(
            "\tmemset((char *)en->data + 8, 0, 12);",
            "\tmemset(((SECTOR_ENTITY *)en->data)->data_8, 0, sizeof(((SECTOR_ENTITY *)en->data)->data_8));",
            1,
        )
    elif rel == "unnamed/cr_draw.c":
        text = text.replace(
            "memcpy(object + 0x10, &raw->viewpoint, sizeof(VIEWPOINT));",
            "memcpy(&((INSTANCE_3D *)object)->vp, &raw->viewpoint, sizeof(VIEWPOINT));",
            1,
        )
        text = text.replace(
            "*(float *)(object + 0x8c) = *(float *)(*(char **)(physics + 0x2c) + 0x584) - *(float *)(*(char **)(physics + 0x9c) + 0x98);",
            "*(float *)(object + 0xa8) = *(float *)(*(char **)(physics + 0x40) + 0x584) - *(float *)(*(char **)(physics + 0xc0) + 0xa8);",
            1,
        )
    elif rel == "unnamed/ob_draw.c":
        text = text.replace(
            "copy_matrix((VIEWPOINT *)(object + 0x10), &viewpoint);",
            "copy_matrix(&((INSTANCE_3D *)object)->vp, &viewpoint);",
            1,
        )
    elif rel == "unnamed/bo_draw.c":
        text = text.replace(
            "copy_matrix((VIEWPOINT *)(object + 0x10), &viewpoint);",
            "copy_matrix(&((INSTANCE_3D *)object)->vp, &viewpoint);",
            1,
        )
    elif rel == "unnamed/gh_draw.c":
        text = text.replace(
            "memcpy(raw->object + 0x10, &raw->viewpoint, sizeof(VIEWPOINT));",
            "memcpy(&((INSTANCE_3D *)raw->object)->vp, &raw->viewpoint, sizeof(VIEWPOINT));",
            1,
        )
    elif rel == "fr3/source/ui/ui_scrns/ui_state.c":
        text = text.replace("extern int data_590d20;", "/* data_590d20 == driver_rating_info[2].text_enum (0x158) */")
        text = text.replace("get_text(data_590d20)", "get_text(0x158)")
    elif rel == "unnamed/at49a440.c":
        text = text.replace("extern int data_591764[];", "extern const char *data_591764[];")
        text = text.replace("int func_49a4f0(int *p)", "const char *func_49a4f0(int *p)")
    elif rel == "fr3/source/entity/people/director/dt_seq.c":
        text = text.replace("= (int)return_camera_id;", "= (intptr_t)return_camera_id;")
    elif rel == "include/db_comp.h":
        text = text.replace("int tracks[MAX_COMPETITION_TRACKS];", "void *tracks[MAX_COMPETITION_TRACKS];")
    elif rel == "fr3/source/database/db_comp.c":
        text = text.replace("(int)get_database_track_data(buffer);", "(void *)get_database_track_data(buffer);")
    elif rel == "include/ui_outpt.h":
        text = "#include <stdint.h>\n" + text
        text = text.replace("int int_value;", "intptr_t int_value;")
        text = text.replace("int int_value, char *string_value", "intptr_t int_value, char *string_value")
        text = text.replace("int option_enum, int int_value);", "int option_enum, intptr_t int_value);")
        text = text.replace("int get_ui_data_item_int(", "intptr_t get_ui_data_item_int(")
    elif rel == "fr3/source/ui/ui_outpt.c":
        text = text.replace("int int_value, char *string_value", "intptr_t int_value, char *string_value")
        text = text.replace("int option_enum, int int_value)", "int option_enum, intptr_t int_value)")
        text = text.replace("int get_ui_data_item_int(", "intptr_t get_ui_data_item_int(")
    elif rel == "modules5/ui/ui_sys/ui_funcs/ui_flags.c":
        text = text.replace("SET_UI_OBJECT_INT_FUNCTION fn_set_ui_object_item_number[NUM_UI_TYPES];",
                            "SET_UI_OBJECT_INTPTR_FUNCTION fn_set_ui_object_item_number[NUM_UI_TYPES];")
        text = text.replace("GET_UI_OBJECT_INT_FUNCTION fn_get_ui_object_item_number[NUM_UI_TYPES];",
                            "GET_UI_OBJECT_INTPTR_FUNCTION fn_get_ui_object_item_number[NUM_UI_TYPES];")
        text = text.replace("SET_UI_OBJECT_INT_FUNCTION fn_set_ui_object_item_number2[NUM_UI_TYPES];",
                            "SET_UI_OBJECT_INTPTR_FUNCTION fn_set_ui_object_item_number2[NUM_UI_TYPES];")
        text = text.replace("GET_UI_OBJECT_INT_FUNCTION fn_get_ui_object_item_number2[NUM_UI_TYPES];",
                            "GET_UI_OBJECT_INTPTR_FUNCTION fn_get_ui_object_item_number2[NUM_UI_TYPES];")
        text = text.replace("void default_set_ui_object_flag(UI_OBJECT *obj, int flag)\n{\n}",
                            "void default_set_ui_object_flag(UI_OBJECT *obj, int flag)\n{\n}\nstatic void default_set_ui_object_intptr(UI_OBJECT *obj, intptr_t flag) {}\nstatic intptr_t default_get_ui_object_intptr(UI_OBJECT *obj) { return 0; }")
        text = text.replace("fn_set_ui_object_item_number[i] = default_set_ui_object_flag;",
                            "fn_set_ui_object_item_number[i] = default_set_ui_object_intptr;")
        text = text.replace("fn_get_ui_object_item_number[i] = default_get_ui_object_flag;",
                            "fn_get_ui_object_item_number[i] = default_get_ui_object_intptr;")
        text = text.replace("fn_set_ui_object_item_number2[i] = default_set_ui_object_flag;",
                            "fn_set_ui_object_item_number2[i] = default_set_ui_object_intptr;")
        text = text.replace("fn_get_ui_object_item_number2[i] = default_get_ui_object_flag;",
                            "fn_get_ui_object_item_number2[i] = default_get_ui_object_intptr;")
    elif rel == "modules5/ui/ui_obj/basic/ba_flags.c":
        text = text.replace("void set_basic_ui_object_item_number(UI_OBJECT *obj, int item_number)",
                            "void set_basic_ui_object_item_number(UI_OBJECT *obj, intptr_t item_number)")
        text = text.replace("int get_basic_ui_object_item_number(UI_OBJECT *obj)",
                            "intptr_t get_basic_ui_object_item_number(UI_OBJECT *obj)")
        text = text.replace("void set_basic_ui_object_item_number2(UI_OBJECT *obj, int item_number2)",
                            "void set_basic_ui_object_item_number2(UI_OBJECT *obj, intptr_t item_number2)")
        text = text.replace("int get_basic_ui_object_item_number2(UI_OBJECT *obj)",
                            "intptr_t get_basic_ui_object_item_number2(UI_OBJECT *obj)")
    elif rel == "modules5/ui/ui_sys/ui_funcs/ui_fns.c":
        text = text.replace("int default_call_ui_object_function(UI_OBJECT *obj, int state)",
                            "int default_call_ui_object_function(UI_OBJECT *obj, intptr_t state)")
        text = text.replace("int call_ui_object_time_function(UI_OBJECT *obj, int state)",
                            "int call_ui_object_time_function(UI_OBJECT *obj, intptr_t state)")
    elif rel == "modules5/ui/ui_obj/basic/ba_fns.c":
        text = re.sub(r"\(UI_OBJECT \*obj, int arg\)", "(UI_OBJECT *obj, intptr_t arg)", text)
    elif rel == "modules5/ui/ui_obj/text/tx_fns.c":
        text = text.replace("(UI_OBJECT *obj, int arg)", "(UI_OBJECT *obj, intptr_t arg)")
    elif rel == "modules5/ui/ui_obj/screen/screen.c":
        text = text.replace("(int)&", "(intptr_t)&")
    elif rel == "fr3/source/ui/ui_init.c":
        text = text.replace("(int)&flag", "(intptr_t)&flag")
        text = text.replace("static void ui_up(", "void ui_up(")
        text = text.replace("static void ui_down(", "void ui_down(")
        text = text.replace("static void ui_left(", "void ui_left(")
        text = text.replace("static void ui_right(", "void ui_right(")
    elif rel == "unnamed/gh_updt.c":
        text = text.replace("static void record_ghost_key(", "void record_ghost_key(")
    elif rel == "fr3/source/ui/ui_scrns/ui_cmpr.c":
        text = text.replace("func_527660", "get_competition_position")
        text = text.replace("func_5276c0", "get_competition_points_for_position")
    elif rel == "fr3/source/ui/ui_3d.c":
        text = text.replace("(int)object)", "(intptr_t)object)")
        text = text.replace("extern SET_UI_OBJECT_INT_FUNCTION fn_set_ui_object_item_number2[];",
                            "extern SET_UI_OBJECT_INTPTR_FUNCTION fn_set_ui_object_item_number2[];")
        text = text.replace("extern GET_UI_OBJECT_INT_FUNCTION fn_get_ui_object_item_number2[];",
                            "extern GET_UI_OBJECT_INTPTR_FUNCTION fn_get_ui_object_item_number2[];")
    elif rel == "fr3/source/game/gf_manag.c":
        text = "extern void fr3_switch_log(const char *fmt, ...);\n" + text
        text = text.replace("((unsigned int)element + sizeof(LINKED_LIST_ELEMENT))",
                            "((uintptr_t)element + sizeof(LINKED_LIST_ELEMENT))")
        text = text.replace(
            "\tswitch (current_stage)",
            '\t{ static int _ls = -99, _lm = -99; if (current_stage != _ls || current_module_type != _lm) { _ls = current_stage; _lm = current_module_type; fr3_switch_log("[GAMEFLOW] stage=%d ui_mod=%d", current_stage, current_module_type); } }\n\tswitch (current_stage)',
        )
    elif rel == "modules5/sound/pc/soundsys.c":
        text = text.replace(
            "\twhile (volume > 0.0f || get_speech_playing())\n\t{",
            "\t{ int _fade_guard = 0;\n\twhile ((volume > 0.0f || get_speech_playing()) && ++_fade_guard < 150)\n\t{",
        )
        text = text.replace(
            "\t\tSleep(5);\n\t}\n\tstop_music_track();",
            "\t\tSleep(5);\n\t} }\n\tstop_music_track();",
        )
    elif rel == "modules5/3d/pc/3dgeobuf.c":
        text = text.replace("#define MAXIMUM_GEOMETRY_SURFACES 0x2000", "#define MAXIMUM_GEOMETRY_SURFACES 0x4000", 1)
        text = text.replace("#define MAXIMUM_TRANSLUCENT_SURFACES 256", "#define MAXIMUM_TRANSLUCENT_SURFACES 1024", 1)
        text = text.replace("#define MAXIMUM_GEOMETRY_SLOTS 0x400", "#define MAXIMUM_GEOMETRY_SLOTS 0x800", 1)
        text = text.replace("#define MAXIMUM_TEXTURE_GROUPS 0x400", "#define MAXIMUM_TEXTURE_GROUPS 0x800", 1)
        text = text.replace("((int)texture >> 3)", "((uintptr_t)texture >> 3)")
        text = text.replace("\tint data_8c;\n\tint data_90;\n\tint data_94;",
                            "\tvoid *data_8c;\n\tvoid *data_90;\n\tvoid *data_94;")
        text = text.replace("typedef struct TRANSLUCENT_SURFACE\n{\n\tvoid *data_0;\n\tvoid *data_4;\n\tvoid *data_8;\n\tint data_c;\n\tstruct TRANSLUCENT_SURFACE *succ;\n} TRANSLUCENT_SURFACE;",
                            "typedef struct TRANSLUCENT_SURFACE\n{\n\tint data_0;\n\tvoid *data_4;\n\tvoid *data_8;\n\tvoid *data_c;\n\tstruct TRANSLUCENT_SURFACE *succ;\n} TRANSLUCENT_SURFACE;")
        text = text.replace("void add_translucent_surface(void *data_4, void *data_0, void *data_8, int data_c)",
                            "void add_translucent_surface(void *data_4, int data_0, void *data_8, void *data_c)")
        text = text.replace(
            "\tsurface = &translucent_surface_buffer[number_of_translucent_surfaces];",
            "\tif (number_of_translucent_surfaces >= MAXIMUM_TRANSLUCENT_SURFACES)\n\t\treturn;\n\tsurface = &translucent_surface_buffer[number_of_translucent_surfaces];",
            1,
        )
        text = text.replace("extern void func_451ab0(void *data, void *geometry, int type);",
                            "extern void func_451ab0(void *data, void *geometry, void *type);")
        text = text.replace("extern void func_455290(void *data, void *geometry, int type);",
                            "extern void func_455290(void *data, void *geometry, void *type);")
        text = text.replace("extern void func_459150(void *data, void *geometry, int type);",
                            "extern void func_459150(void *data, void *geometry, void *type);")
        text = text.replace("extern void func_45c3d0(void *data, void *geometry, int type);",
                            "extern void func_45c3d0(void *data, void *geometry, void *type);")
        text = text.replace("void draw_geometry_object(void *data, void *geometry, int type)",
                            "void draw_geometry_object(void *data, void *geometry, void *type)")
    elif rel in ("modules5/3d/pc/3dr_ffp1.c", "modules5/3d/pc/3dr_ffp2.c", "modules5/3d/pc/3dr_vps1.c", "modules5/3d/pc/3dr_vps2.c"):
        text = text.replace("#define MAXIMUM_TEXTURE_GROUPS 0x400", "#define MAXIMUM_TEXTURE_GROUPS 0x800", 1)
        # Separate true OBJECT_3D_DATABASE (textures @ +0xf8 -> +0x140) from OBJECT_3D_INSTANCE_REF
        # (flags has_opaque_surfaces/mirrored @ +0x70 -> +0x74, passed as instance_database)!
        text = text.replace(
            "typedef struct\n{\n\tchar unknown_0[0x70];\n\tunsigned char unknown_70 : 6;\n\tunsigned char has_opaque_surfaces : 1;\n\tunsigned char mirrored : 1;\n\tchar unknown_71[0x87];\n\tTEXTURE **textures;\n} OBJECT_3D_DATABASE;",
            "typedef struct\n{\n\tchar unknown_0[0xf8];\n\tTEXTURE **textures;\n} OBJECT_3D_DATABASE;\n\n"
            "typedef struct\n{\n\tchar unknown_0[0x70];\n\tunsigned char unknown_70 : 6;\n\tunsigned char has_opaque_surfaces : 1;\n\tunsigned char mirrored : 1;\n} OBJECT_3D_INSTANCE_REF;",
        )
        old_tobj = "typedef struct\n{\n\tchar unknown_0[0x50];\n\tint id;\n} OBJECT_3D_INSTANCE;"
        new_tobj = (
            "typedef struct\n{\n\tchar unknown_0[0x50];\n\tint id;\n} OBJECT_3D_INSTANCE;\n"
            "_Static_assert(__builtin_offsetof(OBJECT_3D_INSTANCE, id) == 0x50, \"LP64 TRANSLUCENT_OBJECT.geometry_id == 0x50\");"
        )
        if old_tobj not in text:
            raise RuntimeError(f"Failed to assert TRANSLUCENT_OBJECT.id == 0x50 in {rel}")
        text = text.replace(old_tobj, new_tobj, 1)
        text = text.replace("OBJECT_3D_DATABASE *instance_database;", "OBJECT_3D_INSTANCE_REF *instance_database;")
        text = text.replace("OBJECT_3D_DATABASE *instance_database)", "OBJECT_3D_INSTANCE_REF *instance_database)")
        text = text.replace("func_441c40(OBJECT_3D_DATABASE *database,", "func_441c40(OBJECT_3D_INSTANCE_REF *database,")
        text = text.replace("func_441cd0(OBJECT_3D_DATABASE *database,", "func_441cd0(OBJECT_3D_INSTANCE_REF *database,")
        text = text.replace("func_441d80(OBJECT_3D_DATABASE *database)", "func_441d80(OBJECT_3D_INSTANCE_REF *database)")
        text = text.replace("OBJECT_3D_INSTANCE *instance, VIEWPOINT *matrix, OBJECT_3D_DATABASE *database)",
                            "OBJECT_3D_INSTANCE *instance, VIEWPOINT *matrix, OBJECT_3D_INSTANCE_REF *database)")
    elif rel == "unnamed/objinst.c":
        text = "#include <string.h>\n" + text
        text = text.replace("extern int func_4386b0(int object);", "extern void *func_4386b0(int object);")
        text = text.replace(
            "\t\tnumber_of_object_instances++;\n\t\tfunc_4386b0(object);",
            "\t\tnumber_of_object_instances++;\n\t\tmemset(instance, 0, sizeof(*instance));\n\t\tfunc_4386b0(object);",
            1,
        )
    elif rel == "unnamed/at4371a0.c":
        # LP64 fix: OBJECT_3D_INSTANCE.view_position starts at 0x54 (viewpoint @ 0x14 + 0x40), NOT 0x50!
        old_inst437 = "typedef struct\n{\n\tchar unknown[0x50];"
        new_inst437 = "typedef struct\n{\n\tchar unknown[0x54];"
        if old_inst437 not in text:
            raise RuntimeError("Failed to patch LP64 INSTANCE_4371A0 offset in at4371a0.c")
        text = text.replace(old_inst437, new_inst437, 1)
        text = text.replace(
            "} INSTANCE_4371A0;",
            "} INSTANCE_4371A0;\n_Static_assert(__builtin_offsetof(INSTANCE_4371A0, data_50) == 0x54, \"LP64 INSTANCE_4371A0.view_position == 0x54\");",
            1,
        )
    elif rel == "fr3/source/appsound/snd_init.c":
        text = text.replace("(int)get_sound_instance_user_data(instance)",
                            "(int)(intptr_t)get_sound_instance_user_data(instance)")
    elif rel == "fr3/source/entity/mobile/camera/camera.c":
        text = text.replace("(int)((CAMERA_ENTITY *)camera_en->data)->camera_data",
                            "(int)(intptr_t)((CAMERA_ENTITY *)camera_en->data)->camera_data")
    elif rel == "fr3/source/ui/ui_scrns/ui_ntgli.c":
        text = text.replace("\tint status;\n", "\twchar_t *status;\n")
        text = text.replace("status = (int)get_text(", "status = get_text(")
        text = text.replace("(int)session)", "(intptr_t)session)")
        text = re.sub(r"\(UI_OBJECT \*(\w+),\s*int (\w+)\)", r"(UI_OBJECT *\1, intptr_t \2)", text)
    if rel.startswith("fr3/source/ui/ui_scrns/"):
        text = text.replace("((unsigned int)selected_car + sizeof(LINKED_LIST_ELEMENT))",
                            "((uintptr_t)selected_car + sizeof(LINKED_LIST_ELEMENT))")
        text = text.replace("((unsigned int)element + sizeof(LINKED_LIST_ELEMENT))",
                            "((uintptr_t)element + sizeof(LINKED_LIST_ELEMENT))")
        text = text.replace("((unsigned int)selected_track + sizeof(LINKED_LIST_ELEMENT))",
                            "((uintptr_t)selected_track + sizeof(LINKED_LIST_ELEMENT))")
        text = text.replace("((unsigned int)net_create_track + sizeof(LINKED_LIST_ELEMENT))",
                            "((uintptr_t)net_create_track + sizeof(LINKED_LIST_ELEMENT))")
        text = re.sub(r"\(int\)(element|list_element|competition|track|name|competition->icon_filename)\)",
                      r"(intptr_t)\1)", text)
        # Ensure all UI_OBJECT_NOTIFY_FUNCTION callbacks in ui_scrns accept intptr_t arg (64-bit safe!)
        text = re.sub(r"\(UI_OBJECT \*(\w+),\s*int (\w+)\)", r"(UI_OBJECT *\1, intptr_t \2)", text)
        if rel == "fr3/source/ui/ui_scrns/ui_car.c":
            text = "extern int fr3_cfg_is_43(void);\nextern float fr3_cfg_ui_w(void);\n" + text
            text = text.replace("get_screen_width(main_screen)", "fr3_cfg_ui_w()")
            text = text.replace(
                "set_application_render_target_aspect(0, RENDER_TARGET_MAIN, 4.0f, 3.0f);",
                "set_application_render_target_aspect(0, RENDER_TARGET_MAIN, fr3_cfg_is_43() ? 4.0f : 16.0f, fr3_cfg_is_43() ? 3.0f : 9.0f);",
            )
        elif rel == "fr3/source/ui/ui_scrns/ui_cmpsl.c":
            text = "extern float fr3_cfg_ui_x0(void);\nextern float fr3_cfg_ui_w(void);\n" + text
            text = text.replace("HALO_BORDER / get_screen_width(main_screen)", "HALO_BORDER / fr3_cfg_ui_w()")
            text = text.replace("x1 = get_screen_width(main_screen) * x1;", "x1 = fr3_cfg_ui_x0() + fr3_cfg_ui_w() * x1;")
            text = text.replace("x2 = get_screen_width(main_screen) * x2;", "x2 = fr3_cfg_ui_x0() + fr3_cfg_ui_w() * x2;")
        elif rel in (
            "fr3/source/ui/ui_scrns/ui_chall.c",
            "fr3/source/ui/ui_scrns/ui_rewrd.c",
            "fr3/source/ui/ui_scrns/ui_track.c",
            "fr3/source/ui/ui_scrns/ui_dhsc.c",
            "fr3/source/ui/ui_scrns/ui_ntser.c",
            "fr3/source/ui/ui_scrns/ui_calib.c",
        ):
            text = "extern float fr3_cfg_ui_w(void);\n" + text
            text = text.replace("get_screen_width(main_screen)", "fr3_cfg_ui_w()")
        elif rel in ("fr3/source/ui/ui_scrns/ui_cmpin.c", "fr3/source/ui/ui_scrns/ui_rndin.c"):
            text = "extern float fr3_cfg_ui_w(void);\n" + text
            text = text.replace("/ get_screen_width(main_screen)", "/ fr3_cfg_ui_w()")
        elif rel == "fr3/source/ui/ui_scrns/ui_file.c":
            # If booting directly in 100% Full Save mode and savedata_full/ doesn't exist yet, auto-create it!
            text = "extern int fr3_cfg_is_full_save(void);\nextern int fr3_ensure_full_save_boot(void);\n" + text
            old_nosave = '\t\t\t\t\t\tdebug_printf("No Save Data");\n\t\t\t\t\t\tset_game_flow_ui_module_state(2);'
            new_nosave = (
                '\t\t\t\t\t\tif (fr3_cfg_is_full_save())\n'
                '\t\t\t\t\t\t\tfr3_ensure_full_save_boot();\n'
                '\t\t\t\t\t\tdebug_printf("No Save Data");\n'
                '\t\t\t\t\t\tset_game_flow_ui_module_state(2);'
            )
            if old_nosave not in text:
                raise RuntimeError("Failed to patch boot full-save init hook in ui_file.c")
            text = text.replace(old_nosave, new_nosave, 1)
    elif rel == "fr3/source/entity/system/en_main/en_heap.c":
        text = text.replace(
            "ENTITY *get_free_entity(void)",
            "ENTITY *get_free_entity(int unused_type)",
        )
    elif rel == "fr3/source/app3d/misc3d.c":
        text = text.replace(
            "extern void *create_texture_list(MEMORY_POOL pool, int a, int b, int c);",
            "/* create_texture_list already declared in textlist.h */",
        )
    elif rel == "fr3/source/unlock/unlock.c":
        # Avoid duplicate BSS symbol with fr3/source/hscore/hscore.c
        text = re.sub(r"^int number_of_tracks;\s*$", "extern int number_of_tracks;", text, flags=re.M)
        # Fix Watcom EAX implicit arg passing in unlock_all_rewards() on AArch64!
        text = text.replace("extern void set_driver_profile_driver_rating_points(void);",
                            "extern void set_driver_profile_driver_rating_points(int points);")
        text = text.replace("extern void get_driver_rating_points(int x);",
                            "extern int get_driver_rating_points(int x);")
        text = text.replace(
            "\tget_driver_rating_points(6);\n\tset_driver_profile_driver_rating_points();",
            "\tset_driver_profile_driver_rating_points(get_driver_rating_points(6));",
        )
    elif rel == "fr3/source/misc/save.c":
        # Fix Watcom EAX implicit return in load_game_data() on AArch64!
        old_lgd = """void load_game_data(int port, int save_type, int save_index, int check_only)
{
\tchar path[128];
\tchar file[128];

\tconstruct_save_game_pathname(save_type, 0, path, 128);
\tconstruct_save_game_primary_filename(save_type, 0, file, 128);
\tif (check_only)
\t\tsave_game_result = memory_card_file_exist(port, path, file);
\telse
\t\tsave_game_result = internal_load_game_data(port, path, file, save_type);
}"""
        new_lgd = """int load_game_data(int port, int save_type, int save_index, int check_only)
{
\tchar path[128];
\tchar file[128];

\tconstruct_save_game_pathname(save_type, 0, path, 128);
\tconstruct_save_game_primary_filename(save_type, 0, file, 128);
\tif (check_only)
\t\tsave_game_result = memory_card_file_exist(port, path, file);
\telse
\t\tsave_game_result = internal_load_game_data(port, path, file, save_type);
\treturn save_game_result;
}"""
        if old_lgd not in text:
            raise RuntimeError("Failed to patch int return in fr3/source/misc/save.c")
        text = text.replace(old_lgd, new_lgd, 1)
    elif rel == "modules5/sound/pc/soundsys.c":
        # 1. Bump MAX_CHANNELS from 16 -> 48 so 6-car races never starve/restart looping engine/tyre voices
        text = text.replace("#define MAX_CHANNELS 16", "#define MAX_CHANNELS 48", 1)
        # 2. Clamp all sound_volume_table[] indices to [0, 255] to prevent OOB reads / audio static spikes
        text = text.replace(
            "volume = (int)(system_sound_instance_play_list[loop]->output_volume * 255.0f);\n"
            "\t\t\t\tresult = system_sound_instance_play_list[loop]->buffer->lpVtbl->SetVolume(system_sound_instance_play_list[loop]->buffer, sound_volume_table[volume]);",
            "volume = (int)(system_sound_instance_play_list[loop]->output_volume * 255.0f);\n"
            "\t\t\t\tvolume = CLAMP(volume, 0, 255);\n"
            "\t\t\t\tresult = system_sound_instance_play_list[loop]->buffer->lpVtbl->SetVolume(system_sound_instance_play_list[loop]->buffer, sound_volume_table[volume]);",
            1,
        )
        text = text.replace(
            "volume = (int)((1.0f + system_sound_instance_play_list[loop]->output_pan) * 255.0f);\n"
            "\t\t\t\t\t\tpan = sound_volume_table[volume];",
            "volume = (int)((1.0f + system_sound_instance_play_list[loop]->output_pan) * 255.0f);\n"
            "\t\t\t\t\t\tvolume = CLAMP(volume, 0, 255);\n"
            "\t\t\t\t\t\tpan = sound_volume_table[volume];",
            1,
        )
        text = text.replace(
            "volume = (int)((1.0f - system_sound_instance_play_list[loop]->output_pan) * 255.0f);\n"
            "\t\t\t\t\t\tpan = -sound_volume_table[volume];",
            "volume = (int)((1.0f - system_sound_instance_play_list[loop]->output_pan) * 255.0f);\n"
            "\t\t\t\t\t\tvolume = CLAMP(volume, 0, 255);\n"
            "\t\t\t\t\t\tpan = -sound_volume_table[volume];",
            1,
        )
    elif rel == "modules5/sound/pc/speech.c":
        # Fix missing speech->loaded = 1 in play_speech() (prevents leaking a full WAV buffer on every replay)
        text = text.replace(
            "\t\tif (!speech->loaded)\n\t\t\tspeech->segment = load_audio_stream_segment(speech_stream, speech->filename);",
            "\t\tif (!speech->loaded)\n\t\t{\n\t\t\tspeech->segment = load_audio_stream_segment(speech_stream, speech->filename);\n\t\t\tspeech->loaded = 1;\n\t\t}",
            1,
        )
    elif rel == "unnamed/wavefile.c":
        # Honor RIFF 2-byte word alignment for odd-sized subchunks
        text = text.replace(
            "position += chunk->size + sizeof(WAVE_CHUNK);",
            "position += ((chunk->size + 1) & ~1) + sizeof(WAVE_CHUNK);",
        )
    elif rel == "unnamed/textpix.c":
        # Fix upstream 32-bit PIXEL_TEXTURE_ALPHA typo reading palette_pixels_16 instead of palette_pixels_32
        text = text.replace(
            "\t\t\t\t\tp = (unsigned int *)(pixels + pitch * y) + x;\n"
            "\t\t\t\t\tpixel = palette_pixels_16[index];",
            "\t\t\t\t\tp = (unsigned int *)(pixels + pitch * y) + x;\n"
            "\t\t\t\t\tpixel = palette_pixels_32[index];",
            1,
        )

    # 6. Replace 10 hardcoded ILP32 entity sizes in *_creat.c with sizeof(...)
    if rel in ENTITY_SIZEOF_FIXES:
        hex_sz, sizeof_expr = ENTITY_SIZEOF_FIXES[rel]
        if "#include <ent_data.h>" not in text:
            text = text.replace("#include <entity.h>", "#include <entity.h>\n#include <ent_data.h>", 1)
        text = text.replace(f", {hex_sz}, 0)", f", {sizeof_expr}, 0)")
        text = text.replace(f", 0, {hex_sz})", f", 0, {sizeof_expr})")

    # 7. Exact LP64 pointer-cast & VTBL fixes
    if rel == "modules5/3d/3dobjid.c":
        text = text.replace("typedef struct\n{\n\tOBJECT_3D_ID_BITS id;\n\tvoid *data;\n} SCENE_LOCATOR;",
                            "typedef struct\n{\n\tOBJECT_3D_ID_BITS id;\n\tOBJECT_3D_ID_BITS data;\n} SCENE_LOCATOR;")
        text = text.replace("#include <files.h>", "#include <files.h>\nextern int free_file_memory(MEMORY_POOL pool, void *data);", 1)
        # Fix 64-bit LP64 .xbx string-offset table deserialization in initialise_3d_objects_info():
        # On disk, each table is `count` 32-bit uint32_t offsets into db->information.
        # Original 32-bit code patched them in-place as `char *` (4B). On LP64 (8B), allocate
        # a proper `char **` array in `pool` and advance `file_mem += count * 4`!
        helper = (
            "static char **fr3_lp64_unpack_name_table(MEMORY_POOL pool, char *info_base, char **file_mem_p, int count)\n"
            "{\n"
            "    char **table;\n"
            "    int i;\n"
            "    if (count <= 0) return NULL;\n"
            "    table = (char **)safe_malloc_aligned_memory(pool, (int)(count * (int)sizeof(char *)), 0);\n"
            "    for (i = 0; i < count; i++)\n"
            "    {\n"
            "        uint32_t off;\n"
            "        memcpy(&off, *file_mem_p + i * 4, 4);\n"
            "        table[i] = info_base + off;\n"
            "    }\n"
            "    *file_mem_p += count * 4;\n"
            "    return table;\n"
            "}\n\n"
        )
        old_fn_re = re.compile(
            r"(char \*initialise_3d_objects_info\(MEMORY_POOL pool, OBJECT_3D_DATABASE \*db, char \*file_mem\)\n\{)(.*?)(\n\}\n\n// FUNCTION: 0x43cfd0)",
            re.S,
        )
        new_body = """
\tint total_length;
\tchar *end_of_objects_info = file_mem;

\tdb->information = file_mem;
\ttotal_length = READ_INT(file_mem);
\tend_of_objects_info += total_length;

\tdb->number_of_scene_names = READ_INT(file_mem);
\tdb->scene_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_scene_names);

\tdb->number_of_sub_object_names = READ_INT(file_mem);
\tdb->sub_object_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_sub_object_names);

\tdb->number_of_camera_names = READ_INT(file_mem);
\tdb->camera_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_camera_names);

\tdb->number_of_livery_names = READ_INT(file_mem);
\tdb->livery_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_livery_names);

\tdb->number_of_texture_transform_names = READ_INT(file_mem);
\tdb->texture_transform_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_texture_transform_names);

\tdb->number_of_scene_link_type_names = READ_INT(file_mem);
\tdb->scene_link_type_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_scene_link_type_names);

\tdb->number_of_light_names = READ_INT(file_mem);
\tdb->light_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_light_names);

\tdb->number_of_boundary_type_names = READ_INT(file_mem);
\tdb->boundary_type_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_boundary_type_names);

\tdb->number_of_joint_names = READ_INT(file_mem);
\tdb->joint_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_joint_names);

\tdb->number_of_locator_names = READ_INT(file_mem);
\tdb->locator_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_locator_names);

\tif (db->scene_names && file_mem != db->scene_names[0])
\t{
\t\tdb->number_of_skeletal_animation_names = READ_INT(file_mem);
\t\tdb->skeletal_animation_names = fr3_lp64_unpack_name_table(pool, db->information, &file_mem, db->number_of_skeletal_animation_names);
\t}

\tend_of_objects_info = (char *)(((uintptr_t)end_of_objects_info + 15u) & ~(uintptr_t)15u);
\treturn end_of_objects_info;"""
        text, n_rep = old_fn_re.subn(lambda m: helper + m.group(1) + new_body + m.group(3), text, count=1)
        if n_rep != 1:
            raise RuntimeError("Failed to patch initialise_3d_objects_info in 3dobjid.c")
    elif rel == "modules5/3d/pc/3dobject.c":
        text = text.replace(
            "#define ALIGN_POINTER(p) ((char *)(((unsigned int)(p) + 3) & ~3))",
            "#include <stdint.h>\n#define ALIGN_POINTER(p) ((char *)(((uintptr_t)(p) + 3u) & ~(uintptr_t)3u))",
        )
        text = text.replace("unsigned long x;\n\tunsigned long y;\n\tunsigned long width;\n\tunsigned long height;",
                            "unsigned int x;\n\tunsigned int y;\n\tunsigned int width;\n\tunsigned int height;")
        text = text.replace("char unknown_0[0xbc];", "void *unknown_0[0xbc / 4];")
    elif rel == "modules5/3d/pc/3dshadow.c":
        text = text.replace("unsigned long x;\n\tunsigned long y;\n\tunsigned long width;\n\tunsigned long height;",
                            "unsigned int x;\n\tunsigned int y;\n\tunsigned int width;\n\tunsigned int height;")
        text = text.replace("char unknown_0[0xbc];", "void *unknown_0[0xbc / 4];")
        text = text.replace("char unknown_0[0x94];", "void *unknown_0[0x94 / 4];")
        text = text.replace("char unknown_0[0x90];", "void *unknown_0[0x90 / 4];")
    elif rel == "modules5/system/mfile.c":
        text = "#include <stdint.h>\n#include <string.h>\n" + text
        text = text.replace('#include "../../zlib/zlib.h"', '#include <zlib.h>')
        text = text.replace("extern int load_file_to_memory(", "extern void *load_file_to_memory(")
        text = text.replace("z_stream strm;", "z_stream strm; memset(&strm, 0, sizeof(strm));")
        text = text.replace("(int)p - file->file_start", "(intptr_t)p - file->file_start")
        text = text.replace("file->file_current = (int)p;", "file->file_current = (intptr_t)p;")
    elif rel == "modules5/3d/pc/3dobjbuf.c":
        text = text.replace("\tint data_74;", "\tvoid *data_74;", 1)
        text = text.replace("extern void func_4413d0(int a);", "extern void func_4413d0(void *a);", 1)
        old_dist_cull = "\tif (distance * factor > entry->maximum_distance)\n\t\treturn 0;"
        new_dist_cull = (
            "\t{\n"
            "\t\tfloat eff_distance = distance;\n"
            "\t\tif (entry->radius > 100.0f && entry->radius > entry->maximum_distance * 0.5f)\n"
            "\t\t{\n"
            "\t\t\teff_distance = distance - entry->radius;\n"
            "\t\t\tif (eff_distance < 0.0f) eff_distance = 0.0f;\n"
            "\t\t}\n"
            "\t\tif (eff_distance * factor > entry->maximum_distance)\n"
            "\t\t\treturn 0;\n"
            "\t}"
        )
        if old_dist_cull not in text:
            raise RuntimeError("Failed to patch huge-object distance cull in 3dobjbuf.c")
        text = text.replace(old_dist_cull, new_dist_cull, 1)
    elif rel == "unnamed/3ddraw.c":
        old_sc_fade = "\tchar unknown_18[0x34];\n\tfloat fade_distance;"
        new_sc_fade = "\tchar unknown_18[0x30];\n\tfloat radius;\n\tfloat fade_distance;"
        if old_sc_fade not in text:
            raise RuntimeError("Failed to expose OBJECT_3D_SCENE.radius in 3ddraw.c")
        text = text.replace(old_sc_fade, new_sc_fade, 1)
        old_fade_lvl = "\t\tlevel = factor * eye_distance;\n\t\tlevel /= scene->fade_distance;"
        new_fade_lvl = (
            "\t\t{\n"
            "\t\t\tfloat eff_eye = eye_distance;\n"
            "\t\t\tif (scene->radius > 100.0f && scene->radius > scene->fade_distance * 0.5f)\n"
            "\t\t\t{\n"
            "\t\t\t\teff_eye = eye_distance - scene->radius;\n"
            "\t\t\t\tif (eff_eye < 0.0f) eff_eye = 0.0f;\n"
            "\t\t\t}\n"
            "\t\t\tlevel = factor * eff_eye;\n"
            "\t\t}\n"
            "\t\tlevel /= scene->fade_distance;"
        )
        if old_fade_lvl not in text:
            raise RuntimeError("Failed to patch huge-object fade distance in 3ddraw.c")
        text = text.replace(old_fade_lvl, new_fade_lvl, 1)
    elif rel == "unnamed/sndload.c":
        text = text.replace("extern int get_cached_sound_bank(char *name);", "extern void *get_cached_sound_bank(char *name);", 1)
        text = text.replace("int misc_sound_bank = 0;", "void *misc_sound_bank = 0;", 1)
        text = text.replace("int get_misc_sound_bank(void)", "void *get_misc_sound_bank(void)", 1)
    elif rel == "modules5/misc/file_uni.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("(int)ptr - fp->file->file_start", "(intptr_t)ptr - fp->file->file_start")
        text = text.replace("fp->file->file_current = (int)ptr;", "fp->file->file_current = (intptr_t)ptr;")
    elif rel == "modules5/misc/file_asc.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("(int)p - ", "(intptr_t)p - ")
        text = text.replace("(int)ptr - ", "(intptr_t)ptr - ")
        text = text.replace("= (int)p;", "= (intptr_t)p;")
        text = text.replace("= (int)ptr;", "= (intptr_t)ptr;")
    elif rel == "include/mfile.h":
        text = "#include <stdint.h>\n" + text
        text = text.replace("int file_start;", "intptr_t file_start;")
        text = text.replace("int file_current;", "intptr_t file_current;")
    elif rel == "unnamed/d3dcaps.c":
        # data_5b36f0 has D3D_OBJECT *d3d (8B) followed immediately by data_5b36f4 (D3D_STATE: 7 ptrs = 0x38B!)
        # In original ILP32: d3d(4) + device(4) + x_4[0x18] = 0x20, then int x_1c (which is D3D_STATE+0x1c!)
        # In canonical LP64 D3D_STATE: 7 ptrs (0x00..0x37) -> x_1c is at D3D_STATE+0x38!
        # With d3d (8B) + device (8B) = 0x10, pad needs 0x38 - 0x08 = 0x30 bytes!
        text = text.replace("char x_4[0x1c - 0x4];", "char x_4[0x30];")
        text += "\n_Static_assert(__builtin_offsetof(D3D_STATE, device) == 0x8, \"d3dcaps device\");\n"
        text += "_Static_assert(__builtin_offsetof(D3D_STATE, x_1c) == 0x40, \"d3dcaps x_1c == data_5b36f4+0x38\");\n"
    elif rel == "include/d3dvert.h":
        # D3D_VERTEX is FVF 0x1c4 (32 bytes = 0x20); D3D_SLOT_KEY must match D3D_TEXTURE_KEY (8B ptr + 4B flags)!
        text = text.replace("unsigned long diffuse;\n\tunsigned long specular;",
                            "unsigned int diffuse;\n\tunsigned int specular;")
        text = text.replace("typedef struct\n{\n\tint data_0;\n\tint data_4;\n} D3D_SLOT_KEY;",
                            "typedef struct\n{\n\tvoid *data_0;\n\tunsigned int data_4;\n} D3D_SLOT_KEY;\n"
                            "_Static_assert(sizeof(D3D_VERTEX) == 0x20, \"LP64 D3D_VERTEX must be 32 bytes\");")
    elif rel == "modules5/graphics/pc/d3dstate.c":
        text = text.replace("long (__stdcall *GetRenderState)(struct D3D_DEVICE *device, int state, unsigned long *value);",
                            "long (__stdcall *GetRenderState)(struct D3D_DEVICE *device, int state, unsigned int *value);")
        text = text.replace("long (__stdcall *GetTextureStageState)(struct D3D_DEVICE *device, unsigned long stage, int state, unsigned long *value);",
                            "long (__stdcall *GetTextureStageState)(struct D3D_DEVICE *device, unsigned long stage, int state, unsigned int *value);")
        text = text.replace("unsigned long diffuse_value = diffuse;\n\tunsigned long specular_value = specular;",
                            "unsigned int diffuse_value = (unsigned int)diffuse;\n\tunsigned int specular_value = (unsigned int)specular;")
        text = text.replace("\tunsigned long value;\n\n\tdata_5b36f4.device->lpVtbl->GetRenderState",
                            "\tunsigned int value = 0;\n\n\tdata_5b36f4.device->lpVtbl->GetRenderState")
        text = text.replace("\t\tunsigned long value;\n\n\t\tstate =",
                            "\t\tunsigned int value = 0;\n\n\t\tstate =")
        text = text.replace("\t\t\tunsigned long value;\n\n\t\t\tstate =",
                            "\t\t\tunsigned int value = 0;\n\n\t\t\tstate =")
    elif rel == "include/d3dwrap.h":
        text = text.replace("extern long get_d3d_occlusion_query_result(struct D3D_QUERY *query, unsigned long *number_of_pixels);",
                            "extern long get_d3d_occlusion_query_result(struct D3D_QUERY *query, unsigned int *number_of_pixels);")
    elif rel == "modules5/graphics/pc/d3dwrap.c":
        text = text.replace("unsigned long *number_of_passes", "unsigned int *number_of_passes")
        text = text.replace("unsigned long *number_of_pixels", "unsigned int *number_of_pixels")
        text = text.replace("unsigned long number_of_passes;", "unsigned int number_of_passes = 0;")
    elif rel == "modules5/graphics/pc/undxtc.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("unsigned long *pixel", "unsigned int *pixel")
        text = text.replace("unsigned long *colours", "unsigned int *colours")
        text = text.replace("(unsigned long *)", "(unsigned int *)")
        text = text.replace("unsigned long alpha_zero", "unsigned int alpha_zero")
        text = text.replace("unsigned long bits;", "unsigned int bits;")
        text = text.replace("unsigned long masks[4]", "unsigned int masks[4]")
        text = text.replace("(unsigned long)data", "(uintptr_t)data")
        text = text.replace("(unsigned long)pixels", "(uintptr_t)pixels")
        text = text.replace("unsigned long image;", "uintptr_t image;")
    elif rel == "fr3/source/game/gamepool.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace("extern int func_4217d0(MEMORY_POOL pool, void *a, void *b, void *c);",
                            "extern void *func_4217d0(MEMORY_POOL pool, void *a, intptr_t b, intptr_t c);")
        text = text.replace("extern int func_423c40(MEMORY_POOL pool, void *a, void *b);",
                            "extern void *func_423c40(MEMORY_POOL pool, void *a, void *b);")
        text = text.replace("extern int construct_3d_object(MEMORY_POOL pool, void *a);",
                            "extern void *construct_3d_object(MEMORY_POOL pool, intptr_t a);")
        text = text.replace("extern int destruct_3d_object(MEMORY_POOL pool, void *a, void *b, void *c);",
                            "extern void destruct_3d_object(MEMORY_POOL pool, void *a);")
        text = text.replace("int func_4f79b0(int pool, void *a, void *b, void *c)\n{\n\treturn func_4217d0(get_game_memory_pool(pool), a, b, c);\n}",
                            "void *func_4f79b0(int pool, void *a, intptr_t b, intptr_t c)\n{\n\treturn func_4217d0(get_game_memory_pool(pool), a, b, c);\n}")
        text = text.replace("int func_4f79c0(int pool, void *a, void *b)\n{\n\treturn func_423c40(get_game_memory_pool(pool), a, b);\n}",
                            "void *func_4f79c0(int pool, void *a, void *b)\n{\n\treturn func_423c40(get_game_memory_pool(pool), a, b);\n}")
        text = text.replace("int func_4f7a20(int pool, void *a)\n{\n\treturn construct_3d_object(get_game_memory_pool(pool), a);\n}",
                            "void *func_4f7a20(int pool, intptr_t a)\n{\n\treturn construct_3d_object(get_game_memory_pool(pool), a);\n}")
        text = text.replace("int func_4f7a30(int pool, void *a, void *b, void *c)\n{\n\treturn destruct_3d_object(get_game_memory_pool(pool), a, b, c);\n}",
                            "void func_4f7a30(int pool, void *a)\n{\n\tdestruct_3d_object(get_game_memory_pool(pool), a);\n}")
    elif rel == "unnamed/d3dflush.c":
        text = text.replace("void func_415350(int number_of_vertices, int unused)",
                            "void func_415350(int number_of_vertices, void *unused)")
        text = text.replace("void func_4153f0(int number_of_vertices, int unused)",
                            "void func_4153f0(int number_of_vertices, void *unused)")
    elif rel == "modules5/input/pc/ctrl_db.c":
        # Fix LP64 sscanf overflow (%ld writes 8B into 4B uint32_t Data1; %d writes 4B into 2B uint16_t Data2/Data3)
        text = text.replace(
            'sscanf(line, "BEGIN:%ld-%d-%d-%d,%d,%d,%d,%d,%d,%d,%d", &controller->guid.Data1, &controller->guid.Data2,\n'
            '\t\t\t\t&controller->guid.Data3, &data0, &data1, &data2, &data3, &data4, &data5, &data6,\n'
            '\t\t\t\t&data7);',
            '{ unsigned int d1 = 0; int d2 = 0, d3 = 0;\n'
            '\t\t\tsscanf(line, "BEGIN:%u-%d-%d-%d,%d,%d,%d,%d,%d,%d,%d", &d1, &d2, &d3,\n'
            '\t\t\t\t&data0, &data1, &data2, &data3, &data4, &data5, &data6, &data7);\n'
            '\t\t\tcontroller->guid.Data1 = d1; controller->guid.Data2 = (unsigned short)d2; controller->guid.Data3 = (unsigned short)d3; }',
        )
    elif rel == "modules5/ui/ui_sys/ui_attrs/ui_attrs.c":
        text = "#include <stdint.h>\n" + text
        text = text.replace(
            "\t\t\tcase ui_attr_item_number:\n\t\t\t{\n\t\t\t\tint value;\n\n\t\t\t\tvalue = va_arg(*args, int);",
            "\t\t\tcase ui_attr_item_number:\n\t\t\t{\n\t\t\t\tintptr_t value;\n\n\t\t\t\tvalue = va_arg(*args, intptr_t);",
        )
        text = text.replace(
            "\t\t\tcase ui_attr_item_number2:\n\t\t\t{\n\t\t\t\tint value;\n\n\t\t\t\tvalue = va_arg(*args, int);",
            "\t\t\tcase ui_attr_item_number2:\n\t\t\t{\n\t\t\t\tintptr_t value;\n\n\t\t\t\tvalue = va_arg(*args, intptr_t);",
        )
    elif rel == "fr3/source/entity/system/en_attrs/en_attrs.c":
        # Replace x86 cdecl (&en + 1) stack-walking with portable AArch64 <stdarg.h> va_list
        text = """/* \\fr3\\source\\entity\\system\\en_attrs\\en_attrs.c (LP64/AArch64 stdarg port) */
#include <stdarg.h>
#include <debug.h>
#include <entity.h>

char *entity_attribute_database[NUM_ENTITY_ATTRS] =
{
\t"ENTITY_ATTR_INVALID",
\t"ENTITY_ATTR_CHILD_PRED",
\t"ENTITY_ATTR_END",
\t"ENTITY_ATTR_FIRST_CHILD",
\t"ENTITY_ATTR_PARENT"
};

void set_entity_attributes(ENTITY *en, char *pargs)
{
\tva_list *ap = (va_list *)pargs;
\tENTITY *child;

\tif (!ap) return;
\twhile (1)
\t{
\t\tENTITY_ATTRIBUTES attr = (ENTITY_ATTRIBUTES)va_arg(*ap, int);
\t\tswitch (attr)
\t\t{
\t\t\tcase ENTITY_ATTR_CHILD_PRED:
\t\t\t{
\t\t\t\tLIST_TYPES type = (LIST_TYPES)va_arg(*ap, int);
\t\t\t\tchild = va_arg(*ap, ENTITY *);
\t\t\t\tfn_set_entity_child_pred[en->type][type](en, type, child);
\t\t\t\tbreak;
\t\t\t}
\t\t\tcase ENTITY_ATTR_END:
\t\t\t\treturn;
\t\t\tcase ENTITY_ATTR_FIRST_CHILD:
\t\t\t{
\t\t\t\tLIST_TYPES type = (LIST_TYPES)va_arg(*ap, int);
\t\t\t\tchild = va_arg(*ap, ENTITY *);
\t\t\t\tfn_set_entity_first_child[en->type][type](en, type, child);
\t\t\t\tbreak;
\t\t\t}
\t\t\tcase ENTITY_ATTR_PARENT:
\t\t\t{
\t\t\t\tLIST_TYPES type = (LIST_TYPES)va_arg(*ap, int);
\t\t\t\tchild = va_arg(*ap, ENTITY *);
\t\t\t\tfn_set_entity_parent[en->type][type](en, type, child);
\t\t\t\tbreak;
\t\t\t}
\t\t\tdefault:
\t\t\t\tset_error_location(__FILE__, __LINE__, 0);
\t\t\t\terror_printf("Invalid entity attribute = %d", attr);
\t\t\t\treturn;
\t\t}
\t}
}

void set_entity_attribute_values(ENTITY *en, ...)
{
\tva_list args;
\tva_start(args, en);
\tset_entity_attributes(en, (char *)&args);
\tva_end(args);
}
"""
    elif rel == "fr3/source/entity/system/en_funcs/en_creat.c":
        text = "#include <stdarg.h>\n" + text
        text = text.replace(
            "\tENTITY *en = fn_create_entity[type](type, &type + 1);",
            "\tva_list args;\n\tENTITY *en;\n\tva_start(args, type);\n\ten = fn_create_entity[type](type, &args);\n\tva_end(args);",
        )
    elif rel == "fr3/source/game/gameloop.c":
        text = "extern void fr3_switch_log(const char *fmt, ...);\nextern int fr3_win32_is_quitting(void);\n" + text
        text = text.replace("extern unsigned long get_time_in_tenths_of_milliseconds(void);",
                            "extern unsigned int get_time_in_tenths_of_milliseconds(void);")
        text = text.replace("extern unsigned long last_high_precision_system_timer_value;",
                            "extern unsigned int last_high_precision_system_timer_value;")
        text = text.replace(
            "void start_gameloop(void)\n{\n\tgameloop();\n}",
            'void start_gameloop(void)\n{\n\tfr3_switch_log("[GAMELOOP] Entering Ford Racing 3 main gameloop()!");\n\tgameloop();\n}',
        )
        text = text.replace(
            "\twhile (!gameloop_exit_flag)\n\t{",
            "\twhile (!gameloop_exit_flag && !fr3_win32_is_quitting())\n\t{",
            1,
        )
        text = text.replace(
            "\t\tif (gameloop_exit_flag)\n\t\t\tbreak;",
            "\t\tif (gameloop_exit_flag || fr3_win32_is_quitting())\n\t\t\tbreak;",
        )
    elif rel == "modules5/graphics/fontsys.c":
        text = "extern float fr3_cfg_ui_x0(void);\nextern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace(
            "extern void initialise_font_system_platform(void);",
            "extern void initialise_font_system_platform(void);\nextern font_character *fr3_texfont_get_or_rasterize_unicode(font_type *font, int unicode_value);",
            1,
        )
        text = text.replace(
            "return get_font_string_length(string) / (float)get_screen_width(main_screen);",
            "return get_font_string_length(string) / fr3_cfg_ui_w();",
        )
        text = text.replace("x *= get_screen_width(main_screen);", "x = fr3_cfg_ui_x0() + x * fr3_cfg_ui_w();")
        text = text.replace("rotation_origin_x *= get_screen_width(main_screen);", "rotation_origin_x = fr3_cfg_ui_x0() + rotation_origin_x * fr3_cfg_ui_w();")
        text = text.replace("scale_origin_x *= get_screen_width(main_screen);", "scale_origin_x = fr3_cfg_ui_x0() + scale_origin_x * fr3_cfg_ui_w();")
        text = text.replace("length /= get_screen_width(main_screen);", "length /= fr3_cfg_ui_w();")
        text = text.replace(
            "\tif (ptr)\n\t\treturn ptr;\n\treturn get_font_character(0x25a1);",
            "\tif (ptr)\n\t\treturn ptr;\n"
            "\tif (unicode_value >= 0x80 && unicode_value != 0x25a1)\n"
            "\t{\n"
            "\t\tfont_character *dyn = fr3_texfont_get_or_rasterize_unicode(current_font, unicode_value);\n"
            "\t\tif (dyn)\n"
            "\t\t\treturn dyn;\n"
            "\t}\n"
            "\treturn get_font_character(0x25a1);",
        )
        # Enable clean CJK word wrapping in get_font_sub_string_from_max_width()
        old_wrap = """\twhile (*current_char)
\t{
\t\tfont_character *character;

\t\tif (*current_char == '\\t' || *current_char == '\\n' || *current_char == '|')
\t\t{
\t\t\tcurrent_char++;
\t\t\t*next_string = current_char;
\t\t\t*valid_count = count;
\t\t\treturn length;
\t\t}
\t\tif (*current_char == ' ')
\t\t{
\t\t\t*next_string = current_char + 1;
\t\t\t*valid_count = count;
\t\t\tcharacter = get_font_character(*current_char);
\t\t}
\t\telse
\t\t\tcharacter = get_font_character(*current_char);
\t\tif (!character || !character->valid)
\t\t{
\t\t\tcurrent_char++;
\t\t\t*next_string = current_char;
\t\t\t*valid_count = count;
\t\t\tbreak;
\t\t}
\t\tlength += scale_x_to_screen(character->abcA + character->abcB + character->abcC +
\t\t\tget_kerning_offset(current_char));
\t\tcount++;
\t\tif (length > max_width && string != *next_string)
\t\t\treturn length;
\t\tcurrent_char++;
\t}"""
        new_wrap = """\twhile (*current_char)
\t{
\t\tfont_character *character;
\t\tfloat char_w;
\t\tunsigned int cp = (unsigned int)(unsigned short)(*current_char);

\t\tif (*current_char == '\\t' || *current_char == '\\n' || *current_char == '|')
\t\t{
\t\t\tcurrent_char++;
\t\t\t*next_string = current_char;
\t\t\t*valid_count = count;
\t\t\treturn length;
\t\t}
\t\tif (*current_char == ' ')
\t\t{
\t\t\t*next_string = current_char + 1;
\t\t\t*valid_count = count;
\t\t\tcharacter = get_font_character(*current_char);
\t\t}
\t\telse
\t\t\tcharacter = get_font_character(*current_char);
\t\tif (!character || !character->valid)
\t\t{
\t\t\tcurrent_char++;
\t\t\t*next_string = current_char;
\t\t\t*valid_count = count;
\t\t\tbreak;
\t\t}
\t\tchar_w = scale_x_to_screen(character->abcA + character->abcB + character->abcC +
\t\t\tget_kerning_offset(current_char));
\t\tif (count > 0 && length + char_w > max_width)
\t\t{
\t\t\tif (string != *next_string)
\t\t\t\treturn length;
\t\t\tif (cp >= 0x2E80u || (unsigned int)(unsigned short)(current_char[-1]) >= 0x2E80u)
\t\t\t{
\t\t\t\t*next_string = current_char;
\t\t\t\t*valid_count = count;
\t\t\t\treturn length;
\t\t\t}
\t\t}
\t\tlength += char_w;
\t\tcount++;
\t\tif (cp >= 0x2E80u && current_char[1] != 0)
\t\t{
\t\t\tunsigned int nxt = (unsigned int)(unsigned short)current_char[1];
\t\t\tif (nxt != 0x3001u && nxt != 0x3002u && nxt != 0xFF0Cu && nxt != 0xFF01u &&
\t\t\t    nxt != 0xFF1Fu && nxt != 0xFF1Au && nxt != 0xFF1Bu && nxt != 0xFF09u &&
\t\t\t    nxt != 0x300Bu && nxt != 0x3011u && nxt != 0x201Du && nxt != 0x2019u &&
\t\t\t    nxt != 0x2026u)
\t\t\t{
\t\t\t\t*next_string = current_char + 1;
\t\t\t\t*valid_count = count;
\t\t\t}
\t\t}
\t\tif (length > max_width && string != *next_string)
\t\t\treturn length;
\t\tcurrent_char++;
\t}"""
        if old_wrap not in text:
            raise RuntimeError("Failed to patch CJK word-wrap in fontsys.c")
        text = text.replace(old_wrap, new_wrap, 1)
    elif rel == "fr3/source/misc/translat.c":
        text = (
            "#include <stdint.h>\n"
            "#include <stdio.h>\n"
            "#include <stdlib.h>\n"
            "extern int fr3_cfg_is_zh_cn(void);\n"
            "extern void fr3_switch_log(const char *fmt, ...);\n"
            "extern const uint8_t fr3_tlate_zh_data[];\n"
            "extern const uint32_t fr3_tlate_zh_size;\n"
            + text
        )
        text = text.replace("#define LANGUAGE_DATABASE_SIZE 0xc400", "#define LANGUAGE_DATABASE_SIZE 0x14000")
        old_open = """\tfilename = get_current_language_filename(get_current_language());
\tfile_ptr.file = game_memory_file_open(TRANSLATION_MEMORY_POOL, filename);"""
        new_open = """\tMEMORY_FILE zh_mfile;
\tvoid *zh_sd_buf = NULL;
\tint use_zh = fr3_cfg_is_zh_cn();
\tfilename = get_current_language_filename(get_current_language());
\tif (use_zh)
\t{
\t\tFILE *sd_fp = fopen("sdmc:/switch/fr3/tlate_zh.dat", "rb");
\t\tif (sd_fp)
\t\t{
\t\t\tfseek(sd_fp, 0, SEEK_END);
\t\t\tlong sz = ftell(sd_fp);
\t\t\tfseek(sd_fp, 0, SEEK_SET);
\t\t\tif (sz > 4 && sz < 4 * 1024 * 1024)
\t\t\t{
\t\t\t\tzh_sd_buf = malloc((size_t)sz);
\t\t\t\tif (zh_sd_buf && (long)fread(zh_sd_buf, 1, (size_t)sz, sd_fp) == sz)
\t\t\t\t{
\t\t\t\t\tzh_mfile.file_start = (intptr_t)zh_sd_buf;
\t\t\t\t\tzh_mfile.file_current = (intptr_t)zh_sd_buf;
\t\t\t\t\tzh_mfile.length = (int)sz;
\t\t\t\t\tfile_ptr.file = &zh_mfile;
\t\t\t\t\tfr3_switch_log("[LANG] Loaded SD override sdmc:/switch/fr3/tlate_zh.dat (%ld B)", sz);
\t\t\t\t}
\t\t\t}
\t\t\tfclose(sd_fp);
\t\t}
\t\tif (!zh_sd_buf)
\t\t{
\t\t\tzh_mfile.file_start = (intptr_t)fr3_tlate_zh_data;
\t\t\tzh_mfile.file_current = (intptr_t)fr3_tlate_zh_data;
\t\t\tzh_mfile.length = (int)fr3_tlate_zh_size;
\t\t\tfile_ptr.file = &zh_mfile;
\t\t\tfr3_switch_log("[LANG] Loaded embedded Simplified Chinese database (%u B)", fr3_tlate_zh_size);
\t\t}
\t}
\telse
\t{
\t\tfile_ptr.file = game_memory_file_open(TRANSLATION_MEMORY_POOL, filename);
\t\tfr3_switch_log("[LANG] Loaded retail English database (%s)", filename);
\t}"""
        if old_open not in text:
            raise RuntimeError("Failed to patch open block in translat.c")
        text = text.replace(old_open, new_open, 1)
        text = text.replace(
            "\t\tgame_memory_file_close(TRANSLATION_MEMORY_POOL, file_ptr.file);",
            "\t\tif (use_zh) { if (zh_sd_buf) free(zh_sd_buf); } else { game_memory_file_close(TRANSLATION_MEMORY_POOL, file_ptr.file); }",
        )
        text += """
void fr3_reload_language_live(void)
{
\tif (language_database_initialised && language_database)
\t{
\t\tinitialise_language_file();
\t}
}
"""
    elif rel == "modules5/graphics/pc/screens.c":
        # Exact 1:1 square pixels on 1280x720 (scale_x = 720/480 = 1.5x, matching scale_y = 1.5x!)
        old_sx = """float scale_x_to_screen(float x)
{
\tfloat result;

\tif (data_5b34a4 != 640)
\t\tresult = data_5b34a4 / 640.0f * x;
\telse
\t\tresult = x;
\treturn result;
}"""
        new_sx = """float scale_x_to_screen(float x)
{
\tfloat result;

\tif (data_5b34a8 != 480)
\t\tresult = data_5b34a8 / 480.0f * x;
\telse
\t\tresult = x;
\treturn result;
}"""
        old_isx = """float func_418b90(float x)
{
\tfloat result;

\tif (data_5b34a4 != 640)
\t\tresult = x * 640.0f / data_5b34a4;
\telse
\t\tresult = x;
\treturn result;
}"""
        new_isx = """float func_418b90(float x)
{
\tfloat result;

\tif (data_5b34a8 != 480)
\t\tresult = x * 480.0f / data_5b34a8;
\telse
\t\tresult = x;
\treturn result;
}"""
        if old_sx not in text or old_isx not in text:
            raise RuntimeError("Failed to patch scale_x_to_screen in screens.c")
        text = text.replace(old_sx, new_sx, 1).replace(old_isx, new_isx, 1)
    elif rel == "modules5/ui/ui_obj/basic/ba_pos.c":
        text = "extern float fr3_cfg_ui_x0(void);\nextern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace("x *= get_screen_width(main_screen);", "x = fr3_cfg_ui_x0() + x * fr3_cfg_ui_w();")
        text = text.replace("= x * get_screen_width(main_screen);", "= fr3_cfg_ui_x0() + x * fr3_cfg_ui_w();")
        text = text.replace("x = px / get_screen_width(main_screen);", "x = (px - fr3_cfg_ui_x0()) / fr3_cfg_ui_w();")
    elif rel == "modules5/ui/ui_obj/basic/ba_size.c":
        text = "extern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace("size *= get_screen_width(main_screen);", "size *= fr3_cfg_ui_w();")
        text = text.replace("= x_size * get_screen_width(main_screen);", "= x_size * fr3_cfg_ui_w();")
    elif rel == "modules5/ui/ui_obj/area/area.c":
        text = "extern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace("* get_screen_width(main_screen)", "* fr3_cfg_ui_w()")
    elif rel == "modules5/ui/ui_draw/uiclip.c":
        text = "extern float fr3_cfg_ui_x0(void);\nextern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace(
            "\tfloat screen_min_x = 0.0f;\n\tfloat screen_min_y = 0.0f;\n\tfloat screen_max_x = get_screen_width(func_417f90());",
            "\tfloat screen_min_x = fr3_cfg_ui_x0();\n"
            "\tfloat screen_min_y = 0.0f;\n"
            "\tfloat screen_max_x = fr3_cfg_ui_x0() + fr3_cfg_ui_w();",
        )
    elif rel == "modules5/ui/ui_draw/uiarea.c":
        text = "extern int fr3_cfg_is_wide_menu(void);\nextern float fr3_cfg_ui_x0(void);\nextern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace(
            "\tstate = fn_get_ui_object_state[obj->type](obj);\n\tui_clip_area(&x1, &y1, &x2, &y2);",
            "\tstate = fn_get_ui_object_state[obj->type](obj);\n"
            "\tui_clip_area(&x1, &y1, &x2, &y2);\n"
            "\tif (fr3_cfg_is_wide_menu() && x2 > x1 && y2 > y1)\n"
            "\t{\n"
            "\t\tfloat ux0 = fr3_cfg_ui_x0();\n"
            "\t\tfloat ux1 = ux0 + fr3_cfg_ui_w();\n"
            "\t\tif ((x2 - x1) >= 180.0f)\n"
            "\t\t{\n"
            "\t\t\tif (x1 <= ux0 + 8.0f) x1 = 0.0f;\n"
            "\t\t\tif (x2 >= ux1 - 8.0f) x2 = 1280.0f;\n"
            "\t\t}\n"
            "\t}",
        )
    elif rel == "fr3/source/ui/ui_funcs.c":
        text = "extern int fr3_cfg_is_43(void);\nextern float fr3_cfg_ui_x0(void);\nextern float fr3_cfg_ui_w(void);\n" + text
        text = text.replace("get_screen_width(main_screen)", "fr3_cfg_ui_w()")
        text = text.replace(
            "\tset_application_render_target_draw_area(0, 0, x, y, x2, y2);\n\tset_application_render_target_aspect(0, 0, x_size * 4.0f, y_size * 3.0f);",
            "\tif (fr3_cfg_is_43())\n"
            "\t\tset_application_render_target_draw_area(0, 0, x, y, x2, y2);\n"
            "\telse\n"
            "\t\tset_application_render_target_draw_area(0, 0, (fr3_cfg_ui_x0() + x * fr3_cfg_ui_w()) / 1280.0f, y, (fr3_cfg_ui_x0() + x2 * fr3_cfg_ui_w()) / 1280.0f, y2);\n"
            "\tset_application_render_target_aspect(0, 0, x_size * 4.0f, y_size * 3.0f);",
        )
        text = text.replace(
            "\tset_application_render_target_aspect(0, 0, 4.0f, 3.0f);",
            "\tset_application_render_target_aspect(0, 0, fr3_cfg_is_43() ? 4.0f : 16.0f, fr3_cfg_is_43() ? 3.0f : 9.0f);",
        )
        text = text.replace(
            "\tx = x * (1.0f / width);",
            "\tx = (x - fr3_cfg_ui_x0()) * (1.0f / width);",
        )
    elif rel == "fr3/source/app3d/rendtarg.c":
        text = (
            '#include "fr3_switch_cfg.h"\n'
            + text
        )
        old_va = """\tswitch (render_info->view_angle_mode)
\t{
\t\tcase VIEW_ANGLE_MODE_WIDTH:
\t\t\ttan_view_angle = (float)tan(render_info->view_angle * 0.5f);
\t\t\trender_info->width_view_angle = render_info->view_angle;
\t\t\trender_info->height_view_angle = (float)atan(render_info->aspect_height / render_info->aspect_width * tan_view_angle) * 2.0f;
\t\t\tbreak;
\t\tcase VIEW_ANGLE_MODE_4_3:
\t\t\ttan_view_angle = (float)tan(render_info->view_angle * 0.5f);
\t\t\trender_info->height_view_angle = (float)atan((tan_view_angle * 0.75f)) * 2.0f;
\t\t\trender_info->width_view_angle = (float)atan(render_info->aspect_width / render_info->aspect_height * (tan_view_angle * 0.75f)) * 2.0f;
\t\t\tbreak;
\t\tcase VIEW_ANGLE_MODE_HEIGHT:
\t\t\ttan_view_angle = (float)tan(render_info->view_angle * 0.5f);
\t\t\trender_info->height_view_angle = render_info->view_angle;
\t\t\trender_info->width_view_angle = (float)atan(render_info->aspect_width / render_info->aspect_height * tan_view_angle) * 2.0f;
\t\t\tbreak;"""
        new_va = """\t{
\t\tfloat eff_va = render_info->view_angle;
\t\tint eff_mode = render_info->view_angle_mode;
\t\tif (render_info->render_type == RENDER_TARGET_MAIN)
\t\t{
\t\t\teff_va += fr3_cfg_fov_offset_rad();
\t\t\tif (eff_va < (float)RAD(35.0)) eff_va = (float)RAD(35.0);
\t\t\tif (eff_va > (float)RAD(115.0)) eff_va = (float)RAD(115.0);
\t\t\t/* True Hor+: preserve vertical FOV of 4:3 and expand horizontal FOV in 16:9! */
\t\t\tif (eff_mode == VIEW_ANGLE_MODE_WIDTH) eff_mode = VIEW_ANGLE_MODE_4_3;
\t\t\tdraw_distance = 800.0f * fr3_cfg_draw_distance_scale();
\t\t}
\t\tswitch (eff_mode)
\t\t{
\t\t\tcase VIEW_ANGLE_MODE_WIDTH:
\t\t\t\ttan_view_angle = (float)tan(eff_va * 0.5f);
\t\t\t\trender_info->width_view_angle = eff_va;
\t\t\t\trender_info->height_view_angle = (float)atan(render_info->aspect_height / render_info->aspect_width * tan_view_angle) * 2.0f;
\t\t\t\tbreak;
\t\t\tcase VIEW_ANGLE_MODE_4_3:
\t\t\t\ttan_view_angle = (float)tan(eff_va * 0.5f);
\t\t\t\trender_info->height_view_angle = (float)atan((tan_view_angle * 0.75f)) * 2.0f;
\t\t\t\trender_info->width_view_angle = (float)atan(render_info->aspect_width / render_info->aspect_height * (tan_view_angle * 0.75f)) * 2.0f;
\t\t\t\tbreak;
\t\t\tcase VIEW_ANGLE_MODE_HEIGHT:
\t\t\t\ttan_view_angle = (float)tan(eff_va * 0.5f);
\t\t\t\trender_info->height_view_angle = eff_va;
\t\t\t\trender_info->width_view_angle = (float)atan(render_info->aspect_width / render_info->aspect_height * tan_view_angle) * 2.0f;
\t\t\t\tbreak;"""
        if old_va not in text:
            raise RuntimeError("Failed to patch Hor+ view angles in rendtarg.c")
        text = text.replace(old_va, new_va, 1)
        text = text.replace(
            "\t\tdefault:\n#line 497",
            "\t\t\tdefault:\n#line 497",
        )
        text = text.replace(
            "\trender_info->distance_factor = (float)tan(RAD(54.43) * 0.5) / tan_view_angle;",
            "\t}\n"
            "\trender_info->distance_factor = (float)tan(RAD(54.43) * 0.5) / tan_view_angle;\n"
            "\tif (render_info->render_type == RENDER_TARGET_MAIN)\n"
            "\t{\n"
            "\t\tfloat dscale = fr3_cfg_draw_distance_scale();\n"
            "\t\tif (dscale > 0.25f) render_info->distance_factor /= dscale;\n"
            "\t}",
        )
        old_scan = "\t\t\t\trender_info->sector_scan_radius =\n\t\t\t\t\tapplication_sector_scan_table[main_render_target_count - 1][application_visual_range][render_target];"
        new_scan = (
            "\t\t\t\t{\n"
            "\t\t\t\t\tint scan_rad = application_sector_scan_table[main_render_target_count - 1][application_visual_range][render_target];\n"
            "\t\t\t\t\tif (render_target == RENDER_TARGET_MAIN)\n"
            "\t\t\t\t\t{\n"
            "\t\t\t\t\t\tfloat dscale = fr3_cfg_draw_distance_scale();\n"
            "\t\t\t\t\t\tif (dscale > 1.0f)\n"
            "\t\t\t\t\t\t{\n"
            "\t\t\t\t\t\t\tscan_rad = (int)(scan_rad * dscale + 0.5f);\n"
            "\t\t\t\t\t\t\tif (scan_rad > 18) scan_rad = 18;\n"
            "\t\t\t\t\t\t}\n"
            "\t\t\t\t\t}\n"
            "\t\t\t\t\trender_info->sector_scan_radius = scan_rad;\n"
            "\t\t\t\t}"
        )
        if old_scan not in text:
            raise RuntimeError("Failed to patch sector_scan_radius scaling in rendtarg.c")
        text = text.replace(old_scan, new_scan, 1)
        old_da = """\trender_info->x1 = x1 * width;
\trender_info->y1 = y1 * height;
\trender_info->x2 = x2 * width;
\trender_info->y2 = y2 * height;"""
        new_da = """\tif (render_target == RENDER_TARGET_MAIN && fr3_cfg_is_43())
\t{
\t\trender_info->x1 = fr3_cfg_ui_x0() + x1 * fr3_cfg_ui_w();
\t\trender_info->x2 = fr3_cfg_ui_x0() + x2 * fr3_cfg_ui_w();
\t}
\telse
\t{
\t\trender_info->x1 = x1 * width;
\t\trender_info->x2 = x2 * width;
\t}
\trender_info->y1 = y1 * height;
\trender_info->y2 = y2 * height;"""
        if old_da not in text:
            raise RuntimeError("Failed to patch draw_area in rendtarg.c")
        text = text.replace(old_da, new_da, 1)
        text = text.replace(
            "\trender_info->drawable = drawable;",
            "\tif (render_target == RENDER_TARGET_MIRROR)\n"
            "\t{\n"
            "\t\tif (g_fr3_cfg.mirror_mode == 2) drawable = 0;\n"
            "\t\telse if (g_fr3_cfg.mirror_mode == 1 && render_info->valid) drawable = 1;\n"
            "\t}\n"
            "\trender_info->drawable = drawable;",
        )
        text = text.replace(
            "\t\t\t\t\tcase RENDER_TARGET_MIRROR:\n\t\t\t\t\t\trender_info->viewport_x1 = 0.0f;",
            "\t\t\t\t\tcase RENDER_TARGET_MIRROR:\n"
            "\t\t\t\t\t\tif (g_fr3_cfg.mirror_mode == 2) render_info->drawable = 0;\n"
            "\t\t\t\t\t\trender_info->viewport_x1 = 0.0f;",
        )
    elif rel == "fr3/source/entity/people/director/director.c":
        text = "extern int fr3_cfg_effective_screen_mode(int profile_mode);\n" + text
        text = text.replace(
            "if (get_driver_profile_screen_mode() == 2)",
            "if (fr3_cfg_effective_screen_mode(get_driver_profile_screen_mode()) == 2)",
        )
    elif rel == "unnamed/draw3d.c":
        text = '#include "fr3_switch_cfg.h"\n' + text
        text = text.replace("\tprocess_shadows();", "\tif (g_fr3_cfg.shadows_enabled)\n\t\tprocess_shadows();")
        text = text.replace(
            "\t\t\t\t\tcase RENDER_TARGET_ENVMAP:\n\t\t\t\t\t\tif (OBJECT_3D_ID_VALID(get_track_mini_horizon_id()))",
            "\t\t\t\t\tcase RENDER_TARGET_ENVMAP:\n\t\t\t\t\t\tif (!g_fr3_cfg.envmap_enabled) break;\n\t\t\t\t\t\tif (OBJECT_3D_ID_VALID(get_track_mini_horizon_id()))",
        )
        text = text.replace(
            "void draw_application_particle_systems(void)\n{",
            "void draw_application_particle_systems(void)\n{\n\tif (g_fr3_cfg.particles_mode == 0) return;",
        )
    elif rel == "fr3/source/database/car_parts.h":
        text = text.replace(
            "typedef DATABASE_BODY_STRUCT DATABASE_BODY;",
            'typedef DATABASE_BODY_STRUCT DATABASE_BODY;\n'
            '_Static_assert(__builtin_offsetof(DATABASE_BODY, dimensions) == 0x60, "LP64 DATABASE_BODY.dimensions");\n'
            '_Static_assert(__builtin_offsetof(DATABASE_BODY, object_3d_shape_name) == 0x70, "LP64 DATABASE_BODY.object_3d_shape_name");\n'
            '_Static_assert(__builtin_offsetof(DATABASE_BODY, database_id) == 0x84, "LP64 DATABASE_BODY.database_id");',
            1,
        )
    elif rel == "unnamed/bodylist.c":
        text = text.replace("*(int *)(body + 0x70)", "*(int *)(body + 0x84)")
    elif rel == "modules5/3d/3dconstr.c":
        old_c3d = "\tobject = (OBJECT_3D_INSTANCE *)memory;\n\tmemory_ptr = memory + sizeof(OBJECT_3D_INSTANCE);"
        new_c3d = "\tobject = (OBJECT_3D_INSTANCE *)memory;\n\tmemset(object, 0, sizeof(OBJECT_3D_INSTANCE));\n\tmemory_ptr = memory + sizeof(OBJECT_3D_INSTANCE);"
        if old_c3d not in text:
            raise RuntimeError("Failed to patch memset in 3dconstr.c")
        text = text.replace(old_c3d, new_c3d, 1)
        # LP64 fix: scene->number_of_keyframes (offset 0x0f) is actually number_of_texture_transforms,
        # and object->keyframes (offset 0x98) is OBJECT_3D_TEXTURE_TRANSFORM **texture_transforms (8B pointers!).
        if text.count("scene->number_of_keyframes * sizeof(float)") != 3:
            raise RuntimeError("Failed to patch LP64 texture_transforms pointer allocation in 3dconstr.c")
        text = text.replace("scene->number_of_keyframes * sizeof(float)", "scene->number_of_keyframes * sizeof(void *)")
        # Huge objects (SEA/SEA1/SEA2/RIVER/TREEWALL) with radius > max LOD threshold: use distance to bounding sphere
        old_lod = "\tif (active_3d_environment)\n\t\tdistance *= active_3d_environment->lod_scale;"
        new_lod = (
            "\tif (scene->radius > 100.0f && scene->number_of_lod_thresholds >= 2 &&\n"
            "\t\tscene->radius > scene->lod_thresholds[scene->number_of_lod_thresholds - 1] * 0.5f)\n"
            "\t{\n"
            "\t\tdistance -= scene->radius;\n"
            "\t\tif (distance < 0.0f) distance = 0.0f;\n"
            "\t}\n"
            "\tif (active_3d_environment)\n\t\tdistance *= active_3d_environment->lod_scale;"
        )
        if old_lod not in text:
            raise RuntimeError("Failed to patch huge-object LOD distance in 3dconstr.c")
        text = text.replace(old_lod, new_lod, 1)
    elif rel == "fr3/source/game/gf_main.c":
        old_gf_body = """typedef struct
{
\tchar unknown_0[0x5c];
\tchar name[0x20];
} CAR_BODY;"""
        new_gf_body = """typedef struct
{
\tchar unknown_0[0x70];
\tchar name[0x14];
} CAR_BODY;
_Static_assert(__builtin_offsetof(CAR_BODY, name) == 0x70, "LP64 CAR_BODY.name == DATABASE_BODY.object_3d_shape_name");"""
        if old_gf_body not in text:
            raise RuntimeError("Failed to patch LP64 CAR_BODY in gf_main.c")
        text = text.replace(old_gf_body, new_gf_body, 1)
    elif rel == "fr3/source/entity/gameplay/gp_misc.c":
        text = text.replace(
            "typedef struct\n{\n\tchar unknown_0[0x54];\n\tfloat length;\n} CAR_BODY_DATA;",
            'typedef struct\n{\n\tchar unknown_0[0x68];\n\tfloat length;\n} CAR_BODY_DATA;\n_Static_assert(__builtin_offsetof(CAR_BODY_DATA, length) == 0x68, "LP64 CAR_BODY_DATA.length");',
            1,
        )
    elif rel == "fr3/source/entity/people/driver/ai/behave/bh_game.c":
        text = text.replace(
            "typedef struct\n{\n\tchar data_0[0x4c];\n\tfloat width;\n} CAR_BODY_DATA;",
            'typedef struct\n{\n\tchar data_0[0x60];\n\tfloat width;\n} CAR_BODY_DATA;\n_Static_assert(__builtin_offsetof(CAR_BODY_DATA, width) == 0x60, "LP64 CAR_BODY_DATA.width");',
            1,
        )
    elif rel == "fr3/source/entity/people/driver/ai/behave/bh_highl.c":
        text = text.replace(
            "typedef struct\n{\n\tchar unknown_0[0x2c];\n\tPHYSICS_STATE *state;\n\tchar unknown_30[0x6c];\n\tCAR_WHEEL_POINT *wheels;\n} PHYSICS;",
            'typedef struct\n{\n\tchar unknown_0[0x40];\n\tPHYSICS_STATE *state;\n\tchar unknown_48[0x78];\n\tCAR_WHEEL_POINT *wheels;\n} PHYSICS;\n_Static_assert(__builtin_offsetof(PHYSICS, state) == 0x40, "LP64 PHYSICS.state");\n_Static_assert(__builtin_offsetof(PHYSICS, wheels) == 0xc0, "LP64 PHYSICS.wheels");',
            1,
        )
        text = text.replace(
            "typedef struct\n{\n\tchar unknown_0[0x4c];\n\tfloat width;\n} CAR_BODY;",
            'typedef struct\n{\n\tchar unknown_0[0x60];\n\tfloat width;\n} CAR_BODY;\n_Static_assert(__builtin_offsetof(CAR_BODY, width) == 0x60, "LP64 CAR_BODY.width");',
            1,
        )
    elif rel == "fr3/source/entity/people/driver/ai/behave/bh_prcv.c":
        text = text.replace(
            "typedef struct\n{\n\tchar unknown_0[0x4c];\n\tfloat width;\n\tchar unknown_50[0x4];\n\tfloat length;\n} CAR_BODY;",
            'typedef struct\n{\n\tchar unknown_0[0x60];\n\tfloat width;\n\tchar unknown_64[0x4];\n\tfloat length;\n} CAR_BODY;\n_Static_assert(__builtin_offsetof(CAR_BODY, width) == 0x60, "LP64 CAR_BODY.width");\n_Static_assert(__builtin_offsetof(CAR_BODY, length) == 0x68, "LP64 CAR_BODY.length");',
            1,
        )
    elif rel == "unnamed/language.c":
        # Retail EN ISO ships English fonts (FONTS\fontbase.dat); default to English (0 = tlate_en.dat)
        # instead of upstream Czech edition's hardcoded 7 (tlate_cz.dat).
        text = text.replace("system_language = 7;", "system_language = 0;")

    # 7b. AArch64 AAPCS64 variadic safety:
    #     - C11 promotes char/short->int and float->double in '...'; GCC emits a hard trap (`brk #1000`)
    #       if va_arg(..., unsigned char/short/float) is ever reached (84 hits in ui_attrs.c!).
    if rel.endswith(".c") and "va_arg" in text:
        text = re.sub(r"va_arg\s*\(([^,]+),\s*unsigned\s+char\s*\)", r"(unsigned char)va_arg(\1, int)", text)
        text = re.sub(r"va_arg\s*\(([^,]+),\s*signed\s+char\s*\)", r"(signed char)va_arg(\1, int)", text)
        text = re.sub(r"va_arg\s*\(([^,]+),\s*char\s*\)", r"(char)va_arg(\1, int)", text)
        text = re.sub(r"va_arg\s*\(([^,]+),\s*unsigned\s+short\s*\)", r"(unsigned short)va_arg(\1, int)", text)
        text = re.sub(r"va_arg\s*\(([^,]+),\s*short\s*\)", r"(short)va_arg(\1, int)", text)
        text = re.sub(r"va_arg\s*\(([^,]+),\s*float\s*\)", r"(float)va_arg(\1, double)", text)
    #     - Bare integer `0` passed for pointer-taking ui_attr_* leaves garbage in upper 32 bits of stack slots!
    #     - `ui_attr_item_number` / `ui_attr_item_number2` read `intptr_t` (64-bit) so cast all callers to `(intptr_t)`.
    if rel.endswith(".c") and "ui_attr_" in text:
        _ptr_ui_attrs = (
            "ui_attr_add_text|ui_attr_association|ui_attr_child|ui_attr_down_connection|"
            "ui_attr_draw_function|ui_attr_function|ui_attr_highlighted_function|"
            "ui_attr_highlighted_texture_graphic|ui_attr_left_connection|ui_attr_next|"
            "ui_attr_object_id|ui_attr_parent|ui_attr_prev|ui_attr_right_connection|"
            "ui_attr_link_1b4|ui_attr_selected_texture_graphic|ui_attr_sound_effect|"
            "ui_attr_text|ui_attr_texture_graphic|ui_attr_time_colour_function|"
            "ui_attr_time_position_function|ui_attr_time_size_function|"
            "ui_attr_up_connection|ui_attr_time_function"
        )
        text = re.sub(rf"\b({_ptr_ui_attrs})\s*,\s*0\b(?!\.)", r"\1, (void *)0", text)
        if rel != "modules5/ui/ui_sys/ui_attrs/ui_attrs.c":
            text = re.sub(r"\b(ui_attr_item_number2?)\s*,\s*([^,\)\n]+)", r"\1, (intptr_t)(\2)", text)

    # 8. Unify all 14 shared LP64-sensitive struct families with _Static_assert proofs!
    text, unified_n = unify_file_structs(rel, text)
    return text, unified_n


from typing import Tuple


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--upstream", required=True, help="Path to upstream/fr3-re/src")
    ap.add_argument("--out", required=True, help="Output path e.g. build/fr3_src")
    args = ap.parse_args()

    src_root = Path(args.upstream)
    out_root = Path(args.out)
    updated = 0
    total = 0
    total_unified = 0

    for p in sorted(src_root.rglob("*")):
        if not p.is_file():
            continue
        if p.suffix.lower() not in (".c", ".h"):
            continue
        rel = p.relative_to(src_root).as_posix()
        total += 1
        dst = out_root / rel
        raw = p.read_bytes().decode("latin-1")
        new_text, un = sanitize_text(rel, raw)
        total_unified += un
        if dst.exists():
            old_text = dst.read_bytes().decode("latin-1")
            if old_text == new_text:
                continue
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(new_text.encode("latin-1"))
        updated += 1

    print(f"Prepared {total} files into {out_root} ({updated} updated, {total_unified} LP64 structs unified with _Static_assert)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
