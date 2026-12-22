/*
 * shrek_opt.h — Native C replacements for hot Shrek (Xbox) lifted functions.
 *
 * Included by src/recomp_manual.c. Each function preserves exact guest ABI
 * (register inputs, return value in g_eax, stack cleanup g_esp += N,
 * and callee-saved register preservation where required).
 */
#ifndef SHREK_OPT_H
#define SHREK_OPT_H

#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#if defined(_M_X64) || defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define SOPT_SSE2 1
#else
#define SOPT_SSE2 0
#endif

extern ptrdiff_t g_xbox_mem_offset;
typedef void (*recomp_func_t)(void);
extern recomp_func_t recomp_lookup(uint32_t xbox_va);

/* External guest functions called by a few optimized routines */
extern void sub_0015DD20(void); /* D3DDevice_SetVertexShaderConstant (ret 12) */
extern void sub_001055F0(void); /* scratch arena state getter (ret) */
extern void sub_001056D0(void); /* scratch arena error handler (ret) */
extern void sub_000DE3D0(void); /* scratch arena allocator (ret 12) */
extern void sub_000F8D40(void); /* singleton init slow path (ret) */
extern void sub_00048D20(void); /* particle remove (ecx=this, [esp+4]=idx; ret 4) */
extern void sub_000D02C0(void); /* particle VB lock (ecx=vb_info, edx=out_ptr, [esp+4]=nverts, [esp+8]=0; ret 8) */
extern void sub_000D0280(void); /* particle VB bind/unbind (ecx=0, edx=vb_info_or_0, [esp+4]=stride_or_0; ret 4) */
extern void sub_000D3020(void); /* set texture (ecx=0, edx=tex; ret) */
extern void sub_000C8DA0(void); /* set render state (ecx=rs, edx=val; ret) */
extern void sub_000C8F90(void); /* set texture stage state (ecx=0, edx=4, [esp+4]=val; ret 4) */
extern void sub_000CAE10(void); /* post-draw cleanup (ret) */
extern void sub_0015DC40(void); /* D3DDevice_SetVertexShader (ret 4) */
extern void sub_00166980(void); /* D3DDevice_SetPixelShader (ret 4) */
extern void sub_001664C0(void); /* D3DDevice_DrawVertices (ret 12) */
extern void sub_0015C290(void); /* D3DDevice_SetRenderStateNotInline (ret 8) */
extern void sub_0015BDB0(void); /* D3D_StartPush (ret 4) */
extern void sub_0002B850(void); /* std::map RB-tree insert node (ret 16) */

#define SOPT_PTR(va)        ((uint8_t*)((uintptr_t)(uint32_t)(va) + g_xbox_mem_offset))
#define SOPT_MEM8(va)       (*(uint8_t*)SOPT_PTR(va))
#define SOPT_MEM16(va)      (*(uint16_t*)SOPT_PTR(va))
#define SOPT_SMEM16(va)     (*(int16_t*)SOPT_PTR(va))
#define SOPT_MEM32(va)      (*(uint32_t*)SOPT_PTR(va))
#define SOPT_SMEM32(va)     (*(int32_t*)SOPT_PTR(va))
#define SOPT_MEMF(va)       (*(float*)SOPT_PTR(va))
#define SOPT_PUSH32(sp, v)  do { (sp) -= 4u; SOPT_MEM32(sp) = (uint32_t)(v); } while (0)
#define SOPT_POP32(sp, dst) do { (dst) = SOPT_MEM32(sp); (sp) += 4u; } while (0)

/* =========================================================================
 * CLUSTER 1: Core Math & Bounding Volumes (14 functions)
 * ========================================================================= */

static __forceinline void sopt_mat4_mul(uint32_t out_va, uint32_t a_va, uint32_t b_va)
{
    const float *a = (const float*)SOPT_PTR(a_va);
    const float *b = (const float*)SOPT_PTR(b_va);
    float *out = (float*)SOPT_PTR(out_va);
#if SOPT_SSE2
    __m128 b0 = _mm_loadu_ps(b + 0);
    __m128 b1 = _mm_loadu_ps(b + 4);
    __m128 b2 = _mm_loadu_ps(b + 8);
    __m128 b3 = _mm_loadu_ps(b + 12);
    for (int i = 0; i < 4; i++) {
        const float *ai = a + i * 4;
        __m128 r = _mm_mul_ps(_mm_set1_ps(ai[0]), b0);
        r = _mm_add_ps(r, _mm_mul_ps(_mm_set1_ps(ai[1]), b1));
        r = _mm_add_ps(r, _mm_mul_ps(_mm_set1_ps(ai[2]), b2));
        r = _mm_add_ps(r, _mm_mul_ps(_mm_set1_ps(ai[3]), b3));
        _mm_storeu_ps(out + i * 4, r);
    }
#else
    float b00 = b[0],  b01 = b[1],  b02 = b[2],  b03 = b[3];
    float b10 = b[4],  b11 = b[5],  b12 = b[6],  b13 = b[7];
    float b20 = b[8],  b21 = b[9],  b22 = b[10], b23 = b[11];
    float b30 = b[12], b31 = b[13], b32 = b[14], b33 = b[15];
    for (int i = 0; i < 4; i++) {
        float a0 = a[i * 4 + 0];
        float a1 = a[i * 4 + 1];
        float a2 = a[i * 4 + 2];
        float a3 = a[i * 4 + 3];
        out[i * 4 + 0] = a0 * b00 + a1 * b10 + a2 * b20 + a3 * b30;
        out[i * 4 + 1] = a0 * b01 + a1 * b11 + a2 * b21 + a3 * b31;
        out[i * 4 + 2] = a0 * b02 + a1 * b12 + a2 * b22 + a3 * b32;
        out[i * 4 + 3] = a0 * b03 + a1 * b13 + a2 * b23 + a3 * b33;
    }
#endif
}

/* sub_000E2920: ecx=out, edx=a, [esp+4]=b; ret 4 */
static __forceinline void shrek_opt_000E2920(void)
{
    uint32_t b_va = SOPT_MEM32(g_esp + 4u);
    sopt_mat4_mul(g_ecx, g_edx, b_va);
    g_esp += 8u;
}

/* sub_000C95E0: ecx=out, edx=a, [esp+4]=b; returns out in eax; ret 4 */
static __forceinline void shrek_opt_000C95E0(void)
{
    uint32_t out_va = g_ecx;
    uint32_t b_va = SOPT_MEM32(g_esp + 4u);
    sopt_mat4_mul(out_va, g_edx, b_va);
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_000C8CA0: ecx=vec4, [esp+4]=out, [esp+8]=mat4; returns out in eax; ret 8 */
static __forceinline void shrek_opt_000C8CA0(void)
{
    const float *v = (const float*)SOPT_PTR(g_ecx);
    uint32_t out_va = SOPT_MEM32(g_esp + 4u);
    const float *m = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 8u));
    float *out = (float*)SOPT_PTR(out_va);
#if SOPT_SSE2
    __m128 r = _mm_mul_ps(_mm_set1_ps(v[0]), _mm_loadu_ps(m + 0));
    r = _mm_add_ps(r, _mm_mul_ps(_mm_set1_ps(v[1]), _mm_loadu_ps(m + 4)));
    r = _mm_add_ps(r, _mm_mul_ps(_mm_set1_ps(v[2]), _mm_loadu_ps(m + 8)));
    r = _mm_add_ps(r, _mm_mul_ps(_mm_set1_ps(v[3]), _mm_loadu_ps(m + 12)));
    _mm_storeu_ps(out, r);
#else
    float v0 = v[0], v1 = v[1], v2 = v[2], v3 = v[3];
    out[0] = v0 * m[0] + v1 * m[4] + v2 * m[8]  + v3 * m[12];
    out[1] = v0 * m[1] + v1 * m[5] + v2 * m[9]  + v3 * m[13];
    out[2] = v0 * m[2] + v1 * m[6] + v2 * m[10] + v3 * m[14];
    out[3] = v0 * m[3] + v1 * m[7] + v2 * m[11] + v3 * m[15];
#endif
    g_eax = out_va;
    g_esp += 12u;
}

