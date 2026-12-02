/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Relocating shim for code handed to the RK3288 boot ROM over USB (the "472" stage).
 * The ROM does not load that stage at address 0, but U-Boot SPL is linked to run at 0.
 * This shim is position independent: it turns the MMU and caches off, optionally starts the
 * watchdog, optionally clears the boot ROM download flag, copies the payload that follows it
 * to address 0 and jumps there.
 *
 * Layout of the download: [this shim, 256 bytes][payload, PAYLOAD_LEN bytes]
 */
#ifndef PAYLOAD_LEN
#define PAYLOAD_LEN 0x190000
#endif
#define SHIM_SIZE 0x100
#define ROUTINE_AT 0x06000000
	.arm
	.text
	.global _start
_start:
	b	1f
	.word	0
1:	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #5		/* MMU and data cache off */
	bic	r0, r0, #0x1800		/* instruction cache and branch prediction off */
	mcr	p15, 0, r0, c1, c0, 0
	isb
#ifdef START_WDT
	ldr	r0, =0xff800000		/* DesignWare watchdog */
	mov	r1, #13
	str	r1, [r0, #4]		/* TORR */
	mov	r1, #0x76
	str	r1, [r0, #12]		/* CRR */
	mov	r1, #1
	str	r1, [r0]		/* CR: enable, reset */
#endif
#ifdef CLEAR_BROM_FLAG
	/*
	 * Entering mask ROM through the stock loader leaves BOOT_BROM_DOWNLOAD in the PMU boot
	 * mode register; an unmodified SPL would hand straight back to the ROM. Clear it, so the
	 * storage SPL can be tested over USB exactly as it will run from the eMMC.
	 */
	ldr	r0, =0xff730094
	mov	r1, #0
	str	r1, [r0]
	str	r1, [r0, #4]		/* PMU_SYS_REG1: diagnostic breadcrumbs */
#endif
	adr	r4, _start		/* where the ROM actually put us */
	adr	r0, copy_start
	ldr	r1, =ROUTINE_AT
	adr	r2, copy_end
2:	ldr	r3, [r0], #4
	str	r3, [r1], #4
	cmp	r0, r2
	blo	2b
	add	r0, r4, #SHIM_SIZE	/* source: the payload */
	mov	r1, #0			/* destination */
	ldr	r2, =PAYLOAD_LEN
	ldr	pc, =ROUTINE_AT
copy_start:
3:	ldr	r3, [r0], #4
	str	r3, [r1], #4
	subs	r2, r2, #4
	bgt	3b
	mov	r0, #0
	mcr	p15, 0, r0, c7, c5, 0	/* invalidate instruction cache */
	mcr	p15, 0, r0, c7, c5, 6	/* invalidate branch predictor */
	dsb
	isb
	mov	r0, #0
	bx	r0
copy_end:
	.ltorg
	.balign SHIM_SIZE
