/**
 * Manual function overrides and ICALL diagnostics
 *
 * This file provides:
 *   - recomp_lookup_manual()  : intercept specific Xbox VAs with hand-written code
 *   - recomp_icall_fail_log() : log when an indirect call target can't be resolved
 *   - ICALL trace ring buffer  : globals used by the RECOMP_ICALL macro
 *
 * The recomp pipeline generates an auto-dispatch table (recomp_lookup) that
 * resolves most function addresses. recomp_lookup_manual() is called FIRST,
 * giving you a chance to override any function with a custom implementation.
 *
 * Common reasons to add manual overrides:
 *   - Trace a function to understand call flow (wrap the generated version)
 *   - Fix a function the lifter translated incorrectly
 *   - Stub out a function that crashes (return early, set eax to a safe value)
 *   - Redirect a function to a native implementation (e.g., skip CRT init)
 *   - Intercept D3D/audio calls for custom rendering or sound
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t: not in stdlib.h off MSVC */
#include <stdlib.h>   /* getenv, exit: the spin verdict below */
#include <string.h>   /* strcmp: RECOMP_ICALL_FATAL */
#include <math.h>     /* powf, floorf */
#include <time.h>     /* time, difftime: interactive uptime check for relaunch cap */
#ifdef _WIN32
#include <windows.h>  /* SetEnvironmentVariableA */
#endif

/* One diagnostic report, one piece.
 *
 * Each report below is a dozen fprintf calls and the CRT takes its lock per
 * call, so with more than one guest thread running the lines interleave in
 * the middle of a report. Dino Crisis 3 runs six workers once it is past its
 * menus, and its log came out like this:
 *
 *   callers: 0x004DB424 <- 0x002705B4 <- 0x002705B4[ICALL] unresolved jump
 *   target 0x41B0B870 -- 1 time(s) (total calls: 6930990)
 *
 * -- two threads' reports spliced together, with a caller list that stops
 * mid-sentence and an address that belongs to neither line as read. These
 * diagnostics exist to be read during exactly the multi-threaded bring-up
 * that breaks them.
 *
 * The CRT exposes the lock these calls were already taking one at a time, so
 * hold it across the whole report instead. */
#if defined(_MSC_VER)
#  define RECOMP_DIAG_LOCK()   _lock_file(stderr)
#  define RECOMP_DIAG_UNLOCK() _unlock_file(stderr)
#elif defined(__unix__) || defined(__APPLE__)
#  define RECOMP_DIAG_LOCK()   flockfile(stderr)
#  define RECOMP_DIAG_UNLOCK() funlockfile(stderr)
#else
#  define RECOMP_DIAG_LOCK()   ((void)0)
#  define RECOMP_DIAG_UNLOCK() ((void)0)
#endif

/* ── ICALL trace ring buffer ───────────────────────────────── */

/*
 * These globals are written by the RECOMP_ICALL macro (defined in
 * recomp_types.h) every time an indirect call is dispatched. When a
 * crash occurs, the VEH handler or recomp_icall_fail_log() can dump
 * the last 16 call targets to help you trace what happened.
 *
 * The runtime owns them: xbox_kernel defines all three in
 * src/kernel/xbox_memory_layout.c, and recomp_types.h declares them extern.
 * Declare, do not define -- a definition here as well is a duplicate symbol,
 * and a project copied from this template failed to link on all three:
 *
 *   xbox_memory_layout.obj : error LNK2005: g_icall_count already defined
 *                            in recomp_manual.obj
 */
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;

typedef void (*recomp_func_t)(void);

/* ── Register state (defined in xbox_memory_layout.c) ──────── */

/* The guest registers (g_eax, g_esp, g_icall_saved_esp, ...) are fields of
 * one thread-local struct, declared once in recomp_cpu.h, which the lifter
 * copies into gen/ beside the code it describes. Take them from there; never
 * redeclare one here. They used to be redeclared by hand, and a declaration
 * without the thread-local storage class linked and silently read other
 * storage, so every read got 0 -- which is why the log below once reported
 * no call site: not because the guest esp was stale, but because this file
 * was not reading the guest esp at all. The names are macros now, so a
 * redeclaration no longer compiles. */
#include "recomp/gen/recomp_cpu.h"
#include "recomp_config.h"
#include "shrek_opt.h"

extern float xbox_D3D8ClaimHorPlus(void);
extern void  sub_000BC310(void);
extern void  sub_000BC350(void);
extern void  sub_000DB640(void);
extern void  sub_000DB760(void);

/* Live Hor+ state for Shrek's native CPU projection & frustum systems.
 *
 * Shrek uses deferred shading and CPU-side culling that both depend on the
 * projection matrix in g_pRenderer (0x214D38) and the 6 frustum planes in
 * g_pCamera (0x211A34 + 0x40 / +0xB4). In addition, its deferred lighting and
 * stencil-shadow resolve shaders (0x2119A8 / 0x2119AC) reuse c[96] for 2D
 * screen-space scaling rather than 3D projection. Claiming Hor+ on the CPU
 * keeps c[96] untouched on those shaders while widening every 3D projection
 * matrix, inverse projection, screen-bbox projection (sub_000DC540 /
 * sub_000E52E0), and both sphere (sub_00098700) and AABB (sub_000C9840)
 * frustum culls in lockstep with the live aspect ratio. */
static float    s_shrek_hp          = 1.0f;
static uint32_t s_shrek_rend_va     = 0;
static float    s_shrek_rend_hp     = 1.0f;
static float    s_shrek_rend_e4     = 0.0f;
static float    s_shrek_rend_1b0    = 0.0f;
static float    s_shrek_rend_330    = 0.0f;
static float    s_shrek_rend_pl[4];
static float    s_shrek_rend_pr[4];

static uint32_t s_shrek_cam_va      = 0;
static float    s_shrek_cam_hp      = 1.0f;
static float    s_shrek_cam_vl[4];
static float    s_shrek_cam_vr[4];
static float    s_shrek_cam_wl[4];
static float    s_shrek_cam_wr[4];
static float    s_shrek_cam_last_wl[4];

static void shrek_widen_lr_planes(float *dst_l, float *dst_r,
                                  const float *base_l, const float *base_r,
                                  float hp)
{
    if (!(hp > 0.0f && hp < 1.0f)) {
        memcpy(dst_l, base_l, 16);
        memcpy(dst_r, base_r, 16);
        return;
    }
    float a = 0.5f * (1.0f + hp);
    float c = 0.5f * (1.0f - hp);
    float wl[4], wr[4];
    for (int i = 0; i < 4; i++) {
        wl[i] = a * base_l[i] + c * base_r[i];
        wr[i] = a * base_r[i] + c * base_l[i];
    }
    float len_l = sqrtf(wl[0] * wl[0] + wl[1] * wl[1] + wl[2] * wl[2]);
    float len_r = sqrtf(wr[0] * wr[0] + wr[1] * wr[1] + wr[2] * wr[2]);
    if (len_l > 1e-6f) {
        float inv = 1.0f / len_l;
        for (int i = 0; i < 4; i++) wl[i] *= inv;
    }
    if (len_r > 1e-6f) {
        float inv = 1.0f / len_r;
        for (int i = 0; i < 4; i++) wr[i] *= inv;
    }
    memcpy(dst_l, wl, 16);
    memcpy(dst_r, wr, 16);
}

static void shrek_update_lr_sign_masks(uint8_t *mask_lr,
                                       const float *pl, const float *pr)
{
    mask_lr[0] = (pl[0] >= 0.0f) ? 1u : 0u;
    mask_lr[1] = (pl[1] >= 0.0f) ? 1u : 0u;
    mask_lr[2] = (pl[2] >= 0.0f) ? 1u : 0u;
    mask_lr[3] = (pr[0] >= 0.0f) ? 1u : 0u;
    mask_lr[4] = (pr[1] >= 0.0f) ? 1u : 0u;
    mask_lr[5] = (pr[2] >= 0.0f) ? 1u : 0u;
}

static void shrek_widen_camera_frustum(uint32_t cam, int fresh_4_3)
{
    if (!g_xbox_mem_offset || cam < 0x00010000u || cam >= 0x84000000u)
        return;
    float *vl = (float *)SOPT_PTR(cam + 0x60u);
    float *vr = (float *)SOPT_PTR(cam + 0x70u);
    float *wl = (float *)SOPT_PTR(cam + 0xD4u);
    float *wr = (float *)SOPT_PTR(cam + 0xE4u);
    if (fresh_4_3 || cam != s_shrek_cam_va) {
        memcpy(s_shrek_cam_vl, vl, 16);
        memcpy(s_shrek_cam_vr, vr, 16);
        memcpy(s_shrek_cam_wl, wl, 16);
        memcpy(s_shrek_cam_wr, wr, 16);
        s_shrek_cam_va = cam;
    }
    shrek_widen_lr_planes(vl, vr, s_shrek_cam_vl, s_shrek_cam_vr, s_shrek_hp);
    shrek_widen_lr_planes(wl, wr, s_shrek_cam_wl, s_shrek_cam_wr, s_shrek_hp);
    shrek_update_lr_sign_masks((uint8_t *)SOPT_PTR(cam + 0xA6u), vl, vr);
    shrek_update_lr_sign_masks((uint8_t *)SOPT_PTR(cam + 0x11Au), wl, wr);
    memcpy(s_shrek_cam_last_wl, wl, 16);
    s_shrek_cam_hp = s_shrek_hp;
}

static void shrek_wrap_000BC310(void)
{
    uint32_t cam = g_ecx;
    sub_000BC310();
    shrek_widen_camera_frustum(cam, 1);
}

static void shrek_wrap_000BC350(void)
{
    uint32_t cam = g_ecx;
    sub_000BC350();
    shrek_widen_camera_frustum(cam, 1);
}

