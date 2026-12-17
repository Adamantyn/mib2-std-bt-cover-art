@ start.S - process entry for ugzwifi (copy of patch/wifi_usb/wpa/wpa2d/start.S) on QNX 6.5 ARM (no QNX SDK on the desk, so no crt1.o).
@ Same steps as the _start of the unit's own executables (checked in bin/in32 at 0x1006ac):
@ r0 = exit hook from the loader, argc at [sp], argv after it, envp after argv's NULL, auxv after envp's NULL;
@ _init_libc(argc, argv, envp, auxv, exit_hook) then main(argc, argv, envp) then exit().
@ Not done (ugzwifi has no C++ constructors): _init/_fini, init arrays, atexit(_fini).
	.syntax unified
	.arm
	.text
	.globl	_start
	.type	_start, %function
_start:
	mov	r4, r0
	ldr	r0, [sp]
	add	r1, sp, #4
	add	r2, r1, r0, lsl #2
	add	r2, r2, #4
	mov	r3, r2
1:	ldr	r12, [r3], #4
	teq	r12, #0
	bne	1b
	str	r4, [sp, #-4]!
	mov	r4, r0
	mov	r5, r1
	mov	r6, r2
	bl	_init_libc
	add	sp, sp, #4
	mov	r0, r4
	mov	r1, r5
	mov	r2, r6
	bl	main
	bl	exit
	.size	_start, . - _start
	.section .note.GNU-stack,"",%progbits