/* sub_000BB020: ecx=out_4x4, [esp+4]=in_3x4 -> transposed 4x4; returns out in eax; ret 4 */
static __forceinline void shrek_opt_000BB020(void)
{
    uint32_t out_va = g_ecx;
    const float *m = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float m00 = m[0], m01 = m[1], m02 = m[2],  m03 = m[3];
    float m10 = m[4], m11 = m[5], m12 = m[6],  m13 = m[7];
    float m20 = m[8], m21 = m[9], m22 = m[10], m23 = m[11];
    out[0]  = m00; out[1]  = m10; out[2]  = m20; out[3]  = 0.0f;
    out[4]  = m01; out[5]  = m11; out[6]  = m21; out[7]  = 0.0f;
    out[8]  = m02; out[9]  = m12; out[10] = m22; out[11] = 0.0f;
    out[12] = m03; out[13] = m13; out[14] = m23; out[15] = 1.0f;
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00104E20: ecx=out_vec3, edx=mat3x4, [esp+4]=v; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00104E20(void)
{
    uint32_t out_va = g_ecx;
    const float *m = (const float*)SOPT_PTR(g_edx);
    const float *v = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float vx = v[0], vy = v[1], vz = v[2];
    out[0] = m[0] * vx + m[1] * vy + m[2]  * vz + m[3];
    out[1] = m[4] * vx + m[5] * vy + m[6]  * vz + m[7];
    out[2] = m[8] * vx + m[9] * vy + m[10] * vz + m[11];
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00104EE0: ecx=out_3x4, edx=a_3x4, [esp+4]=b_3x4; ret 4 */
static __forceinline void shrek_opt_00104EE0(void)
{
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(g_ecx);
    float b00 = b[0], b01 = b[1], b02 = b[2],  b03 = b[3];
    float b10 = b[4], b11 = b[5], b12 = b[6],  b13 = b[7];
    float b20 = b[8], b21 = b[9], b22 = b[10], b23 = b[11];
    for (int r = 0; r < 3; r++) {
        float a0 = a[r * 4 + 0], a1 = a[r * 4 + 1], a2 = a[r * 4 + 2], a3 = a[r * 4 + 3];
        out[r * 4 + 0] = a0 * b00 + a1 * b10 + a2 * b20;
        out[r * 4 + 1] = a0 * b01 + a1 * b11 + a2 * b21;
        out[r * 4 + 2] = a0 * b02 + a1 * b12 + a2 * b22;
        out[r * 4 + 3] = a0 * b03 + a1 * b13 + a2 * b23 + a3;
    }
    g_esp += 8u;
}

/* sub_00104C60: ecx=out_3x3, edx=a_3x3, [esp+4]=b_3x3; ret 4 */
static __forceinline void shrek_opt_00104C60(void)
{
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(g_ecx);
    float b00 = b[0], b01 = b[1], b02 = b[2];
    float b10 = b[3], b11 = b[4], b12 = b[5];
    float b20 = b[6], b21 = b[7], b22 = b[8];
    for (int r = 0; r < 3; r++) {
        float a0 = a[r * 3 + 0], a1 = a[r * 3 + 1], a2 = a[r * 3 + 2];
        out[r * 3 + 0] = a0 * b00 + a1 * b10 + a2 * b20;
        out[r * 3 + 1] = a0 * b01 + a1 * b11 + a2 * b21;
        out[r * 3 + 2] = a0 * b02 + a1 * b12 + a2 * b22;
    }
    g_esp += 8u;
}

/* sub_001060B0: ecx=quat(w,x,y,z), [esp+4]=out_3x4 (col 3 untouched); returns out in eax; ret 4 */
static __forceinline void shrek_opt_001060B0(void)
{
    uint32_t out_va = SOPT_MEM32(g_esp + 4u);
    const float *q = (const float*)SOPT_PTR(g_ecx);
    float *m = (float*)SOPT_PTR(out_va);
    float w = q[0], x = q[1], y = q[2], z = q[3];
    float s = 2.0f / (w * w + x * x + y * y + z * z);
    float xs = x * s, ys = y * s, zs = z * s;
    float wx = w * xs, wy = w * ys, wz = w * zs;
    float xx = x * xs, xy = x * ys, xz = x * zs;
    float yy = y * ys, yz = y * zs, zz = z * zs;
    m[0]  = 1.0f - (yy + zz); m[1]  = xy - wz;          m[2]  = xz + wy;
    m[4]  = xy + wz;          m[5]  = 1.0f - (xx + zz); m[6]  = yz - wx;
    m[8]  = xz - wy;          m[9]  = yz + wx;          m[10] = 1.0f - (xx + yy);
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_001061C0: ecx=out, edx=q0, [esp+4]=q1, [esp+8]=t; returns out in eax; ret 8 */
static __forceinline void shrek_opt_001061C0(void)
{
    uint32_t out_va = g_ecx;
    const float *q0 = (const float*)SOPT_PTR(g_edx);
    const float *q1 = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float t = SOPT_MEMF(g_esp + 8u);
    float *out = (float*)SOPT_PTR(out_va);
    float x0 = q0[0], y0 = q0[1], z0 = q0[2], w0 = q0[3];
    float x1 = q1[0], y1 = q1[1], z1 = q1[2], w1 = q1[3];
    float dot = x0 * x1 + y0 * y1 + z0 * z1 + w0 * w1;
    float s0, s1;
    if (dot + 1.0f <= 1e-6f) {
        s0 = 1.0f - t;
        s1 = -t;
    } else if (1.0f - dot <= 1e-6f) {
        s0 = 1.0f - t;
        s1 = t;
    } else {
        float omega = acosf(dot);
        float inv_sin = 1.0f / sinf(omega);
        s0 = sinf((1.0f - t) * omega) * inv_sin;
        s1 = sinf(t * omega) * inv_sin;
    }
    out[0] = s0 * x0 + s1 * x1;
    out[1] = s0 * y0 + s1 * y1;
    out[2] = s0 * z0 + s1 * z1;
    out[3] = s0 * w0 + s1 * w1;
    g_eax = out_va;
    g_esp += 12u;
}

/* sub_00083F20: ecx=out, edx=a, [esp+4]=b, [esp+8]=t; ret 8 */
static __forceinline void shrek_opt_00083F20(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float t = SOPT_MEMF(g_esp + 8u);
    float *out = (float*)SOPT_PTR(out_va);
    float ax = a[0], ay = a[1], az = a[2];
    float bx = b[0], by = b[1], bz = b[2];
    out[0] = ax + (bx - ax) * t;
    out[1] = ay + (by - ay) * t;
    out[2] = az + (bz - az) * t;
    g_eax = out_va;
    g_esp += 12u;
}

/* sub_000C9180: ecx=aabb; ret */
static __forceinline void shrek_opt_000C9180(void)
{
    uint32_t *u = (uint32_t*)SOPT_PTR(g_ecx);
    u[0] = 0x7CF0BDC2u;
    u[1] = 0x7CF0BDC2u;
    u[2] = 0x7CF0BDC2u;
    u[3] = 0xFCF0BDC2u;
    u[4] = 0xFCF0BDC2u;
    u[5] = 0xFCF0BDC2u;
    g_esp += 4u;
}

/* sub_000C91F0: ecx=aabb, [esp+4]=pt; ret 4 */
static __forceinline void shrek_opt_000C91F0(void)
{
    float *b = (float*)SOPT_PTR(g_ecx);
    const float *p = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float px = p[0], py = p[1], pz = p[2];
    if (px < b[0]) b[0] = px;
    if (px > b[3]) b[3] = px;
    if (py < b[1]) b[1] = py;
    if (py > b[4]) b[4] = py;
    if (pz < b[2]) b[2] = pz;
    if (pz > b[5]) b[5] = pz;
    g_esp += 8u;
}

/* sub_000C9290: ecx=src_aabb, [esp+4]=dst_aabb, [esp+8]=mat3x4; Arvo O(1) transform; ret 8 */
static __forceinline void shrek_opt_000C9290(void)
{
    const float *s = (const float*)SOPT_PTR(g_ecx);
    float *d = (float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    const float *m = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 8u));
    float smin[3] = { s[0], s[1], s[2] };
    float smax[3] = { s[3], s[4], s[5] };
    for (int i = 0; i < 3; i++) {
        float lo = m[i * 4 + 3];
        float hi = lo;
        for (int j = 0; j < 3; j++) {
            float a = m[i * 4 + j] * smin[j];
            float b = m[i * 4 + j] * smax[j];
            if (a < b) { lo += a; hi += b; }
            else       { lo += b; hi += a; }
        }
        d[i]     = lo;
        d[i + 3] = hi;
    }
    g_esp += 12u;
}

/* sub_000C97D0: ecx=aabb, [esp+4]=plane; returns LO8(eax)=1 if any corner >= 0 else 0; ret 4 */
static __forceinline void shrek_opt_000C97D0(void)
{
    const float *b = (const float*)SOPT_PTR(g_ecx);
    const float *pl = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float px = (pl[0] >= 0.0f) ? b[3] : b[0];
    float py = (pl[1] >= 0.0f) ? b[4] : b[1];
    float pz = (pl[2] >= 0.0f) ? b[5] : b[2];
    float d = px * pl[0] + py * pl[1] + pz * pl[2] - pl[3];
    uint8_t res = (d >= 0.0f) ? 1u : 0u;
    g_eax = (g_eax & 0xFFFFFF00u) | res;
    g_esp += 8u;
}

/* =========================================================================
 * CLUSTER 2: Collision / BVH Traversal (7 functions)
 * ========================================================================= */

/* sub_00014A00: ecx=out, edx=v, [esp+4]=u; out = v - (dot(v,u)/dot(u,u))*u; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00014A00(void)
{
    uint32_t out_va = g_ecx;
    const float *v = (const float*)SOPT_PTR(g_edx);
    const float *u = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float vx = v[0], vy = v[1], vz = v[2];
    float ux = u[0], uy = u[1], uz = u[2];
    float k = (vx * ux + vy * uy + vz * uz) / (ux * ux + uy * uy + uz * uz);
    out[0] = vx - k * ux;
    out[1] = vy - k * uy;
    out[2] = vz - k * uz;
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00014A80: ecx=aabb, [esp+4]=center, [esp+8]=radius; ret 8 */
static __forceinline int sopt_aabb_sphere(uint32_t aabb_va, uint32_t pt_va, float r)
{
    const float *b = (const float*)SOPT_PTR(aabb_va);
    const float *p = (const float*)SOPT_PTR(pt_va);
    if (b[0] - r > p[0] || b[1] - r > p[1] || b[2] - r > p[2]) return 0;
    if (b[3] + r < p[0] || b[4] + r < p[1] || b[5] + r < p[2]) return 0;
    return 1;
}

static __forceinline void shrek_opt_00014A80(void)
{
    uint32_t pt_va = SOPT_MEM32(g_esp + 4u);
    float r = SOPT_MEMF(g_esp + 8u);
    g_eax = (uint32_t)sopt_aabb_sphere(g_ecx, pt_va, r);
    g_esp += 12u;
}

/* sub_00014B00: ecx=tri, [esp+4]=edge_idx, [esp+8]=pt; ret 8 */
static __forceinline int sopt_tri_edge_plane(uint32_t tri_va, int edge_idx, uint32_t pt_va)
{
    const uint32_t *tri_u = (const uint32_t*)SOPT_PTR(tri_va);
    const float *n = (const float*)SOPT_PTR(tri_va + 0x0Cu);
    int next_idx = (edge_idx + 1 >= 3) ? 0 : (edge_idx + 1);
    const float *v0 = (const float*)SOPT_PTR(tri_u[edge_idx]);
    const float *v1 = (const float*)SOPT_PTR(tri_u[next_idx]);
    const float *pt = (const float*)SOPT_PTR(pt_va);
    float ex = v1[0] - v0[0], ey = v1[1] - v0[1], ez = v1[2] - v0[2];
    float nx = n[0], ny = n[1], nz = n[2];
    float cx = ny * ez - nz * ey;
    float cy = nz * ex - nx * ez;
    float cz = nx * ey - ny * ex;
    float d_pt = cx * pt[0] + cy * pt[1] + cz * pt[2];
    float d_v0 = cx * v0[0] + cy * v0[1] + cz * v0[2];
    return (d_v0 > d_pt) ? 1 : 0;
}

static __forceinline void shrek_opt_00014B00(void)
{
    int edge_idx = SOPT_SMEM32(g_esp + 4u);
    uint32_t pt_va = SOPT_MEM32(g_esp + 8u);
    g_eax = (uint32_t)sopt_tri_edge_plane(g_ecx, edge_idx, pt_va);
    g_esp += 12u;
}

static __forceinline void sopt_invoke_coll_cb(float contact_x, float contact_y, float contact_z,
                                              uint32_t normal_va, float pen_depth, uint32_t user_data)
{
    uint32_t target = SOPT_MEM32(0x20F530u);
    recomp_func_t fn = recomp_lookup(target);
    if (!fn) return;
    uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t sp = g_esp;
    sp -= 16u;
    uint32_t contact_va = sp;
    float *c = (float*)SOPT_PTR(contact_va);
    c[0] = contact_x; c[1] = contact_y; c[2] = contact_z;
    SOPT_PUSH32(sp, user_data);
    union { float f; uint32_t u; } pu;
    pu.f = pen_depth;
    SOPT_PUSH32(sp, pu.u);
    SOPT_PUSH32(sp, 0x00014F88u);
    g_ecx = contact_va;
    g_edx = normal_va;
    g_esp = sp;
    fn();
    /* Callback is stdcall (ret 8), pops 12 bytes (ret + 2 args); restore our 16B contact buf */
    g_esp += 16u;
    g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi;
}

/* sub_00014ED0: edi=p, [esp+4]=tri, [esp+8]=r; ret 8 */
static __forceinline void sopt_sphere_tri_face(uint32_t p_va, uint32_t tri_va, float r)
{
    SOPT_MEM32(0x20F52Cu) = SOPT_MEM32(0x20F52Cu) + 1u;
    const float *p = (const float*)SOPT_PTR(p_va);
    const float *n = (const float*)SOPT_PTR(tri_va + 0x0Cu);
    float d = p[0] * n[0] + p[1] * n[1] + p[2] * n[2] - n[3];
    if (d <= 0.0f || d >= r) return;
    for (int i = 0; i < 3; i++) {
        if (sopt_tri_edge_plane(tri_va, i, p_va) != 0) return;
    }
    uint32_t user_data = SOPT_MEM32(tri_va + 0x1Cu);
    sopt_invoke_coll_cb(p[0] - d * n[0], p[1] - d * n[1], p[2] - d * n[2],
                        tri_va + 0x0Cu, r - d, user_data);
}

static __forceinline void shrek_opt_00014ED0(void)
{
    uint32_t tri_va = SOPT_MEM32(g_esp + 4u);
    float r = SOPT_MEMF(g_esp + 8u);
    sopt_sphere_tri_face(g_edi, tri_va, r);
    g_esp += 12u;
}

/* sub_00014FA0: edi=edge, esi=p, [esp+4]=r; ret 4 */
static __forceinline void sopt_sphere_edge(uint32_t edge_va, uint32_t p_va, float r)
{
    SOPT_MEM32(0x20F518u) = SOPT_MEM32(0x20F518u) + 1u;
    const float *v0 = (const float*)SOPT_PTR(SOPT_MEM32(edge_va + 0x00u));
    const float *v1 = (const float*)SOPT_PTR(SOPT_MEM32(edge_va + 0x04u));
    const float *p  = (const float*)SOPT_PTR(p_va);
    float ex = v1[0] - v0[0], ey = v1[1] - v0[1], ez = v1[2] - v0[2];
    float px = p[0] - v0[0],  py = p[1] - v0[1],  pz = p[2] - v0[2];
    float dp = px * ex + py * ey + pz * ez;
    if (dp < 0.0f) return;
    float e2 = ex * ex + ey * ey + ez * ez;
    if (dp > e2) return;
    uint32_t t0 = SOPT_MEM32(edge_va + 0x10u);
    uint8_t idx0 = SOPT_MEM8(edge_va + 0x18u);
    if (sopt_tri_edge_plane(t0, (int)idx0, p_va) == 0) return;
    uint32_t t1 = SOPT_MEM32(edge_va + 0x14u);
    uint8_t idx1 = SOPT_MEM8(edge_va + 0x19u);
    if (sopt_tri_edge_plane(t1, (int)idx1, p_va) == 0) return;

    float k = dp / e2;
    float rx = px - k * ex, ry = py - k * ey, rz = pz - k * ez;
    float d2 = rx * rx + ry * ry + rz * rz;
    if (d2 <= 0.0f || d2 >= r * r) return;
    float len = sqrtf(d2);
    float inv = 1.0f / len;
    float nx = rx * inv, ny = ry * inv, nz = rz * inv;

    uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t target = SOPT_MEM32(0x20F530u);
    recomp_func_t fn = recomp_lookup(target);
    if (fn) {
        uint32_t sp = g_esp;
        sp -= 32u;
        uint32_t contact_va = sp;
        uint32_t normal_va = sp + 16u;
        float *c = (float*)SOPT_PTR(contact_va);
        float *n = (float*)SOPT_PTR(normal_va);
        n[0] = nx; n[1] = ny; n[2] = nz;
        c[0] = p[0] - len * nx; c[1] = p[1] - len * ny; c[2] = p[2] - len * nz;
        uint32_t user_data = SOPT_MEM32(edge_va + 0x1Cu);
        SOPT_PUSH32(sp, user_data);
        union { float f; uint32_t u; } pu;
        pu.f = r - len;
        SOPT_PUSH32(sp, pu.u);
        SOPT_PUSH32(sp, 0x00015147u);
        g_ecx = contact_va;
        g_edx = normal_va;
        g_esp = sp;
        fn();
        g_esp += 32u;
    }
    g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi;
}

static __forceinline void shrek_opt_00014FA0(void)
{
    float r = SOPT_MEMF(g_esp + 4u);
    sopt_sphere_edge(g_edi, g_esi, r);
    g_esp += 8u;
}

/* sub_00015160: ecx=vert, esi=p, [esp+4]=r; ret 4 */
static __forceinline void sopt_sphere_vert(uint32_t vert_va, uint32_t p_va, float r)
{
    SOPT_MEM32(0x20F520u) = SOPT_MEM32(0x20F520u) + 1u;
    uint32_t v_va = SOPT_MEM32(vert_va + 0x00u);
    const float *v = (const float*)SOPT_PTR(v_va);
    const float *p = (const float*)SOPT_PTR(p_va);
    float dx = p[0] - v[0], dy = p[1] - v[1], dz = p[2] - v[2];
    float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 <= 0.0f || d2 >= r * r) return;

    uint32_t cur = SOPT_MEM32(vert_va + 0x04u);
    uint32_t edge;
    for (;;) {
        uint32_t e_v0 = SOPT_MEM32(cur + 0x00u);
        uint32_t e_v1 = SOPT_MEM32(cur + 0x04u);
        int is_v1 = (e_v1 == v_va) ? 1 : 0;
        const float *a = (const float*)SOPT_PTR(is_v1 ? e_v1 : e_v0);
        const float *b = (const float*)SOPT_PTR(is_v1 ? e_v0 : e_v1);
        float ex = b[0] - a[0], ey = b[1] - a[1], ez = b[2] - a[2];
        float proj = ex * p[0] + ey * p[1] + ez * p[2];
        float vproj = ex * a[0] + ey * a[1] + ez * a[2];
        if (proj >= vproj) return;
        edge = SOPT_MEM32(cur + (uint32_t)is_v1 * 4u + 8u);
        if (cur == edge) break;
        cur = edge;
    }

    float len = sqrtf(d2);
    float inv = 1.0f / len;
    float nx = dx * inv, ny = dy * inv, nz = dz * inv;
    uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t target = SOPT_MEM32(0x20F530u);
    recomp_func_t fn = recomp_lookup(target);
    if (fn) {
        uint32_t sp = g_esp;
        sp -= 32u;
        uint32_t contact_va = sp;
        uint32_t normal_va = sp + 16u;
        float *c = (float*)SOPT_PTR(contact_va);
        float *n = (float*)SOPT_PTR(normal_va);
        n[0] = nx; n[1] = ny; n[2] = nz;
        c[0] = p[0] - len * nx; c[1] = p[1] - len * ny; c[2] = p[2] - len * nz;
        uint32_t user_data = SOPT_MEM32(edge + 0x1Cu);
        SOPT_PUSH32(sp, user_data);
        union { float f; uint32_t u; } pu;
        pu.f = r - len;
        SOPT_PUSH32(sp, pu.u);
        SOPT_PUSH32(sp, 0x000152D4u);
        g_ecx = contact_va;
        g_edx = normal_va;
        g_esp = sp;
        fn();
        g_esp += 32u;
    }
    g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi;
}

static __forceinline void shrek_opt_00015160(void)
{
    float r = SOPT_MEMF(g_esp + 4u);
    sopt_sphere_vert(g_ecx, g_esi, r);
    g_esp += 8u;
}

/* sub_000152E0: ecx=node; iterative post-order, register-cached BVH walk; ret */
static __forceinline int sopt_aabb_sphere_xyz(uint32_t aabb_va, float px, float py, float pz, float r)
{
    const float *b = (const float*)SOPT_PTR(aabb_va);
    if (b[0] - r > px || b[1] - r > py || b[2] - r > pz) return 0;
    if (b[3] + r < px || b[4] + r < py || b[5] + r < pz) return 0;
    return 1;
}

static __forceinline int sopt_tri_edge_plane_xyz(uint32_t tri_va, int edge_idx, float px, float py, float pz)
{
    const uint32_t *tri_u = (const uint32_t*)SOPT_PTR(tri_va);
    const float *n = (const float*)SOPT_PTR(tri_va + 0x0Cu);
    int next_idx = (edge_idx + 1 >= 3) ? 0 : (edge_idx + 1);
    const float *v0 = (const float*)SOPT_PTR(tri_u[edge_idx]);
    const float *v1 = (const float*)SOPT_PTR(tri_u[next_idx]);
    float ex = v1[0] - v0[0], ey = v1[1] - v0[1], ez = v1[2] - v0[2];
    float nx = n[0], ny = n[1], nz = n[2];
    float cx = ny * ez - nz * ey;
    float cy = nz * ex - nx * ez;
    float cz = nx * ey - ny * ex;
    float d_pt = cx * px + cy * py + cz * pz;
    float d_v0 = cx * v0[0] + cy * v0[1] + cz * v0[2];
    return (d_v0 > d_pt) ? 1 : 0;
}

static __forceinline int sopt_sphere_tri_face_fast(uint32_t tri_va, float px, float py, float pz, float r)
{
    const float *n = (const float*)SOPT_PTR(tri_va + 0x0Cu);
    float d = px * n[0] + py * n[1] + pz * n[2] - n[3];
    if (d <= 0.0f || d >= r) return 0;
    if (sopt_tri_edge_plane_xyz(tri_va, 0, px, py, pz) != 0) return 0;
    if (sopt_tri_edge_plane_xyz(tri_va, 1, px, py, pz) != 0) return 0;
    if (sopt_tri_edge_plane_xyz(tri_va, 2, px, py, pz) != 0) return 0;
    uint32_t user_data = SOPT_MEM32(tri_va + 0x1Cu);
    sopt_invoke_coll_cb(px - d * n[0], py - d * n[1], pz - d * n[2],
                        tri_va + 0x0Cu, r - d, user_data);
    return 1;
}

static __forceinline int sopt_sphere_edge_fast(uint32_t edge_va, float p0x, float p0y, float p0z, float r, float r2)
{
    const float *v0 = (const float*)SOPT_PTR(SOPT_MEM32(edge_va + 0x00u));
    const float *v1 = (const float*)SOPT_PTR(SOPT_MEM32(edge_va + 0x04u));
    float ex = v1[0] - v0[0], ey = v1[1] - v0[1], ez = v1[2] - v0[2];
    float px = p0x - v0[0],   py = p0y - v0[1],   pz = p0z - v0[2];
    float dp = px * ex + py * ey + pz * ez;
    if (dp < 0.0f) return 0;
    float e2 = ex * ex + ey * ey + ez * ez;
    if (dp > e2) return 0;
    uint32_t t0 = SOPT_MEM32(edge_va + 0x10u);
    uint8_t idx0 = SOPT_MEM8(edge_va + 0x18u);
    if (sopt_tri_edge_plane_xyz(t0, (int)idx0, p0x, p0y, p0z) == 0) return 0;
    uint32_t t1 = SOPT_MEM32(edge_va + 0x14u);
    uint8_t idx1 = SOPT_MEM8(edge_va + 0x19u);
    if (sopt_tri_edge_plane_xyz(t1, (int)idx1, p0x, p0y, p0z) == 0) return 0;

    float k = dp / e2;
    float rx = px - k * ex, ry = py - k * ey, rz = pz - k * ez;
    float d2 = rx * rx + ry * ry + rz * rz;
    if (d2 <= 0.0f || d2 >= r2) return 0;
    float len = sqrtf(d2);
    float inv = 1.0f / len;
    float nx = rx * inv, ny = ry * inv, nz = rz * inv;

    uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t target = SOPT_MEM32(0x20F530u);
    recomp_func_t fn = recomp_lookup(target);
    if (fn) {
        uint32_t sp = g_esp;
        sp -= 32u;
        uint32_t contact_va = sp;
        uint32_t normal_va = sp + 16u;
        float *c = (float*)SOPT_PTR(contact_va);
        float *n = (float*)SOPT_PTR(normal_va);
        n[0] = nx; n[1] = ny; n[2] = nz;
        c[0] = p0x - len * nx; c[1] = p0y - len * ny; c[2] = p0z - len * nz;
        uint32_t user_data = SOPT_MEM32(edge_va + 0x1Cu);
        SOPT_PUSH32(sp, user_data);
        union { float f; uint32_t u; } pu;
        pu.f = r - len;
        SOPT_PUSH32(sp, pu.u);
        SOPT_PUSH32(sp, 0x00015147u);
        g_ecx = contact_va;
        g_edx = normal_va;
        g_esp = sp;
        fn();
        g_esp += 32u;
    }
    g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi;
    return 1;
}

static __forceinline int sopt_sphere_vert_fast(uint32_t vert_va, float px, float py, float pz, float r, float r2)
{
    uint32_t v_va = SOPT_MEM32(vert_va + 0x00u);
    const float *v = (const float*)SOPT_PTR(v_va);
    float dx = px - v[0], dy = py - v[1], dz = pz - v[2];
    float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 <= 0.0f || d2 >= r2) return 0;

    uint32_t cur = SOPT_MEM32(vert_va + 0x04u);
    uint32_t edge;
    for (;;) {
        uint32_t e_v0 = SOPT_MEM32(cur + 0x00u);
        uint32_t e_v1 = SOPT_MEM32(cur + 0x04u);
        int is_v1 = (e_v1 == v_va) ? 1 : 0;
        const float *a = (const float*)SOPT_PTR(is_v1 ? e_v1 : e_v0);
        const float *b = (const float*)SOPT_PTR(is_v1 ? e_v0 : e_v1);
        float ex = b[0] - a[0], ey = b[1] - a[1], ez = b[2] - a[2];
        float proj = ex * px + ey * py + ez * pz;
        float vproj = ex * a[0] + ey * a[1] + ez * a[2];
        if (proj >= vproj) return 0;
        edge = SOPT_MEM32(cur + (uint32_t)is_v1 * 4u + 8u);
        if (cur == edge) break;
        cur = edge;
    }

    float len = sqrtf(d2);
    float inv = 1.0f / len;
    float nx = dx * inv, ny = dy * inv, nz = dz * inv;
    uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;
    uint32_t target = SOPT_MEM32(0x20F530u);
    recomp_func_t fn = recomp_lookup(target);
    if (fn) {
        uint32_t sp = g_esp;
        sp -= 32u;
        uint32_t contact_va = sp;
        uint32_t normal_va = sp + 16u;
        float *c = (float*)SOPT_PTR(contact_va);
        float *n = (float*)SOPT_PTR(normal_va);
        n[0] = nx; n[1] = ny; n[2] = nz;
        c[0] = px - len * nx; c[1] = py - len * ny; c[2] = pz - len * nz;
        uint32_t user_data = SOPT_MEM32(edge + 0x1Cu);
        SOPT_PUSH32(sp, user_data);
        union { float f; uint32_t u; } pu;
        pu.f = r - len;
        SOPT_PUSH32(sp, pu.u);
        SOPT_PUSH32(sp, 0x000152D4u);
        g_ecx = contact_va;
        g_edx = normal_va;
        g_esp = sp;
        fn();
        g_esp += 32u;
    }
    g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi;
    return 1;
}