static void shrek_refresh_hor_plus(void)
{
    float hp = xbox_D3D8ClaimHorPlus();
    if (!(hp > 0.0f && hp <= 1.0f))
        hp = 1.0f;
    s_shrek_hp = hp;

    if (!g_xbox_mem_offset)
        return;

    /* 1. Sync g_pRenderer (0x214D38): projection matrices, inverse projection,
     *    screen-space scale (+0x330), and renderer frustum planes (+0x10..0xC0). */
    uint32_t r = SOPT_MEM32(0x214D38u);
    if (r >= 0x00010000u && r < 0x84000000u && SOPT_MEM8(r) != 0) {
        float cur_1b0 = SOPT_MEMF(r + 0x1B0u);
        if (r != s_shrek_rend_va ||
            fabsf(cur_1b0 - s_shrek_rend_1b0 * s_shrek_rend_hp) > 1e-4f) {
            s_shrek_rend_va  = r;
            s_shrek_rend_hp  = 1.0f;
            s_shrek_rend_e4  = SOPT_MEMF(r + 0xE4u);
            s_shrek_rend_1b0 = cur_1b0;
            s_shrek_rend_330 = SOPT_MEMF(r + 0x330u);
            memcpy(s_shrek_rend_pl, SOPT_PTR(r + 0x10u), 16);
            memcpy(s_shrek_rend_pr, SOPT_PTR(r + 0x20u), 16);
        }
        if (hp != s_shrek_rend_hp && g_esp >= 0x00010200u && g_esp < 0x84000000u) {
            SOPT_MEMF(r + 0xE4u)  = s_shrek_rend_e4  * hp;
            SOPT_MEMF(r + 0x1B0u) = s_shrek_rend_1b0 * hp;
            SOPT_MEMF(r + 0x330u) = s_shrek_rend_330 * hp;
            shrek_widen_lr_planes((float *)SOPT_PTR(r + 0x10u),
                                  (float *)SOPT_PTR(r + 0x20u),
                                  s_shrek_rend_pl, s_shrek_rend_pr, hp);

            /* Rebuild world frustum (+0x170, +0x70..+0xC0) and derived
             * projection matrices (+0x1F0..+0x2F0) in the same order as
             * sub_000DBCD0. */
            struct recomp_cpu saved_cpu = g_cpu;

            SOPT_PUSH32(g_esp, 0u);
            SOPT_PUSH32(g_esp, 0x000DC042u);
            g_ecx = r;
            sub_000DB640();

            SOPT_PUSH32(g_esp, 0u);
            SOPT_PUSH32(g_esp, 0u);
            SOPT_PUSH32(g_esp, 1u);
            SOPT_PUSH32(g_esp, 0u);
            SOPT_PUSH32(g_esp, 0x000D531Fu);
            g_ecx = r;
            sub_000DB760();

            g_cpu = saved_cpu;
            s_shrek_rend_hp = hp;
        }
    }

    /* 2. Sync g_pCamera (0x211A34) if newly constructed, overwritten directly,
     *    or after a live aspect-ratio switch while the camera is stationary. */
    uint32_t cam = SOPT_MEM32(0x211A34u);
    if (cam >= 0x00010000u && cam < 0x84000000u) {
        const float *wl = (const float *)SOPT_PTR(cam + 0xD4u);
        int overwritten = (cam == s_shrek_cam_va) &&
            (fabsf(wl[0] - s_shrek_cam_last_wl[0]) > 1e-4f ||
             fabsf(wl[1] - s_shrek_cam_last_wl[1]) > 1e-4f ||
             fabsf(wl[2] - s_shrek_cam_last_wl[2]) > 1e-4f ||
             fabsf(wl[3] - s_shrek_cam_last_wl[3]) > 1e-4f);
        if (cam != s_shrek_cam_va || overwritten)
            shrek_widen_camera_frustum(cam, 1);
        else if (hp != s_shrek_cam_hp)
            shrek_widen_camera_frustum(cam, 0);
    }
}

/* g_eax: recomp_cpu.h. */
/* The guest stack pointer. At the moment an indirect call is refused, the
 * caller has already pushed its guest return address, so the top of the
 * guest stack is the call site -- the one thing the old log did not say. */
/* g_esp: recomp_cpu.h. */
extern ptrdiff_t g_xbox_mem_offset;
/* The lifted code sections, so a value on the guest stack can be told
 * apart from data when naming the callers of a refused call. */
extern uint32_t g_xbox_code_lo;
extern uint32_t g_xbox_code_hi;
/* The esp the dispatch macro captured. Not g_esp, which is stale by the time
 * a refused call is reported. Zero when the title's generated header predates
 * this, and the log then says it has no callers rather than inventing them. */
/* g_icall_saved_esp: recomp_cpu.h. */
/* Which dispatch form was refused: 0 unknown, 1 call, 2 jump. Unknown
 * means this title was lifted before the macros published it. */
/* g_icall_dispatch_form: recomp_cpu.h. */

/* ── Manual function overrides ─────────────────────────────── */

/*
 * Return a function pointer to override the given Xbox VA, or NULL
 * to fall through to the auto-generated dispatch table.
 *
 * This is called on every indirect call (RECOMP_ICALL) and every
 * direct call through the dispatch table, so keep it fast. A chain
 * of if-statements on uint32_t compiles to a simple comparison
 * sequence; for large override tables, consider a sorted array
 * with binary search.
 *
 * Examples of common override patterns:
 *
 *   // Trace wrapper: log entry/exit around the generated function
 *   extern void sub_00012345(void);
 *   static void traced_sub_00012345(void) {
 *       fprintf(stderr, "[TRACE] sub_00012345 entered, eax=0x%08X\n", g_eax);
 *       sub_00012345();
 *       fprintf(stderr, "[TRACE] sub_00012345 returned, eax=0x%08X\n", g_eax);
 *   }
 *
 *   // Stub: skip a function entirely (return 0 in eax)
 *   static void stub_00067890(void) {
 *       g_eax = 0;
 *   }
 *
 *   // Fix: replace a broken lifted function with correct C
 *   static void fixed_sub_000ABCDE(void) {
 *       // Read arguments from stack/registers per calling convention
 *       uint32_t arg1 = g_ecx;
 *       uint32_t arg2 = MEM32(g_esp + 4);
 *       // ... correct implementation ...
 *       g_eax = result;
 *   }
 */
/* =========================================================================
 * Native C performance replacements (implemented in src/shrek_opt.h)
 * ========================================================================= */
void sub_000E2920(void) { shrek_opt_000E2920(); }
void sub_000C95E0(void) { shrek_opt_000C95E0(); }
void sub_000C8CA0(void) { shrek_opt_000C8CA0(); }
void sub_000BB020(void) { shrek_opt_000BB020(); }
void sub_00104E20(void) { shrek_opt_00104E20(); }
void sub_00104EE0(void) { shrek_opt_00104EE0(); }
void sub_00104C60(void) { shrek_opt_00104C60(); }
void sub_001060B0(void) { shrek_opt_001060B0(); }
void sub_001061C0(void) { shrek_opt_001061C0(); }
void sub_00083F20(void) { shrek_opt_00083F20(); }
void sub_000C9180(void) { shrek_opt_000C9180(); }
void sub_000C91F0(void) { shrek_opt_000C91F0(); }
void sub_000C9290(void) { shrek_opt_000C9290(); }
void sub_000C97D0(void) { shrek_opt_000C97D0(); }
void sub_00014A00(void) { shrek_opt_00014A00(); }
void sub_00014A80(void) { shrek_opt_00014A80(); }
void sub_00014B00(void) { shrek_opt_00014B00(); }
void sub_00014ED0(void) { shrek_opt_00014ED0(); }
void sub_00014FA0(void) { shrek_opt_00014FA0(); }
void sub_00015160(void) { shrek_opt_00015160(); }
void sub_000152E0(void) { shrek_opt_000152E0(); }
void sub_000DDE40(void) { shrek_opt_000DDE40(); }
void sub_000DE720(void) { shrek_opt_000DE720(); }
void sub_000DEB70(void) { shrek_opt_000DEB70(); }
void sub_001067B0(void) { shrek_opt_001067B0(); }
void sub_00106840(void) { shrek_opt_00106840(); }
void sub_00106960(void) { shrek_opt_00106960(); }
void sub_00106AC0(void) { shrek_opt_00106AC0(); }
void sub_00106D70(void) { shrek_opt_00106D70(); }
void sub_00106E00(void) { shrek_opt_00106E00(); }
void sub_00106FC0(void) { shrek_opt_00106FC0(); }
void sub_00104030(void) { shrek_opt_00104030(); }
void sub_00029E30(void) { shrek_opt_00029E30(); }
void sub_00029BA0(void) { shrek_opt_00029BA0(); }
void sub_00029ED0(void) { shrek_opt_00029ED0(); }
void sub_00029A70(void) { shrek_opt_00029A70(); }
void sub_00029B10(void) { shrek_opt_00029B10(); }
void sub_00031D40(void) { shrek_opt_00031D40(); }
void sub_000322A0(void) { shrek_opt_000322A0(); }
void sub_000EA250(void) { shrek_opt_000EA250(); }
void sub_001071E0(void) { shrek_opt_001071E0(); }
void sub_001073B0(void) { shrek_opt_001073B0(); }
void sub_001076C0(void) { shrek_opt_001076C0(); }
void sub_00031D00(void) { shrek_opt_00031D00(); }
void sub_00031DC0(void) { shrek_opt_00031DC0(); }
void sub_00031E20(void) { shrek_opt_00031E20(); }
void sub_00032330(void) { shrek_opt_00032330(); }
void sub_000973B0(void) { shrek_opt_000973B0(); }
void sub_000CFCE0(void) { shrek_opt_000CFCE0(); }
void sub_001070B0(void) { shrek_opt_001070B0(); }
void sub_00107530(void) { shrek_opt_00107530(); }
void sub_00107AD0(void) { shrek_opt_00107AD0(); }
void sub_00166B40(void) { shrek_opt_00166B40(); }
void sub_000DE2D0(void) { shrek_opt_000DE2D0(); }
void sub_000298B0(void) { shrek_opt_000298B0(); }
void sub_0002BD20(void) { shrek_opt_0002BD20(); }
void sub_001497E0(void) { shrek_opt_001497E0(); }
void sub_0015B830(void) { shrek_opt_0015B830(); }
void sub_0015B8D0(void) { shrek_opt_0015B8D0(); }

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    if (xbox_va == 0x000BC310u) return shrek_wrap_000BC310;
    if (xbox_va == 0x000BC350u) return shrek_wrap_000BC350;
    return (recomp_func_t)0;
}

extern void hle_XInputGetState(void);

