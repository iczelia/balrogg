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

/*  balrogg as a 7-Zip codec: one method, BLR, whose encoder and decoder
    are ICompressCoder objects over the frame coder.  Written in C with
    hand-made COM vtables; no virtual destructor, which is what 7-Zip on
    Windows and 7-Zip 23 and later on Linux expect.

      7z a -m0=BLR -m1=LZMA2 music.7z music/
      7z a -m0=BLR:x=12 -m1=LZMA2 ...      effort 12

    The method ID is 0x037F62, in 7-Zip's experimental 03 7F range and
    outside 0x037F00-0x037F5F.  */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#define BLR_ALLOW_FREE 1
#include "frame.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#define B7_API __declspec(dllexport) HRESULT WINAPI
#define B7_CALL STDMETHODCALLTYPE
#else
#include <wchar.h>
typedef int32_t HRESULT;
typedef uint32_t ULONG;
typedef uint32_t PROPID;
typedef uint16_t VARTYPE;
typedef int16_t VARIANT_BOOL;
typedef wchar_t * BSTR;
typedef struct { uint32_t Data1;  uint16_t Data2, Data3;  uint8_t Data4[8]; } GUID;
typedef struct {
  VARTYPE vt;
  uint16_t wReserved1, wReserved2, wReserved3;
  union {
    int8_t cVal;  uint8_t bVal;  int16_t iVal;  uint16_t uiVal;
    int32_t lVal;  uint32_t ulVal;  int64_t hVal;  uint64_t uhVal;
    VARIANT_BOOL boolVal;  BSTR bstrVal;  void * p;
  } u;
} PROPVARIANT;
#define B7_API __attribute__((visibility("default"))) HRESULT
#define B7_CALL
#define S_OK ((HRESULT) 0)
#define S_FALSE ((HRESULT) 1)
#define E_NOTIMPL ((HRESULT) 0x80004001L)
#define E_NOINTERFACE ((HRESULT) 0x80004002L)
#define E_ABORT ((HRESULT) 0x80004004L)
#define E_FAIL ((HRESULT) 0x80004005L)
#define E_OUTOFMEMORY ((HRESULT) 0x8007000EL)
#define E_INVALIDARG ((HRESULT) 0x80070057L)
#define CLASS_E_CLASSNOTAVAILABLE ((HRESULT) 0x80040111L)
#define VT_EMPTY 0
#define VT_BSTR 8
#define VT_BOOL 11
#define VT_UI4 19
#define VT_UI8 21
#define VARIANT_TRUE ((VARIANT_BOOL) -1)
#endif

#ifdef _WIN32
#define PV_UL(v) ((v)->ulVal)
#define PV_UH(v) ((v)->uhVal.QuadPart)
#define PV_BOOL(v) ((v)->boolVal)
#define PV_BSTR(v) ((v)->bstrVal)
#else
#define PV_UL(v) ((v)->u.ulVal)
#define PV_UH(v) ((v)->u.uhVal)
#define PV_BOOL(v) ((v)->u.boolVal)
#define PV_BSTR(v) ((v)->u.bstrVal)
#endif

#define B7_ID 0x037F62u
#define B7_NAME "BLR"
#define B7_PROPS_VERSION BLRF_VERSION

