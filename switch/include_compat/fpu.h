/* Switch ARM64 compatibility override for fpu.h (replaces Watcom #pragma aux) */
#ifndef FPU_H
#define FPU_H

extern void set_fpu_control_word(void);
extern void float_to_int(float value, int *result);
extern void double_to_int(double value, int *result);

#endif /* FPU_H */