static time_t s_first_input_poll_time = 0;

void sub_001B6556(void)
{
    /* Disable Shrek's internal 2-vblank (30 FPS) spin-wait limiter so
     * recompose's Frame rate setting paces the game cleanly (30..360 Hz / Unlimited). */
    if (g_xbox_mem_offset)
        *((uint8_t *)((uintptr_t)g_xbox_mem_offset + 0x001FE52Cu)) = 0;
    shrek_refresh_hor_plus();
    if (!s_first_input_poll_time)
        s_first_input_poll_time = time(NULL);
    hle_XInputGetState();
    g_esp += 12;
}

/* Live toggle registered in the Emulation menu ("Run game logic at 30 Hz").
 * 0 (default / Original Game): 40 Hz game logic, matching Xbox/xemu (1.5 vblanks).
 * 1 (Modern PC): 30 Hz game logic, matching the game's internal 1/30 s constant. */
volatile int g_shrek_logic_30hz = 0;

static const float k_shrek_fixed_dt = 1.0f / 30.0f;
static float s_shrek_frame_dt = 1.0f / 30.0f;
static float s_shrek_saved_time_scale = 1.0f;
static int s_shrek_time_scale_active = 0;
static float s_shrek_demo_accum = 0.0f;

static float shrek_logic_speed_scale(void)
{
    return g_shrek_logic_30hz ? 1.0f : (40.0f / 30.0f);
}

extern void sub_000D4AA0_gen(void);
void sub_000D4AA0(void)
{
    uint32_t ret_va = 0;
    if (g_xbox_mem_offset && g_esp >= 0x00010000u && g_esp < 0x84000000u)
        ret_va = *(const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);

    shrek_refresh_hor_plus();
    sub_000D4AA0_gen();

    if (ret_va == 0x000BAB82u && g_xbox_mem_offset) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        double raw_dt = g_fp_stack[g_fp_top & 7u];
        float speed = shrek_logic_speed_scale();
        float real_dt;
        if (!(raw_dt > 0.0) || raw_dt > 0.25)
            real_dt = g_shrek_logic_30hz ? (1.0f / 30.0f) : (1.0f / 40.0f);
        else if (raw_dt < 0.00025)
            real_dt = 0.00025f;
        else if (raw_dt > 0.05)
            real_dt = 0.05f;
        else
            real_dt = (float)raw_dt;

        float dt = real_dt * speed;
        s_shrek_frame_dt = dt;

        float fixed_const = *(const float *)(base + 0x001C33B4u);
        float *time_scale = (float *)(base + 0x001FC768u);
        if (fixed_const > 0.0f) {
            s_shrek_saved_time_scale = *time_scale;
            s_shrek_time_scale_active = 1;
            *time_scale = s_shrek_saved_time_scale * (dt / fixed_const);
        }
    }
}

extern void sub_000BB130_gen(void);
void sub_000BB130(void)
{
    if (s_shrek_time_scale_active && g_xbox_mem_offset) {
        *(float *)((uintptr_t)g_xbox_mem_offset + 0x001FC768u) = s_shrek_saved_time_scale;
        s_shrek_time_scale_active = 0;
    }
    sub_000BB130_gen();
}

extern void sub_000C7E10_gen(void);
void sub_000C7E10(void)
{
    if (g_xbox_mem_offset && g_ecx >= 0x00010000u && g_ecx < 0x84000000u) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        if (*(const uint8_t *)(base + g_ecx + 0x2B8u) != 0) {
            float *rem = (float *)(base + g_ecx + 0x2BCu);
            if (*rem > 0.0f) {
                float fixed_const = *(const float *)(base + 0x001C33B4u);
                float adjusted = *rem + (fixed_const - s_shrek_frame_dt);
                if (adjusted < 1e-6f)
                    adjusted = 1e-6f;
                *rem = adjusted;
            }
        }
    }
    sub_000C7E10_gen();
}

extern void sub_0010F040_gen(void);
void sub_0010F040(void)
{
    uint32_t this_va = g_ecx;
    uint32_t prev_off = 0;
    int valid = (g_xbox_mem_offset && this_va >= 0x00010000u && this_va < 0x84000000u);
    if (valid)
        prev_off = *(const uint32_t *)((uintptr_t)g_xbox_mem_offset + this_va + 0xCu);

    sub_0010F040_gen();

    if (valid) {
        if ((g_eax & 0xFFu) == 0) {
            s_shrek_demo_accum += s_shrek_frame_dt;
            uint32_t steps = 0;
            while (s_shrek_demo_accum >= k_shrek_fixed_dt) {
                s_shrek_demo_accum -= k_shrek_fixed_dt;
                steps++;
            }
            *(uint32_t *)((uintptr_t)g_xbox_mem_offset + this_va + 0xCu) = prev_off + steps * 0x88u;
        } else {
            s_shrek_demo_accum = 0.0f;
        }
    }
}

static int shrek_valid_va(uint32_t va)
{
    return g_xbox_mem_offset && va >= 0x00010000u && va < 0x84000000u;
}

static float shrek_resolve_dt(float dt)
{
    float max_dt = 0.05f * shrek_logic_speed_scale();
    if (dt > 0.0f && dt <= 0.25f) {
        if (dt < 0.00025f)
            return 0.00025f;
        if (dt > max_dt)
            return max_dt;
        return dt;
    }
    return s_shrek_frame_dt;
}

static float shrek_scale_for_dt(float dt)
{
    return shrek_resolve_dt(dt) * 30.0f;
}

static float shrek_lerp_for_dt(float c, float dt)
{
    if (c > 0.0f && c < 1.0f)
        return 1.0f - powf(1.0f - c, shrek_scale_for_dt(dt));
    return c;
}

static uint32_t shrek_write_scaled_f32(float *ptr, float scaled_val)
{
    uint32_t bits = 0;
    *ptr = scaled_val;
    memcpy(&bits, ptr, sizeof(bits));
    return bits;
}

static void shrek_restore_f32_if_unchanged(float *ptr, float orig_val, uint32_t expected_bits)
{
    uint32_t cur_bits = 0;
    memcpy(&cur_bits, ptr, sizeof(cur_bits));
    if (cur_bits == expected_bits)
        *ptr = orig_val;
}

struct ShrekAccumEntry {
    uint32_t key;
    uint32_t tag;
    float accum;
    uint32_t last_use;
};

static struct ShrekAccumEntry s_shrek_accums[64];
static uint32_t s_shrek_accum_clock = 0;

static float *shrek_accum_ptr(uint32_t key, uint32_t tag)
{
    uint32_t i;
    uint32_t free_idx = 64u;
    uint32_t lru_idx = 0;
    uint32_t lru_clock = 0xFFFFFFFFu;
    s_shrek_accum_clock++;
    for (i = 0; i < 64u; i++) {
        if (s_shrek_accums[i].last_use != 0u &&
            s_shrek_accums[i].key == key &&
            s_shrek_accums[i].tag == tag) {
            s_shrek_accums[i].last_use = s_shrek_accum_clock;
            return &s_shrek_accums[i].accum;
        }
        if (s_shrek_accums[i].last_use == 0u && free_idx == 64u) {
            free_idx = i;
        } else if (s_shrek_accums[i].last_use < lru_clock) {
            lru_clock = s_shrek_accums[i].last_use;
            lru_idx = i;
        }
    }
    if (free_idx < 64u)
        lru_idx = free_idx;
    s_shrek_accums[lru_idx].key = key;
    s_shrek_accums[lru_idx].tag = tag;
    s_shrek_accums[lru_idx].accum = 0.0f;
    s_shrek_accums[lru_idx].last_use = s_shrek_accum_clock;
    return &s_shrek_accums[lru_idx].accum;
}

static int32_t shrek_accum_step(float *accum, float delta)
{
    *accum += delta;
    int32_t step = (int32_t)(*accum);
    *accum -= (float)step;
    return step;
}

static void shrek_post_scale_slide_100(uint32_t obj_va, uint32_t tag,
                                       int32_t prev_val, int32_t *field_ptr,
                                       float scale)
{
    int32_t after = *field_ptr;
    int32_t delta = after - prev_val;
    float *acc = shrek_accum_ptr(obj_va, tag);
    if (delta == 0) {
        *acc = 0.0f;
        return;
    }
    int32_t dir = (delta > 0) ? 1 : -1;
    if ((*acc > 0.0f && dir < 0) || (*acc < 0.0f && dir > 0))
        *acc = 0.0f;
    int32_t step = shrek_accum_step(acc, (float)(dir * 23) * scale);
    int32_t next = prev_val + step;
    if (next <= 0) {
        next = 0;
        *acc = 0.0f;
    } else if (next >= 100) {
        next = 100;
        *acc = 0.0f;
    }
    *field_ptr = next;
}

extern void sub_000B0130_gen(void);
void sub_000B0130(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 0x0Cu);
    float *f74 = NULL, *f78 = NULL, *f7C = NULL;
    float o74 = 0.0f, o78 = 0.0f, o7C = 0.0f;
    uint32_t b74 = 0, b78 = 0, b7C = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 0x0Cu);
        f74 = (float *)(base + this_va + 0x74u);
        f78 = (float *)(base + this_va + 0x78u);
        f7C = (float *)(base + this_va + 0x7Cu);
        o74 = *f74;
        o78 = *f78;
        o7C = *f7C;
        b74 = shrek_write_scaled_f32(f74, shrek_lerp_for_dt(o74, dt));
        b78 = shrek_write_scaled_f32(f78, shrek_lerp_for_dt(o78, dt));
        b7C = shrek_write_scaled_f32(f7C, shrek_lerp_for_dt(o7C, dt));
    }

    sub_000B0130_gen();

    if (valid) {
        shrek_restore_f32_if_unchanged(f74, o74, b74);
        shrek_restore_f32_if_unchanged(f78, o78, b78);
        shrek_restore_f32_if_unchanged(f7C, o7C, b7C);
    }
}

extern void sub_000AD3B0_gen(void);
void sub_000AD3B0(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    float *f38 = NULL;
    float o38 = 0.0f;
    uint32_t b38 = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        f38 = (float *)(base + this_va + 0x38u);
        o38 = *f38;
        b38 = shrek_write_scaled_f32(f38, shrek_lerp_for_dt(o38, dt));
    }

    sub_000AD3B0_gen();

    if (valid)
        shrek_restore_f32_if_unchanged(f38, o38, b38);
}

