; Searching text 32 bytes at a time with AVX2, for MASM and the Windows x64 calling convention.
; Leaf functions: only volatile registers, no stack, nothing read outside the given bytes.
; kernels.c has the same in C and decides which is used.

.code

; size_t ld_find_byte_avx2(const void *data /*rcx*/, size_t size /*rdx*/, uint8_t byte /*r8b*/)
ld_find_byte_avx2 PROC
        xor     eax, eax
        cmp     rdx, 32
        jb      tail
        vmovd   xmm0, r8d
        vpbroadcastb ymm0, xmm0
        lea     r10, [rdx - 32]                 ; the last place a whole block fits
        align   16
block:  vpcmpeqb ymm1, ymm0, ymmword ptr [rcx + rax]
        vpmovmskb r11d, ymm1
        test    r11d, r11d
        jnz     found
        add     rax, 32
        cmp     rax, r10
        jbe     block
        vzeroupper
tail:   cmp     rax, rdx
        jae     none
        cmp     byte ptr [rcx + rax], r8b
        je      done
        inc     rax
        jmp     tail
found:  tzcnt   r11d, r11d
        add     rax, r11
        vzeroupper
done:   ret
none:   mov     rax, rdx
        ret
ld_find_byte_avx2 ENDP

; size_t ld_find_pair_avx2(const void *data /*rcx*/, size_t size /*rdx*/, uint8_t first /*r8b*/, uint8_t second /*r9b*/)
ld_find_pair_avx2 PROC
        xor     eax, eax
        cmp     rdx, 33
        jb      tail
        vmovd   xmm0, r8d
        vpbroadcastb ymm0, xmm0
        vmovd   xmm1, r9d
        vpbroadcastb ymm1, xmm1
        lea     r10, [rdx - 33]                 ; the last place a block and the byte after it fit
        align   16
block:  vpcmpeqb ymm2, ymm0, ymmword ptr [rcx + rax]
        vpcmpeqb ymm3, ymm1, ymmword ptr [rcx + rax + 1]
        vptest  ymm2, ymm3
        jnz     found
        add     rax, 32
        cmp     rax, r10
        jbe     block
        vzeroupper
tail:   lea     r10, [rax + 1]
        cmp     r10, rdx
        jae     none
        cmp     byte ptr [rcx + rax], r8b
        jne     next
        cmp     byte ptr [rcx + rax + 1], r9b
        je      done
next:   inc     rax
        jmp     tail
found:  vpand   ymm2, ymm2, ymm3
        vpmovmskb r11d, ymm2
        tzcnt   r11d, r11d
        add     rax, r11
        vzeroupper
done:   ret
none:   mov     rax, rdx
        ret
ld_find_pair_avx2 ENDP

END
