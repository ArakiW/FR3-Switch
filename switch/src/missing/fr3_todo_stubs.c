/* Weak logged stubs & BSS storage for the remaining 15 un-decompiled upstream todo files.
 * Every symbol here is __attribute__((weak)) so as each file is decompiled in Step 6,
 * its strong implementation cleanly overrides the stub with zero link conflicts!
 */
#include <stdint.h>
#include <stddef.h>

extern void fr3_switch_log(const char *fmt, ...);

static void fr3_log_stub_once(const char *name, uint8_t *flag) {
    if (!*flag) {
        *flag = 1;
        fr3_switch_log("[FR3-TODO-STUB] called %s", name);
    }
}

#define FR3_WEAK_STUB(fn) \
    __attribute__((weak)) intptr_t fn(void) { \
        static uint8_t logged = 0; \
        fr3_log_stub_once(#fn, &logged); \
        return 0; \
    }

/* Un-decompiled todo functions */
FR3_WEAK_STUB(FUN_004fa0d0)
FR3_WEAK_STUB(FUN_00529f90)
FR3_WEAK_STUB(FUN_005301c0)
FR3_WEAK_STUB(FUN_00530e10)
FR3_WEAK_STUB(draw_text_function)
FR3_WEAK_STUB(func_419590)
FR3_WEAK_STUB(func_41e630)
FR3_WEAK_STUB(func_41e670)
FR3_WEAK_STUB(func_41e680)
FR3_WEAK_STUB(func_420bc0)
FR3_WEAK_STUB(func_420c00)
FR3_WEAK_STUB(func_420c10)
FR3_WEAK_STUB(func_421370)
FR3_WEAK_STUB(func_4213b0)
FR3_WEAK_STUB(func_421490)
FR3_WEAK_STUB(func_421630)
FR3_WEAK_STUB(func_421650)
FR3_WEAK_STUB(func_4217d0)
FR3_WEAK_STUB(func_423410)
FR3_WEAK_STUB(func_423470)
FR3_WEAK_STUB(func_423510)
FR3_WEAK_STUB(func_4235d0)
FR3_WEAK_STUB(func_423710)
FR3_WEAK_STUB(func_4238c0)
FR3_WEAK_STUB(func_423b90)
FR3_WEAK_STUB(func_423c40)
FR3_WEAK_STUB(func_438310)
FR3_WEAK_STUB(func_438390)
FR3_WEAK_STUB(func_4383c0)
FR3_WEAK_STUB(func_4383d0)
FR3_WEAK_STUB(func_438400)
FR3_WEAK_STUB(func_438480)
FR3_WEAK_STUB(func_438680)
FR3_WEAK_STUB(func_4386b0)
FR3_WEAK_STUB(func_4386f0)
FR3_WEAK_STUB(func_438740)
FR3_WEAK_STUB(func_4387a0)
FR3_WEAK_STUB(func_438950)
FR3_WEAK_STUB(func_43a8a0)
FR3_WEAK_STUB(func_43aaa0)
FR3_WEAK_STUB(func_445600)
FR3_WEAK_STUB(func_445690)
FR3_WEAK_STUB(func_445990)
FR3_WEAK_STUB(func_4459b0)
FR3_WEAK_STUB(func_4459c0)
FR3_WEAK_STUB(func_4459d0)
FR3_WEAK_STUB(func_4459e0)
FR3_WEAK_STUB(func_445a30)
FR3_WEAK_STUB(func_4463b0)
FR3_WEAK_STUB(func_446d30)
FR3_WEAK_STUB(func_4470f0)
FR3_WEAK_STUB(func_4479a0)
FR3_WEAK_STUB(func_447a00)
FR3_WEAK_STUB(func_447a60)
FR3_WEAK_STUB(func_44ad50)
FR3_WEAK_STUB(func_44add0)
FR3_WEAK_STUB(func_44ade0)
FR3_WEAK_STUB(func_44ae50)
FR3_WEAK_STUB(func_44ae90)
FR3_WEAK_STUB(func_44aeb0)
FR3_WEAK_STUB(func_44bd00)
FR3_WEAK_STUB(func_44bd10)
FR3_WEAK_STUB(func_44be30)
FR3_WEAK_STUB(func_44be50)
FR3_WEAK_STUB(func_44c560)
FR3_WEAK_STUB(func_44c990)
FR3_WEAK_STUB(func_44ca60)
FR3_WEAK_STUB(func_44ca70)
FR3_WEAK_STUB(func_44cc40)
FR3_WEAK_STUB(func_45e840)
FR3_WEAK_STUB(func_461960)
FR3_WEAK_STUB(func_4619d0)
FR3_WEAK_STUB(func_4941c0)
FR3_WEAK_STUB(func_494240)
FR3_WEAK_STUB(func_494270)
FR3_WEAK_STUB(func_494430)
FR3_WEAK_STUB(func_494910)
FR3_WEAK_STUB(func_4e03e0)
FR3_WEAK_STUB(func_4e0ca0)
FR3_WEAK_STUB(func_4e0cf0)
FR3_WEAK_STUB(func_4e0d40)
FR3_WEAK_STUB(func_4f9f00)
FR3_WEAK_STUB(func_4fa070)
FR3_WEAK_STUB(func_4fa0c0)
FR3_WEAK_STUB(func_4fa120)
FR3_WEAK_STUB(func_4fa250)
FR3_WEAK_STUB(func_4fd2e0)
FR3_WEAK_STUB(func_4fd850)
FR3_WEAK_STUB(func_4fdad0)
FR3_WEAK_STUB(func_4fe5c0)
FR3_WEAK_STUB(func_500dd0)
FR3_WEAK_STUB(func_501860)
FR3_WEAK_STUB(func_501870)
FR3_WEAK_STUB(func_501920)
FR3_WEAK_STUB(func_501930)
FR3_WEAK_STUB(func_5019c0)
FR3_WEAK_STUB(func_5019d0)
FR3_WEAK_STUB(func_5019e0)
FR3_WEAK_STUB(func_5019f0)
FR3_WEAK_STUB(func_501a00)
FR3_WEAK_STUB(func_501a10)
FR3_WEAK_STUB(func_501ae0)
FR3_WEAK_STUB(func_505c70)
FR3_WEAK_STUB(func_506790)
FR3_WEAK_STUB(func_507de0)
FR3_WEAK_STUB(func_528640)
FR3_WEAK_STUB(func_528740)
FR3_WEAK_STUB(func_528750)
FR3_WEAK_STUB(func_528950)
FR3_WEAK_STUB(func_528fc0)
FR3_WEAK_STUB(func_5295d0)
FR3_WEAK_STUB(func_529620)
FR3_WEAK_STUB(func_5296c0)
FR3_WEAK_STUB(func_529960)
FR3_WEAK_STUB(func_529d60)
FR3_WEAK_STUB(func_52a220)
FR3_WEAK_STUB(func_52ae90)
FR3_WEAK_STUB(func_52b0e0)
FR3_WEAK_STUB(func_52b110)
FR3_WEAK_STUB(func_52b8e0)
FR3_WEAK_STUB(func_52b9d0)
FR3_WEAK_STUB(func_52bf40)
FR3_WEAK_STUB(func_52bf50)
FR3_WEAK_STUB(func_52c700)
FR3_WEAK_STUB(func_52da70)
FR3_WEAK_STUB(func_52da90)
FR3_WEAK_STUB(func_52dac0)
FR3_WEAK_STUB(func_52db30)
FR3_WEAK_STUB(func_52db40)
FR3_WEAK_STUB(func_52dbf0)
FR3_WEAK_STUB(func_52dfd0)
FR3_WEAK_STUB(func_52e010)
FR3_WEAK_STUB(func_52e0e0)
FR3_WEAK_STUB(func_52fb10)
FR3_WEAK_STUB(func_52fb20)
FR3_WEAK_STUB(func_52fd80)
FR3_WEAK_STUB(func_52fe30)
FR3_WEAK_STUB(func_52fee0)
FR3_WEAK_STUB(func_52ff80)
FR3_WEAK_STUB(func_530500)
FR3_WEAK_STUB(func_5307f0)
FR3_WEAK_STUB(func_530850)
FR3_WEAK_STUB(func_530950)
FR3_WEAK_STUB(func_530af0)
FR3_WEAK_STUB(func_530b70)
FR3_WEAK_STUB(func_530bd0)
FR3_WEAK_STUB(func_530ca0)
FR3_WEAK_STUB(func_530f70)
FR3_WEAK_STUB(func_5311d0)
FR3_WEAK_STUB(func_531430)
FR3_WEAK_STUB(func_531730)
FR3_WEAK_STUB(func_5318f0)
FR3_WEAK_STUB(func_531df0)
FR3_WEAK_STUB(func_531fb0)
FR3_WEAK_STUB(func_532050)
FR3_WEAK_STUB(func_5320f0)
FR3_WEAK_STUB(func_532310)
FR3_WEAK_STUB(get_font_height)
FR3_WEAK_STUB(get_position_with_offset_on_racing_line)
FR3_WEAK_STUB(initialise_font_system_platform)
FR3_WEAK_STUB(update_driver_inputs_to_car)

/* Weak BSS/data blocks for globals defined inside the 15 un-decompiled todo files */
__attribute__((weak, aligned(16))) uint8_t data_5828d4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5828dc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58c7bc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58cfa4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58cfd4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58f688[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58f68c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58fa8c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58faac[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58fabc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58fac0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58fac4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_58fad4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_59065c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_590d20[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_591764[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5925e8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5925ec[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594888[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5948a4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5948ac[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5948c0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b00[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b04[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b50[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b54[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b58[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b5c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_594b60[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b37a0[16384] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b4da0[16384] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b63a0[2048] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6660[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6664[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6668[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b666c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6680[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6684[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6688[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b668c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6694[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6698[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66a0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66a8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66b0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66b8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66c0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66c8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66d0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66d4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66d8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66dc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66e0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66e4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66e8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66ec[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66f0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66f4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b66f8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_5b6700[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637438[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_63743c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637440[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637444[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637448[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_63744c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637450[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637454[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637458[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_63745c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637460[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637464[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637468[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_63746c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637470[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_637474[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_63a070[2097152] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7519f8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_751a1c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_751a40[4096] = {0};
__attribute__((weak, aligned(16))) uint8_t data_751b40[16384] = {0};
__attribute__((weak, aligned(16))) uint8_t data_799b90[65536] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d190[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d1d0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d220[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d224[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d230[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d270[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d2b0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d2f0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d2f8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d2fc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d300[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d340[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_79d380[131072] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba380[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba3c0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba3d0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba3d4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba3dc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba3e0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba404[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba424[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba434[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba450[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba464[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba470[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba478[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba47c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba480[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba484[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba488[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba48c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba490[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba494[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba498[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba49c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4a0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4a8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4ac[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4b0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4b4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4b8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4bc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4c0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4c4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4c8[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4cc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4d0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4d4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4dc[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4e0[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4e4[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_7ba4ec[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_80a5c8[131072] = {0};
__attribute__((weak, aligned(16))) uint8_t data_81f61c[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_8e10a0[16384] = {0};
__attribute__((weak, aligned(16))) uint8_t data_8f20b0[4096] = {0};
__attribute__((weak, aligned(16))) uint8_t data_8f70d0[16384] = {0};
__attribute__((weak, aligned(16))) uint8_t data_8f9e70[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_8fc2ec[256] = {0};
__attribute__((weak, aligned(16))) uint8_t data_8fc30c[256] = {0};

/* Remove constructor overwrite now that fr3_physics.c strongly defines data_594888 = 50. */