extern void sub_000A0D80_gen(void);
void sub_000A0D80(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    float *f08 = NULL;
    float o08 = 0.0f;
    uint32_t b08 = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        f08 = (float *)(base + this_va + 8u);
        o08 = *f08;
        b08 = shrek_write_scaled_f32(f08, o08 * shrek_scale_for_dt(dt));
    }

    sub_000A0D80_gen();

    if (valid)
        shrek_restore_f32_if_unchanged(f08, o08, b08);
}

extern void sub_000AB250_gen(void);
void sub_000AB250(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    float *f08 = NULL;
    int32_t *slide_ptr = NULL;
    float o08 = 0.0f, scale = 1.0f;
    uint32_t b08 = 0;
    int32_t prev_slide = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        scale = shrek_scale_for_dt(dt);
        f08 = (float *)(base + this_va + 8u);
        o08 = *f08;
        b08 = shrek_write_scaled_f32(f08, o08 * scale);
        slide_ptr = (int32_t *)(base + this_va + 0x34u);
        prev_slide = *slide_ptr;
    }

    sub_000AB250_gen();

    if (valid) {
        shrek_restore_f32_if_unchanged(f08, o08, b08);
        shrek_post_scale_slide_100(this_va, 0xAB250u, prev_slide, slide_ptr, scale);
    }
}

extern void sub_000AA210_gen(void);
void sub_000AA210(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    float *f2C = NULL;
    int32_t *slide_ptr = NULL;
    float o2C = 0.0f, scale = 1.0f;
    uint32_t b2C = 0;
    int32_t prev_slide = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        scale = shrek_scale_for_dt(dt);
        f2C = (float *)(base + this_va + 0x2Cu);
        o2C = *f2C;
        b2C = shrek_write_scaled_f32(f2C, o2C * scale);
        slide_ptr = (int32_t *)(base + this_va + 0x24u);
        prev_slide = *slide_ptr;
    }

    sub_000AA210_gen();

    if (valid) {
        shrek_restore_f32_if_unchanged(f2C, o2C, b2C);
        shrek_post_scale_slide_100(this_va, 0xAA210u, prev_slide, slide_ptr, scale);
    }
}

extern void sub_000AA380_gen(void);
void sub_000AA380(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    float *f24 = NULL;
    int32_t *slide_ptr = NULL;
    float o24 = 0.0f, scale = 1.0f;
    uint32_t b24 = 0;
    int32_t prev_slide = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        scale = shrek_scale_for_dt(dt);
        f24 = (float *)(base + this_va + 0x24u);
        o24 = *f24;
        b24 = shrek_write_scaled_f32(f24, o24 * scale);
        slide_ptr = (int32_t *)(base + this_va + 0x18u);
        prev_slide = *slide_ptr;
    }

    sub_000AA380_gen();

    if (valid) {
        shrek_restore_f32_if_unchanged(f24, o24, b24);
        shrek_post_scale_slide_100(this_va, 0xAA380u, prev_slide, slide_ptr, scale);
    }
}

extern void sub_000AAA20_gen(void);
void sub_000AAA20(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    int32_t *slide_ptr = NULL;
    float scale = 1.0f;
    int32_t prev_slide = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        scale = shrek_scale_for_dt(dt);
        slide_ptr = (int32_t *)(base + this_va + 0x1Cu);
        prev_slide = *slide_ptr;
    }

    sub_000AAA20_gen();

    if (valid)
        shrek_post_scale_slide_100(this_va, 0xAAA20u, prev_slide, slide_ptr, scale);
}

extern void sub_000AB070_gen(void);
void sub_000AB070(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    int32_t *dir_ptr = NULL;
    int32_t dir = 0;
    float *acc = NULL;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        float scale = shrek_scale_for_dt(dt);
        int32_t *x_ptr = (int32_t *)(base + this_va + 0x1Cu);
        dir_ptr = (int32_t *)(base + this_va + 0x2Cu);
        dir = *dir_ptr;
        acc = shrek_accum_ptr(this_va, 0xAB070u);
        if (dir != 0) {
            int32_t prev_x = *x_ptr;
            if ((*acc > 0.0f && dir < 0) || (*acc < 0.0f && dir > 0))
                *acc = 0.0f;
            int32_t step = shrek_accum_step(acc, (float)(dir * 23) * scale);
            int32_t target_x = prev_x + step;
            *x_ptr = target_x - dir * 23;
        } else {
            *acc = 0.0f;
        }
    }

    sub_000AB070_gen();

    if (valid && *dir_ptr != dir)
        *acc = 0.0f;
}

extern void sub_000AABE0_gen(void);
void sub_000AABE0(void)
{
    uint32_t this_va = g_ecx;
    if (shrek_valid_va(this_va)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        int32_t dir = *(const int32_t *)(base + this_va + 0x84u);
        if (dir != 0) {
            float c = *(const float *)(base + 0x001C56C4u);
            float *alpha_ptr = (float *)(base + this_va + 0x80u);
            float scale = shrek_scale_for_dt(s_shrek_frame_dt);
            *alpha_ptr = *alpha_ptr + (float)dir * c * (scale - 1.0f);
        }
    }

    sub_000AABE0_gen();
}

extern void sub_000AA820_gen(void);
void sub_000AA820(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint32_t *state_ptr = (uint32_t *)(base + this_va + 0x30u);
        int32_t *vel_ptr = (int32_t *)(base + this_va + 0x78u);
        float *hold_ptr = (float *)(base + this_va + 0x34u);
        uint32_t state = *state_ptr;
        float dt = shrek_resolve_dt(*(const float *)(base + g_esp + 4u));
        float *acc = shrek_accum_ptr(this_va, 0xAA820u);
        if (state == 1u || state == 2u || state == 3u || state == 5u || state == 6u) {
            *acc += dt;
            if (*acc < k_shrek_fixed_dt) {
                uint32_t orig_state = state;
                int32_t orig_vel = *vel_ptr;
                float orig_hold = *hold_ptr;
                *state_ptr = 4u;
                *hold_ptr = 1.0f;
                sub_000AA820_gen();
                *state_ptr = orig_state;
                *vel_ptr = orig_vel;
                *hold_ptr = (orig_hold > 0.0f) ? (orig_hold - dt) : orig_hold;
                return;
            }
            *acc -= k_shrek_fixed_dt;
            if (*acc > k_shrek_fixed_dt)
                *acc = k_shrek_fixed_dt;
        } else {
            *acc = 0.0f;
        }
    }

    sub_000AA820_gen();
}

extern void sub_000AAE40_gen(void);
void sub_000AAE40(void)
{
    int valid = g_xbox_mem_offset && shrek_valid_va(g_esp + 4u);
    int32_t *jiggle_ptr = NULL;
    int32_t prev_jiggle = 0;
    float dt = s_shrek_frame_dt;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        jiggle_ptr = (int32_t *)(base + 0x001FC070u);
        prev_jiggle = *jiggle_ptr;
        dt = shrek_resolve_dt(*(const float *)(base + g_esp + 4u));
    }

    sub_000AAE40_gen();

    if (valid && *jiggle_ptr != prev_jiggle) {
        float *acc = shrek_accum_ptr(0x001FC070u, 0xAAE40u);
        *acc += dt;
        if (*acc < k_shrek_fixed_dt) {
            *jiggle_ptr = prev_jiggle;
        } else {
            *acc -= k_shrek_fixed_dt;
            if (*acc > k_shrek_fixed_dt)
                *acc = k_shrek_fixed_dt;
        }
    }
}

extern void sub_000FCAB0_gen(void);
void sub_000FCAB0(void)
{
    uint32_t this_va = g_ecx;
    int scaled = 0;
    float *f08 = NULL;
    float o08 = 0.0f;
    uint32_t b08 = 0;
    if (shrek_valid_va(this_va) && shrek_valid_va(g_esp + 0x10u)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint32_t event_va = *(const uint32_t *)(base + g_esp + 0x10u);
        if (shrek_valid_va(event_va + 8u) && *(const uint32_t *)(base + event_va) == 0x14u) {
            float dt = *(const float *)(base + event_va + 8u);
            scaled = 1;
            f08 = (float *)(base + this_va + 8u);
            o08 = *f08;
            b08 = shrek_write_scaled_f32(f08, o08 * shrek_scale_for_dt(dt));
        }
    }

    sub_000FCAB0_gen();

    if (scaled)
        shrek_restore_f32_if_unchanged(f08, o08, b08);
}

extern void sub_000F4890_gen(void);
void sub_000F4890(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va);
    int32_t *scroll_ptr = NULL, *top_ptr = NULL, *dir_ptr = NULL;
    uint8_t *f7D_ptr = NULL, *f7E_ptr = NULL;
    int32_t prev_scroll = 0, prev_top = 0, prev_dir = 0;
    uint8_t prev_7D = 0, prev_7E = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        scroll_ptr = (int32_t *)(base + this_va + 0x68u);
        top_ptr = (int32_t *)(base + this_va + 0x6Cu);
        dir_ptr = (int32_t *)(base + this_va + 0x70u);
        f7D_ptr = (uint8_t *)(base + this_va + 0x7Du);
        f7E_ptr = (uint8_t *)(base + this_va + 0x7Eu);
        prev_scroll = *scroll_ptr;
        prev_top = *top_ptr;
        prev_dir = *dir_ptr;
        prev_7D = *f7D_ptr;
        prev_7E = *f7E_ptr;
    }

    sub_000F4890_gen();

    if (valid) {
        float *acc = shrek_accum_ptr(this_va, 0xF4890u);
        float scale = shrek_scale_for_dt(s_shrek_frame_dt);
        int32_t after_scroll = *scroll_ptr;
        int32_t cur_dir = *dir_ptr;
        if (prev_scroll == 0) {
            *acc = 0.0f;
            if (after_scroll != 0 && cur_dir != 0) {
                int32_t step = shrek_accum_step(acc, (float)(cur_dir * 17) * scale);
                if (step == 0)
                    step = cur_dir;
                if ((step < 0 ? -step : step) < 0x3E)
                    *scroll_ptr = step;
            }
        } else {
            int32_t step = shrek_accum_step(acc, (float)(prev_dir * 17) * scale);
            int32_t next_scroll = prev_scroll + step;
            int32_t mag = (next_scroll < 0) ? -next_scroll : next_scroll;
            if (mag < 0x3E) {
                if (next_scroll == 0)
                    next_scroll = (prev_dir != 0) ? prev_dir : 1;
                *top_ptr = prev_top;
                *f7D_ptr = prev_7D;
                *f7E_ptr = prev_7E;
                *scroll_ptr = next_scroll;
            } else {
                *acc = 0.0f;
                if (after_scroll != 0) {
                    *scroll_ptr = 0;
                    if (prev_dir < 0) {
                        *top_ptr = prev_top + 1;
                        *f7E_ptr = 1u;
                    } else {
                        *f7D_ptr = 1u;
                    }
                }
            }
        }
    }
}

