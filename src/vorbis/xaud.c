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

#define XA_READ   0
#define XA_LAYOUT 1
#define XA_WRITE  2
#define XA_GROW   4096
#define XA_LVB    8

static void xa_scan(io * z, xpkt * p, xsub * q, int what) {
  vb_setup * s = z->v->cur;
  const vb_res * r = q->r;
  u32 ps, pc, j, k, i, n;
  for (ps = 0; ps < r->npass; ps++)
    for (pc = 0; pc < q->np; ) {
      if (!ps)
        Fj(q->vch,
          u32 * cl = q->cl + j * q->w + pc;
          if (what == XA_READ) cw_split(r, bk_get(z, q->cb), cl, q->pv);
          if (what == XA_WRITE) cw_put(z, r, q->cb, cl, q->pv));
      for (k = 0; k < q->pv && pc < q->np; k++, pc++)
        Fj(q->vch,
          i32 bn = r->book[q->cl[j * q->w + pc]][ps];
          u32 * o = q->off + ((sz) ps * q->vch + j) * q->np + pc;
          vb_book * bk;
          if (bn < 0) continue;
          bk = s->bk + bn;
          rs_step(r, bk, &n);
          if (what == XA_WRITE) {
            Fi(n, bk_put(z, bk, p->sym[*o + i]));
            continue;
          }
          *o = (u32) p->used;
          if (what == XA_READ) {
            p->sym = xgrow(p->sym, &p->nsym, p->used + n, sizeof *p->sym,
                           XA_GROW);
            Fi(n, p->sym[p->used + i] = bk_get(z, bk));
          }
          p->used += n);
    }
}

static void xa_tree(void * ctx, const vb_res * r, vb_book * b, u32 pass, u32 g,
                    u32 il, const u8 * chs, u32 * sym, u32 n) {
  io * z = ctx;
  vbx * m = z->v->xc;
  vb_tree * t = tr_get(z->v);
  u32 i, st = r->type ? 1 : n, m1 = 0, m2 = 0, id = (u32) (b - z->v->cur->bk);
  Fi(n,
    u32 e, c, ch, k, rest, sum = 0, cx[6], hc, near;
    u8 * mg;
    rs_pos(r->type ? g + i * b->dim : g + i, il, &c, &ch);
    hc = MIN(chs[il ? ch : 0], TR_NCH - 1);
    mg = t->mg[hc] + MIN(c, TR_NBIN - 1);
    near = *mg * 2u + (c + 1 < TR_NBIN ? mg[1] : 0);
    cx[0] = TH2(0x50, id);  cx[1] = TH3(0x51, id, blr_ilog(c));
    cx[2] = TH3(0x52, id, m1);  cx[3] = TH4(0x53, id, m1, m2);
    cx[4] = TH3(0x54, id, near);  cx[5] = TH4(0x55, id, near, m1);
    e = sym[i] = tr_entry(z, b, cx, 6, TS_RES + MIN(pass, 3), sym[i]);
    rest = e;
    Fk(b->dim,
      i32 d = tr_digit(b, e, k, &rest);
      vbx_note(m, b, chs[il ? ch : 0], c, d);
      sum += (u32) ABS(d);
      if (il) { ch += st;  while (ch >= il) { ch -= il;  c++; } }
      else c += st);
    m2 = m1;  m1 = blr_ilog(sum);  *mg = (u8) m1);
}

static int xa_level(const vb_ctx * v, const vb_floor * f, u32 fno, u32 k) {
  const uint64_t a = v->tr->h[fno % TR_NFL][MIN(k, TR_NCH - 1)].amp;
  return (int) (f->abits > XA_LVB ? a >> (f->abits - XA_LVB)
                                  : a << (XA_LVB - f->abits));
}

static void xa_payload(io * z, u32 mode) {
  vb_ctx * v = z->v;
  vbx * m = v->xc;
  xpkt * p = vbx_pkt(m);
  vb_setup * s = v->cur;
  vb_map * mp = s->mp + s->mdmap[mode];
  u32 n = vb_half(v, mode), ch = v->i.ch, k, i, j;
  u8 nz[VB_MAXCH];
  u32 * y = scratch(&v->ys, &v->ysn, (sz) ch * VB_MAXPOST);
  sz ncl = 0, noff = 0;
  vbx_bind(m, z->enc ? z->e[S_BULK] : NULL, z->enc ? NULL : z->d[S_BULK]);
  vbx_hook(m, xa_tree, z);
  vbx_frame(m, v->cur->blockflag[mode] != 0, n, ch);
  memset(nz, 0, sizeof nz);
  Fi(mp->nstep, vbx_couple(m, mp->mag[i], mp->ang[i]));
  Fk(ch,
    u32 fno = mp->fl[mp->mux[k]];
    vb_floor * f = s->fl + fno;
    u32 * yc = y + k * VB_MAXPOST, classes[VB_MAXPART];
    int u = 0;
    if (f->lsp) {
      m->lsp = 1;
      nz[k] = (u8) (u = lsp_code(z, fno, k));
      vbx_used(m, k, fno, u, xa_level(v, f, fno, k));
      continue;
    }
    if (z->enc) u = fl_get(z, f, yc, classes);
    u = vbx_floor(m, s, k, fno, f, yc, classes, u);
    nz[k] = (u8) u;
    if (!z->enc) mx_floor_put(z, f, yc, u, classes));
  Fi(mp->nstep,
    if (nz[mp->mag[i]] || nz[mp->ang[i]]) nz[mp->mag[i]] = nz[mp->ang[i]] = 1);
  vbx_ready(m);
  p->ns = 0;  p->used = 0;
  Fi(mp->sub,
    xsub * q = p->sub + p->ns;
    vb_res * r = s->rs + mp->rs[i];
    u32 all = 0, nc = 0, end;
    Fj(ch,
      if (mp->mux[j] != i) continue;
      if (r->type == 2) q->ch[all] = (u8) MIN(j, XC_CH - 1);
      else if (nz[j]) q->ch[nc] = (u8) MIN(j, XC_CH - 1);
      all++;  nc += nz[j]);
    if (!nc) continue;
    if (r->type == 2) { q->il = all;  q->vch = 1;  end = MIN(r->end, n * all); }
    else { q->il = 0;  q->vch = nc;  end = MIN(r->end, n); }
    if (end <= r->beg) continue;
    q->np = (end - r->beg) / r->psz;
    if (!q->np) continue;
    q->r = r;  q->cb = s->bk + r->cbook;  q->pv = q->cb->dim;
    q->w = q->np + q->pv;
    q->clo = ncl;  q->ofo = noff;
    ncl += (sz) q->vch * q->w;  noff += (sz) r->npass * q->vch * q->np;
    p->ns++);
  scratch(&p->cl, &p->ncl, ncl + 1);  scratch(&p->off, &p->noff, noff + 1);
  Fi(p->ns,
    xsub * q = p->sub + i;
    q->cl = p->cl + q->clo;  q->off = p->off + q->ofo;
    if (z->enc) xa_scan(z, p, q, XA_READ));
  Fi(p->ns,
    vbx_classes(m, p->sub + i);
    if (!z->enc) xa_scan(z, p, p->sub + i, XA_LAYOUT));
  if (!z->enc)
    p->sym = xgrow(p->sym, &p->nsym, p->used + 1, sizeof *p->sym, XA_GROW);
  vbx_near(m, p->sub, p->ns);
  vbx_values(m, s, p->sub, p->ns, p->sym);
  if (!z->enc) Fi(p->ns, xa_scan(z, p, p->sub + i, XA_WRITE));
  vbx_frame_end(m);
}