static void sopt_bvh_walk_rec(uint32_t node_va)
{
    if (!node_va) return;
    float r = SOPT_MEMF(0x20F524u);
    if (!sopt_aabb_sphere(node_va, 0x20F538u, r)) return;

    sopt_bvh_walk_rec(SOPT_MEM32(node_va + 0x18u));
    sopt_bvh_walk_rec(SOPT_MEM32(node_va + 0x1Cu));

    int32_t n_verts = SOPT_SMEM32(node_va + 0x30u);
    if (n_verts > 0) {
        uint32_t base = SOPT_MEM32(node_va + 0x34u);
        for (int32_t i = 0; i < n_verts; i++) {
            sopt_sphere_vert(base + (uint32_t)i * 0x0Cu, 0x20F538u, SOPT_MEMF(0x20F524u));
        }
    }
    int32_t n_edges = SOPT_SMEM32(node_va + 0x28u);
    if (n_edges > 0) {
        uint32_t base = SOPT_MEM32(node_va + 0x2Cu);
        for (int32_t i = 0; i < n_edges; i++) {
            sopt_sphere_edge(base + (uint32_t)i * 0x20u, 0x20F538u, SOPT_MEMF(0x20F524u));
        }
    }
    int32_t n_tris = SOPT_SMEM32(node_va + 0x20u);
    if (n_tris > 0) {
        uint32_t base = SOPT_MEM32(node_va + 0x24u);
        for (int32_t i = 0; i < n_tris; i++) {
            sopt_sphere_tri_face(0x20F538u, base + (uint32_t)i * 0x20u, SOPT_MEMF(0x20F524u));
        }
    }
}

static void sopt_bvh_walk(uint32_t root_va)
{
    if (!root_va) return;
    const float *p_glob = (const float*)SOPT_PTR(0x20F538u);
    float px = p_glob[0], py = p_glob[1], pz = p_glob[2];
    float r = SOPT_MEMF(0x20F524u);
    float r2 = r * r;
    if (!sopt_aabb_sphere_xyz(root_va, px, py, pz, r)) return;

    struct { uint32_t va; uint8_t expanded; } stk[64];
    int sp = 0;
    stk[sp].va = root_va;
    stk[sp].expanded = 0u;
    sp++;

    while (sp > 0) {
        sp--;
        uint32_t node_va = stk[sp].va;
        if (!stk[sp].expanded) {
            uint32_t left_va  = SOPT_MEM32(node_va + 0x18u);
            uint32_t right_va = SOPT_MEM32(node_va + 0x1Cu);
            int has_left  = (left_va  && sopt_aabb_sphere_xyz(left_va,  px, py, pz, r));
            int has_right = (right_va && sopt_aabb_sphere_xyz(right_va, px, py, pz, r));
            if (has_left || has_right) {
                if (sp >= 61) {
                    sopt_bvh_walk_rec(node_va);
                    px = p_glob[0]; py = p_glob[1]; pz = p_glob[2];
                    r = SOPT_MEMF(0x20F524u); r2 = r * r;
                    continue;
                }
                if (SOPT_SMEM32(node_va + 0x30u) > 0 ||
                    SOPT_SMEM32(node_va + 0x28u) > 0 ||
                    SOPT_SMEM32(node_va + 0x20u) > 0) {
                    stk[sp].va = node_va;
                    stk[sp].expanded = 1u;
                    sp++;
                }
                if (has_right) {
                    stk[sp].va = right_va;
                    stk[sp].expanded = 0u;
                    sp++;
                }
                if (has_left) {
                    stk[sp].va = left_va;
                    stk[sp].expanded = 0u;
                    sp++;
                }
                continue;
            }
        }

        int32_t n_verts = SOPT_SMEM32(node_va + 0x30u);
        if (n_verts > 0) {
            SOPT_MEM32(0x20F520u) = SOPT_MEM32(0x20F520u) + (uint32_t)n_verts;
            uint32_t base = SOPT_MEM32(node_va + 0x34u);
            for (int32_t i = 0; i < n_verts; i++) {
                if (sopt_sphere_vert_fast(base + (uint32_t)i * 0x0Cu, px, py, pz, r, r2)) {
                    px = p_glob[0]; py = p_glob[1]; pz = p_glob[2];
                    r = SOPT_MEMF(0x20F524u); r2 = r * r;
                }
            }
        }
        int32_t n_edges = SOPT_SMEM32(node_va + 0x28u);
        if (n_edges > 0) {
            SOPT_MEM32(0x20F518u) = SOPT_MEM32(0x20F518u) + (uint32_t)n_edges;
            uint32_t base = SOPT_MEM32(node_va + 0x2Cu);
            for (int32_t i = 0; i < n_edges; i++) {
                if (sopt_sphere_edge_fast(base + (uint32_t)i * 0x20u, px, py, pz, r, r2)) {
                    px = p_glob[0]; py = p_glob[1]; pz = p_glob[2];
                    r = SOPT_MEMF(0x20F524u); r2 = r * r;
                }
            }
        }
        int32_t n_tris = SOPT_SMEM32(node_va + 0x20u);
        if (n_tris > 0) {
            SOPT_MEM32(0x20F52Cu) = SOPT_MEM32(0x20F52Cu) + (uint32_t)n_tris;
            uint32_t base = SOPT_MEM32(node_va + 0x24u);
            for (int32_t i = 0; i < n_tris; i++) {
                if (sopt_sphere_tri_face_fast(base + (uint32_t)i * 0x20u, px, py, pz, r)) {
                    px = p_glob[0]; py = p_glob[1]; pz = p_glob[2];
                    r = SOPT_MEMF(0x20F524u); r2 = r * r;
                }
            }
        }
    }
}

static __forceinline void shrek_opt_000152E0(void)
{
    sopt_bvh_walk(g_ecx);
    g_esp += 4u;
}

/* =========================================================================
 * CLUSTER 3: Shadow Volume & Shader Constant Pipeline (3 functions)
 * ========================================================================= */

/* sub_000DDE40: ecx=mesh, [esp+4]=dst, [esp+8]=unused_or_mesh, [esp+12]=facing; ret 12 */
static __forceinline void shrek_opt_000DDE40(void)
{
    uint32_t mesh_va = g_ecx;
    uint32_t dst_va  = SOPT_MEM32(g_esp + 4u);
    uint32_t facing_va = SOPT_MEM32(g_esp + 12u);

    uint32_t n_tris  = SOPT_MEM32(mesh_va + 0x18u);
    uint32_t n_verts = SOPT_MEM32(mesh_va + 0x14u);
    uint32_t tris_va = SOPT_MEM32(mesh_va + 0x08u);
    uint32_t edges_va = SOPT_MEM32(mesh_va + 0x0Cu);
    uint32_t n_edges = SOPT_MEM32(mesh_va + 0x1Cu);
    uint32_t out_va  = SOPT_MEM32(dst_va + 0x2Cu);

    const uint8_t *facing = (const uint8_t*)SOPT_PTR(facing_va);
    const uint16_t *tris  = (const uint16_t*)SOPT_PTR(tris_va);
    uint16_t *out         = (uint16_t*)SOPT_PTR(out_va);
    uint32_t count = 0;

    for (uint32_t i = 0; i < n_tris; i++) {
        if (facing[i] != 0) {
            uint16_t i0 = tris[i * 3u + 0u];
            uint16_t i1 = tris[i * 3u + 1u];
            uint16_t i2 = tris[i * 3u + 2u];
            out[count++] = i0;
            out[count++] = i1;
            out[count++] = i2;
        }
    }
    for (uint32_t i = 0; i < n_tris; i++) {
        if (facing[i] != 0) {
            uint16_t i0 = tris[i * 3u + 0u];
            uint16_t i1 = tris[i * 3u + 1u];
            uint16_t i2 = tris[i * 3u + 2u];
            out[count++] = (uint16_t)(i0 + n_verts);
            out[count++] = (uint16_t)(i2 + n_verts);
            out[count++] = (uint16_t)(i1 + n_verts);
        }
    }
    const uint8_t *edges = (const uint8_t*)SOPT_PTR(edges_va);
    for (uint32_t i = 0; i < n_edges; i++) {
        const uint8_t *e = edges + i * 16u;
        int32_t t0 = *(const int32_t*)(e + 8);
        int32_t t1 = *(const int32_t*)(e + 12);
        uint8_t f0 = facing[t0];
        uint8_t f1 = facing[t1]; /* t1 may be -1, facing[-1] == 0 sentinel */
        if (f0 != f1) {
            uint16_t v0 = *(const uint16_t*)(e + 0);
            uint16_t v1 = *(const uint16_t*)(e + 4);
            if (f0 == 0) {
                uint16_t tmp = v0; v0 = v1; v1 = tmp;
            }
            uint16_t v0_ex = (uint16_t)(v0 + n_verts);
            uint16_t v1_ex = (uint16_t)(v1 + n_verts);
            out[count++] = v1;
            out[count++] = v0;
            out[count++] = v0_ex;
            out[count++] = v1;
            out[count++] = v0_ex;
            out[count++] = v1_ex;
        }
    }
    SOPT_MEM32(dst_va + 4u) = count;
    g_esp += 16u;
}

/* sub_000DE720: ecx=mesh, [esp+4]=verts_ptr, [esp+8]=clip_pt,
   [esp+12]=extrude_len, [esp+16]=light_dir, [esp+20]=aabb_va; ret 20 */