extern void sub_000F20F0_gen(void);
void sub_000F20F0(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va);
    int suppress_bounce = 0;
    uint8_t *b_ptr = NULL;
    int32_t *scroll_ptr = NULL, *top_ptr = NULL, *dir_ptr = NULL;
    uint8_t *f61_ptr = NULL, *f62_ptr = NULL;
    int32_t prev_scroll = 0, prev_top = 0, prev_dir = 0;
    uint8_t prev_61 = 0, prev_62 = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        b_ptr = (uint8_t *)(base + this_va + 0x63u);
        float *bacc = shrek_accum_ptr(this_va, 0xF20F1u);
        if (*b_ptr != 0u) {
            *bacc += s_shrek_frame_dt;
            if (*bacc < k_shrek_fixed_dt) {
                *b_ptr = 0u;
                suppress_bounce = 1;
            } else {
                *bacc -= k_shrek_fixed_dt;
                if (*bacc > k_shrek_fixed_dt)
                    *bacc = k_shrek_fixed_dt;
            }
        } else {
            *bacc = 0.0f;
        }
        scroll_ptr = (int32_t *)(base + this_va + 0x40u);
        dir_ptr = (int32_t *)(base + this_va + 0x3Cu);
        top_ptr = (int32_t *)(base + this_va + 0x2Cu);
        f61_ptr = (uint8_t *)(base + this_va + 0x61u);
        f62_ptr = (uint8_t *)(base + this_va + 0x62u);
        prev_scroll = *scroll_ptr;
        prev_dir = *dir_ptr;
        prev_top = *top_ptr;
        prev_61 = *f61_ptr;
        prev_62 = *f62_ptr;
    }

    sub_000F20F0_gen();

    if (valid) {
        if (suppress_bounce)
            *b_ptr = 1u;

        float *acc = shrek_accum_ptr(this_va, 0xF20F0u);
        float scale = shrek_scale_for_dt(s_shrek_frame_dt);
        int32_t after_scroll = *scroll_ptr;
        int32_t cur_dir = *dir_ptr;
        if (prev_scroll == 0) {
            *acc = 0.0f;
            if (after_scroll != 0 && cur_dir != 0) {
                int32_t step = shrek_accum_step(acc, (float)(cur_dir * 17) * scale);
                if (step == 0)
                    step = cur_dir;
                if ((step < 0 ? -step : step) < 0x40)
                    *scroll_ptr = step;
            }
        } else {
            int32_t step = shrek_accum_step(acc, (float)(prev_dir * 17) * scale);
            int32_t next_scroll = prev_scroll + step;
            int32_t mag = (next_scroll < 0) ? -next_scroll : next_scroll;
            if (mag < 0x40) {
                if (next_scroll == 0)
                    next_scroll = (prev_dir != 0) ? prev_dir : 1;
                *top_ptr = prev_top;
                *f61_ptr = prev_61;
                *f62_ptr = prev_62;
                *scroll_ptr = next_scroll;
            } else {
                *acc = 0.0f;
                if (after_scroll != 0) {
                    *scroll_ptr = 0;
                    if (prev_dir < 0) {
                        *top_ptr = prev_top + 1;
                        *f61_ptr = 1u;
                    } else {
                        *f62_ptr = 1u;
                    }
                }
            }
        }
    }
}

extern void sub_000EEA90_gen(void);
void sub_000EEA90(void)
{
    uint32_t this_va = g_ecx;
    if (shrek_valid_va(this_va)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float c = *(const float *)(base + 0x001CA2D0u);
        float *f4C = (float *)(base + this_va + 0x4Cu);
        float scale = shrek_scale_for_dt(s_shrek_frame_dt);
        *f4C = *f4C + c * (scale - 1.0f);
    }

    sub_000EEA90_gen();
}

extern void sub_000EEAC0_gen(void);
void sub_000EEAC0(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va);
    float *f4C = NULL;
    float o4C = 0.0f;
    uint32_t b4C = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        f4C = (float *)(base + this_va + 0x4Cu);
        o4C = *f4C;
        b4C = shrek_write_scaled_f32(f4C, o4C * shrek_scale_for_dt(s_shrek_frame_dt));
    }

    sub_000EEAC0_gen();

    if (valid)
        shrek_restore_f32_if_unchanged(f4C, o4C, b4C);
}

extern void sub_000F3460_gen(void);
void sub_000F3460(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va);
    int32_t *y_ptr = NULL, *line_ptr = NULL;
    int32_t prev_y = 0, prev_line = 0;
    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        y_ptr = (int32_t *)(base + this_va + 0x28u);
        line_ptr = (int32_t *)(base + this_va + 0x24u);
        prev_y = *y_ptr;
        prev_line = *line_ptr;
    }

    sub_000F3460_gen();

    if (valid) {
        int32_t after_y = *y_ptr;
        int32_t after_line = *line_ptr;
        float *acc = shrek_accum_ptr(this_va, 0xF3460u);
        if (after_y != prev_y || after_line != prev_line) {
            int32_t step = shrek_accum_step(acc, 3.0f * shrek_scale_for_dt(s_shrek_frame_dt));
            int32_t target_y = prev_y - step;
            if (target_y >= -740) {
                *line_ptr = prev_line;
                *y_ptr = target_y;
            } else if (after_line != prev_line) {
                *y_ptr = after_y + (3 - step);
            } else {
                uintptr_t base = (uintptr_t)g_xbox_mem_offset;
                int32_t lh = (int32_t)floorf(
                    *(const float *)(base + 0x001CA2D8u) *
                    *(const float *)(base + 0x001CAE20u) + 0.5f);
                *line_ptr = prev_line + 1;
                *y_ptr = target_y + lh;
            }
        } else {
            *acc = 0.0f;
        }
    }
}

extern void sub_000EF740_gen(void);
void sub_000EF740(void)
{
    uint32_t this_va = g_ecx;
    int scaled_phase = 0;
    float *rot_ptr = NULL, *y_ptr = NULL;
    float orig_rot = 0.0f, orig_y = 0.0f;
    uint32_t brot = 0, by = 0;

    if (shrek_valid_va(this_va) && shrek_valid_va(g_esp + 0x20u)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint8_t selected = *(const uint8_t *)(base + g_esp + 0x18u);
        uint8_t animate = *(const uint8_t *)(base + g_esp + 0x20u);
        if (selected != 0u && animate != 0u) {
            float scale = shrek_scale_for_dt(s_shrek_frame_dt);
            uint32_t state = *(const uint32_t *)(base + 0x00204EB0u);
            if (state == 0u || state == 2u) {
                float step_c = *(const float *)(base + 0x001CA2C0u) *
                               *(const float *)(base + 0x001BBCB8u);
                float *pop_scale = (float *)(base + 0x00204EB4u);
                *pop_scale = *pop_scale + step_c * (1.0f - scale);
            } else if (state == 1u) {
                float step_c = *(const float *)(base + 0x001CA2C0u) *
                               *(const float *)(base + 0x001BBCB8u);
                float *pop_scale = (float *)(base + 0x00204EB4u);
                *pop_scale = *pop_scale - step_c * (1.0f - scale);
            } else if (state == 3u) {
                uint32_t slot = *(const uint32_t *)(base + this_va + 0x80u);
                if (slot < 4u) {
                    scaled_phase = 1;
                    rot_ptr = (float *)(base + this_va + slot * 4u + 0x10u);
                    y_ptr = (float *)(base + this_va + slot * 4u + 0x60u);
                    orig_rot = *rot_ptr;
                    orig_y = *y_ptr;
                    brot = shrek_write_scaled_f32(rot_ptr, orig_rot * scale);
                    by = shrek_write_scaled_f32(y_ptr, orig_y * scale);
                }
            }
        }
    }

    sub_000EF740_gen();

    if (scaled_phase) {
        shrek_restore_f32_if_unchanged(rot_ptr, orig_rot, brot);
        shrek_restore_f32_if_unchanged(y_ptr, orig_y, by);
    }
}

/* ── Framerate-independent particle & physics knockback fixes ─ */

/*
 * Magic Mirror shimmer star particle system (sub_00048E50).
 * Spawning ([this+0xA0] += dt vs [this+0x9C]) is already dt-scaled, but the
 * per-particle update loop (0x0004904D..0x000490CB) advances phase[i] by
 * [this+0xA4] (~20 deg/frame) and size[i] by +0.1 / -0.05 unconditionally per
 * frame. Scale [this+0xA4] by dt*30 around the original routine and derive
 * each surviving particle's size directly from its phase so shimmer speed,
 * pulse size, and lifetime match native 30 FPS at any framerate.
 */
