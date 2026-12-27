/*  Copyright (C) 2026 Kamila Szewczyk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, version 3.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

#include "vorbis/xc.h"
#include "sys/cpu.h"

#define TBUDGET  ((sz) 32 << 20)
#define ZN_LO    1
#define ZN_HI    65535
#define XE_MAX   65536
#define XW_SITE  1024
#define XW_RB    4
#define XW_SE    3
#define XW_SQ    10
#define XW_OT    5
#define XO_N0    256
#define XX_MIN   64
#define XX_TOT   8
#define XH_NC    7
#define XH_S1    768
#define XH_S2    992
#define XH_S3    768
#define XH_FIELD 0x5000000
#define XH_TREE  0x5100000
#define XH_SLOT  100
#define XH_MANT  64
#define XB_ALL   ((uint64_t) 1 << 32)
#define XB_ONE   33
#define XB_DIG   24
#define XT_ONE   256
#define XT_ON    248
#define XT_OFF   320
#define XT_WARM  8
#define XC_GL0   512
#define XC_ELS   2
#define XC_TTS   2
#define T_HLEN   1
#define T_HUSE   2
#define T_USED   3
#define T_Y01    4
#define T_FCLS   6
#define T_FVAL   7
#define S_CLASS  256
#define S_CLMAX  383
#define XK_SLACK 64
#define XK_CLS   6
#define XK_HFAR  200
#define XK_HNEAR 8
#define XK_HR_LO 40
#define XK_HR_MID 128
#define XK_HR_HI 230
#define XK_SWAP  32
#define XK_MEAN  32
#define XK_BLK   32

i16 vbx_lg[XC_LGN];
u32 vbx_rec[256];
u32 vbx_iv[XC_GLN];
static int vbx_done;

static int lg64(u32 v) {
  u32 l = blr_ilog(v) - 1;
  uint64_t x = (uint64_t) v << (31 - l);
  int r = (int) l, i;
  Fi(8, x = x * x >> 31;  r *= 2;  if (x >> 32) { x >>= 1;  r++; });
  return (r + 2) >> 2;
}

void vbx_prepare(void) {
  int i;
  if (vbx_done) return;
  cm_prepare();
  Fi(XC_LGN, vbx_lg[i] = (i16) lg64((u32) i + 1));
  Fi(256, vbx_rec[i] = 131072u / (2 * (u32) i + 3));
  { uint64_t q = (uint64_t) 1 << 31;
    Fi(6, q = blr_isqrt64(q << 32));
    vbx_iv[0] = (u32) 1 << 24;
    for (i = 1; i < XC_GLN; i++)
      vbx_iv[i] = (u32) ((vbx_iv[i - 1] * q + ((uint64_t) 1 << 31)) >> 32); }
  vbx_done = 1;
}

static int xl_lv(uint64_t x) {
  int l;
  if (x < XC_LGN) return vbx_lg[x ? x - 1 : 0];
  l = (int) blr_ilog64(x) - 12;
  return 64 * l + vbx_lg[(x >> l) - 1];
}

static void aprows(u16 * t, sz rows) {
  u16 row[XC_APR];
  sz i;
  Fi(XC_APR, row[i] = cm_squash16[MIN(i * 128, 4095)]);
  Fi(rows, memcpy(t + i * XC_APR, row, sizeof row));
}

#define M_PAD(n) (((sz) (n) + 63) & ~(sz) 63)
#define M_T    M_PAD(((sz) XC_NC << (XC_TB + 4)) * sizeof (u32))
#define M_W    M_PAD((sz) XC_NM * XC_NSEL * XC_NI * sizeof (i16))
#define M_AP0  M_PAD((sz) XC_AP0 * XC_APR * sizeof (u16))
#define M_AP1  M_PAD((sz) XC_AP1 * XC_APR * sizeof (u16))
#define M_SG   M_PAD(((sz) XC_SNC << XC_SGB) * sizeof (u32))
#define M_WS   M_PAD((sz) XC_SGN * XC_SNI * sizeof (i16))
#define M_OT   M_PAD(((sz) XC_OC << XC_OB) * sizeof (u32))
#define M_OW   M_PAD((sz) 3 * XC_OSEL * XC_ON * sizeof (i16))
#define M_OA   M_PAD((sz) XC_OSEL * XC_APR * sizeof (u16))
#define M_SIG  M_PAD((sz) XK_HMAX * XK_SG)
#define M_HD   M_PAD((sz) XK_HMAX * sizeof (u16))
#define M_CG   M_PAD((sz) XK_HMAX * XK_CG * sizeof (u16))
#define M_HP   M_PAD((sz) XK_HMAX * sizeof (xkept))
#define M_RING M_PAD((sz) XK_RING + XK_SLACK)
#define M_SA   M_PAD((sz) XC_SAP * XC_APR * sizeof (u16))
#define M_ALL  (M_T + M_W + M_AP0 + 2 * M_AP1 + M_SG + M_WS + M_OT + M_OW + \
                M_OA + M_SA)
#define M_KNN  (2 * M_SIG + M_HD + 2 * M_CG + M_HP + M_RING)

static const i16 XW_R[2 * XW_RB + 2][XC_NI] = {
  { 3597, 1474, 4115, 2284, 2854, 2237, 451, -90, 115, -82, -105, -144, 713,
    868, -309, -14, -132, -474, 186, -129, -218, 259, 606, 561, 593, 1103,
    779, 1405, 163, 1038, 1537, 1407, 200, 499, 511, 588, -27, 1138, 1041,
    1106 },
  { 3925, 1557, 4102, 2641, 2778, 2274, 718, 61, -17, -139, -115, 38, 908,
    1262, -435, -262, -132, -467, 141, -292, -215, 269, 424, 497, 667, 1189,
    774, 1449, 284, 978, 1228, 1257, 304, 366, 552, 405, -68, 1117, 1066,
    642 },
  { 3956, 1521, 4127, 2632, 2773, 2273, 639, -140, -11, -108, -59, 86, 872,
    1235, -371, -231, -208, -492, -1, -227, -209, 253, 384, 445, 675, 1171,
    767, 1396, 345, 974, 1184, 1195, 308, 339, 507, 377, -133, 1177, 1130,
    491 },
  { 4107, 1396, 4116, 2705, 2817, 2162, 640, -124, 51, -29, 2, 123, 863,
    1244, -363, -229, -240, -472, -21, -241, -255, 173, 257, 326, 625, 1101,
    669, 1322, 345, 926, 1110, 1120, 311, 335, 489, 373, -121, 1106, 1059,
    364 },
  { 2503, 2004, 3979, 4208, 2243, 2132, -272, -1474, 111, -5, -25, -84, 1153,
    1642, -250, 562, -417, -570, 1311, 311, -676, 18, 792, -8, 310, 1742,
    1655, 2065, 11, 1192, 1891, 1454, 8, 748, 315, 1048, -310, 1107, 514,
    1593 },
  { 2481, 2273, 3905, 4420, 2700, 1923, -918, -1540, -132, -185, -174, -271,
    837, 1198, 227, 1039, -413, -357, 1412, 697, -713, -120, 422, -292, 141,
    1404, 1409, 1574, -53, 1056, 1681, 1205, 47, 769, 125, 1068, -299, 803,
    317, 1560 },
  { 2274, 1774, 3710, 3231, 2632, 2022, -1060, -943, -161, -273, -260, -287,
    634, 988, 703, 973, -384, -384, 1399, 715, -623, -122, 267, -315, 214,
    1339, 1277, 1516, -7, 902, 1451, 1031, -3, 592, 143, 959, -264, 735, 162,
    1422 },
  { 1800, 1565, 3036, 3180, 2052, 1755, -961, -866, -91, -180, -197, -269,
    596, 827, 720, 807, -279, -379, 1126, 634, -508, -219, 221, -327, 202,
    1184, 1077, 1358, -72, 660, 1197, 817, -65, 427, 20, 799, -240, 610, 52,
    1114 },
  { 1576, 2070, 4032, 2408, 1656, 1745, 2643, -1140, 171, 86, 50, 57, 1316,
    2888, -116, 480, -659, -1217, 838, 69, -759, 132, 1001, 797, 727, 2008,
    264, 2843, 45, 872, 407, 1195, -296, 304, 348, 328, -746, 893, 790, 1371 },
  { 2229, 1998, 4496, 4036, 2463, 841, 659, -1493, -25, -141, -182, -302,
    747, 1254, -442, 156, -559, -730, 1649, -79, -337, -49, 316, -304, -140,
    965, 346, 1133, -197, 802, 260, 1041, -243, 518, 7, 387, -530, 455, 304,
    1333 }
};

static const i16 XW_S[XW_SE + XW_SQ][XC_SNI] = {
  { 7, 2732, 1842, 1063, 1726, 3941, 4101, 1595, 490, 2305, 1729, 1247, 1632,
    1498, 1581, 1046, -59, -29, 42, 88, 95, 121, -343, 17, 23, -170, -1249,
    335, 395, -4, 240, -479, -201, 2, -176, -252, 1062, 0, 0, 0 },
  { 1408, 2546, 1834, 696, 1218, 4447, 3720, 1563, 865, 2167, 1436, 2421,
    871, 1421, 920, 1053, -21, -31, 16, 36, 92, 70, -134, -163, 561, -164,
    -1269, 276, 330, -27, -44, -601, 24, 131, -38, -104, 1720, 0, 0, 0 },
  { 1291, 2577, 1850, 731, 1249, 4462, 3762, 1575, 852, 2183, 1452, 2372,
    931, 1444, 997, 1026, -36, -39, 25, 79, 71, 71, -152, -196, 397, -205,
    -1199, 267, 308, 3, 610, -493, -44, 61, -51, -137, 1667, 0, 0, 0 },
  { 467, 2639, 1724, 1629, 2549, 2934, 3887, 1389, 362, 2157, 2470, 1499,
    1511, 1270, 1491, 1133, -110, -77, 43, 76, 120, 144, -460, 548, 663,
    -385, -1291, 281, 404, -21, 182, -591, -87, 129, -97, -150, 484, 0, 0, 0 },
  { 337, 2702, 1807, 1293, 2106, 3652, 3941, 1534, 587, 2240, 2033, 1440,
    1557, 1523, 1500, 1074, -78, -51, 46, 85, 110, 134, -348, 111, 293, -296,
    -1389, 313, 400, -5, 183, -548, -130, 47, -132, -205, 1129, 0, 0, 0 },
  { 475, 2763, 1768, 1607, 2798, 3763, 3856, 1466, 763, 2198, 2413, 1485,
    1907, 1894, 1766, 1095, -122, -68, 59, 83, 125, 174, -310, 163, 424,
    -437, -1785, 370, 516, -14, 54, -709, -61, 58, -117, -191, 1180, 0, 0, 0 },
  { 518, 2692, 1873, 1394, 2552, 3781, 3766, 1657, 1141, 2260, 2209, 1415,
    1804, 2021, 1607, 1095, -36, -63, 93, 143, 165, 172, -308, -184, 315,
    -485, -2017, 334, 385, 39, 46, -637, -177, 49, -177, -314, 2819, 0, 0, 0 },
  { 486, 2751, 1947, 1412, 2425, 3736, 3825, 1719, 1223, 2284, 2218, 1394,
    1620, 2141, 1460, 1100, -32, -71, 87, 104, 149, 138, -381, -244, 290,
    -475, -2051, 322, 433, 63, 51, -545, -137, 81, -127, -240, 2983, 0, 0, 0 },
  { 444, 2830, 2026, 1430, 2438, 3667, 3853, 1770, 1184, 2357, 2248, 1360,
    1379, 2084, 1303, 1106, -101, 15, 84, 107, 150, 139, -394, -277, 267,
    -452, -1926, 313, 371, 23, 130, -573, -127, 39, -56, -234, 2890, 0, 0, 0 },
  { 389, 2874, 2052, 1482, 2442, 3531, 3855, 1811, 1132, 2361, 2245, 1293,
    1279, 2051, 1203, 1107, -36, -68, 46, 103, 103, 137, -369, -255, 273,
    -503, -1881, 293, 415, 8, 127, -534, -135, 100, -134, -113, 2774, 0, 0,
    0 },
  { 335, 2904, 2090, 1454, 2448, 3226, 3904, 1867, 971, 2390, 2243, 1230,
    1199, 1824, 1187, 1114, -72, -117, 43, 51, 124, 152, -354, -263, 297,
    -530, -1711, 282, 293, -1, 172, -636, -119, 43, -105, -158, 2606, 0, 0,
    0 },
  { 130, 2887, 2034, 1492, 2271, 2350, 3772, 1782, 427, 2368, 2169, 1221,
    982, 986, 1000, 960, -82, -23, 163, 100, 214, 227, -428, -695, 251, -486,
    -1150, 235, 312, -9, 29, -433, -122, 69, -145, -196, 885, 0, 0, 0 },
  { 306, 2679, 1686, 1699, 2186, 2376, 3574, 1454, 418, 2164, 2334, 1235,
    923, 905, 892, 1014, -113, -98, 8, 83, 108, 152, -379, -18, 342, -467,
    -994, 116, 195, 17, 118, -384, -49, -61, -52, -84, 331, 0, 0, 0 }
};

static const i16 XW_O[XW_OT + 3][XC_ON] = {
  { 4000, 1439, 2777, 3654, 866, 2924, 1426, 2193, 325, 1394, 2639, 1516,
    3058, 3114, 459, 2245, 395, 936, 3477, 0, 40, 0, 0, 0 },
  { 1360, 755, 566, 2693, 2029, 2732, 85, 619, 1059, 1073, 2094, 106, 3058,
    -223, 2098, 2245, 378, 2652, 5600, 0, 458, 0, 0, 0 },
  { 1566, 1118, 1511, 1744, 1913, 2933, 154, 689, 761, 1000, 2313, 1264,
    3058, 675, 2003, 2087, 296, 2787, 5311, 0, 454, 0, 0, 0 },
  { 3659, -265, 998, 3508, 2216, 2414, 1036, -102, 1167, 1665, 3671, 1206,
    1666, 2583, 459, 2245, 395, 936, 3477, 0, 40, 0, 0, 0 },
  { 3738, 152, 2457, 1434, 351, 3651, 898, 1228, 1785, 1253, 3878, 405, -314,
    2120, 693, 3582, 1121, 1340, 5908, 0, 40, 0, 0, 0 },
  { 2457, -295, 2377, 4392, -528, 1413, 1976, 4585, -918, 1721, 1359, 2262,
    2267, 2203, 459, 2245, 395, 936, 3477, 0, 40, 0, 0, 0 },
  { 2192, -565, 1820, 3268, -59, 2555, 1397, 2530, 448, 1335, 2416, 1774,
    2690, 2751, 1441, 2027, 791, 2027, 4988, 0, 374, 0, 0, 0 },
  { 2780, 182, 1841, 2887, 490, 3179, 1236, 1984, 483, 1219, 2539, 1012,
    2368, 2344, 801, 1933, 587, 1412, 3573, 0, 139, 0, 0, 0 }
};

static int xw_r(sz i) {
  const sz s = i % XC_NSEL, digit = s / XW_SITE & 1;
  if (i >= XC_NSEL) return (int) (2 * XW_RB + digit);
  return (int) (digit ? XW_RB + MIN((s & 31) >> 1, XW_RB - 1) : (s & 63) >> 4);
}

static int xw_s(sz i) {
  if (i < XC_SG2) return (int) (i % (64 * XW_SE) / 64);
  return (int) (XW_SE + MIN((i - XC_SG2) / 32, XW_SQ - 1));
}

static int xw_o(sz i) {
  const sz s = i % XC_OSEL;
  if (i >= XC_OSEL) return (int) (XW_OT + i / XC_OSEL);
  return s >= S_CLASS ? XW_OT : (int) MAX(MIN(s >> 4, 7), 3) - 3;
}

static void * carve(vbx * m, sz * at, sz n) {
  void * p = m->mem.p + *at;
  *at += n;
  return p;
}

vbx * vbx_new(int opt) {
  vbx * m = xcalloc(1, sizeof *m);
  sz i, j, at = 0;
  vbx_prepare();
  m->opt = opt;
  Fi(XL_N,
    const int g = XL_ONE + XL_ONE * XL_GAIN * XL_HALF /
                           (XL_HALF + (int) i * XL_STEP);
    m->rr[i] = (u16) (XR_RATE * g / XL_ONE);
    m->rs[i] = (u16) (XS_RATE * g / XL_ONE));
  m->lsn = opt & XO_LS ? XC_BIN : opt & (XO_LSLO | XO_LSA) ? XC_LSLO : 0;
  m->lsa = !(opt & XO_LSA);  m->tq = XT_ONE * 16;
  if (m->lsn) m->rg = xcalloc((sz) XC_CH * m->lsn * XC_NR, sizeof *m->rg);
  m->k = &vbx_kern_scalar;
#if defined(HAVE_SSE2)
  if (blr_cpu_sse2()) m->k = &vbx_kern_sse2;
#endif
#if defined(HAVE_AVX2)
  if (blr_cpu_avx2()) m->k = &vbx_kern_avx2;
#endif
  bm_alloc_huge(&m->mem, M_ALL + (opt & XO_KNN ? M_KNN : 0));
  m->t = carve(m, &at, M_T);  m->w = carve(m, &at, M_W);
  m->ap[0] = carve(m, &at, M_AP0);  m->ap[1] = carve(m, &at, M_AP1);
  m->ap[2] = carve(m, &at, M_AP1);
  m->sg = carve(m, &at, M_SG);  m->ws = carve(m, &at, M_WS);
  m->ot = carve(m, &at, M_OT);  m->ow = carve(m, &at, M_OW);
  m->oa = carve(m, &at, M_OA);  m->sa = carve(m, &at, M_SA);
  Fi((sz) XC_NM * XC_NSEL,
    memcpy(m->w + i * XC_NI, XW_R[xw_r(i)], sizeof *XW_R));
  Fi(4, Fj(XC_NM, m->wf[i][j] = 65536 / XC_NM));
  aprows(m->ap[0], XC_AP0);  aprows(m->ap[1], XC_AP1);
  aprows(m->ap[2], XC_AP1);
  Fi(XC_SGN, memcpy(m->ws + i * XC_SNI, XW_S[xw_s(i)], sizeof *XW_S));
  Fi((sz) 3 * XC_OSEL,
    memcpy(m->ow + i * XC_ON, XW_O[xw_o(i)], sizeof *XW_O));
  aprows(m->oa, XC_OSEL);  aprows(m->sa, XC_SAP);
  Fi(XC_CH,
    Fj(XC_LW,
      m->cu[i][j] = m->pl[i][j] = m->pq[0][i][j] = m->pq[1][i][j] = XC_Z0;
      m->rm[i][j] = XK_NONE));
  m->ci = 6;  m->pi[0] = 0;  m->pi[1] = 1;  m->p2[0] = 2;  m->p2[1] = 3;
  m->p3[0] = 4;  m->p3[1] = 5;
  m->hr = XC_HR0;  m->rlast = -1;
  memset(m->el, 0xFF, sizeof m->el);
  memset(m->xref, -1, sizeof m->xref);
  if (opt & XO_KNN) {
    m->sig = carve(m, &at, M_SIG);  m->sic = carve(m, &at, M_SIG);
    m->hd = carve(m, &at, M_HD);  m->hp = carve(m, &at, M_HP);
    m->cg = carve(m, &at, M_CG);  m->cgc = carve(m, &at, M_CG);
    m->ring = carve(m, &at, M_RING);
  }
  return m;
}

void vbx_free(vbx * m) {
  int i;
  if (!m) return;
  bm_free(&m->mem);
  Fi(XC_CH, xfree(m->ls[0][i]);  xfree(m->ls[1][i]));
  xfree(m->rg);
  xfree(m->p.sym);  xfree(m->p.cl);  xfree(m->p.off);
  xfree(m);
}

void vbx_bind(vbx * m, rc_enc * e, rc_dec * d) { m->e = e;  m->d = d; }

void vbx_hook(vbx * m, xtree * fn, void * ctx) { m->tree = fn;  m->tz = ctx; }

void vbx_link(vbx * m) {
  int i;
  Fi(XC_NF, m->f[i].valid = 0);
  memset(m->pused, 0, sizeof m->pused);
}

xpkt * vbx_pkt(vbx * m) { return &m->p; }

static u16 pclamp(u32 p) { return (u16) CLAMP(p, 2, 65534); }

static void mkrec(i16 * r, const uint64_t * w, const int * dd, u32 nv,
                  u32 mm) {
  uint64_t ms[3] = { 0, 0, 0 };
  u32 i, j, k;
  int f, fix, val = 0;
  Fi(nv, ms[dd[i] < 0 ? 0 : dd[i] > 0 ? 2 : 1] += w[i]);
  f = (ms[1] && (ms[0] || ms[2]) ? XF_Z : 0) | (!ms[1] ? XF_NZ : 0) |
      (ms[0] && ms[2] ? XF_S : 0) | (ms[0] ? XF_NEG : 0);
  r[1] = cm_str16[pclamp(vb_pfrac(ms[0] + ms[2], ms[1]))];
  r[2] = cm_str16[pclamp(vb_pfrac(ms[0], ms[2]))];
  Fk(2,
    for (j = 1; j <= mm; j++) {
      uint64_t ge = 0, gt = 0;
      Fi(nv,
        if ((k ? dd[i] < 0 : dd[i] > 0) && w[i]) {
          if ((u32) ABS(dd[i]) >= j) ge += w[i];
          if ((u32) ABS(dd[i]) > j) gt += w[i];
        });
      r[3 + k * mm + j - 1] =
        (i16) (!gt ? XP_END : ge == gt ? XP_YES
                   : cm_str16[pclamp(vb_pfrac(gt, ge - gt))]);
    });
  fix = !(f & (XF_Z | XF_S));
  if (fix && f & XF_NZ) {
    const i16 * pm = r + 3 + (f & XF_NEG ? mm : 0) - 1;
    int mag;
    for (mag = 1; mag < (int) mm && pm[mag] != XP_END; mag++)
      if (pm[mag] != XP_YES) { fix = 0;  break; }
    val = f & XF_NEG ? -mag : mag;
  }
  if (fix) { f |= XF_FIX;  r[1] = (i16) val; }
  r[0] = (i16) f;
}

static xbook * xb_get(vb_book * b) {
  xbook * p = b->xc;
  if (!p) p = b->xc = xcalloc(1, sizeof *p);
  return p;
}

static xbook * xb_res(vbx * m, vb_book * b) {
  xbook * p = xb_get(b);
  u32 i, j, k, nrec = 0;
  int dd[VB_MAXNV];
  uint64_t w[VB_MAXNV], * ms[25], sum;
  if (p->rec) return p;
  FATAL_UNLESS(!b->odd, "vorbis: residue book of %lu multiplicands",
               (unsigned long) b->nv);
  p->id = m->nbk < XC_NBK - 1 ? m->nbk++ : XC_NBK - 1;
  p->del = vb_bdel(b);  p->rdel = ((uint64_t) 1 << 32) / (uint64_t) p->del;
  p->ld = vbx_lvl(p->del);
  p->nv = b->nv;  p->dim = b->dim;
  Fi(b->nv,
    dd[i] = (int) b->mult[i] - (int) b->off;
    if ((u32) ABS(dd[i]) > p->mm) p->mm = (u32) ABS(dd[i]));
  p->rs = 3 + 2 * p->mm;
  sum = vb_gsum(b->nv, b->dim);
  if (sum && m->tbl + sum * (sizeof (uint64_t) + p->rs * 2) <= TBUDGET) {
    m->tbl += sum * p->rs * 2;
    vb_gfill(ms, p->pw, b, b->nv, b->dim, 0);
    Fk(b->dim, p->roff[k] = nrec;  nrec += p->pw[k]);
    p->rec = xmalloc((sz) nrec * p->rs * sizeof *p->rec);
    Fk(b->dim,
      Fj(p->pw[k],
        Fi(b->nv, w[i] = ms[k + 1][j + i * p->pw[k]]);
        mkrec(p->rec + (sz) (p->roff[k] + j) * p->rs, w, dd, b->nv, p->mm)));
    for (k = 0; k <= b->dim; k++) xfree(ms[k]);
  } else {
    p->rec = xmalloc((sz) p->rs * sizeof *p->rec);
    Fi(b->nv, w[i] = 1);
    mkrec(p->rec, w, dd, b->nv, p->mm);
  }
  return p;
}

static const uint64_t * xb_cum(vb_book * b) {
  xbook * p = xb_get(b);
  u32 i;
  if (p->cum || b->ent > XE_MAX) return p->cum;
  p->cum = xmalloc(((sz) b->ent + 1) * sizeof *p->cum);
  p->cum[0] = 0;
  Fi(b->ent, p->cum[i + 1] = p->cum[i] + vb_mass(b->len[i]));
  return p->cum;
}

void vbx_book_free(void * q) {
  xbook * p = q;
  if (!p) return;
  xfree(p->rec);  xfree(p->cum);  xfree(p);
}

static xres * xr_get(vbx * m, vb_res * r, vb_book * cb) {
  xres * p = r->xc;
  u32 pv = cb->dim;
  uint64_t sum;
  if (p) return p;
  p = xcalloc(1, sizeof *p);
  p->ncl = r->ncl;  p->pv = pv;
  for (p->nn = 2; p->nn < 2 * r->ncl; p->nn *= 2) ;
  sum = vb_gsum(r->ncl, pv);
  if (sum && m->tbl + sum * sizeof (uint64_t) <= TBUDGET) {
    m->tbl += sum * sizeof (uint64_t);
    vb_gfill(p->m, p->pw, cb, r->ncl, pv, 1);
  }
  r->xc = p;
  return p;
}

void vbx_res_free(void * q) {
  xres * p = q;
  u32 k;
  if (!p) return;
  Fk(25, xfree(p->m[k]);  xfree(p->nc[k]));
  xfree(p);
}

static void oset(vbx * m, const u32 * c, int n) {
  int i;
  Fi(n, m->ocx[i] = vbx_h3(c[i], (u32) i, 7));
  m->onc = n;
  Fi(XC_OV, m->opv[i] = -1;  m->onum[i] = 0);
}

static int onl(int d) {
  int a = ABS(d), l = XO_N0 + 2 * vbx_lg[MIN(a, XC_LGMAX)];
  l = MIN(l, 2047);
  return d < 0 ? -l : l;
}

static u32 osym(vbx * m, u32 val, u32 n, const uint64_t * cum, int tag, u32 a2,
                u32 a3) {
  u32 lo = 0, hi = n, node = 1;
  int d = 0, k;
  while (hi - lo > 1) {
    u32 mid = (lo + hi + 1) / 2;
    int pr = 0, bit, dd = MIN(d, 15);
    d++;
    if (cum) {
      uint64_t a = cum[mid] - cum[lo], c = cum[hi] - cum[mid];
      if (!a) { lo = mid;  node = node * 2 + 1;  continue; }
      if (!c) { hi = mid;  node *= 2;  continue; }
      pr = cm_str16[pclamp(vb_pfrac(c, a))];
    }
    Fk(XC_OV,
      m->onum[k] = (i16) (m->opv[k] < 0 ? 0
                          : onl(2 * m->opv[k] + 1 - 2 * (int) mid)));
    bit = m->k->obit(m, val >= mid, node, pr, tag * 16 + dd,
                     (int) (a2 & 31) * 32 + dd * 2,
                     tag * 64 + dd * 4 + (int) (a3 & 3));
    if (bit) lo = mid;
    else hi = mid;
    node = node * 2 + (u32) bit;
  }
  return lo;
}

static void xh_ctx(vbx * m, u32 k, u32 tag) {
  const u32 l1 = m->hl[k & 63][0], l2 = m->hl[k & 63][1], t = tag + k * 16;
  u32 cx[XH_NC];
  int i;
  cx[0] = vbx_h3(t, 0, 0);  cx[1] = vbx_h3(t, l1, 1);
  cx[2] = vbx_h3(t, vbx_h2(l1, l2), 2);
  Fi(4, cx[3 + i] = vbx_h3(t, m->hh[i], 3 + (u32) i));
  oset(m, cx, XH_NC);
  m->hs[0] = (int) (XH_S1 + (k & 127));
  m->hs[1] = (int) (XH_S2 + MIN(l1, 16));
  m->hs[2] = (int) (XH_S3 + (m->hh[0] & 255));
}

static void xh_push(vbx * m, u32 k, u32 f) {
  m->hl[k & 63][1] = m->hl[k & 63][0];  m->hl[k & 63][0] = f;
  f = vbx_h2(k, f);
  m->hh[3] = vbx_h2(m->hh[2], f);  m->hh[2] = vbx_h2(m->hh[1], f);
  m->hh[1] = vbx_h2(m->hh[0], f);  m->hh[0] = f;
}

static int xh_bit(vbx * m, int bit, u32 node) {
  return m->k->obit(m, bit, node, 0, m->hs[0], m->hs[1], m->hs[2]);
}

u32 vbx_field(vbx * m, int k, u32 r) {
  const i32 s = (i32) r;
  const u32 a = s < 0 ? 0u - (u32) s : (u32) s;
  u32 nb, i, v = 0;
  xh_ctx(m, (u32) k, XH_FIELD);
  if (xh_bit(m, r != 0, 1)) {
    const int neg = xh_bit(m, s < 0, 2);
    nb = blr_ilog(a);
    for (i = 1; i < 32; i++)
      if (!xh_bit(m, nb > i, 2 + i)) break;
    nb = i;  v = 1;
    for (i = nb - 1; i > 0; i--)
      v = v * 2 + (u32) xh_bit(m, (int) (a >> (i - 1) & 1),
                               XH_MANT + ((nb * 32 + i) << 4 |
                                          (nb - i <= 3 ? v & 7 : 8)));
    if (neg) v = 0u - v;
  }
  xh_push(m, (u32) k, v);
  return v;
}

u32 vbx_tbits(vbx * m, int slot, int dep, u32 v) {
  u32 idx = 1;
  int i;
  xh_ctx(m, XH_SLOT + (u32) slot, XH_TREE);
  for (i = dep - 1; i >= 0; i--)
    idx = idx * 2 + (u32) xh_bit(m, (int) (v >> i & 1), idx);
  idx -= (u32) 1 << dep;
  xh_push(m, XH_SLOT + (u32) slot, idx);
  return idx;
}

void vbx_lens(xlens * q, u32 ent, u32 nv, const u8 * len,
              const u8 * ref) {
  memset(q, 0, sizeof *q);
  q->ent = ent;  q->nv = nv;  q->len = len;  q->ref = ref;  q->rem = XB_ALL;
}

u32 vbx_len(vbx * m, xlens * q, u32 i, int sparse, u32 v) {
  const u8 * len = q->len + i;
  const u32 nv = q->nv, a = i ? len[-1] : 0, a2 = i > 1 ? len[-2] : 0,
            a3 = i > 2 ? len[-3] : 0, rf = q->ref ? q->ref[i] + 1u : 0,
            b = i >= nv ? *(len - nv) : 0, c = i > nv ? *(len - nv - 1) : 0,
            cls = blr_ilog(q->ent) | (u32) sparse << 5;
  u32 t = i, pw = 1, mg = 0, fs = 0, fn = 0, f, e, av, pl, cx[XC_OC];
  uint64_t w;
  int k, l;
  for (k = 0; t && k < XB_DIG; k++) {
    const u32 d = t % nv;
    if (d && !(d & 1) && *(len - pw)) { fs += *(len - pw);  fn++; }
    mg += (d + 1) / 2;  t /= nv;
    if (t) pw *= nv;
  }
  mg = MIN(mg, XB_MAG - 1);
  f = fn ? (2 * fs + fn) / (2 * fn) : 0;
  av = q->mn[mg] ? (2 * q->ms[mg] + q->mn[mg]) / (2 * q->mn[mg]) : 0;
  pl = a && b && c ? (u32) CLAMP((int) (a + b) - (int) c, 1, 32) : 0;
  l = q->rem ? xl_lv(q->ent - i) + (XB_ONE - 1) * 64 - xl_lv(q->rem)
             : XB_ONE * 64;
  l = CLAMP(l, 0, XB_ONE * 64);  e = (u32) l >> 5;
  if (sparse) {
    const u32 h = (u32) !a | (u32) !a2 << 1 | (u32) !a3 << 2,
              bz = i >= nv ? 1 + !b : 0, cz = i > nv ? 1 + !c : 0;
    cx[0] = vbx_h3(T_HUSE, h, 1);  cx[1] = vbx_h3(T_HUSE, h | bz << 3, 2);
    cx[2] = vbx_h3(T_HUSE, e, 3);  cx[3] = vbx_h3(T_HUSE, rf, 4);
    cx[4] = vbx_h3(T_HUSE, mg | cls << 8, 5);
    cx[5] = vbx_h3(T_HUSE, a | b << 8, 6);
    cx[6] = vbx_h3(T_HUSE, (u32) !a | bz << 1 | cz << 3, 7);
    cx[7] = vbx_h3(T_HUSE, a | a2 << 8 | a3 << 16, 8);
    oset(m, cx, 8);
    if (!m->k->obit(m, v != 0, 1, 0, T_HUSE * 16, T_HUSE * 32, T_HUSE * 64))
      return 0;
  }
  cx[0] = vbx_h3(T_HLEN, e, 1);  cx[1] = vbx_h3(T_HLEN, e | a << 8, 2);
  cx[2] = vbx_h3(T_HLEN, a | a2 << 8, 3);
  cx[3] = vbx_h3(T_HLEN, a | b << 8, 4);
  cx[4] = vbx_h3(T_HLEN, f | e << 8, 5);
  cx[5] = vbx_h3(T_HLEN, f | av << 8, 6);
  cx[6] = vbx_h3(T_HLEN, pl, 7);  cx[7] = vbx_h3(T_HLEN, av | e << 8, 8);
  cx[8] = vbx_h3(T_HLEN, rf | a << 8, 9);
  cx[9] = vbx_h3(T_HLEN, a | b << 8 | c << 16, 10);
  cx[10] = vbx_h3(T_HLEN, mg | cls << 8, 11);  cx[11] = vbx_h3(T_HLEN, 0, 12);
  oset(m, cx, XC_OC);
  m->opv[0] = (int) a - 1;  m->opv[1] = (int) b - 1;
  m->opv[2] = (int) f - 1;  m->opv[3] = (int) av - 1;
  m->opv[4] = (int) pl - 1;  m->opv[5] = MIN((l + 32) / 64, 32) - 1;
  m->opv[6] = (int) rf - 2;  m->opv[7] = (int) a2 - 1;
  v = osym(m, v - 1, 32, NULL, T_HLEN, (u32) sparse, 0) + 1;
  w = XB_ALL >> v;  q->rem -= MIN(w, q->rem);
  q->ms[mg] += v;  q->mn[mg]++;
  return v;
}

static const u8 * xk_blob(const vbx * m, int i) {
  return m->ring + (m->hp[i & (XK_HMAX - 1)].off & (XK_RING - 1));
}

void vbx_frame(vbx * m, int bf, u32 n, u32 nch) {
  xfr * F;
  int i, j;
  m->bf = bf;  m->lsp = 0;
  F = m->f + m->ci;
  F->valid = 1;
  m->nch = (int) MIN(nch, XC_CH);
  m->n = F->n = (int) MIN(n, XC_BIN);
  Fi(XC_CH, m->role[i] = 0;  m->partner[i] = -1;  m->used[i] = 0;
            m->fno[i] = -1);
  Fi(m->nch,
    int hi = m->wr[i];
    memset(m->acc[i], 0, (sz) hi * sizeof **m->acc);
    memset(m->sc[i], 0, (sz) hi * sizeof **m->sc);
    memset(m->q8[i], 0, (sz) hi);
    Fj(hi, m->cu[i][j] = XC_Z0);
    m->wr[i] = m->n + 2 * XC_PAD;
    memset(m->rcl[i], 0, sizeof m->rcl[i]);
    memset(F->flo[i], 0, (sz) m->n);
    F->used[i] = 0);
  m->kn = m->fkn = 0;  m->rfin = NULL;  m->cand = -1;
  if (m->ring) {
    i = m->rlast + 1;
    m->kind = (int) ((blr_ilog((u32) m->n) * 16 + (u32) m->nch) & 255);
    if (m->rlast >= 0 && i < m->nh && i >= m->hlo &&
        m->hp[i & (XK_HMAX - 1)].kind == m->kind &&
        m->hp[i & (XK_HMAX - 1)].nch == m->nch) {
      m->cand = i;  m->rfin = xk_blob(m, i);
    }
    m->fhit = 4;
    memset(m->ksg, 0, sizeof m->ksg);
    memset(m->fin, 0, sizeof m->fin);
  }
}

void vbx_couple(vbx * m, u32 mag, u32 ang) {
  if (mag >= XC_CH || ang >= XC_CH) return;
  m->role[mag] = 1;  m->partner[mag] = (int) ang;
  m->role[ang] = 2;  m->partner[ang] = (int) mag;
}

static INLINE int point(int x0, int y0, int y1, int x, uint64_t r) {
  int dy = y1 - y0, off;
  if (!r) return y0;
  off = (int) ((uint64_t) (u32) (ABS(dy) * (x - x0)) * r >> 40);
  return dy < 0 ? y0 - off : y0 + off;
}

static u32 zfold(u32 y, u32 py, u32 p) {
  u32 n = 1u << p, d = (y - py) & (n - 1);
  return d < n / 2 ? 2 * d : 2 * (n - d) - 1;
}

static u32 zunfold(u32 v, u32 py, u32 p) {
  u32 n = 1u << p, d = v & 1 ? n - (v + 1) / 2 : v / 2;
  return (py + d) & (n - 1);
}

static int moved(const short * R, const short * fy, const vb_floor * f,
                 u32 pi, int range) {
  u32 lo = f->lo[pi], hi = f->hi[pi];
  int x0 = (int) f->x[lo], x1 = (int) f->x[hi], xx = (int) f->x[pi],
      v = R[pi];
  if (x1 > x0)
    v += ((fy[lo] - R[lo]) * (x1 - xx) + (fy[hi] - R[hi]) * (xx - x0)) /
         (x1 - x0);
  return CLAMP(v, 0, range - 1);
}

static void xk_fhit(vbx * m, int c, u32 x, int v) {
  if (!m->rfin || x >= XK_FIN) return;
  m->fhit = m->rfin[c * XK_FIN + x] == (u8) v ? MIN(m->fhit + 1, 7)
                                              : m->fhit >> 1;
}

void vbx_used(vbx * m, u32 k, u32 fno, int u, int level) {
  xfr * F = m->f + m->ci;
  const int kc = k < XC_CH ? (int) k : XC_CH - 1;
  m->used[kc] = F->used[kc] = (u8) u;  m->fno[kc] = (int) fno;
  memset(F->flo[kc], u ? CLAMP(level, 0, 255) : 0, (sz) F->n);
  memset(m->fy[kc], 0, sizeof m->fy[kc]);
  memset(m->fraw[kc], 0, sizeof m->fraw[kc]);
  memset(m->fcl[kc], 0, sizeof m->fcl[kc]);
}

int vbx_floor(vbx * m, const vb_setup * s, u32 k, u32 fno, const vb_floor * f,
              u32 * y, u32 * classes, int u) {
  xfr * F = m->f + m->ci;
  const int bf = m->bf, kc = k < XC_CH ? (int) k : XC_CH - 1,
            range = (int) f->quant;
  int oc = -1, pok, pook, ook, p2ok, i, kk;
  short * fy = m->fy[kc], * raw = m->fraw[kc];
  const short * P = m->pfy[bf][kc], * PO = m->pfy[1 - bf][kc], * O = NULL;
  u32 cx[XC_OC], post = 2, p, l1 = 0;
  u8 step2[VB_MAXPOST];
  for (i = kc - 1; i >= 0; i--)
    if (m->fno[i] == (int) fno && m->used[i]) { oc = i;  break; }
  pok = m->pused[bf][kc] && m->pfno[bf][kc] == (int) fno;
  pook = m->pused[1 - bf][kc] && m->pfno[1 - bf][kc] == (int) fno;
  p2ok = m->p2used[bf][kc] && m->p2fno[bf][kc] == (int) fno;
  ook = oc >= 0;
  if (ook) O = m->fy[oc];
  { u32 h = m->uh[kc],
        bs = T_USED | (u32) kc << 8 | (u32) bf << 12 | (u32) ook << 13 |
             (u32) m->pused[bf][kc] << 14;
    Fi(XC_OC,
      cx[i] = vbx_h3(bs, i < 8 ? h & ((1u << i) - 1) : h & ((1u << 2 * i) - 1),
                     99 + (u32) i));
    oset(m, cx, XC_OC);
    u = m->k->obit(m, u, 1, 0, T_USED * 16, T_USED * 32, T_USED * 64);
    m->uh[kc] = h << 1 | (u32) u; }
  m->used[kc] = F->used[kc] = (u8) u;  m->fno[kc] = (int) fno;
  if (!u) return 0;
  FATAL_UNLESS(range >= 2 && range <= 256, "vorbis: floor range %d", range);
  p = blr_ilog(f->quant - 1);
  memset(step2, 0, sizeof step2);
  Fi(2,
    u32 py = pok ? (u32) P[i] + 1 : 0, oy = ook ? (u32) O[i] + 1 : 0,
        pyo = pook ? (u32) PO[i] + 1 : 0,
        ov = ook ? (u32) m->fraw[oc][i] + 1 : 0,
        d0 = i ? (u32) raw[0] + 1 : 0,
        pd = pok ? (u32) m->praw[bf][kc][i] + 1 : 0,
        bs = (u32) (T_Y01 + i) | (u32) bf << 8 | (fno & 15) << 9 |
             (u32) pok << 13, v;
    cx[0] = vbx_h3(bs, 0, 1);
    cx[1] = vbx_h3(bs, ov, 2);
    cx[2] = vbx_h3(bs, d0, 3);
    cx[3] = vbx_h3(bs, ov | d0 << 9, 4);
    cx[4] = vbx_h3(bs, py, 5);
    cx[5] = vbx_h3(bs, py >> 2 | ov << 8, 6);
    cx[6] = vbx_h3(bs, pyo, 7);
    cx[7] = vbx_h3(bs, (u32) kc, 8);
    cx[8] = vbx_h3(bs, pd, 9);
    cx[9] = vbx_h3(bs, pd | ov << 9, 10);
    cx[10] = vbx_h3(bs, oy | py << 9, 11);
    cx[11] = vbx_h3(bs, i ? (u32) fy[0] + 1 : 0, 12);
    if (m->rfin)
      cx[0] = vbx_h3(bs, m->rfin[kc * XK_FIN + i] | (u32) m->fhit << 8 | 1u << 16,
                     1);
    oset(m, cx, XC_OC);
    if (pok) {
      if (ook) {
        m->opv[0] = (int) ov - 1;
        m->opv[4] = (int) zfold((u32) O[i], (u32) P[i], p);
      }
      if (i) m->opv[1] = (int) d0 - 1;
      m->opv[2] = (int) pd - 1;
      if (m->rfin)
        m->opv[3] = (int) zfold(MIN(m->rfin[kc * XK_FIN + i], (1u << p) - 1),
                                (u32) P[i], p);
      if (pook) m->opv[5] = (int) zfold((u32) PO[i], (u32) P[i], p);
      if (p2ok)
        m->opv[6] = (int) zfold((u32) CLAMP(2 * P[i] - m->p2fy[bf][kc][i], 0,
                                            (1 << p) - 1), (u32) P[i], p);
    } else {
      if (ook) m->opv[0] = (int) oy - 1;
      if (pook) m->opv[1] = (int) pyo - 1;
      if (i) m->opv[2] = fy[0];
    }
    v = m->e ? (pok ? zfold(y[i], (u32) P[i], p) : y[i]) : 0;
    FATAL_IF_HOT(v >> p)("vorbis: floor end point out of range");
    v = osym(m, v, 1u << p, NULL, T_Y01 + i, (u32) pok, 0);
    y[i] = pok ? zunfold(v, (u32) P[i], p) : v;
    fy[i] = (short) MIN(y[i], (u32) range - 1);  raw[i] = (short) v;
    xk_fhit(m, kc, (u32) i, fy[i]);
    step2[i] = 1);
  Fi((int) f->parts,
    u32 c = f->pcls[i], cd = f->cdim[c], cs = f->csub[c], cv = 0, cvv;
    if (cs) {
      vb_book * cbk = s->bk + f->cbook[c];
      u32 bs = T_FCLS | (u32) f->cbook[c] << 8 | (u32) bf << 20,
          pv = pok ? m->pfcl[bf][kc][i] : 0,
          pv2 = pok ? m->p2fcl[bf][kc][i] : 0,
          ot = ook ? m->fcl[oc][i] : 0,
          fp0 = (u32) fy[post > 2 ? post - 1 : 1];
      cx[0] = vbx_h3(bs, (u32) i, 1);
      cx[1] = vbx_h3(bs, l1, 2);
      cx[2] = vbx_h3(bs, pv, 3);
      cx[3] = vbx_h3(bs, ot, 4);
      cx[4] = vbx_h3(bs, (u32) i | pv << 8, 5);
      cx[5] = vbx_h3(bs, pv | ot << 16, 6);
      cx[6] = vbx_h3(bs, pv | l1 << 16, 7);
      cx[7] = vbx_h3(bs, (u32) i | (u32) kc << 8, 8);
      cx[8] = vbx_h3(bs, pv | pv2 << 16, 9);
      cx[9] = vbx_h3(bs, l1 | ot << 16, 10);
      cx[10] = vbx_h3(bs, fp0 >> 2 | (u32) i << 8, 11);
      cx[11] = vbx_h3(bs, 0, 12);
      if (m->rfin && post < XK_FIN)
        cx[11] = vbx_h3(bs, m->rfin[kc * XK_FIN + post] | (u32) m->fhit << 8 |
                            (u32) i << 16, 12);
      oset(m, cx, XC_OC);
      cv = osym(m, m->e ? classes[i] : 0, cbk->ent, xb_cum(cbk), T_FCLS,
                pv != 0, 0);
      l1 = cv + 1;
    }
    classes[i] = cv;  m->fcl[kc][i] = (u16) MIN(cv + 1, 65535);
    cvv = cv;
    for (kk = 0; kk < (int) cd; kk++) {
      u32 pi = post + (u32) kk, lo = f->lo[pi], hi = f->hi[pi], val = 0;
      i32 bn = f->csb[c][cvv & ((1u << cs) - 1)];
      int pr = point((int) f->x[lo], fy[lo], fy[hi], (int) f->x[pi],
                     f->rdx[pi]), t;
      cvv >>= cs;
      if (bn >= 0) {
        vb_book * vb = s->bk + bn;
        u32 bs = T_FVAL | (u32) bn << 8, r1 = (u32) raw[pi - 1],
            r2 = pi > 3 ? (u32) raw[pi - 2] : 0,
            fp = pok ? (u32) vb_fold(pr, P[pi], range) + 1 : 0,
            fo = pook ? (u32) vb_fold(pr, PO[pi], range) + 1 : 0,
            fc = ook ? (u32) vb_fold(pr, O[pi], range) + 1 : 0,
            et = pok ? (u32) vb_fold(pr, moved(P, fy, f, pi, range), range) + 1
                     : 0,
            eo = ook ? (u32) vb_fold(pr, moved(O, fy, f, pi, range), range) + 1
                     : 0;
        cx[0] = vbx_h3(bs, pi, 1);
        cx[1] = vbx_h3(bs, r1, 2);
        cx[2] = vbx_h3(bs, et, 3);
        cx[3] = vbx_h3(bs, eo, 4);
        cx[4] = vbx_h3(bs, r1 | r2 << 8, 5);
        cx[5] = vbx_h3(bs, fo | pi << 16, 6);
        cx[6] = vbx_h3(bs, fp | r1 << 16, 7);
        cx[7] = vbx_h3(bs, (u32) raw[lo] | (u32) raw[hi] << 8, 8);
        cx[8] = vbx_h3(bs, (u32) pr, 9);
        cx[9] = vbx_h3(bs, eo | et << 11, 10);
        cx[10] = vbx_h3(bs, fo | fp << 11, 11);
        cx[11] = vbx_h3(bs, eo | fc << 11, 12);
        if (m->rfin && pi < XK_FIN)
          cx[8] = vbx_h3(bs, (u32) vb_fold(pr, MIN(m->rfin[kc * XK_FIN + pi],
                                                  range - 1), range) |
                             (u32) m->fhit << 10, 13);
        oset(m, cx, XC_OC);
        m->opv[0] = (int) et - 1;  m->opv[1] = (int) eo - 1;
        m->opv[2] = (int) fp - 1;
        if (m->rfin && pi < XK_FIN)
          m->opv[3] = vb_fold(pr, MIN(m->rfin[kc * XK_FIN + pi], range - 1),
                              range);
        m->opv[4] = (int) fc - 1;
        val = osym(m, m->e ? y[pi] : 0, vb->ent, xb_cum(vb), T_FVAL, (u32) bn,
                   (u32) (fp > 1) + 2 * (u32) (fc > 1));
      }
      y[pi] = val;  raw[pi] = (short) MIN(val, 32767);
      t = val ? vb_unfold(pr, (int) MIN(val, 32767), range) : pr;
      fy[pi] = (short) CLAMP(t, 0, range - 1);
      xk_fhit(m, kc, pi, fy[pi]);
      if (val) step2[lo] = step2[hi] = step2[pi] = 1;
    }
    post += cd);
  { int lx = 0, ly = fy[0] * (int) f->mult, xx, n = F->n;
    for (i = 1; i < (int) f->posts; i++) {
      u32 pi = f->srt[i];
      int hx, hy;
      if (!step2[pi]) continue;
      hx = (int) f->x[pi];  hy = fy[pi] * (int) f->mult;
      if (hx > lx) {
        int dy = hy - ly, ady = ABS(dy), adx = hx - lx,
            qs = ady / adx, rs = ady % adx, q = 0, r = 0;
        for (xx = lx; xx < hx && xx < n; xx++) {
          int t = dy < 0 ? ly - q : ly + q;
          F->flo[kc][xx] = (u8) CLAMP(t, 0, 255);
          q += qs;  r += rs;
          if (r >= adx) { r -= adx;  q++; }
        }
      }
      lx = hx;  ly = hy;
    }
    for (xx = lx; xx < n; xx++) F->flo[kc][xx] = (u8) CLAMP(ly, 0, 255); }
  if (m->ring) {
    const int w = m->nch > 1 ? XK_SG / 2 : XK_SG;
    Fi((int) MIN(f->posts, XK_FIN), m->fin[kc][i] = (u8) fy[i]);
    if (kc < 2) Fi((int) MIN(f->posts, (u32) w), m->ksg[kc * w + i] = (u8) fy[i]);
  }
  return 1;
}

static vba_lsq * xl_row(vbx * m, int c) {
  if (!m->ls[m->bf][c])
    m->ls[m->bf][c] = xcalloc((sz) m->lsn / XC_LSL, sizeof (vba_lsq));
  return m->ls[m->bf][c];
}

static i32 * xl_blk(vbx * m, int c, int j) {
  return m->rg + ((sz) c * (m->lsn / XC_LSL) + (sz) (j / XC_LSL)) * XC_NR *
                 XC_LSL;
}

static int64_t xl_rg(const xfr * X, int c, int j, int fl) {
  return X->valid && j >= 0 && j < X->n
       ? vb_rat(X->lr[c][j], (int) X->flo[c][j] - fl) : 0;
}

static void xl_regs(const vbx * m, int c, int j, int fl, i32 * r) {
  static const int OFF[5] = { 0, -1, 1, -2, 2 };
  const xfr * P = m->f + m->pi[m->bf], * P2 = m->f + m->p2[m->bf],
            * P3 = m->f + m->p3[m->bf];
  const int o = m->nch == 2 ? c ^ 1 : -1;
  int64_t v[XC_NR];
  int i, k;
  Fi(5,
    v[2 * i] = xl_rg(P, c, j + OFF[i], fl);
    v[2 * i + 1] = xl_rg(P2, c, j + OFF[i], fl));
  v[10] = xl_rg(P3, c, j, fl);
  v[11] = o >= 0 ? xl_rg(P, o, j, fl) : 0;
  Fk(XC_NR, r[k * XC_LSL] = (i32) vb_clip24(v[k]));
}

static void xl_pred(const vba_lsq * s, const i32 * r, i32 * out) {
  int i, j;
  Fj(XC_LSL,
    int64_t o = 0, mx = 0, tr = 0;
    Fi(XC_NR,
      const int64_t v = r[i * XC_LSL + j];
      tr += s->a[i * (i + 3) / 2][j];
      o += v * s->w[i][j];  mx = MAX(mx, ABS(v)));
    o >>= 14;
    out[j] = tr > 0 ? (i32) CLAMP(o, -3 * mx, 3 * mx) : 0);
}

static int xl_lim(const vbx * m, int n) {
  const int w = m->lsw[m->bf];
  if (m->opt & XO_LSA)
    return m->lsa && w >= XT_WARM ? MIN(n, m->lsn) : 0;
  return MIN(n, w < XC_LSWARM ? MIN(m->lsn, XC_LSLO) : m->lsn);
}

static INLINE int64_t scl(const xfr * X, const xfr * F, int c, int j) {
  return vb_rat(X->lr[c][j], (int) X->flo[c][j] - (int) F->flo[c][j]);
}

void vbx_ready(vbx * m) {
  const xfr * F = m->f + m->ci, * P = m->f + m->pi[m->bf],
            * P2 = m->f + m->p2[m->bf];
  const int n = F->n, ln = xl_lim(m, n), full = !(m->opt & XO_LSA),
            sw = full && m->tq < XT_ON * 16 ? 2 : 1;
  int i, j, k;
  Fi(XC_CH,
    m->oc[i] = m->role[i] ? m->partner[i] : i > 0 ? i - 1
             : m->nch > 1 ? 1 : -1);
  m->pcok = P->valid && P2->valid && P->n == n && P2->n == n;
  m->giv = ln || !(m->opt & XO_LEAN);
  m->snc = m->giv || m->lsp ? XC_SNC : XC_SNL;
  m->any = 0;
  Fi(m->nch, m->any |= m->used[i]);
  if (m->ring && m->any) {
    int rf[XK_FKR], so[XK_FKR];
    vbx_coarse(m->ksg, m->kcg);
    m->fkn = m->k->find(m, m->ksg, NULL, m->cand, XK_FKR, rf, so);
    if (m->fkn) m->cand = rf[0];
    Fi(m->fkn,
      m->fnp[i] = m->hp[rf[i] & (XK_HMAX - 1)].np;
      m->fkc[i] = xk_blob(m, rf[i]) + m->nch * XK_FIN);
    Fi(m->nch, m->chit[i] = 4);
  }
  if (!m->pcok) {
    Fi(m->nch,
      Fj(n, m->pl[i][j + XC_PAD] = XC_Z0);
      memset(m->ps[i] + XC_PAD, 0, (sz) n * sizeof **m->ps));
    return;
  }
  Fi(m->nch,
    vba_lsq * s = ln ? xl_row(m, i) : NULL;
    const int64_t * tn = m->tn[m->bf][i], * td = m->td[m->bf][i];
    Fj(ln,
      i32 * b = xl_blk(m, i, j);
      const int t = j % XC_LSL, j0 = j - t;
      xl_regs(m, i, j, F->flo[i][j], b + t);
      if (t != XC_LSL - 1) continue;
      if (F->used[i] && (full || !((m->lsk[m->bf] + j / XC_LSL) & 1)))
        vba_lspred(s + j / XC_LSL, (const i32 (*)[XC_LSL]) b, m->pc[i] + j0,
                   sw);
      else if (F->used[i]) xl_pred(s + j / XC_LSL, b, m->pc[i] + j0);
      else memset(m->pc[i] + j0, 0, XC_LSL * sizeof **m->pc);
      Fk(XC_LSL,
        const int64_t te = s[j / XC_LSL].te[k], tx = s[j / XC_LSL].tx[k];
        const int l = xl_lv((uint64_t) te * 3 >> 5) / 2 - XC_GL0;
        m->gg[i][j0 + k] = (u8) (tx <= 0 ? 8 : te >= tx ? 0 : te < tx / 64 ? 7
                         : te < tx / 16 ? 6 : te < tx / 8 ? 5 : te < tx / 4 ? 4
                         : te < tx / 2 ? 3 : 2);
        m->gl[i][j0 + k] = (i16) CLAMP(l, 0, XC_GLN - 1)));
    memcpy(m->gl[i] + ln, m->el[m->bf][i] + ln, (sz) (n - ln) * sizeof **m->gl);
    memset(m->gg[i] + ln, XC_NOGG, (sz) (n - ln));
    if (!F->used[i]) {
      memset(m->pc[i] + ln, 0, (sz) (n - ln) * sizeof **m->pc);
      continue;
    }
    for (j = ln; j < n; j++) {
      const int64_t sn = tn[j], sd = td[j];
      int64_t a = sd > 0 ? sn / ((sd >> 14) + 1) : 0, v;
      a = CLAMP(a, -32768, 32768);
      v = sd > 0 ? (a * scl(P, F, i, j) >> 14) - scl(P2, F, i, j) : 0;
      m->pc[i][j] = (i32) CLAMP(v, -(1 << 28), 1 << 28);
    });
  Fi(m->nch, memcpy(m->pu[i], m->pc[i], (sz) n * sizeof **m->pc));
  Fi(m->nch,
    int a = m->partner[i];
    if (m->role[i] != 1) continue;
    Fj(n,
      i32 l = m->pc[i][j], r = m->pc[a][j];
      m->pc[i][j] = ABS(l) > ABS(r) ? l : r;
      m->pc[a][j] = ABS(l) > ABS(r) ? (l > 0 ? l - r : r - l)
                                    : (r > 0 ? l - r : r - l)));
  Fi(m->nch,
    Fj(n,
      int x = vbx_lvl(m->pc[i][j]);
      m->pl[i][j + XC_PAD] = (i16) (x + XC_Z0);
      m->ps[i][j + XC_PAD] = (i16) (m->pc[i][j] < 0 ? -x : x)));
}

static u32 magq(u32 v) {
  u32 l, r;
  if (v <= 3) return v ? (v & 1) + 1 : 0;
  l = blr_ilog(v) - 2;
  r = 2 * l + (v >> l & 1) + 1;
  return MIN(r, 31);
}

static u32 xclass(vbx * m, xres * R, const xsub * q, int c, int oc, u32 part,
                  u32 k, u32 pre, u32 val) {
  const xfr * F = m->f + m->ci;
  const vb_res * r = q->r;
  const int bf = m->bf;
  const u8 * C = m->rcl[c] + XC_PPAD, * P = m->prcl[bf][c] + XC_PPAD;
  const int pp = (int) MIN(part, XC_NPART - 1);
  u32 ppv = P[pp], pc1 = C[pp - 1],
      pc2 = C[pp - 2], pn = P[pp - 1] + 64u * P[pp + 1],
      ocl = oc >= 0 ? m->rcl[oc][XC_PPAD + pp] : 0, pe = magq(m->pe[bf][c][pp]),
      ncl = R->ncl, lo = 0, hi = ncl, node = 1, lvl = 0, qm = 0, row, cx[XC_OC],
      rc = 0,
      bs = vbx_h3(r->cbook | (u32) bf << 8 | (u32) (q->il != 0) << 9, 55, 21),
      j0 = r->beg + part * r->psz, j1 = j0 + r->psz, b;
  u16 * nc;
  if (q->il) { j0 /= q->il;  j1 /= q->il; }
  if (j1 > (u32) F->n) j1 = (u32) F->n;
  if (j0 < j1) lvl = F->flo[c][(j0 + j1) / 2];
  if (m->pcok) {
    uint64_t e = 0;
    u32 t, nt = q->il ? MIN(q->il, XC_CH) : 1;
    for (t = 0; t < nt; t++) {
      const i32 * a = m->pc[q->il ? q->ch[t] : c];
      for (b = j0; b < j1; b++) e += (uint64_t) ABS(a[b]) >> 8;
    }
    qm = magq((u32) MIN(e, 0x7FFFFFFF)) + 1;
  }
  cx[0] = vbx_h3(bs, ppv, 1);
  cx[1] = vbx_h3(bs, ppv | pc1 << 8, 2);
  cx[2] = vbx_h3(bs, pc1 | pc2 << 8, 3);
  cx[3] = vbx_h3(bs, ppv | pn << 8, 4);
  cx[4] = vbx_h3(bs, ocl | ppv << 8, 5);
  cx[5] = vbx_h3(bs, pe | ppv << 8, 6);
  cx[6] = vbx_h3(bs, pe | lvl >> 3 << 8, 7);
  cx[7] = vbx_h3(bs, (u32) pp | ppv << 16, 8);
  cx[8] = vbx_h3(bs, k | pre << 4, 12);
  cx[9] = vbx_h3(bs, lvl >> 4 | ppv << 8 | pc1 << 16, 14);
  cx[10] = vbx_h3(bs, pe | pc1 << 8, 15);
  cx[11] = vbx_h3(bs, qm | pe << 8, 16);
  if (m->fkn) {
    u32 t2 = 0;
    int i;
    rc = part < (u32) m->fnp[0] ? m->fkc[0][c * m->fnp[0] + (int) part] : 0;
    Fi(m->fkn,
      t2 += part < (u32) m->fnp[i] ? m->fkc[i][c * m->fnp[i] + (int) part] : 0);
    cx[0] = vbx_h3(bs, ppv | rc << 8, 1);
    cx[3] = vbx_h3(bs, t2 * 2 / (u32) m->fkn | pc1 << 8, 17);
    cx[11] = vbx_h3(bs, rc | (u32) m->chit[c] << 8, 16);
  }
  oset(m, cx, XC_OC);
  row = R->m[0] ? k : 0;
  if (!R->nc[row])
    R->nc[row] = xcalloc((sz) (R->m[0] ? R->pw[row] : 1) * R->nn, sizeof (u16));
  nc = R->nc[row] + (sz) (R->m[0] ? pre : 0) * R->nn;
  while (hi - lo > 1) {
    u32 mid = (lo + hi + 1) / 2, pr = nc[node];
    int bit, sel = S_CLASS + (int) (node & 15) + 16 * (int) (pe >> 2);
    if (!pr) {
      const uint64_t * pm = R->m[0] ? R->m[k + 1] + (sz) pre * ncl : NULL;
      uint64_t a = 0, e = 0;
      u32 t;
      for (t = lo; t < mid; t++) a += pm ? pm[t] : 1;
      for (t = mid; t < hi; t++) e += pm ? pm[t] : 1;
      pr = nc[node] = (u16) (!a ? ZN_HI : !e ? ZN_LO : pclamp(vb_pfrac(e, a)));
    }
    if (pr == ZN_HI) { lo = mid;  node = node * 2 + 1;  continue; }
    if (pr == ZN_LO) { hi = mid;  node = node * 2;  continue; }
    bit = m->k->obit(m, val >= mid, node, cm_str16[pr], MIN(sel, S_CLMAX),
                     (int) (ppv * 16 + (node & 15)),
                     512 + (int) ((r->cbook & 15) * 16 + (node & 15)));
    if (bit) lo = mid;
    else hi = mid;
    node = node * 2 + (u32) bit;
  }
  if (part < XC_NPART) m->rcl[c][XC_PPAD + part] = (u8) (lo + 1);
  if (m->fkn)
    m->chit[c] = rc == lo + 1 && part < (u32) m->fnp[0] ? MIN(m->chit[c] + 1, 7)
                                                        : m->chit[c] >> 1;
  return lo;
}

void vbx_classes(vbx * m, xsub * q) {
  xres * R = xr_get(m, q->r, q->cb);
  u32 pc, j, k;
  for (pc = 0; pc < q->np; pc += q->pv)
    Fj(q->vch,
      u32 pre = 0, * cl = q->cl + j * q->w + pc;
      Fk(q->pv,
        cl[k] = xclass(m, R, q, q->ch[q->il ? 0 : j],
                       !q->il && j ? q->ch[j - 1] : -1, pc + k, k, pre,
                       m->e ? cl[k] : 0);
        pre = pre * R->ncl + cl[k]));
}

void vbx_near(vbx * m, const xsub * subs, u32 ns) {
  const int n = m->n, w = ns && (subs[0].il || m->nch < 2) ? XK_SG : XK_SG / 2;
  int sco[XK_KR], i, j, k, c, mx = 0;
  u16 t[XC_BIN];
  if (m->ring && m->any) {
    Fi(XK_SG / w,
      Fj(w, m->ksg[XK_SG + i * w + j] = (u8) (m->rcl[i][XC_PPAD + j] * XK_CLS)));
    vbx_coarse(m->ksg + XK_SG, m->kcg + XK_CG);
    m->kn = m->k->find(m, m->ksg, m->ksg + XK_SG, m->cand, XK_KR, m->kref, sco);
  }
  if (!m->kn) {
    if (m->rmw) Fi(m->nch, Fj(XC_LW, m->rm[i][j] = XK_NONE));
    m->rmw = 0;
    return;
  }
  m->rmw = 1;
  m->kcur = 0;
  m->hr = sco[0] >= XK_HFAR ? XK_HR_LO
        : sco[0] < XK_HNEAR ? XK_HR_HI : XK_HR_MID;
  Fk(m->kn,
    const xkept * h = m->hp + (m->kref[k] & (XK_HMAX - 1));
    m->kb[k] = (const i8 *) xk_blob(m, m->kref[k]) + m->nch * (XK_FIN + h->np);
    m->kbn[k] = MIN((int) h->n, n);  m->kh[k] = 0;
    mx = MAX(mx, m->kbn[k]));
  Fi(m->nch,
    i16 * rm = m->rm[i] + XC_PAD;
    memset(t, 0, (sz) mx * sizeof *t);
    Fk(m->kn,
      const i8 * b = m->kb[k] + i * m->kbn[k];
      Fj(m->kbn[k], t[j] = (u16) (t[j] + ABS(b[j]))));
    Fj(mx,
      c = (int) ((u32) t[j] * XK_MEAN / (u32) m->kn);
      rm[j] = (i16) (t[j] ? vbx_lg[MIN(c, XC_LGMAX)] + XK_NONE : XK_NONE));
    for (j = mx; j < n + XC_PAD; j++) rm[j] = XK_NONE);
}

static int xk_like(const i8 * a, const i8 * b, int n) {
  int i, g = 0;
  Fi(n, g += a[i] != b[i] ? -1 : a[i] ? 4 : 0);
  return g;
}

static void xk_vote(vbx * m, const xsub * q, u32 pc) {
  const vb_res * r = q->r;
  u32 b0 = r->beg + pc * r->psz, b1 = b0 + r->psz, t,
      nt = q->il ? MIN(q->il, XC_CH) : q->vch;
  int k, best = 0;
  if (q->il) { b0 /= q->il;  b1 /= q->il; }
  Fk(m->kn,
    const int e = MIN((int) b1, m->kbn[k]);
    int g = 0;
    if ((int) b0 < e)
      for (t = 0; t < nt; t++) {
        const int ch = q->ch[t];
        g += xk_like(m->q8[ch] + XC_PAD + b0, m->kb[k] + ch * m->kbn[k] + b0,
                     e - (int) b0);
      }
    m->kh[k] += g * 16 - m->kh[k] / 8;
    if (m->kh[k] > m->kh[best]) best = k);
  if (best != m->kcur && m->kh[best] > m->kh[m->kcur] + XK_SWAP) {
    m->kcur = best;  m->hr = MAX(m->hr, XK_HR_MID);
  }
}

static void xk_keep(vbx * m) {
  const int h = m->nh & (XK_HMAX - 1), nch = m->nch;
  int n = (m->n + XK_BLK - 1) & ~(XK_BLK - 1), np = 0, i, j, c;
  u32 len;
  u8 * b;
  n = MIN(n, XC_BIN);
  for (; n > 0; n -= XK_BLK) {
    int any = 0;
    Fi(nch, for (j = n - XK_BLK; j < n; j++) any |= m->q8[i][XC_PAD + j]);
    if (any) break;
  }
  Fi(nch,
    int e = XC_NPART;
    while (e > 0 && !m->rcl[i][XC_PPAD + e - 1]) e--;
    np = MAX(np, e));
  len = (u32) nch * (u32) (XK_FIN + np + n);
  if ((m->head & (XK_RING - 1)) + len > XK_RING)
    m->head = (m->head | (XK_RING - 1)) + 1;
  m->hp[h].off = m->head;  m->hp[h].n = (u16) n;  m->hp[h].np = (u16) np;
  m->hp[h].kind = (u8) m->kind;  m->hp[h].nch = (u8) nch;
  b = m->ring + (m->head & (XK_RING - 1));
  m->head += len;
  memcpy(m->sig + (sz) h * XK_SG, m->ksg, XK_SG);
  memcpy(m->sic + (sz) h * XK_SG, m->ksg + XK_SG, XK_SG);
  vbx_coarse(m->ksg, m->kcg);  vbx_coarse(m->ksg + XK_SG, m->kcg + XK_CG);
  memcpy(m->cg + (sz) h * XK_CG, m->kcg, XK_CG * sizeof *m->cg);
  memcpy(m->cgc + (sz) h * XK_CG, m->kcg + XK_CG, XK_CG * sizeof *m->cg);
  for (c = 0; c < nch; c++, b += XK_FIN) memcpy(b, m->fin[c], XK_FIN);
  for (c = 0; c < nch; c++, b += np) memcpy(b, m->rcl[c] + XC_PPAD, (sz) np);
  for (c = 0; c < nch; c++, b += n) memcpy(b, m->q8[c] + XC_PAD, (sz) n);
  m->rlast = m->kn ? m->kref[m->kcur] : m->any ? -1 : m->cand;
  m->nh++;
  m->hlo = MAX(m->hlo, m->nh - XK_HMAX + 1);
  while (m->hlo < m->nh &&
         m->head - m->hp[m->hlo & (XK_HMAX - 1)].off > XK_RING) m->hlo++;
  if (m->nh >= XK_REBASE) {
    const int d = m->hlo & ~(XK_HMAX - 1);
    m->nh -= d;  m->hlo -= d;
    m->rlast = m->rlast >= d ? m->rlast - d : -1;
  }
}

void vbx_note(vbx * m, const vb_book * b, u32 ch, u32 c, i32 d) {
  const int cc = (int) MIN(ch, XC_CH - 1), j = (int) MIN(c, XC_BIN - 1) + XC_PAD;
  int64_t r = m->acc[cc][j] + (int64_t) d * vb_bdel(b);
  int x;
  if (!d) return;
  r = CLAMP(r, -0x3FFFFFFF, 0x3FFFFFFF);
  m->acc[cc][j] = (i32) r;
  x = vbx_lvl(r);
  m->cu[cc][j] = (i16) (x + XC_Z0);  m->sc[cc][j] = (i16) (r < 0 ? -x : x);
  r /= XK_ONE;
  m->q8[cc][j] = (i8) CLAMP(r, -127, 127);
}

void vbx_values(vbx * m, const vb_setup * s, xsub * subs, u32 ns, u32 * sym) {
  u32 i, j, pc, ps, b, nsym = 0;
  Fi(ns,
    xsub * q = subs + i;
    const vb_res * r = q->r;
    xpart g;
    signed char xr[XC_CH], pos[XC_CH];
    const u32 nq = q->il ? MIN(q->il, XC_CH) : MIN(q->vch, XC_CH);
    memset(xr, -1, sizeof xr);  memset(pos, -1, sizeof pos);
    Fj(nq, if (q->ch[j] < XC_CH) pos[q->ch[j]] = (signed char) j);
    Fj(XC_CH,
      const int x = m->xref[j];
      if (pos[j] >= 0 && x >= 0 && pos[x] >= 0 && pos[x] < pos[j])
        xr[j] = (signed char) x);
    g.xr = xr;
    g.bf = m->bf;  g.nch = q->il ? (int) q->il : 1;  g.psz = (int) r->psz;
    for (pc = 0; pc < q->np; pc++) {
      for (ps = 0; ps < r->npass; ps++)
        Fj(q->vch,
          const u32 * cl = q->cl + j * q->w;
          i32 bn = r->book[cl[pc]][ps];
          vb_book * bk;
          xbook * B;
          u32 n, st = 1;
          if (bn < 0) continue;
          bk = s->bk + bn;
          if (r->type) n = (r->psz + bk->dim - 1) / bk->dim;
          else st = n = r->psz / bk->dim;
          g.chs = q->il ? q->ch : q->ch + j;
          nsym += n;
          if (bk->odd) {
            m->tree(m->tz, r, bk, ps, r->beg + pc * r->psz, q->il, g.chs,
                    sym + q->off[(ps * q->vch + j) * q->np + pc], n);
            continue;
          }
          B = xb_res(m, bk);
          g.book = (int) B->id;  g.pass = (int) ps;
          g.posp = g.nzp = g.mxp = 0;
          m->k->part(m, bk, &g, sym + q->off[(ps * q->vch + j) * q->np + pc], n,
                     r->beg + pc * r->psz, st, r->type ? bk->dim : 1));
        if (m->kn > 1) xk_vote(m, q, pc);
      }
    Fj(q->vch,
      const int c = q->ch[q->il ? 0 : j];
      u32 nt = q->il ? MIN(q->il, XC_CH) : 1, t;
      memcpy(m->prcl[m->bf][c], m->rcl[c], sizeof m->rcl[c]);
      for (pc = 0; pc < q->np && pc < XC_NPART; pc++) {
        u32 j0 = r->beg + pc * r->psz, j1 = j0 + r->psz;
        uint64_t e = 0;
        if (q->il) { j0 /= q->il;  j1 /= q->il; }
        if (j1 > (u32) m->n) j1 = (u32) m->n;
        for (t = 0; t < nt; t++) {
          const i32 * a = m->acc[q->il ? q->ch[t] : c] + XC_PAD;
          for (b = j0; b < j1; b++) e += (uint64_t) ABS(a[b]) >> 8;
        }
        m->pe[m->bf][c][pc] = (u32) MIN(e, 0x7FFFFFFF);
      }));
  if (m->ring)
    m->credit = (int) MIN((uint64_t) m->credit + XK_CRPK +
                          (uint64_t) XK_CRSYM * nsym, XK_CRMAX);
}

static void xl_tone(vbx * m, const xfr * F) {
  const int n = MIN(F->n, XC_LSLO);
  int64_t a = 0, e = 0;
  int i, j;
  Fi(m->nch,
    const i32 * x = F->lr[i], * p = m->pu[i];
    if (!m->used[i]) continue;
    Fj(n, a += ABS((int64_t) x[j]);  e += ABS((int64_t) x[j] - p[j])));
  a >>= 8;
  if (!a) return;
  e /= a;
  m->tq += (int) MIN(e, 4 * XT_ONE) - m->tq / 16;
  m->tfr++;
  m->ttn += m->tq < XT_ON * 16;
  if (!(m->opt & XO_LSA)) return;
  if (!m->lsa && m->tq < XT_ON * 16) {
    m->lsa = 1;
    m->lsw[0] = m->lsw[1] = 0;
  } else if (m->lsa && m->tq > XT_OFF * 16) m->lsa = 0;
}

int vbx_tonal(const vbx * m) { return m->ttn > m->tfr / 2; }

void vbx_frame_end(vbx * m) {
  xfr * F = m->f + m->ci, * P = m->f + m->pi[m->bf],
      * P2 = m->f + m->p2[m->bf];
  const int bf = m->bf, n = F->n, old = m->p3[bf],
            la = m->lsa ? MIN(n, m->lsn) : 0, ln = xl_lim(m, n);
  int i, j;
  Fi(m->nch,
    if (m->role[i] != 2)
      Fj(n,
        i32 lv = m->acc[i][j + XC_PAD], rv = 0;
        if (m->role[i] == 1) {
          int a = m->partner[i];
          vb_uncouple(lv, m->acc[a][j + XC_PAD], &lv, &rv);
          F->lr[a][j] = F->used[a] ? rv : 0;
        }
        F->lr[i][j] = F->used[i] ? lv : 0));
  if (la && P->valid && P2->valid && P->n == n && P2->n == n) {
    Fi(m->nch,
      vba_lsq * s = xl_row(m, i);
      for (j = 0; j < la; j += XC_LSL, s++) {
        i32 x0[XC_LSL], e[XC_LSL], * b = xl_blk(m, i, j);
        int k;
        Fk(XC_LSL,
          if (j >= ln || !m->pcok)
            xl_regs(m, i, j + k, F->flo[i][j + k], b + k);
          x0[k] = (i32) vb_clip24(F->lr[i][j + k]);
          e[k] = x0[k] - (m->pcok ? m->pu[i][j + k] : 0));
        vba_lsacc(s->a, s->b, s->te, s->tx, (const i32 (*)[XC_LSL]) b, x0, e);
      });
    if (m->lsw[bf] < XC_LSWARM) m->lsw[bf]++;
    m->lsk[bf]++;
  }
  if (m->pcok) xl_tone(m, F);
  if (m->pcok)
    Fi(m->nch,
      i16 * el = m->el[bf][i];
      if (!m->used[i]) continue;
      for (j = ln; j < n; j++) {
        const int l = vbx_lvl((int64_t) m->acc[i][j + XC_PAD] - m->pc[i][j]);
        el[j] = (i16) (el[j] < 0 ? l : el[j] + ((l - el[j]) >> XC_ELS));
      });
  if (P->valid && P2->valid && P->n == n && P2->n == n)
    Fi(m->nch,
      int64_t * tn = m->tn[bf][i], * td = m->td[bf][i];
      for (j = ln; j < n; j++) {
        const int64_t x0 = vb_clip24(F->lr[i][j]),
                      x1 = vb_clip24(scl(P, F, i, j)),
                      x2 = vb_clip24(scl(P2, F, i, j));
        tn[j] += (x0 + x2) * x1 - (tn[j] >> XC_TTS);
        td[j] += x1 * x1 - (td[j] >> XC_TTS);
      });
  Fi(m->nch,
    i16 * fa = m->fa[bf][i] + XC_PAD, * fx = m->fx[bf][i] + XC_PAD;
    const i16 * sc = m->sc[i] + XC_PAD;
    memcpy(m->pq[bf][i], m->cu[i], (sz) (n + 2 * XC_PAD) * sizeof **m->cu);
    memcpy(m->s2[bf][i], m->s1[bf][i], (sz) (n + 2 * XC_PAD) * sizeof **m->cu);
    memcpy(m->s1[bf][i], m->sc[i], (sz) (n + 2 * XC_PAD) * sizeof **m->cu);
    Fj(n,
      int x = ABS(sc[j]), l = (x + (x ? 128 : 0) + XC_FLV(F->flo[i][j])) * 8;
      fa[j] = (i16) (fa[j] + ((l - fa[j]) >> 3));
      fx[j] = (i16) (fa[j] >> 3)));
  if (m->nch > 2 || (m->nch == 2 && !m->role[0] && !m->role[1]))
    Fi(m->nch,
      int best = -1, bs = XX_MIN;
      Fj(i,
        const i8 * a = m->q8[i] + XC_PAD, * b = m->q8[j] + XC_PAD;
        int k, eq = 0, tot = 0;
        Fk(n, tot += (a[k] | b[k]) != 0;  eq += a[k] == b[k] && a[k]);
        if (tot >= XX_TOT)
          m->xs[i][j] = (u8) (m->xs[i][j] + (255 * eq / tot - m->xs[i][j]) / 2);
        if (m->xs[i][j] > bs) { bs = m->xs[i][j];  best = j; });
      m->xref[i] = (signed char) best);
  Fi(XC_CH,
    m->p2used[bf][i] = m->pused[bf][i];  m->p2fno[bf][i] = m->pfno[bf][i];
    m->pused[bf][i] = m->used[i];  m->pfno[bf][i] = m->fno[i];
    if (!m->used[i]) continue;
    memcpy(m->p2fy[bf][i], m->pfy[bf][i], sizeof m->fy[i]);
    memcpy(m->pfy[bf][i], m->fy[i], sizeof m->fy[i]);
    Fj(VB_MAXPART,
      m->p2fcl[bf][i][j] = m->pfcl[bf][i][j];
      m->pfcl[bf][i][j] = m->fcl[i][j]);
    memcpy(m->praw[bf][i], m->fraw[i], sizeof m->fraw[i]));
  m->p3[bf] = m->p2[bf];  m->p2[bf] = m->pi[bf];  m->pi[bf] = m->ci;
  m->ci = old;
  if (m->ring) xk_keep(m);
}