static __forceinline void shrek_opt_000DE720(void)
{
    uint32_t mesh_va       = g_ecx;
    uint32_t verts_ptr_va  = SOPT_MEM32(g_esp + 4u);
    uint32_t clip_pt_va    = SOPT_MEM32(g_esp + 8u);
    float extrude_len      = SOPT_MEMF(g_esp + 12u);
    uint32_t light_dir_va  = SOPT_MEM32(g_esp + 16u);
    uint32_t aabb_va       = SOPT_MEM32(g_esp + 20u);

    uint32_t saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi, saved_ebp = g_ebp;
    g_ebp = g_seh_ebp;

    /* Arena state 1 (0x32C4D0) */
    uint32_t arena_va = 0x32C4D0u;
    uint32_t cur1 = SOPT_MEM32(arena_va + 4u);
    uint32_t lim1 = SOPT_MEM32(arena_va + 8u);
    uint32_t aligned1 = (cur1 + 15u) & ~15u;
    uint32_t shadow_va = 0;
    if (aligned1 + 0x30u < lim1) {
        SOPT_MEM32(arena_va + 4u) = aligned1 + 0x30u;
        if (aligned1 != 0u) {
            SOPT_PUSH32(g_esp, 0u);
            uint32_t nv = SOPT_MEM32(mesh_va + 0x14u);
            uint32_t nt = SOPT_MEM32(mesh_va + 0x18u);
            SOPT_PUSH32(g_esp, nt * 3u);
            SOPT_PUSH32(g_esp, nv);
            SOPT_PUSH32(g_esp, 0x000DE808u);
            g_ecx = aligned1;
            sub_000DE3D0();
            shadow_va = g_eax;
        }
    } else {
        g_ecx = 0x1BB430u;
        SOPT_PUSH32(g_esp, 0x000DE753u);
        sub_001056D0();
    }

    uint32_t n_verts = SOPT_MEM32(mesh_va + 0x14u);
    uint32_t n_tris  = SOPT_MEM32(mesh_va + 0x18u);
    const float *ld = (const float*)SOPT_PTR(light_dir_va);
    const float *cp = (const float*)SOPT_PTR(clip_pt_va);

    /* Store light_dir into shadow+0xC */
    float *sh_ld = (float*)SOPT_PTR(shadow_va + 0x0Cu);
    float ldx = ld[0], ldy = ld[1], ldz = ld[2];
    sh_ld[0] = ldx; sh_ld[1] = ldy; sh_ld[2] = ldz;

    /* Dominant axis of light_dir for clip distance */
    int axis = 0;
    if (fabsf(ldx) <= fabsf(ldy)) axis = 1;
    if (fabsf(ld[axis]) <= fabsf(ldz)) axis = 2;
    float aabb_val = (ld[axis] > 0.0f) ? SOPT_MEMF(aabb_va + (uint32_t)axis * 4u + 0x0Cu)
                                       : SOPT_MEMF(aabb_va + (uint32_t)axis * 4u);
    float proj = (aabb_val - cp[axis]) / ld[axis];
    if (proj < 0.0f) proj = 0.0f;
    float ext = extrude_len * 2.0f + proj;

    /* Single-pass copy + extrude vertices */
    float * __restrict v_dst = (float*)SOPT_PTR(SOPT_MEM32(shadow_va + 0x28u));
    const float * __restrict v_src = (const float*)SOPT_PTR(SOPT_MEM32(verts_ptr_va));
    float ex = ext * ldx, ey = ext * ldy, ez = ext * ldz;
    float * __restrict v_ext = v_dst + n_verts * 3u;
    uint32_t i = 0;
#if SOPT_SSE2
    {
        __m128 o0 = _mm_set_ps(ex, ez, ey, ex);
        __m128 o1 = _mm_set_ps(ey, ex, ez, ey);
        __m128 o2 = _mm_set_ps(ez, ey, ex, ez);
        for (; i + 4u <= n_verts; i += 4u) {
            uint32_t k = i * 3u;
            __m128 v0 = _mm_loadu_ps(v_src + k);
            __m128 v1 = _mm_loadu_ps(v_src + k + 4u);
            __m128 v2 = _mm_loadu_ps(v_src + k + 8u);
            _mm_storeu_ps(v_dst + k,      v0);
            _mm_storeu_ps(v_dst + k + 4u, v1);
            _mm_storeu_ps(v_dst + k + 8u, v2);
            _mm_storeu_ps(v_ext + k,      _mm_add_ps(v0, o0));
            _mm_storeu_ps(v_ext + k + 4u, _mm_add_ps(v1, o1));
            _mm_storeu_ps(v_ext + k + 8u, _mm_add_ps(v2, o2));
        }
    }
#endif
    for (; i < n_verts; i++) {
        uint32_t k = i * 3u;
        float vx = v_src[k + 0u];
        float vy = v_src[k + 1u];
        float vz = v_src[k + 2u];
        v_dst[k + 0u] = vx;
        v_dst[k + 1u] = vy;
        v_dst[k + 2u] = vz;
        v_ext[k + 0u] = vx + ex;
        v_ext[k + 1u] = vy + ey;
        v_ext[k + 2u] = vz + ez;
    }

    /* Arena state 2 for temporary facing buffer */
    uint32_t saved_cur2 = SOPT_MEM32(arena_va + 4u);
    uint32_t aligned3 = (saved_cur2 + 15u) & ~15u;
    uint32_t end3 = aligned3 + n_tris + 1u;
    uint32_t facing_alloc = 0;
    if (end3 < SOPT_MEM32(arena_va + 8u)) {
        SOPT_MEM32(arena_va + 4u) = end3;
        facing_alloc = aligned3;
    } else {
        g_ecx = 0x1BB430u;
        SOPT_PUSH32(g_esp, 0x000DE8F9u);
        sub_001056D0();
        facing_alloc = 0;
    }
    uint32_t f_va = facing_alloc + 1u;
    SOPT_MEM8(f_va - 1u) = 0; /* facing[-1] == 0 sentinel */
    uint8_t * __restrict f_ptr = (uint8_t*)SOPT_PTR(f_va);
    const uint16_t * __restrict tris = (const uint16_t*)SOPT_PTR(SOPT_MEM32(mesh_va + 8u));
    uint16_t * __restrict out = (uint16_t*)SOPT_PTR(SOPT_MEM32(shadow_va + 0x2Cu));
    uint16_t * __restrict out_p = out;
    const uint16_t nv16 = (uint16_t)n_verts;

    /* Fused facing test + branchless front-cap + back-cap emission.
     * sub_000DE3D0 allocates n_tris * 12 uint16_t indices, so unconditionally
     * writing 6 indices per triangle is always strictly in-bounds (<= 6*n_tris)
     * and avoids a ~50%-mispredicted branch per triangle. */
    const uint16_t * __restrict tp = tris;
    for (uint32_t i = 0; i < n_tris; i++, tp += 3) {
        uint16_t i0 = tp[0];
        uint16_t i1 = tp[1];
        uint16_t i2 = tp[2];
        const float *p0 = v_dst + (uint32_t)i0 * 3u;
        const float *p1 = v_dst + (uint32_t)i1 * 3u;
        const float *p2 = v_dst + (uint32_t)i2 * 3u;
        float e1x = p1[0] - p0[0], e1y = p1[1] - p0[1], e1z = p1[2] - p0[2];
        float e2x = p2[0] - p0[0], e2y = p2[1] - p0[1], e2z = p2[2] - p0[2];
        float nx = e1y * e2z - e1z * e2y;
        float ny = e1z * e2x - e1x * e2z;
        float nz = e1x * e2y - e1y * e2x;
        uint32_t front = (nx * ldx + ny * ldy + nz * ldz < 0.0f) ? 1u : 0u;
        f_ptr[i] = (uint8_t)front;
        out_p[0] = i0;
        out_p[1] = i1;
        out_p[2] = i2;
        out_p[3] = (uint16_t)(i0 + nv16);
        out_p[4] = (uint16_t)(i2 + nv16);
        out_p[5] = (uint16_t)(i1 + nv16);
        out_p += front * 6u;
    }

    /* Silhouette edge quads */
    uint32_t n_edges = SOPT_MEM32(mesh_va + 0x1Cu);
    const uint32_t * __restrict e32 = (const uint32_t*)SOPT_PTR(SOPT_MEM32(mesh_va + 0x0Cu));
    for (uint32_t i = 0; i < n_edges; i++, e32 += 4) {
        int32_t t0 = (int32_t)e32[2];
        int32_t t1 = (int32_t)e32[3];
        uint8_t f0 = f_ptr[t0];
        uint8_t f1 = f_ptr[t1]; /* t1 may be -1, facing[-1] == 0 sentinel */
        if (f0 != f1) {
            uint16_t e0 = (uint16_t)e32[0];
            uint16_t e1 = (uint16_t)e32[1];
            uint16_t v0 = f0 ? e0 : e1;
            uint16_t v1 = f0 ? e1 : e0;
            uint16_t v0_ex = (uint16_t)(v0 + nv16);
            uint16_t v1_ex = (uint16_t)(v1 + nv16);
            out_p[0] = v1;
            out_p[1] = v0;
            out_p[2] = v0_ex;
            out_p[3] = v1;
            out_p[4] = v0_ex;
            out_p[5] = v1_ex;
            out_p += 6;
        }
    }
    SOPT_MEM32(shadow_va + 4u) = (uint32_t)(out_p - out);

    /* Restore arena cursor */
    SOPT_MEM32(arena_va + 4u) = saved_cur2;

    g_eax = shadow_va;
    g_ebx = saved_ebx; g_esi = saved_esi; g_edi = saved_edi; g_ebp = saved_ebp;
    g_esp += 24u;
}

/* sub_000DE2D0: ecx=mesh_va, [esp+4]=bone_mats_va; ret 8 */
static __forceinline void shrek_opt_000DE2D0(void)
{
    uint32_t mesh_va      = g_ecx;
    uint32_t bone_mats_va = SOPT_MEM32(g_esp + 4u);
    uint32_t arena_va     = 0x32C4D0u;

    uint32_t n_verts  = SOPT_MEM32(mesh_va + 0x14u);
    uint32_t cur      = SOPT_MEM32(arena_va + 4u);
    uint32_t lim      = SOPT_MEM32(arena_va + 8u);
    uint32_t aligned  = (cur + 15u) & ~15u;
    uint32_t end      = aligned + n_verts * 12u;
    uint32_t alloc_va = 0u;
    if (end < lim) {
        SOPT_MEM32(arena_va + 4u) = end;
        alloc_va = aligned;
    } else {
        uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp, sseh = g_seh_ebp;
        g_ecx = 0x1BB430u;
        SOPT_PUSH32(g_esp, 0x000DE30Du);
        sub_001056D0();
        g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp; g_seh_ebp = sseh;
    }

    uint32_t n_groups = SOPT_MEM32(mesh_va + 0x20u);
    if (n_groups > 0u && alloc_va != 0u) {
        const uint32_t * __restrict groups = (const uint32_t*)SOPT_PTR(SOPT_MEM32(mesh_va + 0x10u));
        const float * __restrict src       = (const float*)SOPT_PTR(SOPT_MEM32(mesh_va + 4u));
        float * __restrict dst             = (float*)SOPT_PTR(alloc_va);
        for (uint32_t g = 0; g < n_groups; g++) {
            uint32_t bone_idx = groups[g * 3u + 0u];
            int32_t start     = (int32_t)groups[g * 3u + 1u];
            int32_t end_v     = start + (int32_t)groups[g * 3u + 2u];
            const float * __restrict m = (const float*)SOPT_PTR(bone_mats_va + bone_idx * 48u);
            float m00 = m[0], m01 = m[1], m02 = m[2],  m03 = m[3];
            float m10 = m[4], m11 = m[5], m12 = m[6],  m13 = m[7];
            float m20 = m[8], m21 = m[9], m22 = m[10], m23 = m[11];
            const float * __restrict sp = src + (uint32_t)start * 3u;
            float * __restrict dp       = dst + (uint32_t)start * 3u;
            for (int32_t v = start; v < end_v; v++, sp += 3, dp += 3) {
                float vx = sp[0], vy = sp[1], vz = sp[2];
                dp[0] = m00 * vx + m01 * vy + m02 * vz + m03;
                dp[1] = m10 * vx + m11 * vy + m12 * vz + m13;
                dp[2] = m20 * vx + m21 * vy + m22 * vz + m23;
            }
        }
    }

    g_eax = alloc_va;
    g_esp += 12u;
}

/* sub_000DEB70: ecx=reg_idx, edx=mat3x4_va; ret */
static __forceinline void shrek_opt_000DEB70(void)
{
    uint32_t reg_idx = g_ecx;
    const float *m = (const float*)SOPT_PTR(g_edx);
    const float *vp = (const float*)SOPT_PTR(SOPT_MEM32(0x214D38u) + 0xF0u);

    float m0 = m[0], m1 = m[1], m2  = m[2],  m3  = m[3];
    float m4 = m[4], m5 = m[5], m6  = m[6],  m7  = m[7];
    float m8 = m[8], m9 = m[9], m10 = m[10], m11 = m[11];

    uint32_t sp = g_esp;
    sp = (sp - 48u) & ~15u;
    uint32_t mat_va = sp;
    float *dst = (float*)SOPT_PTR(mat_va);

    for (int c = 0; c < 3; c++) {
        float vp0 = vp[c], vp4 = vp[4 + c], vp8 = vp[8 + c], vp12 = vp[12 + c];
        dst[c * 4 + 0] = m0 * vp0 + m4 * vp4 + m8  * vp8;
        dst[c * 4 + 1] = m1 * vp0 + m5 * vp4 + m9  * vp8;
        dst[c * 4 + 2] = m2 * vp0 + m6 * vp4 + m10 * vp8;
        dst[c * 4 + 3] = m3 * vp0 + m7 * vp4 + m11 * vp8 + vp12;
    }

    uint32_t saved_esp = g_esp;
    SOPT_PUSH32(sp, 3u);
    SOPT_PUSH32(sp, mat_va);
    SOPT_PUSH32(sp, reg_idx);
    SOPT_PUSH32(sp, 0x000DEC04u);
    g_esp = sp;
    sub_0015DD20(); /* D3DDevice_SetVertexShaderConstant (ret 12) */
    g_esp = saved_esp + 4u;
}

static __forceinline uint8_t sopt_clamp_byte_ps(float v)
{
    if (v > 1.0f) v = 1.0f;
    else if (v < 0.0f) v = 0.0f;
    return (uint8_t)(int32_t)(v * 255.0f + 0.5f);
}

/* sub_00166B40: D3DDevice_SetPixelShaderConstant(reg, pConstantData, ConstantCount); ret 12 */
static __forceinline void shrek_opt_00166B40(void)
{
    uint32_t reg     = SOPT_MEM32(g_esp + 4u);
    uint32_t data_va = SOPT_MEM32(g_esp + 8u);
    uint32_t count   = SOPT_MEM32(g_esp + 12u);

    if (count == 0u) {
        g_esp += 16u;
        return;
    }

    uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp, sseh = g_seh_ebp;
    uint32_t dev    = SOPT_MEM32(0x16B8C0u);
    uint32_t ps_def = SOPT_MEM32(SOPT_MEM32(dev + 0x414u) + 8u);

    for (uint32_t k = 0; k < count; k++, reg++, data_va += 16u) {
        const float *f = (const float*)SOPT_PTR(data_va);
        uint8_t r = sopt_clamp_byte_ps(f[0]);
        uint8_t g = sopt_clamp_byte_ps(f[1]);
        uint8_t b = sopt_clamp_byte_ps(f[2]);
        uint8_t a = sopt_clamp_byte_ps(f[3]);
        uint32_t argb = ((uint32_t)a << 24) | ((uint32_t)r << 16) |
                        ((uint32_t)g << 8)  | (uint32_t)b;

        SOPT_MEM32(dev + reg * 4u + 0x424u) = argb;

        uint32_t m0 = SOPT_MEM32(ps_def + 0xE4u);
        for (uint32_t i = 0; i < 8u; i++) {
            if (((m0 >> (i * 4u)) & 0xFu) == reg) {
                SOPT_PUSH32(g_esp, argb);
                SOPT_PUSH32(g_esp, i + 0xAu);
                SOPT_PUSH32(g_esp, 0x00166D01u);
                sub_0015C290();
            }
        }
        uint32_t m1 = SOPT_MEM32(ps_def + 0xE8u);
        for (uint32_t i = 0; i < 8u; i++) {
            if (((m1 >> (i * 4u)) & 0xFu) == reg) {
                SOPT_PUSH32(g_esp, argb);
                SOPT_PUSH32(g_esp, i + 0x12u);
                SOPT_PUSH32(g_esp, 0x00166D2Du);
                sub_0015C290();
            }
        }
        uint32_t m2 = SOPT_MEM32(ps_def + 0xECu);
        for (uint32_t i = 0; i < 2u; i++) {
            if (((m2 >> (i * 4u)) & 0xFu) == reg) {
                SOPT_PUSH32(g_esp, argb);
                SOPT_PUSH32(g_esp, i + 0x2Bu);
                SOPT_PUSH32(g_esp, 0x00166D5Bu);
                sub_0015C290();
            }
        }
        if (reg == 0u) {
            SOPT_PUSH32(g_esp, dev);
            SOPT_PUSH32(g_esp, 0x00166D76u);
            sub_0015BDB0();
            uint32_t pb = g_eax;
            const uint32_t *u = (const uint32_t*)SOPT_PTR(data_va);
            SOPT_MEM32(pb)       = 0xC181Cu;
            SOPT_MEM32(pb + 4u)  = u[0];
            SOPT_MEM32(pb + 8u)  = u[1];
            SOPT_MEM32(pb + 12u) = u[2];
            SOPT_MEM32(dev)      = pb + 16u;
        }
    }

    g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp; g_seh_ebp = sseh;
    g_esp += 16u;
}

/* =========================================================================
 * CLUSTER 4: Skeletal Animation Sampling & Blending (8 functions)
 * ========================================================================= */

/* sub_001067B0: ecx=keyframe_ptr, [esp+4]=out_quat; ret 4 */
static __forceinline void sopt_unpack_quat_f(uint32_t kf_va, float *out)
{
    const int16_t *s = (const int16_t*)SOPT_PTR(kf_va + 4u);
    const float scale = 6.103515625e-5f; /* 1.0f / 16384.0f */
    out[0] = (float)s[0] * scale;
    out[1] = (float)s[1] * scale;
    out[2] = (float)s[2] * scale;
    out[3] = (float)s[3] * scale;
}

static __forceinline void sopt_unpack_quat(uint32_t kf_va, uint32_t out_va)
{
    sopt_unpack_quat_f(kf_va, (float*)SOPT_PTR(out_va));
}