extern void sub_00048E50_gen(void);
void sub_00048E50(void)
{
    uint32_t this_va = g_ecx;
    int valid = shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u);
    float *phase_step_ptr = NULL;
    float orig_phase_step = 0.0f;
    uint32_t scaled_bits = 0;

    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = *(const float *)(base + g_esp + 4u);
        float scale = shrek_scale_for_dt(dt);
        phase_step_ptr = (float *)(base + this_va + 0xA4u);
        orig_phase_step = *phase_step_ptr;
        scaled_bits = shrek_write_scaled_f32(phase_step_ptr, orig_phase_step * scale);
    }

    sub_00048E50_gen();

    if (valid) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        shrek_restore_f32_if_unchanged(phase_step_ptr, orig_phase_step, scaled_bits);

        if (orig_phase_step > 1e-6f) {
            int32_t count = *(const int32_t *)(base + this_va + 0x74u);
            uint32_t size_va = *(const uint32_t *)(base + this_va + 0x48u);
            uint32_t phase_va = *(const uint32_t *)(base + this_va + 0x68u);
            if (count > 0 && count <= 256 &&
                shrek_valid_va(size_va) && shrek_valid_va(phase_va)) {
                float *sizes = (float *)(base + size_va);
                const float *phases = (const float *)(base + phase_va);
                float pi = *(const float *)(base + 0x001BD238u);
                float grow = *(const float *)(base + 0x001BBCB8u);   /* 0.1f */
                float shrink = *(const float *)(base + 0x001BD234u); /* 0.05f */
                float half_ticks = pi / orig_phase_step;
                float peak_size = half_ticks * grow;
                int32_t i;
                for (i = 0; i < count; i++) {
                    float ph = phases[i];
                    if (ph < 0.0f)
                        ph = 0.0f;
                    float ticks = ph / orig_phase_step;
                    float sz = (ph < pi)
                        ? (ticks * grow)
                        : (peak_size - (ticks - half_ticks) * shrink);
                    if (sz < 0.0f)
                        sz = 0.0f;
                    sizes[i] = sz;
                }
            }
        }
    }
}

/*
 * Unscaled particle emitter updater (sub_00094D50, called from sub_0007D6A0).
 * Accepts (float dt, uint8_t stop_spawning) with ret 8, but ignores dt
 * completely: moves pos += vel, scales life *= 0.97 and size *= 1.04, and
 * spawns a new particle every raw frame. Step at fixed 30 Hz via accumulator.
 */
extern void sub_00094D50_gen(void);
void sub_00094D50(void)
{
    uint32_t this_va = g_ecx;
    if (!shrek_valid_va(this_va) || !shrek_valid_va(g_esp + 8u)) {
        sub_00094D50_gen();
        return;
    }

    uintptr_t base = (uintptr_t)g_xbox_mem_offset;
    uint32_t entry_esp = g_esp;
    uint32_t ret_va = *(const uint32_t *)(base + entry_esp);
    uint32_t arg1_bits = *(const uint32_t *)(base + entry_esp + 4u);
    uint32_t arg2_bits = *(const uint32_t *)(base + entry_esp + 8u);
    float raw_dt = 0.0f;
    memcpy(&raw_dt, &arg1_bits, sizeof(raw_dt));
    float dt = shrek_resolve_dt(raw_dt);

    float *acc = shrek_accum_ptr(this_va, 0x94D50u);
    *acc += dt;
    int ticks = 0;
    while (*acc >= k_shrek_fixed_dt && ticks < 2) {
        *acc -= k_shrek_fixed_dt;
        ticks++;
    }
    if (*acc > k_shrek_fixed_dt)
        *acc = k_shrek_fixed_dt;

    if (ticks == 0) {
        /* Emulate callee-cleanup ret 8 (pop retaddr + 8 bytes of args). */
        g_esp = entry_esp + 12u;
        return;
    }

    int k;
    for (k = 0; k < ticks; k++) {
        g_ecx = this_va;
        g_esp = entry_esp;
        *(uint32_t *)(base + entry_esp) = ret_va;
        *(uint32_t *)(base + entry_esp + 4u) = arg1_bits;
        *(uint32_t *)(base + entry_esp + 8u) = arg2_bits;
        sub_00094D50_gen();
    }
}

/*
 * Particle size twinkle updater (sub_00096140, called from sub_0008ABE0).
 * Position and lifetime already scale by dt, but size[i] oscillates by
 * +/-0.05 around 0.7 once per raw frame. Gate the size oscillation to 30 Hz
 * while letting dt-scaled motion and lifetime run every frame.
 */
extern void sub_00096140_gen(void);
void sub_00096140(void)
{
    uint32_t this_va = g_ecx;
    int hold_size = 0;
    int32_t prev_count = 0;
    float raw_dt = 0.0f;
    float saved_sizes[256];
    float saved_lives[256];

    if (shrek_valid_va(this_va) && shrek_valid_va(g_esp + 4u)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        raw_dt = *(const float *)(base + g_esp + 4u);
        float dt = shrek_resolve_dt(raw_dt);
        float *acc = shrek_accum_ptr(this_va, 0x96140u);
        *acc += dt;
        if (*acc < k_shrek_fixed_dt) {
            int32_t count = *(const int32_t *)(base + this_va + 0x74u);
            uint32_t size_va = *(const uint32_t *)(base + this_va + 0x48u);
            uint32_t life_va = *(const uint32_t *)(base + this_va + 0x58u);
            if (count > 0 && count <= 256 &&
                shrek_valid_va(size_va) && shrek_valid_va(life_va)) {
                memcpy(saved_sizes, (const void *)(base + size_va),
                       (size_t)count * sizeof(float));
                memcpy(saved_lives, (const void *)(base + life_va),
                       (size_t)count * sizeof(float));
                prev_count = count;
                hold_size = 1;
            }
        } else {
            *acc -= k_shrek_fixed_dt;
            if (*acc > k_shrek_fixed_dt)
                *acc = k_shrek_fixed_dt;
        }
    }

    sub_00096140_gen();

    if (hold_size) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        int32_t cur_count = *(const int32_t *)(base + this_va + 0x74u);
        uint32_t size_va = *(const uint32_t *)(base + this_va + 0x48u);
        uint32_t life_va = *(const uint32_t *)(base + this_va + 0x58u);
        if (cur_count > 0 && shrek_valid_va(size_va) && shrek_valid_va(life_va)) {
            int32_t limit = (cur_count < prev_count) ? cur_count : prev_count;
            float *sizes = (float *)(base + size_va);
            const float *lives = (const float *)(base + life_va);
            int32_t i;
            for (i = 0; i < limit; i++) {
                /* Only restore slots whose particle stayed in place (not swap-removed/respawned). */
                if (fabsf((saved_lives[i] - raw_dt) - lives[i]) < 1e-4f)
                    sizes[i] = saved_sizes[i];
            }
        }
    }
}

/*
 * Shrek gas cloud (Fart_Ent::Update sub_000869B0, SphereGrower::Update
 * sub_000867C0, and gas particle emitter sub_00095340).
 *
 * Fart_Ent spawns with bounding sphere radius 0.5f ([this+0x48]) and a 3.3 s
 * dt-timed lifetime ([this+0x124]). While remaining_life >= 2.0 s (1.3 s) it
 * calls sub_000867C0 to add +0.02f (+0.04f with big-gas cheat) per raw frame
 * without dt scaling, and while remaining_life < 1.0 s it adds -0.01f (-0.02f)
 * per raw frame. At 360 FPS that grows the collision sphere to ~9.86 units
 * instead of native 30 FPS's ~1.28 units, igniting the gas cloud from distant
 * fires/torches. Scale sub_000867C0's additive rate by dt*30 when called from
 * sub_000869B0 (ret 0x00086A5D) while leaving Fart_Boom_Ent's frame-counted
 * calls untouched, and step Fart_Ent's unscaled gas particle emitter
 * (sub_00095340: pos += vel, size += state * step, state--) at fixed 30 Hz.
 */
static float s_shrek_fart_dt = 1.0f / 30.0f;
static int s_shrek_fart_active = 0;

extern void sub_000869B0_gen(void);
void sub_000869B0(void)
{
    float prev_dt = s_shrek_fart_dt;
    int prev_active = s_shrek_fart_active;

    if (shrek_valid_va(g_esp + 4u)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint32_t dt_va = *(const uint32_t *)(base + g_esp + 4u);
        if (shrek_valid_va(dt_va)) {
            s_shrek_fart_dt = *(const float *)(base + dt_va);
            s_shrek_fart_active = 1;
        }
    }

    sub_000869B0_gen();

    s_shrek_fart_dt = prev_dt;
    s_shrek_fart_active = prev_active;
}

extern void sub_000867C0_gen(void);
void sub_000867C0(void)
{
    uint32_t this_va = g_ecx;
    int scaled = 0;
    float *rate_ptr = NULL;
    float orig_rate = 0.0f;
    uint32_t scaled_bits = 0;

    if (s_shrek_fart_active && shrek_valid_va(this_va + 4u) && shrek_valid_va(g_esp)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint32_t ret_va = *(const uint32_t *)(base + g_esp);
        if (ret_va == 0x00086A5Du && *(const uint8_t *)(base + this_va) != 0u) {
            float scale = (s_shrek_fart_dt > 0.0f) ? shrek_scale_for_dt(s_shrek_fart_dt) : 0.0f;
            rate_ptr = (float *)(base + this_va + 4u);
            orig_rate = *rate_ptr;
            scaled_bits = shrek_write_scaled_f32(rate_ptr, orig_rate * scale);
            scaled = 1;
        }
    }

    sub_000867C0_gen();

    if (scaled)
        shrek_restore_f32_if_unchanged(rate_ptr, orig_rate, scaled_bits);
}

extern void sub_00095340_gen(void);
void sub_00095340(void)
{
    uint32_t this_va = g_ecx;
    if (!shrek_valid_va(this_va) || !shrek_valid_va(g_esp + 4u)) {
        sub_00095340_gen();
        return;
    }

    uintptr_t base = (uintptr_t)g_xbox_mem_offset;
    uint32_t entry_esp = g_esp;
    uint32_t ret_va = *(const uint32_t *)(base + entry_esp);
    uint32_t arg1_bits = *(const uint32_t *)(base + entry_esp + 4u);
    float raw_dt = 0.0f;
    memcpy(&raw_dt, &arg1_bits, sizeof(raw_dt));
    if (!(raw_dt > 0.0f)) {
        g_esp = entry_esp + 8u;
        return;
    }
    float dt = shrek_resolve_dt(raw_dt);

    float *acc = shrek_accum_ptr(this_va, 0x95340u);
    *acc += dt;
    int ticks = 0;
    while (*acc >= k_shrek_fixed_dt && ticks < 2) {
        *acc -= k_shrek_fixed_dt;
        ticks++;
    }
    if (*acc > k_shrek_fixed_dt)
        *acc = k_shrek_fixed_dt;

    if (ticks == 0) {
        /* Emulate callee-cleanup ret 4 (pop retaddr + 4-byte dt arg). */
        g_esp = entry_esp + 8u;
        return;
    }

    uint32_t fixed_dt_bits = 0;
    memcpy(&fixed_dt_bits, &k_shrek_fixed_dt, sizeof(fixed_dt_bits));

    int k;
    for (k = 0; k < ticks; k++) {
        g_ecx = this_va;
        g_esp = entry_esp;
        *(uint32_t *)(base + entry_esp) = ret_va;
        *(uint32_t *)(base + entry_esp + 4u) = fixed_dt_bits;
        sub_00095340_gen();
    }
}

