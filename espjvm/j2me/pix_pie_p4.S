/*
 * Pixel loops with the ESP32-P4's 128-bit vector unit (PIE). Only to be called through pix_pie.h, which
 * switches the unit on with interrupts off: the FreeRTOS way of using it would pin the calling Java
 * thread to whatever core it happens to be on.
 *
 * They process blocks of 8 pixels; dst is 16-byte aligned, src need not be. Up to 16 bytes past the last
 * block of src are read (see pie_keep()).
 */
    .text
    .align 4

/* void pie_copy16(void *dst, const void *src, uint32_t blocks) */
    .global pie_copy16
    .type pie_copy16, @function
pie_copy16:
    esp.ld.128.usar.ip q0, a1, 16
1:  esp.vld.128.ip   q1, a1, 16
    esp.src.q.qup    q2, q0, q1
    esp.vst.128.ip   q2, a0, 16
    addi a2, a2, -1
    bnez a2, 1b
    ret
    .size pie_copy16, .-pie_copy16

/* void pie_fill16(void *dst, const uint16_t *pixel, uint32_t blocks) */
    .global pie_fill16
    .type pie_fill16, @function
pie_fill16:
    esp.vldbc.16.ip  q0, a1, 0
1:  esp.vst.128.ip   q0, a0, 16
    addi a2, a2, -1
    bnez a2, 1b
    ret
    .size pie_fill16, .-pie_fill16

/* void pie_blend16(uint16_t *dst, const uint16_t *src, uint32_t blocks, const uint16_t *k)
 * k = 8 lanes each of: alpha, 16 - alpha, 0xF800, 0x07E0, 0x001F (16-byte aligned).
 * Per field: (src * alpha + dst * (16 - alpha)) >> 4, the same as pix_blend(). */
    .global pie_blend16
    .type pie_blend16, @function
pie_blend16:
    esp.vld.128.ip   q6, a3, 16             /* alpha */
    esp.vld.128.ip   q7, a3, 16             /* 16 - alpha */
    li   a4, 4
    esp.ld.128.usar.ip q2, a1, 16
1:  esp.vld.128.ip   q3, a1, 16
    esp.src.q.qup    q0, q2, q3             /* q0 = 8 source pixels */
    esp.vld.128.ip   q1, a0, 0              /* q1 = 8 target pixels */

    esp.vld.128.ip   q3, a3, 16             /* red */
    esp.zero.qacc
    esp.andq         q4, q0, q3
    esp.vmulas.u16.qacc q4, q6
    esp.andq         q4, q1, q3
    esp.vmulas.u16.qacc q4, q7
    esp.srcmb.u16.qacc q5, a4, 0
    esp.andq         q5, q5, q3

    esp.vld.128.ip   q3, a3, 16             /* green */
    esp.zero.qacc
    esp.andq         q4, q0, q3
    esp.vmulas.u16.qacc q4, q6
    esp.andq         q4, q1, q3
    esp.vmulas.u16.qacc q4, q7
    esp.srcmb.u16.qacc q4, a4, 0
    esp.andq         q4, q4, q3
    esp.orq          q5, q5, q4

    esp.vld.128.ip   q3, a3, -32            /* blue */
    esp.zero.qacc
    esp.andq         q4, q0, q3
    esp.vmulas.u16.qacc q4, q6
    esp.andq         q4, q1, q3
    esp.vmulas.u16.qacc q4, q7
    esp.srcmb.u16.qacc q4, a4, 0
    esp.orq          q5, q5, q4

    esp.vst.128.ip   q5, a0, 16
    addi a2, a2, -1
    bnez a2, 1b
    ret
    .size pie_blend16, .-pie_blend16