static __forceinline void shrek_opt_001067B0(void)
{
    uint32_t out_va = SOPT_MEM32(g_esp + 4u);
    sopt_unpack_quat(g_ecx, out_va);
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00106840: ecx=anim, [esp+4]=out_quat, [esp+8]=track, [esp+12]=t; returns out in eax; ret 12 */
static __forceinline void sopt_sample_quat_track_f(uint32_t anim_va, float *out, uint32_t track_va, float t)
{
    int32_t first = SOPT_SMEM32(track_va + 4u);
    int32_t count = SOPT_SMEM32(track_va + 8u);
    if (count == 1) {
        sopt_unpack_quat_f(anim_va + (uint32_t)((first + 2) * 12), out);
        return;
    }
    int32_t lo = first;
    int32_t hi = first + count - 1;
    while (hi - lo > 1) {
        int32_t mid = (lo + hi) >> 1;
        float mt = SOPT_MEMF(anim_va + (uint32_t)((mid + 2) * 12));
        if (t < mt) hi = mid;
        else lo = mid;
    }
    uint32_t k0_va = anim_va + (uint32_t)((lo + 2) * 12);
    uint32_t k1_va = anim_va + (uint32_t)((hi + 2) * 12);
    float t0 = SOPT_MEMF(k0_va);
    if (t <= t0) {
        sopt_unpack_quat_f(k0_va, out);
        return;
    }
    float t1 = SOPT_MEMF(k1_va);
    if (t >= t1) {
        sopt_unpack_quat_f(k1_va, out);
        return;
    }
    float u = (t - t0) / (t1 - t0);
    const int16_t *s0 = (const int16_t*)SOPT_PTR(k0_va + 4u);
    const int16_t *s1 = (const int16_t*)SOPT_PTR(k1_va + 4u);
    const float scale = 6.103515625e-5f;
    float x0 = (float)s0[0] * scale, y0 = (float)s0[1] * scale, z0 = (float)s0[2] * scale, w0 = (float)s0[3] * scale;
    float x1 = (float)s1[0] * scale, y1 = (float)s1[1] * scale, z1 = (float)s1[2] * scale, w1 = (float)s1[3] * scale;
    float dot = x0 * x1 + y0 * y1 + z0 * z1 + w0 * w1;
    float c0, c1;
    if (dot + 1.0f <= 1e-6f) {
        c0 = 1.0f - u;
        c1 = -u;
    } else if (1.0f - dot <= 5e-4f) {
        c0 = 1.0f - u;
        c1 = u;
    } else {
        float omega = acosf(dot);
        float inv_sin = 1.0f / sinf(omega);
        c0 = sinf((1.0f - u) * omega) * inv_sin;
        c1 = sinf(u * omega) * inv_sin;
    }
    out[0] = c0 * x0 + c1 * x1;
    out[1] = c0 * y0 + c1 * y1;
    out[2] = c0 * z0 + c1 * z1;
    out[3] = c0 * w0 + c1 * w1;
}

static __forceinline void sopt_sample_quat_track(uint32_t anim_va, uint32_t out_va, uint32_t track_va, float t)
{
    sopt_sample_quat_track_f(anim_va, (float*)SOPT_PTR(out_va), track_va, t);
}

static __forceinline void shrek_opt_00106840(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    uint32_t track_va = SOPT_MEM32(g_esp + 8u);
    float t           = SOPT_MEMF(g_esp + 12u);
    sopt_sample_quat_track(g_ecx, out_va, track_va, t);
    g_eax = out_va;
    g_esp += 16u;
}

/* sub_00106960: ecx=anim, [esp+4]=out_vec3, [esp+8]=track, [esp+12]=t; returns out in eax; ret 12 */
static __forceinline void sopt_sample_pos_track_f(uint32_t anim_va, float *out, uint32_t track_va, float t)
{
    int32_t first = SOPT_SMEM32(track_va + 0x0Cu);
    int32_t count = SOPT_SMEM32(track_va + 0x10u);
    uint32_t base = anim_va + (uint32_t)((SOPT_SMEM32(anim_va + 0x10u) + 2) * 12);
    if (count == 1) {
        const float *k = (const float*)SOPT_PTR(base + (uint32_t)(first * 16) + 4u);
        out[0] = k[0]; out[1] = k[1]; out[2] = k[2];
        return;
    }
    int32_t lo = first;
    int32_t hi = first + count - 1;
    while (hi - lo > 1) {
        int32_t mid = (lo + hi) >> 1;
        float mt = SOPT_MEMF(base + (uint32_t)(mid * 16));
        if (t < mt) hi = mid;
        else lo = mid;
    }
    uint32_t k0_va = base + (uint32_t)(lo * 16);
    uint32_t k1_va = base + (uint32_t)(hi * 16);
    float t0 = SOPT_MEMF(k0_va);
    if (t <= t0) {
        const float *k0 = (const float*)SOPT_PTR(k0_va + 4u);
        out[0] = k0[0]; out[1] = k0[1]; out[2] = k0[2];
        return;
    }
    float t1 = SOPT_MEMF(k1_va);
    if (t >= t1) {
        const float *k1 = (const float*)SOPT_PTR(k1_va + 4u);
        out[0] = k1[0]; out[1] = k1[1]; out[2] = k1[2];
        return;
    }
    float u = (t - t0) / (t1 - t0);
    const float *k0 = (const float*)SOPT_PTR(k0_va + 4u);
    const float *k1 = (const float*)SOPT_PTR(k1_va + 4u);
    out[0] = k0[0] + (k1[0] - k0[0]) * u;
    out[1] = k0[1] + (k1[1] - k0[1]) * u;
    out[2] = k0[2] + (k1[2] - k0[2]) * u;
}

static __forceinline void sopt_sample_pos_track(uint32_t anim_va, uint32_t out_va, uint32_t track_va, float t)
{
    sopt_sample_pos_track_f(anim_va, (float*)SOPT_PTR(out_va), track_va, t);
}

static __forceinline void shrek_opt_00106960(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    uint32_t track_va = SOPT_MEM32(g_esp + 8u);
    float t           = SOPT_MEMF(g_esp + 12u);
    sopt_sample_pos_track(g_ecx, out_va, track_va, t);
    g_eax = out_va;
    g_esp += 16u;
}

/* sub_00106AC0: ecx=anim, [esp+4]=out_pose(7 floats), [esp+8]=bone_idx, [esp+12]=t; ret 12 */
static __forceinline void shrek_opt_00106AC0(void)
{
    uint32_t anim_va  = g_ecx;
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 8u);
    float t           = SOPT_MEMF(g_esp + 12u);
    uint32_t track_va = anim_va + (SOPT_MEM32(anim_va + 0x14u) << 4)
                      + (uint32_t)((SOPT_SMEM32(anim_va + 0x10u) + 2) * 12)
                      + bone_idx * 20u;
    sopt_sample_quat_track(anim_va, out_va, track_va, t);
    sopt_sample_pos_track(anim_va, out_va + 16u, track_va, t);
    g_esp += 16u;
}

/* sub_00106D70: ecx=out_pose(7 floats), [esp+4]=w, [esp+8]=in_pose(7 floats); ret 8 */
static __forceinline void shrek_opt_00106D70(void)
{
    float *out = (float*)SOPT_PTR(g_ecx);
    float w    = SOPT_MEMF(g_esp + 4u);
    const float *in = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 8u));
    out[0] += w * in[0];
    out[1] += w * in[1];
    out[2] += w * in[2];
    out[3] += w * in[3];
    out[4] += w * in[4];
    out[5] += w * in[5];
    out[6] += w * in[6];
    g_esp += 12u;
}

/* sub_00106E00: ecx=in_pose(8 floats), [esp+4]=out_pose(7 floats), [esp+8]=total_w; ret 8 */
static __forceinline void shrek_opt_00106E00(void)
{
    const float *in = (const float*)SOPT_PTR(g_ecx);
    float *out = (float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float total_w = SOPT_MEMF(g_esp + 8u);
    float q0 = in[0], q1 = in[1], q2 = in[2], q3 = in[3];
    float inv_q = 1.0f / sqrtf(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3);
    float inv_w = 1.0f / total_w;
    out[0] = q0 * inv_q;
    out[1] = q1 * inv_q;
    out[2] = q2 * inv_q;
    out[3] = q3 * inv_q;
    out[4] = in[4] * inv_w;
    out[5] = in[5] * inv_w;
    out[6] = in[6] * inv_w;
    g_esp += 12u;
}

/* sub_00106FC0: ecx=channel, [esp+4]=out_pose(8 floats), [esp+8]=weight, [esp+12]=bone_idx; ret 12 */
static __forceinline void sopt_anim_eval_channel_f(uint32_t chan_va, float *out, float weight, uint32_t bone_idx)
{
    uint32_t anim_va  = SOPT_MEM32(chan_va + 0x0Cu);
    uint32_t track_va = anim_va + (SOPT_MEM32(anim_va + 0x14u) << 4)
                      + (uint32_t)((SOPT_SMEM32(anim_va + 0x10u) + 2) * 12)
                      + bone_idx * 20u;
    uint32_t mask = SOPT_MEM32(anim_va) & SOPT_MEM32(track_va);
    float w = (mask != 0) ? weight : 0.0f;
    if (w > 0.0f) {
        float t = SOPT_MEMF(chan_va + 4u);
        float q[4], p[3];
        sopt_sample_quat_track_f(anim_va, q, track_va, t);
        sopt_sample_pos_track_f(anim_va, p, track_va, t);
        out[0] += w * q[0];
        out[1] += w * q[1];
        out[2] += w * q[2];
        out[3] += w * q[3];
        out[4] += w * p[0];
        out[5] += w * p[1];
        out[6] += w * p[2];
        out[7] += w;
    }
}

static __forceinline void shrek_opt_00106FC0(void)
{
    uint32_t chan_va  = g_ecx;
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    float weight      = SOPT_MEMF(g_esp + 8u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 12u);
    sopt_anim_eval_channel_f(chan_va, (float*)SOPT_PTR(out_va), weight, bone_idx);
    g_esp += 16u;
}

static void sopt_anim_eval_pose_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx);

static __forceinline void sopt_anim_eval_scaled_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx)
{
    float cw = weight * SOPT_MEMF(node_va + 8u);
    if (cw != 0.0f)
        sopt_anim_eval_pose_f(SOPT_MEM32(node_va + 4u), out, cw, bone_idx);
}

static __forceinline void sopt_anim_eval_lerp_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx)
{
    if (weight == 0.0f)
        return;
    float alpha = SOPT_MEMF(node_va + 4u);
    float w0 = (1.0f - alpha) * weight;
    float w1 = weight * alpha;
    if (w0 != 0.0f)
        sopt_anim_eval_pose_f(SOPT_MEM32(node_va + 8u), out, w0, bone_idx);
    if (w1 != 0.0f)
        sopt_anim_eval_pose_f(SOPT_MEM32(node_va + 12u), out, w1, bone_idx);
}

static __forceinline void sopt_anim_eval_list_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx)
{
    if (weight == 0.0f)
        return;
    int32_t n = SOPT_SMEM32(node_va + 4u);
    uint32_t arr = SOPT_MEM32(node_va + 8u);
    for (int32_t i = 0; i < n; i++) {
        uint32_t child = SOPT_MEM32(arr + (uint32_t)i * 8u);
        float cw = weight * SOPT_MEMF(arr + (uint32_t)i * 8u + 4u);
        if (cw != 0.0f)
            sopt_anim_eval_pose_f(child, out, cw, bone_idx);
    }
}

static __forceinline void sopt_anim_eval_layer2_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx)
{
    if (weight == 0.0f)
        return;
    float prev_w = out[7];
    float w0 = (1.0f - SOPT_MEMF(node_va + 4u)) * weight;
    if (w0 != 0.0f)
        sopt_anim_eval_pose_f(SOPT_MEM32(node_va + 8u), out, w0, bone_idx);
    float w1 = weight - (out[7] - prev_w);
    if (w1 != 0.0f)
        sopt_anim_eval_pose_f(SOPT_MEM32(node_va + 12u), out, w1, bone_idx);
}

static __forceinline void sopt_anim_eval_layer_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx)
{
    if (weight == 0.0f)
        return;
    int32_t n = SOPT_SMEM32(node_va + 4u);
    uint32_t arr = SOPT_MEM32(node_va + 8u);
    float rem = weight;
    float eps = SOPT_MEMF(0x1BB410u);
    for (int32_t i = 0; i < n; i++) {
        float prev_w = out[7];
        uint32_t child = SOPT_MEM32(arr + (uint32_t)i * 8u);
        float cw = rem * SOPT_MEMF(arr + (uint32_t)i * 8u + 4u);
        if (cw != 0.0f)
            sopt_anim_eval_pose_f(child, out, cw, bone_idx);
        rem -= (out[7] - prev_w);
        if (rem <= eps)
            break;
    }
}

static void sopt_anim_eval_pose_f(uint32_t node_va, float out[8], float weight, uint32_t bone_idx)
{
    uint32_t vtbl = SOPT_MEM32(node_va);
    uint32_t fn_va = SOPT_MEM32(vtbl + 8u);
    switch (fn_va) {
    case 0x000C7A00u:
        return;
    case 0x00106FC0u:
        sopt_anim_eval_channel_f(node_va, out, weight, bone_idx);
        return;
    case 0x001070B0u:
        sopt_anim_eval_scaled_f(node_va, out, weight, bone_idx);
        return;
    case 0x001071E0u:
        sopt_anim_eval_lerp_f(node_va, out, weight, bone_idx);
        return;
    case 0x001073B0u:
        sopt_anim_eval_list_f(node_va, out, weight, bone_idx);
        return;
    case 0x00107530u:
        sopt_anim_eval_layer2_f(node_va, out, weight, bone_idx);
        return;
    case 0x001076C0u:
        sopt_anim_eval_layer_f(node_va, out, weight, bone_idx);
        return;
    default: {
        recomp_func_t fn = recomp_lookup(fn_va);
        if (fn) {
            uint32_t wbits = 0;
            uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp, sseh = g_seh_ebp;
            uint32_t orig_esp = g_esp;
            uint32_t tmp_va = (orig_esp - 48u) & ~15u;
            memcpy(SOPT_PTR(tmp_va), out, 32u);
            g_esp = tmp_va;
            memcpy(&wbits, &weight, sizeof(wbits));
            SOPT_PUSH32(g_esp, bone_idx);
            SOPT_PUSH32(g_esp, wbits);
            SOPT_PUSH32(g_esp, tmp_va);
            SOPT_PUSH32(g_esp, 0x001073FCu);
            g_ecx = node_va;
            fn();
            memcpy(out, SOPT_PTR(tmp_va), 32u);
            g_esp = orig_esp;
            g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp; g_seh_ebp = sseh;
        }
        return;
    }
    }
}

static __forceinline void shrek_opt_001070B0(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    float weight      = SOPT_MEMF(g_esp + 8u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 12u);
    sopt_anim_eval_scaled_f(g_ecx, (float*)SOPT_PTR(out_va), weight, bone_idx);
    g_esp += 16u;
}

static __forceinline void shrek_opt_001071E0(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    float weight      = SOPT_MEMF(g_esp + 8u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 12u);
    sopt_anim_eval_lerp_f(g_ecx, (float*)SOPT_PTR(out_va), weight, bone_idx);
    g_esp += 16u;
}

static __forceinline void shrek_opt_001073B0(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    float weight      = SOPT_MEMF(g_esp + 8u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 12u);
    sopt_anim_eval_list_f(g_ecx, (float*)SOPT_PTR(out_va), weight, bone_idx);
    g_esp += 16u;
}

static __forceinline void shrek_opt_00107530(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    float weight      = SOPT_MEMF(g_esp + 8u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 12u);
    sopt_anim_eval_layer2_f(g_ecx, (float*)SOPT_PTR(out_va), weight, bone_idx);
    g_esp += 16u;
}

static __forceinline void shrek_opt_001076C0(void)
{
    uint32_t out_va   = SOPT_MEM32(g_esp + 4u);
    float weight      = SOPT_MEMF(g_esp + 8u);
    uint32_t bone_idx = SOPT_MEM32(g_esp + 12u);
    sopt_anim_eval_layer_f(g_ecx, (float*)SOPT_PTR(out_va), weight, bone_idx);
    g_esp += 16u;
}

enum {
    SOPT_OP_CHAN = 0,
    SOPT_OP_L2_BEGIN,
    SOPT_OP_L2_MID,
    SOPT_OP_LN_BEGIN,
    SOPT_OP_LN_CHILD,
    SOPT_OP_LN_AFTER,
    SOPT_OP_POP
};

typedef struct SoptAnimOp {
    uint8_t  kind;
    uint8_t  skip_pc;
    uint8_t  end_pc;
    uint8_t  pad;
    float    val;        /* weight_mul or child_scale */
    float    alpha;      /* lerp alpha or t */
    uint32_t anim_va;
    uint32_t anim_mask;
    uint32_t pos_base;
    uint32_t tracks_base;
} SoptAnimOp;

typedef struct SoptAnimCompile {
    SoptAnimOp ops[128];
    int n_ops;
} SoptAnimCompile;