/*
 * World simulation update (sub_00019510).
 * Native 30 FPS runs [0x001F4EA8] = 4 physics substeps per frame (h0 = 1/120 s).
 * Keeping 4 substeps at 360 FPS shrinks h to 1/1440 s and runs 1440 substeps/sec.
 * Scale the substep count dynamically to target h <= 1/120 s (4 at 30 FPS, 2 at
 * 60 FPS, 1 at >=120 FPS) so physics stays smooth every rendered frame without
 * oversubstepping.
 */
extern void sub_00019510_gen(void);
void sub_00019510(void)
{
    int scaled = 0;
    int32_t *substeps_ptr = NULL;
    int32_t orig_substeps = 4;

    if (g_xbox_mem_offset && shrek_valid_va(g_esp + 4u)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float dt = shrek_resolve_dt(*(const float *)(base + g_esp + 4u));
        substeps_ptr = (int32_t *)(base + 0x001F4EA8u);
        orig_substeps = *substeps_ptr;
        if (orig_substeps > 0) {
            int32_t n = (int32_t)ceilf(dt * 120.0f - 0.01f);
            if (n < 1) n = 1;
            if (n > 8) n = 8;
            *substeps_ptr = n;
            scaled = 1;
        }
    }

    sub_00019510_gen();

    if (scaled)
        *substeps_ptr = orig_substeps;
}

/*
 * Baraff-Witkin implicit Euler physics step (sub_0002DC10(float h, float alpha)).
 * Solves:
 *   (I - (h*alpha)^2 M^-1 dF/dx - (h*alpha) M^-1 dF/dv) dv
 *       = h M^-1 (F + (h*alpha) dF/dx v) + J_queue
 * Queued impulses (sub_00039080: Shrek::takeDamage knockback, enemy hits,
 * bounces) are added unscaled to the RHS. While standing in ground contact
 * (penalty spring k=1e6, damper c=1e5 in sub_00030A90), shrinking h below the
 * native h0 = 1/120 s collapses A(h) toward I and massively amplifies knockback
 * (launching Shrek sky-high at high framerates). When an impulse is queued and
 * h < 1/120 s, set alpha = h0 / h so h*alpha == h0 and A matches native 30 FPS
 * exactly on that impulse substep while keeping position integration at h.
 */
extern void sub_0002DC10_gen(void);
void sub_0002DC10(void)
{
    static const float k_shrek_phys_h0 = 1.0f / 120.0f;

    if (shrek_valid_va(g_ecx) && shrek_valid_va(g_esp + 8u)) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        float h = *(const float *)(base + g_esp + 4u);
        float alpha = *(const float *)(base + g_esp + 8u);
        if (h > 1e-6f && h < k_shrek_phys_h0 && alpha > 0.0f) {
            uint32_t mgr_va = *(const uint32_t *)(base + g_ecx);
            if (shrek_valid_va(mgr_va + 0x48u)) {
                uint32_t head_va = *(const uint32_t *)(base + mgr_va + 0x48u);
                if (shrek_valid_va(head_va) &&
                    *(const uint32_t *)(base + head_va) != head_va) {
                    float new_alpha = k_shrek_phys_h0 / h;
                    if (new_alpha > 64.0f)
                        new_alpha = 64.0f;
                    if (new_alpha > alpha)
                        *(float *)(base + g_esp + 8u) = new_alpha;
                }
            }
        }
    }

    sub_0002DC10_gen();
}

/*
 * Sewer steam pipe jet push (Sewer_Steam_Ent::OnOverlap, sub_0008FA10).
 * Called once per rendered frame from sub_00019510 with (UpdateCtx *ctx,
 * Entity *other) and ret 8, where ctx->dt is at [ctx + 0x00]. When active
 * ([this+0x12C] != 0) and past the 0.25 s warmup ([this+0x13C] > 0.25f),
 * sub_0008FA10 dynamic_casts `other` to RBody_Ent, verifies sphere/cone
 * overlap, and adds (dot(dir, jet_dir) * jet_dir) * clamp(power * 0.25f,
 * 3.0f, 5.0f) directly to RBody_Ent linear velocity ([rbody+0x124..0x12C])
 * without scaling by dt. At framerates above native 30/40 Hz that applies
 * the push proportionally too many times per second. Snapshot RBody_Ent's
 * velocity around sub_0008FA10_gen() and scale the resulting velocity delta
 * by dt * 30.0f so total steam push matches native timing at any framerate.
 */
extern void sub_0008FA10_gen(void);
extern void sub_00121F64(void);
void sub_0008FA10(void)
{
    uint32_t this_va = g_ecx;
    int tracked = 0;
    float *vel_ptr = NULL;
    float old_vx = 0.0f, old_vy = 0.0f, old_vz = 0.0f;
    float scale = 1.0f;

    if (shrek_valid_va(this_va) && shrek_valid_va(this_va + 0x140u) &&
        g_esp >= 0x00010200u && g_esp < 0x83FFFFF0u) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint8_t active = *(const uint8_t *)(base + this_va + 0x12Cu);
        float timer = *(const float *)(base + this_va + 0x13Cu);
        if (active != 0u && timer > 0.25f) {
            uint32_t ctx_va = *(const uint32_t *)(base + g_esp + 4u);
            uint32_t other_va = *(const uint32_t *)(base + g_esp + 8u);
            float raw_dt = s_shrek_frame_dt;
            if (shrek_valid_va(ctx_va))
                raw_dt = *(const float *)(base + ctx_va);
            scale = (raw_dt > 0.0f) ? shrek_scale_for_dt(raw_dt) : 0.0f;

            if (shrek_valid_va(other_va) && fabsf(scale - 1.0f) > 1e-5f) {
                struct recomp_cpu saved_cpu = g_cpu;
                SOPT_PUSH32(g_esp, 0u);
                SOPT_PUSH32(g_esp, 0x001F6690u); /* .?AVRBody_Ent@@ */
                SOPT_PUSH32(g_esp, 0x001F4EACu); /* .?AVEntity@@ */
                SOPT_PUSH32(g_esp, 0u);
                SOPT_PUSH32(g_esp, other_va);
                SOPT_PUSH32(g_esp, 0x0008FA55u);
                sub_00121F64();
                uint32_t rbody_va = g_eax;
                g_cpu = saved_cpu;

                if (shrek_valid_va(rbody_va) && shrek_valid_va(rbody_va + 0x130u)) {
                    vel_ptr = (float *)(base + rbody_va + 0x124u);
                    old_vx = vel_ptr[0];
                    old_vy = vel_ptr[1];
                    old_vz = vel_ptr[2];
                    tracked = 1;
                }
            }
        }
    }

    sub_0008FA10_gen();

    if (tracked &&
        (vel_ptr[0] != old_vx || vel_ptr[1] != old_vy || vel_ptr[2] != old_vz)) {
        vel_ptr[0] = old_vx + (vel_ptr[0] - old_vx) * scale;
        vel_ptr[1] = old_vy + (vel_ptr[1] - old_vy) * scale;
        vel_ptr[2] = old_vz + (vel_ptr[2] - old_vz) * scale;
    }
}

static int shrek_ascii_stricmp(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb)
            return (int)ca - (int)cb;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static void shrek_reset_relaunch_count(void)
{
#ifdef _WIN32
    _putenv_s("RECOMP_RELAUNCH_COUNT", "0");
    SetEnvironmentVariableA("RECOMP_RELAUNCH_COUNT", "0");
#else
    setenv("RECOMP_RELAUNCH_COUNT", "0", 1);
#endif
}

extern void sub_000BD6B2_gen(void);

void sub_000BD6B2(void)
{
    sub_000BD6B2_gen();

    /* Workaround for upstream recompose bridge_HalReturnToFirmware() requiring
     * an empty LaunchDataPage.LaunchPath (page + 8 == 0) for self-relaunch.
     * When exiting the Demo, Shrek calls XLaunchNewImageA("D:\\default.xbe",
     * "peach"), which populates LaunchPath with "\Device\CdRom0;default.xbe"
     * and TitleId with 0x544D0001. Shrek's XGetLaunchInfo (sub_000BD78C) never
     * reads LaunchPath, only LaunchDataType, TitleId, and LaunchData (+0x400).
     * Clearing LaunchPath for disc-root default.xbe lets recompose's existing
     * self-relaunch path carry RECOMP_LAUNCH_DATA into a fresh instance.
     * See docs/recompose-self-relaunch-bug.md. */
    if ((int32_t)g_eax >= 0 && g_xbox_mem_offset) {
        uintptr_t base = (uintptr_t)g_xbox_mem_offset;
        uint32_t ldp_ptr = *(const uint32_t *)(base + 0x001BB214u);
        if (ldp_ptr >= 0x00010000u && ldp_ptr < 0x84000000u) {
            uint32_t page = *(const uint32_t *)(base + ldp_ptr);
            if (page >= 0x00010000u && page < 0x84000000u) {
                uint32_t title_id = *(const uint32_t *)(base + page + 4u);
                char *launch_path = (char *)(base + page + 8u);
                if (title_id == 0x544D0001u &&
                    (shrek_ascii_stricmp(launch_path, "\\Device\\CdRom0;default.xbe") == 0 ||
                     shrek_ascii_stricmp(launch_path, "\\Device\\CdRom0;\\default.xbe") == 0 ||
                     shrek_ascii_stricmp(launch_path, "\\Device\\CdRom0\\default.xbe") == 0)) {
                    fprintf(stderr,
                            "[SHREK] Clearing self-relaunch path '%s' for recompose relaunch\n",
                            launch_path);
                    launch_path[0] = '\0';
                    /* Keep recompose's 3-relaunch cap as a startup boot-loop guard,
                     * but reset it after >=5s of interactive input polling so exiting
                     * the Demo >3 times in one session does not close the game. */
                    if (s_first_input_poll_time &&
                        difftime(time(NULL), s_first_input_poll_time) >= 5.0) {
                        shrek_reset_relaunch_count();
                    }
                }
            }
        }
    }
}