/*  7-Zip's IIDs: {23170F69-40C1-278A-0000-00yy00xx0000}.  */
static int iid7(const GUID * g, int yy, int xx) {
  static const uint8_t Z[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
  return g->Data1 == 0x23170F69u && g->Data2 == 0x40C1 &&
         g->Data3 == 0x278A && !memcmp(g->Data4, Z, 3) &&
         g->Data4[3] == yy && !g->Data4[4] && g->Data4[5] == xx &&
         !g->Data4[6] && !g->Data4[7];
}

static int iid_unknown(const GUID * g) {
  static const uint8_t D[8] = { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
  return !g->Data1 && !g->Data2 && !g->Data3 && !memcmp(g->Data4, D, 8);
}

#define I_SEQIN 3, 0x01
#define I_SEQOUT 3, 0x02
#define I_PROGRESS 4, 0x04
#define I_CODER 4, 0x05
#define I_SETPROPS 4, 0x20
#define I_SETDECPROPS 4, 0x22
#define I_WRITEPROPS 4, 0x23
#define I_SETMT 4, 0x25

/*  The interfaces 7-Zip hands over.  */
typedef struct seqin seqin;
typedef struct {
  HRESULT (B7_CALL * QueryInterface)(seqin *, const GUID *, void **);
  ULONG (B7_CALL * AddRef)(seqin *);
  ULONG (B7_CALL * Release)(seqin *);
  HRESULT (B7_CALL * Read)(seqin *, void *, uint32_t, uint32_t *);
} seqin_vt;
struct seqin { const seqin_vt * vt; };

typedef struct seqout seqout;
typedef struct {
  HRESULT (B7_CALL * QueryInterface)(seqout *, const GUID *, void **);
  ULONG (B7_CALL * AddRef)(seqout *);
  ULONG (B7_CALL * Release)(seqout *);
  HRESULT (B7_CALL * Write)(seqout *, const void *, uint32_t, uint32_t *);
} seqout_vt;
struct seqout { const seqout_vt * vt; };

typedef struct progress progress;
typedef struct {
  HRESULT (B7_CALL * QueryInterface)(progress *, const GUID *, void **);
  ULONG (B7_CALL * AddRef)(progress *);
  ULONG (B7_CALL * Release)(progress *);
  HRESULT (B7_CALL * SetRatioInfo)(progress *, const uint64_t *,
                                   const uint64_t *);
} progress_vt;
struct progress { const progress_vt * vt; };

/*  The coder object: one interface pointer per interface, and the state.  */
typedef struct coder coder;
typedef struct { const void * vt; } iface;

struct coder {
  iface i_coder, i_mt, i_props, i_wprops, i_dprops;
  volatile long refs;
  int enc, level, threads;
  size_t mem;  /* the budget in MiB, 0 for the default */
  int bad_props;
};

#define BASE(p, field) \
  ((coder *) (void *) ((char *) (p) - offsetof(coder, field)))

static HRESULT qi(coder * c, const GUID * iid, void ** out) {
  *out = NULL;
  if (iid_unknown(iid) || iid7(iid, I_CODER)) *out = &c->i_coder;
  else if (iid7(iid, I_SETMT)) *out = &c->i_mt;
  else if (c->enc && iid7(iid, I_SETPROPS)) *out = &c->i_props;
  else if (c->enc && iid7(iid, I_WRITEPROPS)) *out = &c->i_wprops;
  else if (!c->enc && iid7(iid, I_SETDECPROPS)) *out = &c->i_dprops;
  else return E_NOINTERFACE;
#ifdef _WIN32
  InterlockedIncrement(&c->refs);
#else
  __atomic_add_fetch(&c->refs, 1, __ATOMIC_ACQ_REL);
#endif
  return S_OK;
}

static ULONG addref(coder * c) {
#ifdef _WIN32
  return (ULONG) InterlockedIncrement(&c->refs);
#else
  return (ULONG) __atomic_add_fetch(&c->refs, 1, __ATOMIC_ACQ_REL);
#endif
}

static ULONG release(coder * c) {
#ifdef _WIN32
  long r = InterlockedDecrement(&c->refs);
#else
  long r = __atomic_sub_fetch(&c->refs, 1, __ATOMIC_ACQ_REL);
#endif
  if (!r) free(c);
  return (ULONG) r;
}

#define UNKNOWN(field) \
  static HRESULT B7_CALL field##_qi(void * p, const GUID * iid, void ** o) { \
    return qi(BASE(p, field), iid, o); } \
  static ULONG B7_CALL field##_addref(void * p) { \
    return addref(BASE(p, field)); } \
  static ULONG B7_CALL field##_release(void * p) { \
    return release(BASE(p, field)); }