static int sopt_anim_compile(SoptAnimCompile *ctx, uint32_t node_va, float scale, int depth)
{
    if (ctx->n_ops >= 120 || depth >= 14)
        return 0;
    uint32_t fn_va = SOPT_MEM32(SOPT_MEM32(node_va) + 8u);
    switch (fn_va) {
    case 0x000C7A00u:
        return 1;
    case 0x001070B0u: {
        float s = scale * SOPT_MEMF(node_va + 8u);
        if (s == 0.0f) return 1;
        return sopt_anim_compile(ctx, SOPT_MEM32(node_va + 4u), s, depth + 1);
    }
    case 0x001071E0u: {
        float alpha = SOPT_MEMF(node_va + 4u);
        float s0 = (1.0f - alpha) * scale;
        float s1 = alpha * scale;
        if (s0 != 0.0f && !sopt_anim_compile(ctx, SOPT_MEM32(node_va + 8u), s0, depth + 1))
            return 0;
        if (s1 != 0.0f && !sopt_anim_compile(ctx, SOPT_MEM32(node_va + 12u), s1, depth + 1))
            return 0;
        return 1;
    }
    case 0x001073B0u: {
        int32_t n = SOPT_SMEM32(node_va + 4u);
        uint32_t arr = SOPT_MEM32(node_va + 8u);
        for (int32_t i = 0; i < n; i++) {
            float s = scale * SOPT_MEMF(arr + (uint32_t)i * 8u + 4u);
            if (s != 0.0f && !sopt_anim_compile(ctx, SOPT_MEM32(arr + (uint32_t)i * 8u), s, depth + 1))
                return 0;
        }
        return 1;
    }
    case 0x00106FC0u: {
        uint32_t anim_va = SOPT_MEM32(node_va + 0x0Cu);
        uint32_t pos_base = anim_va + (uint32_t)((SOPT_SMEM32(anim_va + 0x10u) + 2) * 12);
        SoptAnimOp *op = &ctx->ops[ctx->n_ops++];
        op->kind        = SOPT_OP_CHAN;
        op->val         = scale;
        op->alpha       = SOPT_MEMF(node_va + 4u);
        op->anim_va     = anim_va;
        op->anim_mask   = SOPT_MEM32(anim_va);
        op->pos_base    = pos_base;
        op->tracks_base = pos_base + (SOPT_MEM32(anim_va + 0x14u) << 4);
        return 1;
    }
    case 0x00107530u: {
        float alpha = SOPT_MEMF(node_va + 4u);
        if (alpha == 1.0f)
            return sopt_anim_compile(ctx, SOPT_MEM32(node_va + 12u), scale, depth + 1);
        int begin_idx = ctx->n_ops++;
        ctx->ops[begin_idx].kind  = SOPT_OP_L2_BEGIN;
        ctx->ops[begin_idx].val   = scale;
        ctx->ops[begin_idx].alpha = alpha;
        if (!sopt_anim_compile(ctx, SOPT_MEM32(node_va + 8u), 1.0f, depth + 1))
            return 0;
        if (ctx->n_ops >= 124) return 0;
        int mid_idx = ctx->n_ops++;
        ctx->ops[mid_idx].kind = SOPT_OP_L2_MID;
        if (!sopt_anim_compile(ctx, SOPT_MEM32(node_va + 12u), 1.0f, depth + 1))
            return 0;
        if (ctx->n_ops >= 127) return 0;
        int pop_idx = ctx->n_ops++;
        ctx->ops[pop_idx].kind = SOPT_OP_POP;
        uint8_t after = (uint8_t)ctx->n_ops;
        ctx->ops[begin_idx].skip_pc = after;
        ctx->ops[mid_idx].end_pc    = after;
        return 1;
    }
    case 0x001076C0u: {
        int32_t n = SOPT_SMEM32(node_va + 4u);
        uint32_t arr = SOPT_MEM32(node_va + 8u);
        int begin_idx = ctx->n_ops++;
        int after_idxs[32];
        int n_after = 0;
        ctx->ops[begin_idx].kind = SOPT_OP_LN_BEGIN;
        ctx->ops[begin_idx].val  = scale;
        for (int32_t i = 0; i < n; i++) {
            float cw = SOPT_MEMF(arr + (uint32_t)i * 8u + 4u);
            if (cw == 0.0f) continue;
            if (ctx->n_ops >= 122 || n_after >= 32) return 0;
            int ch_idx = ctx->n_ops++;
            ctx->ops[ch_idx].kind = SOPT_OP_LN_CHILD;
            ctx->ops[ch_idx].val  = cw;
            if (!sopt_anim_compile(ctx, SOPT_MEM32(arr + (uint32_t)i * 8u), 1.0f, depth + 1))
                return 0;
            if (ctx->n_ops >= 125) return 0;
            after_idxs[n_after++] = ctx->n_ops++;
            ctx->ops[after_idxs[n_after - 1]].kind = SOPT_OP_LN_AFTER;
        }
        if (ctx->n_ops >= 127) return 0;
        int pop_idx = ctx->n_ops++;
        ctx->ops[pop_idx].kind = SOPT_OP_POP;
        uint8_t after = (uint8_t)ctx->n_ops;
        ctx->ops[begin_idx].end_pc = after;
        for (int k = 0; k < n_after; k++)
            ctx->ops[after_idxs[k]].end_pc = after;
        return 1;
    }
    default:
        return 0;
    }
}

static __forceinline void sopt_anim_exec(const SoptAnimCompile *ctx, float acc[8], uint32_t bone_idx, float eps)
{
    struct { float saved_w, val, prev_w; } st[16];
    int sp = 0;
    float cur_w = 1.0f;
    uint32_t bone_off = bone_idx * 20u;
    int pc = 0;

    while (pc < ctx->n_ops) {
        const SoptAnimOp *op = &ctx->ops[pc++];
        switch (op->kind) {
        case SOPT_OP_CHAN: {
            uint32_t track_va = op->tracks_base + bone_off;
            if ((op->anim_mask & SOPT_MEM32(track_va)) != 0u) {
                float w = cur_w * op->val;
                if (w > 0.0f) {
                    float q[4], p[3];
                    sopt_sample_quat_track_f(op->anim_va, q, track_va, op->alpha);
                    sopt_sample_pos_track_f(op->anim_va, p, track_va, op->alpha);
                    acc[0] += w * q[0];
                    acc[1] += w * q[1];
                    acc[2] += w * q[2];
                    acc[3] += w * q[3];
                    acc[4] += w * p[0];
                    acc[5] += w * p[1];
                    acc[6] += w * p[2];
                    acc[7] += w;
                }
            }
            break;
        }
        case SOPT_OP_L2_BEGIN: {
            float lw = cur_w * op->val;
            if (lw == 0.0f) {
                pc = op->skip_pc;
            } else {
                st[sp].saved_w = cur_w;
                st[sp].val     = lw;
                st[sp].prev_w  = acc[7];
                sp++;
                cur_w = (1.0f - op->alpha) * lw;
            }
            break;
        }
        case SOPT_OP_L2_MID: {
            float w1 = st[sp - 1].val - (acc[7] - st[sp - 1].prev_w);
            if (w1 == 0.0f) {
                cur_w = st[--sp].saved_w;
                pc = op->end_pc;
            } else {
                cur_w = w1;
            }
            break;
        }
        case SOPT_OP_LN_BEGIN: {
            float rem = cur_w * op->val;
            if (rem == 0.0f) {
                pc = op->end_pc;
            } else {
                st[sp].saved_w = cur_w;
                st[sp].val     = rem;
                st[sp].prev_w  = 0.0f;
                sp++;
            }
            break;
        }
        case SOPT_OP_LN_CHILD:
            st[sp - 1].prev_w = acc[7];
            cur_w = st[sp - 1].val * op->val;
            break;
        case SOPT_OP_LN_AFTER:
            st[sp - 1].val -= (acc[7] - st[sp - 1].prev_w);
            if (st[sp - 1].val <= eps) {
                cur_w = st[--sp].saved_w;
                pc = op->end_pc;
            }
            break;
        case SOPT_OP_POP:
            cur_w = st[--sp].saved_w;
            break;
        }
    }
}

/* sub_00107AD0: ecx=this_va, [esp+4]=out_poses_va, [esp+8]=n_bones; ret 8 */
static __forceinline void shrek_opt_00107AD0(void)
{
    uint32_t this_va      = g_ecx;
    uint32_t out_poses_va = SOPT_MEM32(g_esp + 4u);
    int32_t  n_bones      = SOPT_SMEM32(g_esp + 8u);

    uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp, sseh = g_seh_ebp;
    g_ebp = g_seh_ebp;

    recomp_func_t get_ctrl = recomp_lookup(SOPT_MEM32(SOPT_MEM32(this_va) + 0x0Cu));
    uint32_t ctrl_va = 0u;
    if (get_ctrl) {
        SOPT_PUSH32(g_esp, 0x00107ADCu);
        g_ecx = this_va;
        get_ctrl();
        ctrl_va = g_eax;
    }

    uint32_t saved_cur = SOPT_MEM32(0x32C4D0u + 4u);
    recomp_func_t get_root = recomp_lookup(SOPT_MEM32(SOPT_MEM32(ctrl_va) + 0x14u));
    uint32_t root_va = 0u;
    if (get_root) {
        SOPT_PUSH32(g_esp, 0x00107AF7u);
        g_ecx = ctrl_va;
        get_root();
        root_va = g_eax;
    }

    if (n_bones > 1 && root_va != 0u) {
        SoptAnimCompile compiled;
        compiled.n_ops = 0;
        int ok = sopt_anim_compile(&compiled, root_va, 1.0f, 0);
        const float *def_pose = (const float*)SOPT_PTR(0x32CED8u);
        float d0 = def_pose[0], d1 = def_pose[1], d2 = def_pose[2], d3 = def_pose[3];
        float d4 = def_pose[4], d5 = def_pose[5], d6 = def_pose[6];
        float eps = SOPT_MEMF(0x1BB410u);

        for (int32_t bone = 1; bone < n_bones; bone++) {
            float acc[8] = { d0, d1, d2, d3, d4, d5, d6, 0.0f };
            if (ok)
                sopt_anim_exec(&compiled, acc, (uint32_t)bone, eps);
            else
                sopt_anim_eval_pose_f(root_va, acc, 1.0f, (uint32_t)bone);

            float *dst = (float*)SOPT_PTR(out_poses_va + (uint32_t)bone * 28u);
            float q0 = acc[0], q1 = acc[1], q2 = acc[2], q3 = acc[3];
            float inv_q = 1.0f / sqrtf(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3);
            float inv_w = 1.0f / acc[7];
            dst[0] = q0 * inv_q;
            dst[1] = q1 * inv_q;
            dst[2] = q2 * inv_q;
            dst[3] = q3 * inv_q;
            dst[4] = acc[4] * inv_w;
            dst[5] = acc[5] * inv_w;
            dst[6] = acc[6] * inv_w;
        }
    }

    SOPT_MEM32(0x32C4D0u + 4u) = saved_cur;
    g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp; g_seh_ebp = sseh;
    g_esp += 12u;
}

/* sub_00104030: fast singleton getter; ret */
static __forceinline void shrek_opt_00104030(void)
{
    if ((SOPT_MEM8(0x22BDD4u) & 1u) != 0) {
        g_eax = 0x22BDC4u;
        g_esp += 4u;
        return;
    }
    sub_000F8D40();
}

/* =========================================================================
 * CLUSTER 5: Physics 6x6 & 3x3 Matrix Ops (7 functions)
 * ========================================================================= */

/* sub_00029E30: ecx=out_6x6, edx=a_6x6, [esp+4]=b_6x6; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00029E30(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float tmp[36];
    for (int r = 0; r < 6; r++) {
        for (int c = 0; c < 6; c++) {
            float sum = 0.0f;
            for (int k = 0; k < 6; k++) sum += a[r * 6 + k] * b[k * 6 + c];
            tmp[r * 6 + c] = sum;
        }
    }
    memcpy(out, tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00029BA0: ecx=out_v6, edx=m_6x6, [esp+4]=v6; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00029BA0(void)
{
    uint32_t out_va = g_ecx;
    const float *m = (const float*)SOPT_PTR(g_edx);
    const float *v = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float tmp[6];
    for (int r = 0; r < 6; r++) {
        float sum = 0.0f;
        for (int c = 0; c < 6; c++) sum += m[r * 6 + c] * v[c];
        tmp[r] = sum;
    }
    memcpy(out, tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00029ED0: ecx=out_v6, edx=m_6x6, [esp+4]=v6; m^T * v; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00029ED0(void)
{
    uint32_t out_va = g_ecx;
    const float *m = (const float*)SOPT_PTR(g_edx);
    const float *v = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float tmp[6];
    for (int c = 0; c < 6; c++) {
        float sum = 0.0f;
        for (int r = 0; r < 6; r++) sum += m[r * 6 + c] * v[r];
        tmp[c] = sum;
    }
    memcpy(out, tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00029A70: ecx=out_6x6, edx=a_6x6, [esp+4]=b_6x6; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00029A70(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    for (int i = 0; i < 36; i++) out[i] = a[i] + b[i];
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00029B10: ecx=out_6x6, edx=a_6x6, [esp+4]=scale; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00029B10(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    float s = SOPT_MEMF(g_esp + 4u);
    float *out = (float*)SOPT_PTR(out_va);
    for (int i = 0; i < 36; i++) out[i] = a[i] * s;
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00031D40: ecx=out_3x3, edx=a_3x3, [esp+4]=b_3x3; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00031D40(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float *out = (float*)SOPT_PTR(out_va);
    float tmp[9];
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            tmp[r * 3 + c] = a[r * 3 + 0] * b[0 + c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
        }
    }
    memcpy(out, tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_000322A0: ecx=submat_desc{data_ptr, row_off, col_off}, [esp+4]=src_3x3; ret 4 */
static __forceinline void shrek_opt_000322A0(void)
{
    float *dst = (float*)SOPT_PTR(SOPT_MEM32(g_ecx + 0u));
    uint32_t row_off = SOPT_MEM32(g_ecx + 4u);
    uint32_t col_off = SOPT_MEM32(g_ecx + 8u);
    const float *src = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    for (uint32_t r = 0; r < 3u; r++) {
        uint32_t base = (row_off + r) * 6u + col_off;
        dst[base + 0u] += src[r * 3u + 0u];
        dst[base + 1u] += src[r * 3u + 1u];
        dst[base + 2u] += src[r * 3u + 2u];
    }
    g_esp += 8u;
}

/* =========================================================================
 * CLUSTER 6: Sutherland-Hodgman Polygon Clipper (1 function)
 * ========================================================================= */

/* sub_000EA250: ecx=out_verts, edx=in_verts, [esp+4]=stride_floats,
   [esp+8]=plane_vec4, [esp+12]=num_verts; returns out_count in eax; ret 12 */
static __forceinline void shrek_opt_000EA250(void)
{
    uint32_t out_va = g_ecx;
    uint32_t in_va  = g_edx;
    int32_t stride_floats = SOPT_SMEM32(g_esp + 4u);
    const float *pl = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 8u));
    int32_t n_verts = SOPT_SMEM32(g_esp + 12u);

    if (n_verts <= 0) {
        g_eax = 0u;
        g_esp += 16u;
        return;
    }

    float pl0 = pl[0], pl1 = pl[1], pl2 = pl[2], pl3 = pl[3];
    uint32_t stride_bytes = (uint32_t)stride_floats * 4u;
    const float *prev = (const float*)SOPT_PTR(in_va + (uint32_t)(n_verts - 1) * stride_bytes);
    float prev_d = prev[0] * pl0 + prev[1] * pl1 + prev[2] * pl2 + pl3;

    uint32_t out_count = 0;
    const float *curr = (const float*)SOPT_PTR(in_va);
    float *out = (float*)SOPT_PTR(out_va);

    for (int32_t i = 0; i < n_verts; i++) {
        float curr_d = curr[0] * pl0 + curr[1] * pl1 + curr[2] * pl2 + pl3;
        if (prev_d >= 0.0f) {
            memcpy(out, prev, stride_bytes);
            out += stride_floats;
            out_count++;
        }
        union { float f; int32_t i; } u_prev, u_curr;
        u_prev.f = prev_d;
        u_curr.f = curr_d;
        if ((u_prev.i ^ u_curr.i) < 0) {
            if (stride_floats > 0) {
                float t = prev_d / (prev_d - curr_d);
                for (int32_t k = 0; k < stride_floats; k++) {
                    out[k] = prev[k] + (curr[k] - prev[k]) * t;
                }
                out += stride_floats;
            }
            out_count++;
        }
        prev = curr;
        prev_d = curr_d;
        curr += stride_floats;
    }

    g_eax = out_count;
    g_esp += 16u;
}

/* =========================================================================
 * CLUSTER 7: Physics Vector/Matrix Math & Particle Pipeline (6 functions)
 * ========================================================================= */

/* sub_00031D00: ecx=out_vec3, edx=in_vec3, [esp+4]=float s; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00031D00(void)
{
    uint32_t out_va = g_ecx;
    const float *in = (const float*)SOPT_PTR(g_edx);
    float s = SOPT_MEMF(g_esp + 4u);
    float x = in[0] * s, y = in[1] * s, z = in[2] * s;
    float *out = (float*)SOPT_PTR(out_va);
    out[0] = x; out[1] = y; out[2] = z;
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00031DC0: ecx=out_mat3, edx=in_mat3, [esp+4]=float s; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00031DC0(void)
{
    uint32_t out_va = g_ecx;
    const float *in = (const float*)SOPT_PTR(g_edx);
    float s = SOPT_MEMF(g_esp + 4u);
    float tmp[9];
    for (int i = 0; i < 9; i++)
        tmp[i] = in[i] * s;
    memcpy(SOPT_PTR(out_va), tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00031E20: ecx=out_mat3, edx=a_mat3, [esp+4]=b_mat3; returns out in eax; ret 4 */