/* ── ICALL failure logging ─────────────────────────────────── */

/*
 * Called when RECOMP_ICALL cannot resolve a target address.
 * This usually means one of:
 *   - A vtable dispatch to an address not in the dispatch table
 *   - A function pointer loaded from uninitialized or corrupt memory
 *   - A kernel thunk address that the bridge doesn't handle
 *
 * During early bring-up you will see many of these. Most are harmless
 * (the ICALL macro pops the dummy return address and continues).
 * Focus on the ones that cause crashes or incorrect behavior.
 */
void recomp_icall_fail_log(uint32_t va)
{
    /*
     * Rate-limited per target, reporting at 1, 10, 100 ...
     *
     * An unresolved target inside a loop is the normal case, not the rare
     * one: Mortal Kombat: Deadly Alliance produced 46843 of these for a
     * single address in one 30-second run, seventeen lines each. That buries
     * every other diagnostic in the log and says nothing the first report did
     * not. The progression is the useful part -- one line says a target was
     * never identified, a run of them says the title is stuck on it.
     */
    enum { SLOTS = 16 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }

    RECOMP_DIAG_LOCK();
    fprintf(stderr, "[ICALL] unresolved %starget 0x%08X -- %llu time(s) "
                    "(total calls: %llu)\n",
            g_icall_dispatch_form == 1 ? "call " :
            g_icall_dispatch_form == 2 ? "jump " : "",
            va, (unsigned long long)hits[i],
            (unsigned long long)g_icall_count);
    if (g_icall_dispatch_form == 2 && hits[i] == 1)
        fprintf(stderr, "  a jump, not a call: if this address is inside a "
                        "function rather than at its start, the guest is doing "
                        "its own control flow (a coroutine, a longjmp, or a "
                        "switch arm) and seeding it as a function will not "
                        "help\n");

    /*
     * Who called it. The lifted caller pushed its return address on the guest
     * stack, so code-range values above esp name the chain -- the same scan
     * the memory watchpoints use. It is a heuristic: stale return addresses
     * from earlier frames show up too, and the first entry is the reliable
     * one. It is still the difference between an address with no context and
     * a function to open, which is what an unresolved target needs.
     */
    {
        const uint8_t *stack = (const uint8_t *)g_xbox_mem_offset
                             + g_icall_saved_esp;
        int shown = 0;
        fprintf(stderr, "  callers:");
        for (i = 0; g_xbox_mem_offset && g_icall_saved_esp
                    && i < 160 && shown < 6; i++) {
            uint32_t v;
            memcpy(&v, stack + (size_t)i * 4, sizeof v);
            if (v >= g_xbox_code_lo && v < g_xbox_code_hi) {
                fprintf(stderr, "%s 0x%08X", shown ? " <-" : "", v);
                shown++;
            }
        }
        if (!shown)
            fprintf(stderr, " (none on the stack)");
        fprintf(stderr, "\n");
    }

    /* The recent-target ring buffer, once per address. What ran just before
     * an unresolved call is context for the first report and noise after. */
    if (hits[i] == 1) {
        fprintf(stderr, "  Recent ICALL targets:\n");
        for (i = 0; i < 16; i++) {
            int idx = (g_icall_trace_idx - 16 + i) & 15;
            if (g_icall_trace[idx])
                fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
        }
    }
    RECOMP_DIAG_UNLOCK();
    fflush(stderr);
}
/* An indirect call whose target is not code: a null or wild function pointer.
 *
 * Skipping these is right -- calling a data address is worse -- but skipping
 * them *silently* is not. They almost always arrive inside a loop, so the
 * symptom is a hang with no output rather than a diagnosable null vtable call.
 *
 * Rate-limited per address: a spin can produce millions of these, and the
 * useful information is which addresses occur, not how often.
 */
void recomp_icall_not_code_log(uint32_t va, uint32_t saved_esp)
{
    /* A power of ten, because the rate limiter above only reaches this
     * function body at 1, 10, 100 ... and the verdict has to land on one of
     * those. A hundred thousand skips of one target is unambiguous: no title
     * makes progress through that. */
    enum { SLOTS = 16, SPIN_VERDICT = 100000 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    static int said_it;   /* the verdict below is said once, not once per target */
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    /* Report at 1, 10, 100, 1000 ... rather than once. A single line says a
     * wild pointer was skipped; the progression says it is being skipped in a
     * loop, which is the difference between a curiosity and the reason the
     * title is hung. */
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    {
        /* The call site, read off the guest stack. Without it the log
         * says a wild pointer was skipped but not by whom, and the
         * caller is the only thing that leads anywhere.
         *
         * It comes from the esp the dispatch macro captured, not from
         * g_esp. The lifted call site pushes its return address onto the
         * *local* esp and only syncs g_esp at certain points, so g_esp is
         * stale here -- it read 0 exactly when a null target most needed
         * explaining, which sent three rounds of Jet Set Radio Future
         * chasing inferences instead of a call site. saved_esp is the value
         * before that push, so the return address is the dword below it.
         *
         * Only for the call form. A tail jump pushes no return address, so
         * that dword is whatever the frame happened to leave there: Tony
         * Hawk's Pro Skater 2X reported "from 0x00000008" and then "from
         * 0x00000004" for the same million skipped calls, and both are
         * plainly not code. Printing a number that cannot be an address as
         * though it were the caller is worse than printing nothing, because
         * it is the one field a reader goes to next.
         *
         * So: name the form, and where the top of the stack cannot answer,
         * scan for code-range values the way the unresolved-target logger
         * above does. Stale return addresses from earlier frames come back
         * too and the first is the reliable one, but a list of real code
         * addresses is a place to start and 0x00000008 is not. */
        uint32_t caller = 0;
        if (g_icall_dispatch_form != 2 && saved_esp >= 4 && g_xbox_mem_offset)
            caller = *(const uint32_t *)((const uint8_t *)g_xbox_mem_offset
                                         + (saved_esp - 4));
        if (caller < g_xbox_code_lo || caller >= g_xbox_code_hi)
            caller = 0;
        RECOMP_DIAG_LOCK();
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped "
                        "%llu time(s) via a %s",
                va, (unsigned long long)hits[i],
                g_icall_dispatch_form == 2 ? "jump" : "call");
        if (caller)
            fprintf(stderr, " from 0x%08X", caller);
        fprintf(stderr, " (null or wild function pointer, at call #%llu)\n",
                (unsigned long long)g_icall_count);

        /* The stack scan, once per address: the same heuristic the
         * unresolved-target logger uses, and the only thing that names a
         * caller when the return address is not where it should be. */
        if (hits[i] == 1) {
            const uint8_t *stack = (const uint8_t *)g_xbox_mem_offset
                                 + saved_esp;
            int shown = 0, k;
            fprintf(stderr, "  callers:");
            for (k = 0; g_xbox_mem_offset && saved_esp
                        && k < 160 && shown < 6; k++) {
                uint32_t v;
                memcpy(&v, stack + (size_t)k * 4, sizeof v);
                if (v >= g_xbox_code_lo && v < g_xbox_code_hi) {
                    fprintf(stderr, "%s 0x%08X", shown ? " <-" : "", v);
                    shown++;
                }
            }
            if (!shown)
                fprintf(stderr, " (none on the stack)");
            fprintf(stderr, "\n");
        }

        /* RECOMP_ICALL_FATAL=1: fault here instead of skipping, so the crash
         * handler prints the guest call stack that reached this call.
         *
         * The caller printed above is read from the top of the guest stack,
         * which is right only when the lifted call site pushed a return
         * address there and nothing has since moved esp. When it reads 0 --
         * exactly the case where a null target most needs explaining -- the
         * line says a wild pointer was skipped and nothing about by whom. A
         * deliberate fault costs the run and buys the backtrace. */
        {
            static int fatal = -1;
            if (fatal < 0) {
                const char *v = getenv("RECOMP_ICALL_FATAL");
                fatal = v && *v && strcmp(v, "0") != 0;
            }
            if (fatal) {
                fprintf(stderr, "[ICALL] RECOMP_ICALL_FATAL: faulting here for "
                                "a backtrace\n");
                fflush(stderr);
                *(volatile int *)0 = 1;
            }
        }
    }

    /* Past a certain count this stops being a warning and becomes a verdict.
     *
     * A skipped call sets eax to 0 and returns. Zero is a fine answer for a
     * null function pointer in most code -- it reads as NULL, false, or
     * nothing -- but it is also S_OK, so in COM-shaped code a loop that
     * repeats while the result is non-negative can never leave. Panzer
     * Dragoon Orta hung exactly there, three billion skips in forty seconds,
     * with no frame ever presented.
     *
     * The value is deliberately left alone: there is no return value that is
     * right for both conventions, and guessing failure would break the
     * callers for which zero is correct. What can be fixed is the silence.
     * Say plainly that the title is hung, once, and say what to do about it.
     */
    if (hits[i] == SPIN_VERDICT && !said_it) {
        said_it = 1;
        fprintf(stderr,
            "[ICALL] ^^ this is a hang, not slow progress. One target has been\n"
            "        skipped %d times. The skip returns eax = 0, which is also\n"
            "        S_OK, so a loop testing for a non-negative result will\n"
            "        never exit. Try `py -3 -m tools.seed_from_log <log>` to\n"
            "        recover the target as a function, and read\n"
            "        docs/technical/memory-watchpoints.md for who wrote the\n"
            "        pointer. Set RECOMP_ICALL_SPIN_FATAL=1 to stop here\n"
            "        instead of spinning.\n", SPIN_VERDICT);
        fflush(stderr);
        if (getenv("RECOMP_ICALL_SPIN_FATAL")) {
            fprintf(stderr, "[ICALL] RECOMP_ICALL_SPIN_FATAL is set; exiting.\n");
            fflush(stderr);
            exit(3);
        }
    }
    RECOMP_DIAG_UNLOCK();
    fflush(stderr);
}