UNKNOWN(i_coder)
UNKNOWN(i_mt)
UNKNOWN(i_props)
UNKNOWN(i_wprops)
UNKNOWN(i_dprops)

/* ------------------------------------------------------------ coding */

typedef struct { seqout * out;  HRESULT hr; } wctx;

static int write_out(void * p, const void * b, size_t n) {
  wctx * w = p;
  const char * s = b;
  while (n) {
    uint32_t k = n > 0x40000000u ? 0x40000000u : (uint32_t) n, done = 0;
    HRESULT hr = w->out->vt->Write(w->out, s, k, &done);
    if (hr != S_OK) { w->hr = hr;  return 1; }
    if (!done) { w->hr = E_FAIL;  return 1; }
    s += done;  n -= done;
  }
  return 0;
}

#define B7_BUF ((size_t) 1 << 20)

static HRESULT B7_CALL code(void * p, seqin * in, seqout * out,
                            const uint64_t * insize, const uint64_t * outsize,
                            progress * pr) {
  coder * c = BASE(p, i_coder);
  blrf_options o;
  wctx w;
  blrf * f;
  unsigned char * buf;
  HRESULT hr = S_OK;
  int e = BLRF_OK;
  uint64_t tin = 0;
  (void) insize;
  if (c->bad_props) return E_NOTIMPL;
  blrf_options_default(&o);
  o.level = c->level;  o.threads = c->threads;  o.memory_mib = c->mem;
  w.out = out;  w.hr = S_OK;
  if (!(buf = malloc(B7_BUF))) return E_OUTOFMEMORY;
  if (!(f = blrf_new(c->enc, &o, write_out, &w))) {
    free(buf);  return E_OUTOFMEMORY;
  }
  for (;;) {
    uint32_t got = 0;
    hr = in->vt->Read(in, buf, (uint32_t) B7_BUF, &got);
    if (hr != S_OK) break;
    if (!got) break;
    tin += got;
    if ((e = blrf_put(f, buf, got)) != BLRF_OK) break;
    if (pr) {
      uint64_t o2 = 0;
      blrf_stats(f, NULL, &o2, NULL, NULL);
      hr = pr->vt->SetRatioInfo(pr, c->enc ? &tin : &o2, c->enc ? &o2 : &tin);
      if (hr != S_OK) break;
    }
  }
  if (hr == S_OK && e == BLRF_OK) e = blrf_end(f);
  if (hr == S_OK && e == BLRF_OK && !c->enc && outsize) {
    uint64_t o2 = 0;
    blrf_stats(f, NULL, &o2, NULL, NULL);
    if (o2 != *outsize) e = BLRF_EDATA;
  }
  blrf_free(f);
  free(buf);
  if (hr != S_OK) return hr;
  switch (e) {
  case BLRF_OK: return S_OK;
  case BLRF_EWRITE: return w.hr != S_OK ? w.hr : E_FAIL;
  case BLRF_EMEM: return E_OUTOFMEMORY;
  case BLRF_EDATA: return S_FALSE;
  default: return E_FAIL;
  }
}

static HRESULT B7_CALL set_threads(void * p, uint32_t n) {
  coder * c = BASE(p, i_mt);
  c->threads = n < 1 ? 1 : n > 64 ? 64 : (int) n;
  return S_OK;
}

/*  Coder property IDs: kLevel, kNumThreads, and kUsedMemorySize (mem=)
    and kMemUse (memuse=) in bytes for the memory budget; the rest do not
    apply.  */
#ifdef B7_TRACE
#include <stdio.h>
#endif
#define K_MEM 2
#define K_THREADS 13
#define K_LEVEL 15
#define K_MEMUSE 21