static __forceinline void shrek_opt_00031E20(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float tmp[9];
    for (int i = 0; i < 9; i++)
        tmp[i] = a[i] + b[i];
    memcpy(SOPT_PTR(out_va), tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_00032330: ecx=out_mat3, edx=a_vec3, [esp+4]=b_vec3 (outer product); returns out in eax; ret 4 */
static __forceinline void shrek_opt_00032330(void)
{
    uint32_t out_va = g_ecx;
    const float *a = (const float*)SOPT_PTR(g_edx);
    const float *b = (const float*)SOPT_PTR(SOPT_MEM32(g_esp + 4u));
    float tmp[9];
    float a0 = a[0], a1 = a[1], a2 = a[2];
    float b0 = b[0], b1 = b[1], b2 = b[2];
    tmp[0] = a0 * b0; tmp[1] = a0 * b1; tmp[2] = a0 * b2;
    tmp[3] = a1 * b0; tmp[4] = a1 * b1; tmp[5] = a1 * b2;
    tmp[6] = a2 * b0; tmp[7] = a2 * b1; tmp[8] = a2 * b2;
    memcpy(SOPT_PTR(out_va), tmp, sizeof(tmp));
    g_eax = out_va;
    g_esp += 8u;
}

/* sub_000973B0: ecx=this_va, [esp+4]=float dt; ret 4 */
static __forceinline void shrek_opt_000973B0(void)
{
    uint32_t this_va = g_ecx;
    float dt = SOPT_MEMF(g_esp + 4u);
    uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp = g_ebp, sseh = g_seh_ebp;

    uint32_t vtbl = SOPT_MEM32(this_va);
    recomp_func_t get_count_fn = recomp_lookup(SOPT_MEM32(vtbl + 8u));
    if (!get_count_fn) {
        g_esp += 8u;
        return;
    }
    SOPT_PUSH32(g_esp, 0x000973BEu);
    g_ecx = this_va;
    get_count_fn();
    int32_t count = (int32_t)g_eax;

    int32_t idx = 0;
    float c_grav_bias  = SOPT_MEMF(0x1FAFE8u);
    float c_grav_scale = SOPT_MEMF(0x1FAFD8u);
    float c_life_thr   = SOPT_MEMF(0x1FAFDCu);
    float c_life_rate  = SOPT_MEMF(0x1FAFE4u);
    float c_life_mult  = SOPT_MEMF(0x1BBCA4u);
    float c_freq       = SOPT_MEMF(0x1FAFE0u);
    float c_zero       = SOPT_MEMF(0x1BB404u);

    while (idx < count) {
        float *vel = (float*)SOPT_PTR(SOPT_MEM32(this_va + 0x28u));
        float *pos = (float*)SOPT_PTR(SOPT_MEM32(this_va + 0x18u));
        float *f68 = (float*)SOPT_PTR(SOPT_MEM32(this_va + 0x68u));
        float *f48 = (float*)SOPT_PTR(SOPT_MEM32(this_va + 0x48u));
        float *f58 = (float*)SOPT_PTR(SOPT_MEM32(this_va + 0x58u));
        uint32_t i3 = (uint32_t)idx * 3u;

        f68[idx] += (vel[i3 + 1u] - c_grav_bias) * c_grav_scale * dt;
        pos[i3 + 0u] += dt * vel[i3 + 0u];
        pos[i3 + 1u] += dt * vel[i3 + 1u];
        pos[i3 + 2u] += dt * vel[i3 + 2u];

        float v48 = f48[idx];
        float step48 = c_life_rate * dt;
        if (!(v48 > c_life_thr))
            step48 *= c_life_mult;
        v48 += step48;
        f48[idx] = v48;

        float s = sinf(c_freq * v48);
        f58[idx] = s;
        if (s < c_zero) {
            SOPT_PUSH32(g_esp, (uint32_t)idx);
            SOPT_PUSH32(g_esp, 0x00097482u);
            g_ecx = this_va;
            sub_00048D20();
        } else {
            idx++;
        }

        uint32_t cur_vtbl = SOPT_MEM32(this_va);
        if (cur_vtbl != vtbl) {
            vtbl = cur_vtbl;
            get_count_fn = recomp_lookup(SOPT_MEM32(vtbl + 8u));
            if (!get_count_fn)
                break;
        }
        SOPT_PUSH32(g_esp, 0x0009748Fu);
        g_ecx = this_va;
        get_count_fn();
        count = (int32_t)g_eax;
    }

    g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp; g_seh_ebp = sseh;
    g_esp += 8u;
}

static __forceinline uint32_t sopt_call_this_0(uint32_t obj_va, uint32_t voff, uint32_t ret_va)
{
    uint32_t fn_va = SOPT_MEM32(SOPT_MEM32(obj_va) + voff);
    recomp_func_t fn = recomp_lookup(fn_va);
    if (!fn)
        return 0u;
    SOPT_PUSH32(g_esp, ret_va);
    g_ecx = obj_va;
    fn();
    return g_eax;
}

static __forceinline uint8_t sopt_clamp_u8_magic(float v, float c_255, double c_magic)
{
    double d = (double)(v * c_255) + c_magic;
    int32_t iv = 0;
    memcpy(&iv, &d, sizeof(iv));
    if (iv < 0) return 0u;
    if (iv > 255) return 255u;
    return (uint8_t)iv;
}

/* sub_000CFCE0: ecx=this_va; ret */
static __forceinline void shrek_opt_000CFCE0(void)
{
    uint32_t this_va = g_ecx;
    uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp_save = g_ebp, sseh = g_seh_ebp;
    uint32_t orig_esp = g_esp;

    uint32_t frame = (orig_esp - 128u) & ~15u;
    uint32_t proj_mat_va = frame;        /* 64 bytes, 16-byte aligned */
    uint32_t vb_info_va  = frame + 64u;  /* 16 bytes */
    uint32_t out_ptr_va  = frame + 80u;  /* 4 bytes */
    g_esp = frame;

    uint32_t psys = SOPT_MEM32(this_va - 4u);
    int32_t total_slots = (int32_t)sopt_call_this_0(psys, 4u, 0x000CFCF9u);
    uint32_t active_count = sopt_call_this_0(psys, 8u, 0x000CFD05u);
    if (active_count == 0u)
        goto done;

    uint32_t alive_va = sopt_call_this_0(psys, 0x10u, 0x000CFD19u);
    uint32_t pos_va   = sopt_call_this_0(psys, 0x14u, 0x000CFD25u);
    uint32_t rgb_va   = sopt_call_this_0(psys, 0x1Cu, 0x000CFD31u);
    uint32_t alpha_va = sopt_call_this_0(psys, 0x24u, 0x000CFD3Du);
    uint32_t size_va  = sopt_call_this_0(psys, 0x20u, 0x000CFD49u);
    uint32_t rot_va   = sopt_call_this_0(psys, 0x28u, 0x000CFD55u);

    uint32_t node_va = this_va - 152u;
    recomp_func_t node_fn = recomp_lookup(SOPT_MEM32(SOPT_MEM32(node_va) + 8u));
    uint32_t node_mat_va = 0u;
    if (node_fn) {
        SOPT_PUSH32(g_esp, 0u);
        SOPT_PUSH32(g_esp, 0x000CFD6Au);
        g_ecx = node_va;
        node_fn();
        node_mat_va = g_eax;
    }

    float cam_mat[12];
    {
        const float *a = (const float*)SOPT_PTR(SOPT_MEM32(0x211A34u) + 4u);
        const float *b = (const float*)SOPT_PTR(node_mat_va);
        for (int r = 0; r < 3; r++) {
            float a0 = a[r * 4 + 0], a1 = a[r * 4 + 1], a2 = a[r * 4 + 2], a3 = a[r * 4 + 3];
            cam_mat[r * 4 + 0] = a0 * b[0] + a1 * b[4] + a2 * b[8];
            cam_mat[r * 4 + 1] = a0 * b[1] + a1 * b[5] + a2 * b[9];
            cam_mat[r * 4 + 2] = a0 * b[2] + a1 * b[6] + a2 * b[10];
            cam_mat[r * 4 + 3] = a0 * b[3] + a1 * b[7] + a2 * b[11] + a3;
        }
    }

    uint32_t nverts = active_count * 4u;
    SOPT_PUSH32(g_esp, 0u);
    SOPT_PUSH32(g_esp, nverts);
    SOPT_PUSH32(g_esp, 0x000CFD98u);
    g_ecx = vb_info_va;
    g_edx = out_ptr_va;
    sub_000D02C0();
    if ((g_eax & 0xFFu) == 0u)
        goto done;

    if (total_slots > 0) {
        const uint8_t *alive  = (const uint8_t*)SOPT_PTR(alive_va);
        const float   *pos    = (const float*)SOPT_PTR(pos_va);
        const float   *rgb    = (const float*)SOPT_PTR(rgb_va);
        const float   *alphas = (const float*)SOPT_PTR(alpha_va);
        const float   *sizes  = (const float*)SOPT_PTR(size_va);
        const float   *rots   = (const float*)SOPT_PTR(rot_va);
        uint8_t *vb = SOPT_PTR(SOPT_MEM32(out_ptr_va));

        float scale_mul = SOPT_MEMF(this_va + 8u) * SOPT_MEMF(0x1BB408u);
        uint8_t use_rot = SOPT_MEM8(this_va + 0xCu);
        float c_rot = SOPT_MEMF(0x1C736Cu);
        float c_nrA = SOPT_MEMF(0x1C7374u);
        float c_nrB = SOPT_MEMF(0x1C7370u);
        float c_255 = SOPT_MEMF(0x1C7124u);
        double c_magic = *(const double*)SOPT_PTR(0x1FDD78u);

        float m00 = cam_mat[0], m01 = cam_mat[1], m02 = cam_mat[2],  m03 = cam_mat[3];
        float m10 = cam_mat[4], m11 = cam_mat[5], m12 = cam_mat[6],  m13 = cam_mat[7];
        float m20 = cam_mat[8], m21 = cam_mat[9], m22 = cam_mat[10], m23 = cam_mat[11];

        for (int32_t i = 0; i < total_slots; i++) {
            if (alive[i] == 0u)
                continue;
            const float *p = pos + (uint32_t)i * 3u;
            float px = p[0], py = p[1], pz = p[2];
            float cx = m00 * px + m01 * py + m02 * pz + m03;
            float cy = m10 * px + m11 * py + m12 * pz + m13;
            float cz = m20 * px + m21 * py + m22 * pz + m23;

            float sz = sizes[i] * scale_mul;
            float A, B;
            if (use_rot != 0u) {
                float ang = rots[i] - c_rot;
                A = cosf(ang) * sz;
                B = sinf(ang) * sz;
            } else {
                A = sz * c_nrA;
                B = sz * c_nrB;
            }

            uint8_t ca = sopt_clamp_u8_magic(alphas[i], c_255, c_magic);
            const float *c = rgb + (uint32_t)i * 3u;
            uint8_t cr = sopt_clamp_u8_magic(c[0], c_255, c_magic);
            uint8_t cg = sopt_clamp_u8_magic(c[1], c_255, c_magic);
            uint8_t cb = sopt_clamp_u8_magic(c[2], c_255, c_magic);
            uint32_t argb = ((uint32_t)ca << 24) | ((uint32_t)cr << 16) |
                            ((uint32_t)cg << 8)  | (uint32_t)cb;

            float x0 = cx - B, y0 = cy + A;
            float x1 = cx - A, y1 = cy - B;
            float x2 = cx + B, y2 = cy - A;
            float x3 = cx + A, y3 = cy + B;

            *(float*)(vb + 0)  = x0; *(float*)(vb + 4)  = y0; *(float*)(vb + 8)  = cz;
            *(uint32_t*)(vb + 12) = argb; vb[16] = 0xFFu; vb[17] = 0x00u;

            *(float*)(vb + 18) = x1; *(float*)(vb + 22) = y1; *(float*)(vb + 26) = cz;
            *(uint32_t*)(vb + 30) = argb; vb[34] = 0x00u; vb[35] = 0x00u;

            *(float*)(vb + 36) = x2; *(float*)(vb + 40) = y2; *(float*)(vb + 44) = cz;
            *(uint32_t*)(vb + 48) = argb; vb[52] = 0x00u; vb[53] = 0xFFu;

            *(float*)(vb + 54) = x3; *(float*)(vb + 58) = y3; *(float*)(vb + 62) = cz;
            *(uint32_t*)(vb + 66) = argb; vb[70] = 0xFFu; vb[71] = 0xFFu;

            vb += 72;
        }
    }

    SOPT_PUSH32(g_esp, 0x12u);
    SOPT_PUSH32(g_esp, 0x000D0061u);
    g_ecx = 0u;
    g_edx = vb_info_va;
    sub_000D0280();

    uint32_t blend_mode = sopt_call_this_0(psys, 0x38u, 0x000D0069u);

    uint32_t want_vs = SOPT_MEM32(0x211CB4u);
    if (want_vs != SOPT_MEM32(0x214D24u)) {
        SOPT_PUSH32(g_esp, want_vs);
        SOPT_PUSH32(g_esp, 0x000D0084u);
        sub_0015DC40();
        SOPT_MEM32(0x214D24u) = want_vs;
    }

    if (blend_mode == 2u) {
        uint32_t want_ps = SOPT_MEM32(0x211CB0u);
        if (want_ps != SOPT_MEM32(0x214D0Cu)) {
            SOPT_PUSH32(g_esp, want_ps);
            SOPT_PUSH32(g_esp, 0x000D00A9u);
            sub_00166980();
            SOPT_MEM32(0x214D0Cu) = want_ps;
        }
    }

    {
        const float *src_m = (const float*)SOPT_PTR(SOPT_MEM32(0x214D38u) + 0x1F0u);
        float *dst_m = (float*)SOPT_PTR(proj_mat_va);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                dst_m[r * 4 + c] = src_m[c * 4 + r];
        SOPT_PUSH32(g_esp, 4u);
        SOPT_PUSH32(g_esp, proj_mat_va);
        SOPT_PUSH32(g_esp, 0u);
        SOPT_PUSH32(g_esp, 0x000D0140u);
        sub_0015DD20();
    }

    g_ecx = 0u;
    g_edx = SOPT_MEM32(this_va + 4u);
    SOPT_PUSH32(g_esp, 0x000D014Au);
    sub_000D3020();

    g_ecx = 0x3Bu;
    g_edx = 1u;
    SOPT_PUSH32(g_esp, 0x000D0159u);
    sub_000C8DA0();

    if (blend_mode == 1u) {
        g_ecx = 0x3Eu; g_edx = 0x302u;
        SOPT_PUSH32(g_esp, 0x000D016Du);
        sub_000C8DA0();
        g_ecx = 0x3Fu; g_edx = 0x303u;
        SOPT_PUSH32(g_esp, 0x000D01B8u);
        sub_000C8DA0();
        g_ecx = 0u; g_edx = 4u;
        SOPT_PUSH32(g_esp, 4u);
        SOPT_PUSH32(g_esp, 0x000D01C5u);
        sub_000C8F90();
    } else if (blend_mode == 2u) {
        g_ecx = 0x3Eu; g_edx = 0x306u;
        SOPT_PUSH32(g_esp, 0x000D0188u);
        sub_000C8DA0();
        g_ecx = 0x3Fu; g_edx = 0u;
        SOPT_PUSH32(g_esp, 0x000D0194u);
        sub_000C8DA0();
    } else if (blend_mode == 0u) {
        g_ecx = 0x3Eu; g_edx = 0x302u;
        SOPT_PUSH32(g_esp, 0x000D01A9u);
        sub_000C8DA0();
        g_ecx = 0x3Fu; g_edx = 1u;
        SOPT_PUSH32(g_esp, 0x000D01B8u);
        sub_000C8DA0();
        g_ecx = 0u; g_edx = 4u;
        SOPT_PUSH32(g_esp, 4u);
        SOPT_PUSH32(g_esp, 0x000D01C5u);
        sub_000C8F90();
    }

    SOPT_PUSH32(g_esp, nverts);
    SOPT_PUSH32(g_esp, 0u);
    SOPT_PUSH32(g_esp, 8u);
    SOPT_PUSH32(g_esp, 0x000D01CFu);
    sub_001664C0();

    SOPT_PUSH32(g_esp, 0x000D01D4u);
    sub_000CAE10();

    if (blend_mode == 2u) {
        if (SOPT_MEM32(0x214D0Cu) != 0u) {
            SOPT_PUSH32(g_esp, 0u);
            SOPT_PUSH32(g_esp, 0x000D01E9u);
            sub_00166980();
            SOPT_MEM32(0x214D0Cu) = 0u;
        }
    } else {
        g_ecx = 0u; g_edx = 4u;
        SOPT_PUSH32(g_esp, 2u);
        SOPT_PUSH32(g_esp, 0x000D0213u);
        sub_000C8F90();
    }

    g_ecx = 0u; g_edx = 0u;
    SOPT_PUSH32(g_esp, 0u);
    SOPT_PUSH32(g_esp, 0x000D021Eu);
    sub_000D0280();

done:
    g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp_save; g_seh_ebp = sseh;
    g_esp = orig_esp + 4u;
}

/* =========================================================================
 * CLUSTER 6: Physics RB-Tree Lookup
 * ========================================================================= */

static __forceinline uint32_t sopt_rbtree_dec(uint32_t node)
{
    if (SOPT_MEM8(node + 0xA5u) != 0u)
        return SOPT_MEM32(node + 8u);
    uint32_t left = SOPT_MEM32(node);
    if (SOPT_MEM8(left + 0xA5u) == 0u) {
        uint32_t cur = left;
        for (;;) {
            uint32_t r = SOPT_MEM32(cur + 8u);
            if (SOPT_MEM8(r + 0xA5u) != 0u)
                return cur;
            cur = r;
        }
    }
    uint32_t cur = node;
    uint32_t par = SOPT_MEM32(node + 4u);
    while (SOPT_MEM8(par + 0xA5u) == 0u && cur == SOPT_MEM32(par)) {
        cur = par;
        par = SOPT_MEM32(par + 4u);
    }
    if (SOPT_MEM8(par + 0xA5u) == 0u)
        return par;
    return node;
}

/* sub_000298B0: ecx=iter_ptr; RB-tree predecessor; ret 0 */
static __forceinline void shrek_opt_000298B0(void)
{
    SOPT_MEM32(g_ecx) = sopt_rbtree_dec(SOPT_MEM32(g_ecx));
    g_esp += 4u;
}

/* sub_0002BD20: ecx=tree, [esp+4]=out_pair, [esp+8]=val_va; ret 8 */
static __forceinline void shrek_opt_0002BD20(void)
{
    uint32_t tree     = g_ecx;
    uint32_t out_pair = SOPT_MEM32(g_esp + 4u);
    uint32_t val_va   = SOPT_MEM32(g_esp + 8u);
    uint32_t head     = SOPT_MEM32(tree + 0x10u);
    uint32_t cur      = SOPT_MEM32(head + 4u);
    uint32_t y        = head;
    uint8_t  addleft  = 1u;

    if (SOPT_MEM8(cur + 0xA5u) == 0u) {
        int32_t k0 = SOPT_SMEM32(val_va);
        int32_t k1 = SOPT_SMEM32(val_va + 4u);
        do {
            y = cur;
            int32_t nk0 = SOPT_SMEM32(cur + 0x0Cu);
            if (nk0 > k0 || (nk0 == k0 && k1 < SOPT_SMEM32(cur + 0x10u))) {
                cur = SOPT_MEM32(cur);
                addleft = 1u;
            } else {
                cur = SOPT_MEM32(cur + 8u);
                addleft = 0u;
            }
        } while (SOPT_MEM8(cur + 0xA5u) == 0u);
    }

    uint32_t j = y;
    int need_insert = 0;
    if (addleft) {
        if (y == SOPT_MEM32(head)) {
            need_insert = 1;
        } else {
            j = sopt_rbtree_dec(y);
        }
    }
    if (!need_insert) {
        int32_t k0  = SOPT_SMEM32(val_va);
        int32_t jk0 = SOPT_SMEM32(j + 0x0Cu);
        if (k0 > jk0 || (k0 == jk0 && SOPT_SMEM32(j + 0x10u) < SOPT_SMEM32(val_va + 4u)))
            need_insert = 1;
    }

    if (need_insert) {
        uint32_t sb = g_ebx, ss = g_esi, sd = g_edi, sp_save = g_ebp, sseh = g_seh_ebp;
        uint32_t orig_esp = g_esp;
        g_esp -= 4u;
        uint32_t tmp_va = g_esp;
        SOPT_PUSH32(g_esp, val_va);
        SOPT_PUSH32(g_esp, y);
        SOPT_PUSH32(g_esp, (uint32_t)addleft);
        SOPT_PUSH32(g_esp, tmp_va);
        SOPT_PUSH32(g_esp, 0x0002BDDBu);
        g_ecx = tree;
        sub_0002B850();
        uint32_t node = SOPT_MEM32(g_eax);
        g_ebx = sb; g_esi = ss; g_edi = sd; g_ebp = sp_save; g_seh_ebp = sseh;
        g_esp = orig_esp;
        SOPT_MEM32(out_pair) = node;
        SOPT_MEM8(out_pair + 4u) = 1u;
    } else {
        SOPT_MEM32(out_pair) = j;
        SOPT_MEM8(out_pair + 4u) = 0u;
    }

    g_eax = out_pair;
    g_esp += 12u;
}

/* =========================================================================
 * CLUSTER 7: Bink Video YUV420 -> BGRX32 MMX Blitter (sub_001497E0)
 * =========================================================================
 * Original uses MMX scalar emulation in recomp_0037.c (2 scanlines per call,
 * 4 pixels per iteration sharing 2 U and 2 V samples). Fusing both rows in
 * native SSE2 computes the chroma lookup once per 4x2 block and stores 4
 * BGRX pixels per row in one 128-bit store while remaining bit-exact.
 * Calling convention: stdcall, [esp+4] = block_count (4px blocks); ret 4. */
static __forceinline void shrek_opt_001497E0(void)
{
    uint32_t count    = SOPT_MEM32(g_esp + 4u);
    uint32_t dst0_va  = SOPT_MEM32(0x33D8A8u);
    uint32_t dst1_va  = SOPT_MEM32(0x33D8ACu);
    uint32_t y0_va    = SOPT_MEM32(0x33D8B0u);
    uint32_t y1_va    = SOPT_MEM32(0x33D8B4u);
    uint32_t u_va     = SOPT_MEM32(0x33D8B8u);
    uint32_t v_va     = SOPT_MEM32(0x33D8BCu);
    uint32_t dst0_end = dst0_va + (count << 4);
    uint32_t dst1_end = dst1_va + (count << 4);
    uint32_t n        = (dst0_end > dst0_va) ? ((dst0_end - dst0_va + 15u) >> 4) : 1u;

    SOPT_MEM32(0x33D8A8u) = dst0_end;
    SOPT_MEM32(0x33D8ACu) = dst1_end;

    uint8_t * __restrict dst0        = (uint8_t*)SOPT_PTR(dst0_va);
    uint8_t * __restrict dst1        = (uint8_t*)SOPT_PTR(dst1_va);
    const uint8_t * __restrict y0    = (const uint8_t*)SOPT_PTR(y0_va);
    const uint8_t * __restrict y1    = (const uint8_t*)SOPT_PTR(y1_va);
    const uint8_t * __restrict u     = (const uint8_t*)SOPT_PTR(u_va);
    const uint8_t * __restrict v     = (const uint8_t*)SOPT_PTR(v_va);
    const uint32_t * __restrict t_b  = (const uint32_t*)SOPT_PTR(0x33E8F0u);
    const uint32_t * __restrict t_gu = (const uint32_t*)SOPT_PTR(0x33F0F0u);
    const uint32_t * __restrict t_gv = (const uint32_t*)SOPT_PTR(0x33ECF0u);
    const uint32_t * __restrict t_r  = (const uint32_t*)SOPT_PTR(0x33F4F0u);

#if SOPT_SSE2
    const __m128i zero  = _mm_setzero_si128();
    const __m128i c_sub = _mm_loadl_epi64((const __m128i*)SOPT_PTR(0x20F438u));
    const __m128i c_mul = _mm_loadl_epi64((const __m128i*)SOPT_PTR(0x20F440u));
    const __m128i c_sat = _mm_loadl_epi64((const __m128i*)SOPT_PTR(0x20F448u));

    for (uint32_t i = 0; i < n; i++) {
        uint8_t u0 = u[0], u1 = u[1];
        uint8_t v0 = v[0], v1 = v[1];
        u += 2;
        v += 2;

        __m128i cb = _mm_unpacklo_epi32(_mm_cvtsi32_si128((int)t_b[u0]),
                                        _mm_cvtsi32_si128((int)t_b[u1]));
        __m128i gu = _mm_unpacklo_epi32(_mm_cvtsi32_si128((int)t_gu[u0]),
                                        _mm_cvtsi32_si128((int)t_gu[u1]));
        __m128i gv = _mm_unpacklo_epi32(_mm_cvtsi32_si128((int)t_gv[v0]),
                                        _mm_cvtsi32_si128((int)t_gv[v1]));
        __m128i cg = _mm_add_epi16(gu, gv);
        __m128i cr = _mm_unpacklo_epi32(_mm_cvtsi32_si128((int)t_r[v0]),
                                        _mm_cvtsi32_si128((int)t_r[v1]));

        /* Row 0 (even scanline) */
        int32_t y0_raw;
        memcpy(&y0_raw, y0, 4);
        y0 += 4;
        __m128i y0v = _mm_unpacklo_epi8(_mm_cvtsi32_si128(y0_raw), zero);
        y0v = _mm_mulhi_epi16(_mm_slli_epi16(_mm_subs_epu16(y0v, c_sub), 2), c_mul);
        __m128i b0 = _mm_subs_epu16(_mm_adds_epi16(_mm_add_epi16(cb, y0v), c_sat), c_sat);
        __m128i g0 = _mm_subs_epu16(_mm_adds_epi16(_mm_add_epi16(cg, y0v), c_sat), c_sat);
        __m128i r0 = _mm_subs_epu16(_mm_adds_epi16(_mm_add_epi16(cr, y0v), c_sat), c_sat);
        __m128i p0 = _mm_or_si128(
            _mm_or_si128(_mm_unpacklo_epi16(b0, zero),
                         _mm_slli_epi32(_mm_unpacklo_epi16(g0, zero), 8)),
            _mm_slli_epi32(_mm_unpacklo_epi16(r0, zero), 16));
        _mm_storeu_si128((__m128i*)dst0, p0);
        dst0 += 16;

        /* Row 1 (odd scanline) */
        int32_t y1_raw;
        memcpy(&y1_raw, y1, 4);
        y1 += 4;
        __m128i y1v = _mm_unpacklo_epi8(_mm_cvtsi32_si128(y1_raw), zero);
        y1v = _mm_mulhi_epi16(_mm_slli_epi16(_mm_subs_epu16(y1v, c_sub), 2), c_mul);
        __m128i b1 = _mm_subs_epu16(_mm_adds_epi16(_mm_add_epi16(cb, y1v), c_sat), c_sat);
        __m128i g1 = _mm_subs_epu16(_mm_adds_epi16(_mm_add_epi16(cg, y1v), c_sat), c_sat);
        __m128i r1 = _mm_subs_epu16(_mm_adds_epi16(_mm_add_epi16(cr, y1v), c_sat), c_sat);
        __m128i p1 = _mm_or_si128(
            _mm_or_si128(_mm_unpacklo_epi16(b1, zero),
                         _mm_slli_epi32(_mm_unpacklo_epi16(g1, zero), 8)),
            _mm_slli_epi32(_mm_unpacklo_epi16(r1, zero), 16));
        _mm_storeu_si128((__m128i*)dst1, p1);
        dst1 += 16;
    }
#else
    const uint16_t *c_sub = (const uint16_t*)SOPT_PTR(0x20F438u);
    const int16_t  *c_mul = (const int16_t*)SOPT_PTR(0x20F440u);
    const int16_t  *c_sat = (const int16_t*)SOPT_PTR(0x20F448u);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t u0 = u[0], u1 = u[1];
        uint8_t v0 = v[0], v1 = v[1];
        u += 2;
        v += 2;
        uint32_t cb_raw[2] = { t_b[u0], t_b[u1] };
        uint32_t gu_raw[2] = { t_gu[u0], t_gu[u1] };
        uint32_t gv_raw[2] = { t_gv[v0], t_gv[v1] };
        uint32_t cr_raw[2] = { t_r[v0], t_r[v1] };
        int16_t cb[4], cg[4], cr[4];
        memcpy(cb, cb_raw, 8);
        memcpy(cr, cr_raw, 8);
        {
            int16_t gu[4], gv[4];
            memcpy(gu, gu_raw, 8);
            memcpy(gv, gv_raw, 8);
            for (int k = 0; k < 4; k++) cg[k] = (int16_t)((uint16_t)gu[k] + (uint16_t)gv[k]);
        }
        const uint8_t *ys[2] = { y0, y1 };
        uint8_t *ds[2] = { dst0, dst1 };
        for (int r = 0; r < 2; r++) {
            uint32_t *out32 = (uint32_t*)ds[r];
            for (int k = 0; k < 4; k++) {
                uint16_t yv = ys[r][k];
                yv = (yv > c_sub[k]) ? (uint16_t)(yv - c_sub[k]) : 0u;
                int16_t ys_s = (int16_t)(((int32_t)(int16_t)(yv << 2) * (int32_t)c_mul[k]) >> 16);
                int16_t ch[3] = {
                    (int16_t)((uint16_t)cb[k] + (uint16_t)ys_s),
                    (int16_t)((uint16_t)cg[k] + (uint16_t)ys_s),
                    (int16_t)((uint16_t)cr[k] + (uint16_t)ys_s)
                };
                uint32_t cl[3];
                for (int c = 0; c < 3; c++) {
                    int32_t s = (int32_t)ch[c] + (int32_t)c_sat[k];
                    if (s > 32767) s = 32767;
                    else if (s < -32768) s = -32768;
                    uint16_t us = (uint16_t)(int16_t)s;
                    uint16_t sat_u = (uint16_t)c_sat[k];
                    cl[c] = (us > sat_u) ? (uint32_t)(us - sat_u) : 0u;
                }
                out32[k] = cl[0] | (cl[1] << 8) | (cl[2] << 16);
            }
        }
        y0 += 4; y1 += 4;
        dst0 += 16; dst1 += 16;
    }
#endif

    SOPT_MEM32(0x33D8B0u) = y0_va + n * 4u;
    SOPT_MEM32(0x33D8B4u) = y1_va + n * 4u;
    SOPT_MEM32(0x33D8B8u) = u_va + n * 2u;
    SOPT_MEM32(0x33D8BCu) = v_va + n * 2u;
    g_eax = dst1_end;
    g_edx = y1_va + n * 4u;
    g_esp += 8u;
}

/* =========================================================================
 * CLUSTER 8: NV2A Write-Buffer Flush & Push-Buffer KickOff (0x15B830/0x15B8D0)
 * =========================================================================
 * Xbox D3D8 sets bit 0x10000 in NV_PFB_WBC (0xFD100410) and busy-spins until
 * the NV2A clears it, which forces a cross-core round-trip to nv2a_ack_thread
 * on every KickOff and keeps that second thread spinning at ~67% CPU. On the
 * host there is no NV2A write-combining cache to flush; syncing the HLE push
 * buffer and mirroring DMA_GET = DMA_PUT inline avoids both the spin and the
 * second-core wakeup while preserving exact device state. */
extern void hle_d3d8_wait_point_sync(void);
extern void xbox_Nv2aSyncDmaGet(void);

static __forceinline void shrek_opt_0015B830(void)
{
    uint32_t dev  = SOPT_MEM32(0x16B8C0u);
    uint32_t regs = SOPT_MEM32(dev + 0x2308u);
    g_eax = regs;
    g_ecx = SOPT_MEM32(regs + 0x100410u) & ~0x10000u;
    g_esp += 4u;
}

static __forceinline void shrek_opt_0015B8D0(void)
{
    uint32_t dev = g_ecx;
    hle_d3d8_wait_point_sync();
    if (SOPT_MEM32(0x16BB20u) == 0u) {
        uint32_t ptr  = (SOPT_MEM8(dev + 0x0Cu) & 4u) ? SOPT_MEM32(dev + 0x400u)
                                                      : SOPT_MEM32(dev);
        uint32_t regs = SOPT_MEM32(dev + 0x2304u);
        uint32_t phys = ptr & 0x03FFFFFFu;
        SOPT_MEM32(regs + 0x40u) = phys;
        SOPT_MEM32(regs + 0x44u) = phys;
        SOPT_MEM32(dev + 0x18u)  = ptr;
        g_eax = regs;
        g_edx = dev;
    } else {
        uint32_t regs   = SOPT_MEM32(dev + 0x2304u);
        uint32_t get_va = SOPT_MEM32(regs + 0x44u) | 0x80000000u;
        uint32_t t      = SOPT_MEM32(dev + 0x1Cu) - 2u;
        SOPT_MEM32(dev)                     = get_va;
        SOPT_MEM32(dev + 0x18u)             = get_va;
        SOPT_MEM32(SOPT_MEM32(dev + 0x3F0u)) = t;
        SOPT_MEM32(dev + 0x2518u)           = SOPT_MEM32(dev + 0x2B60u);
        g_eax = dev;
        g_edx = t;
    }
    xbox_Nv2aSyncDmaGet();
    g_esp += 4u;
}

#endif /* SHREK_OPT_H */
