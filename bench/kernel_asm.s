# Hand-written AVX-512 version of k_mask: void kmask_asm(u32*dst /*rdi*/, u32 colour /*esi*/, const u8*mask /*rdx*/, int n /*ecx*/)
.intel_syntax noprefix
.globl kmask_asm
.section .rodata
.align 64
repl: .byte 0,0,0,0,4,4,4,4,8,8,8,8,12,12,12,12,0,0,0,0,4,4,4,4,8,8,8,8,12,12,12,12,0,0,0,0,4,4,4,4,8,8,8,8,12,12,12,12,0,0,0,0,4,4,4,4,8,8,8,8,12,12,12,12
alfa: .byte 3,3,3,3,7,7,7,7,11,11,11,11,15,15,15,15,3,3,3,3,7,7,7,7,11,11,11,11,15,15,15,15,3,3,3,3,7,7,7,7,11,11,11,11,15,15,15,15,3,3,3,3,7,7,7,7,11,11,11,11,15,15,15,15
.text
.align 64
kmask_asm:
  vpbroadcastd zmm16, esi
  vmovdqa64 zmm17, [rip+repl]
  vpshufb zmm18, zmm16, [rip+alfa]
  vpxorq zmm19, zmm19, zmm19
  mov eax, 128
  vpbroadcastw zmm20, eax
  mov eax, 257
  vpbroadcastw zmm21, eax
  vpternlogd zmm22, zmm22, zmm22, 255
  vpunpcklbw zmm23, zmm16, zmm19
  vpunpcklbw zmm24, zmm18, zmm19
  xor eax, eax
.align 32
1: vpmovzxbd zmm0, [rdx+rax]
  vpshufb zmm0, zmm0, zmm17
  vmovdqu32 zmm1, [rdi+rax*4]
  vpunpcklbw zmm2, zmm0, zmm19
  vpunpckhbw zmm3, zmm0, zmm19
  vpmullw zmm4, zmm2, zmm24
  vpmullw zmm5, zmm3, zmm24
  vpmullw zmm2, zmm2, zmm23
  vpmullw zmm3, zmm3, zmm23
  vpaddw zmm4, zmm4, zmm20
  vpaddw zmm5, zmm5, zmm20
  vpaddw zmm2, zmm2, zmm20
  vpaddw zmm3, zmm3, zmm20
  vpmulhuw zmm4, zmm4, zmm21
  vpmulhuw zmm5, zmm5, zmm21
  vpmulhuw zmm2, zmm2, zmm21
  vpmulhuw zmm3, zmm3, zmm21
  vpackuswb zmm4, zmm4, zmm5
  vpxord zmm4, zmm4, zmm22
  vpunpcklbw zmm5, zmm4, zmm19
  vpunpckhbw zmm6, zmm4, zmm19
  vpunpcklbw zmm7, zmm1, zmm19
  vpunpckhbw zmm8, zmm1, zmm19
  vpmullw zmm7, zmm7, zmm5
  vpmullw zmm8, zmm8, zmm6
  vpaddw zmm7, zmm7, zmm20
  vpaddw zmm8, zmm8, zmm20
  vpmulhuw zmm7, zmm7, zmm21
  vpmulhuw zmm8, zmm8, zmm21
  vpackuswb zmm2, zmm2, zmm3
  vpackuswb zmm7, zmm7, zmm8
  vpaddb zmm2, zmm2, zmm7
  vmovdqu32 [rdi+rax*4], zmm2
  add rax, 16
  cmp eax, ecx
  jl 1b
  vzeroupper
  ret
.section .note.GNU-stack,"",@progbits