static HRESULT B7_CALL set_props(void * p, const PROPID * ids,
                                 const PROPVARIANT * v, uint32_t n) {
  coder * c = BASE(p, i_props);
  uint32_t i;
  for (i = 0; i < n; i++) {
    uint64_t y;
    uint32_t x;
#ifdef B7_TRACE
    fprintf(stderr, "blr prop %u vt %u\n", (unsigned) ids[i], (unsigned) v[i].vt);
#endif
    if (v[i].vt == VT_UI4) y = PV_UL(&v[i]);
    else if (v[i].vt == VT_UI8) y = PV_UH(&v[i]);
    else continue;
    x = y > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t) y;
    if (ids[i] == K_MEM || ids[i] == K_MEMUSE) {
      y >>= 20;
      c->mem = y < 16 ? 16 : y > ((uint64_t) 1 << 30) ? (size_t) 1 << 30 : (size_t) y;
#ifdef B7_TRACE
      fprintf(stderr, "blr mem %lu MiB\n", (unsigned long) c->mem);
#endif
    } else if (ids[i] == K_LEVEL) {
      if (x > 20) return E_INVALIDARG;
      c->level = x ? (int) x : 1;
    } else if (ids[i] == K_THREADS) c->threads = x < 1 ? 1 : x > 64 ? 64 : (int) x;
  }
  return S_OK;
}

static HRESULT B7_CALL write_props(void * p, seqout * out) {
  unsigned char v = B7_PROPS_VERSION;
  uint32_t done = 0;
  HRESULT hr;
  (void) p;
  hr = out->vt->Write(out, &v, 1, &done);
  return hr != S_OK ? hr : done == 1 ? S_OK : E_FAIL;
}

static HRESULT B7_CALL set_dec_props(void * p, const unsigned char * d,
                                     uint32_t n) {
  coder * c = BASE(p, i_dprops);
  c->bad_props = n > 0 && d[0] != B7_PROPS_VERSION;
  return c->bad_props ? E_NOTIMPL : S_OK;
}

/*  Each vtable: QueryInterface, AddRef, Release and the one method.  */
typedef void (* fnp)(void);
typedef struct { fnp f[4]; } vt4;

#define VT(field, fn) { { (fnp) field##_qi, (fnp) field##_addref, \
                          (fnp) field##_release, (fnp) fn } }
static const vt4 VT_CODER = VT(i_coder, code);
static const vt4 VT_MT = VT(i_mt, set_threads);
static const vt4 VT_PROPS = VT(i_props, set_props);
static const vt4 VT_WPROPS = VT(i_wprops, write_props);
static const vt4 VT_DPROPS = VT(i_dprops, set_dec_props);

static HRESULT make(int enc, const GUID * iid, void ** out) {
  coder * c;
  HRESULT hr;
  *out = NULL;
  if (!iid7(iid, I_CODER) && !iid_unknown(iid)) return E_NOINTERFACE;
  if (!(c = calloc(1, sizeof *c))) return E_OUTOFMEMORY;
  c->i_coder.vt = &VT_CODER;  c->i_mt.vt = &VT_MT;
  c->i_props.vt = &VT_PROPS;  c->i_wprops.vt = &VT_WPROPS;
  c->i_dprops.vt = &VT_DPROPS;
  c->enc = enc;  c->level = 8;  c->threads = 1;
  c->refs = 0;
  hr = qi(c, iid, out);
  if (hr != S_OK) free(c);
  return hr;
}

/* ------------------------------------------------------- the exports */

static HRESULT put_bstr(PROPVARIANT * v, const void * bytes, uint32_t n) {
#ifdef _WIN32
  BSTR s = SysAllocStringByteLen((const char *) bytes, n);
  if (!s) return E_OUTOFMEMORY;
#else
  /*  7-Zip's own BSTR: a 32-bit byte count before the characters and a
      zero character after them, freed with free().  */
  size_t size = ((size_t) n + 2 * sizeof (wchar_t) - 1) &
                ~(sizeof (wchar_t) - 1);
  uint32_t * m = malloc(sizeof (uint32_t) + size);
  BSTR s;
  if (!m) return E_OUTOFMEMORY;
  *m = n;
  s = (BSTR) (void *) (m + 1);
  memset(s, 0, size);
  memcpy(s, bytes, n);
#endif
  v->vt = VT_BSTR;
  PV_BSTR(v) = s;
  return S_OK;
}

static HRESULT put_name(PROPVARIANT * v, const char * a) {
#ifdef _WIN32
  WCHAR w[16];
#else
  wchar_t w[16];
#endif
  size_t i, n = strlen(a);
  for (i = 0; i < n; i++) w[i] = (unsigned char) a[i];
  return put_bstr(v, w, (uint32_t) (n * sizeof w[0]));
}

static void clsid(GUID * g, int enc) {
  int i;
  g->Data1 = 0x23170F69u;  g->Data2 = 0x40C1;
  g->Data3 = enc ? 0x2791 : 0x2790;
  for (i = 0; i < 8; i++) g->Data4[i] = (uint8_t) ((uint64_t) B7_ID >> (8 * i));
}

B7_API GetNumberOfMethods(uint32_t * n);
B7_API GetMethodProperty(uint32_t index, PROPID id, PROPVARIANT * v);
B7_API CreateDecoder(uint32_t index, const GUID * iid, void ** out);
B7_API CreateEncoder(uint32_t index, const GUID * iid, void ** out);
B7_API CreateObject(const GUID * cls, const GUID * iid, void ** out);
B7_API GetModuleProp(PROPID id, PROPVARIANT * v);

B7_API GetNumberOfMethods(uint32_t * n) { *n = 1;  return S_OK; }

/*  NMethodPropID: kID 0, kName 1, kDecoder 2, kEncoder 3,
    kDecoderIsAssigned 7, kEncoderIsAssigned 8.  */
B7_API GetMethodProperty(uint32_t index, PROPID id, PROPVARIANT * v) {
  GUID g;
  if (index) return E_INVALIDARG;
  memset(v, 0, sizeof *v);
  switch (id) {
  case 0: v->vt = VT_UI8;  PV_UH(v) = B7_ID;  return S_OK;
  case 1: return put_name(v, B7_NAME);
  case 2: case 3: clsid(&g, id == 3);  return put_bstr(v, &g, sizeof g);
  case 7: case 8: v->vt = VT_BOOL;  PV_BOOL(v) = VARIANT_TRUE;  return S_OK;
  default: return S_OK;
  }
}

B7_API CreateDecoder(uint32_t index, const GUID * iid, void ** out) {
  if (index) return CLASS_E_CLASSNOTAVAILABLE;
  return make(0, iid, out);
}

B7_API CreateEncoder(uint32_t index, const GUID * iid, void ** out) {
  if (index) return CLASS_E_CLASSNOTAVAILABLE;
  return make(1, iid, out);
}

B7_API CreateObject(const GUID * cls, const GUID * iid, void ** out) {
  GUID d, e;
  clsid(&d, 0);  clsid(&e, 1);
  *out = NULL;
  if (!memcmp(cls, &d, sizeof d)) return make(0, iid, out);
  if (!memcmp(cls, &e, sizeof e)) return make(1, iid, out);
  return CLASS_E_CLASSNOTAVAILABLE;
}

/*  NModulePropID: kInterfaceType 0 (0: IUnknown without a virtual
    destructor), kVersion 1.  */
B7_API GetModuleProp(PROPID id, PROPVARIANT * v) {
  memset(v, 0, sizeof *v);
  if (id == 0) { v->vt = VT_UI4;  PV_UL(v) = 0;  return S_OK; }
  if (id == 1) { v->vt = VT_UI4;  PV_UL(v) = 1 << 16;  return S_OK; }
  return S_OK;
}
