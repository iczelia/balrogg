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

/*  The few thread calls the frame coder needs: POSIX threads, Windows
    threads, or none, in which case it runs on the caller's thread.  */

#ifndef BLR_THR_H
#define BLR_THR_H

#include <stdlib.h>

#if defined(BLR_THREADS) && defined(_WIN32)
#include <windows.h>
#include <process.h>
typedef CRITICAL_SECTION thr_mutex;
typedef CONDITION_VARIABLE thr_cond;
typedef HANDLE thr_t;
#define THR_ON 1
static void thr_mutex_init(thr_mutex * m) { InitializeCriticalSection(m); }
static void thr_mutex_free(thr_mutex * m) { DeleteCriticalSection(m); }
static void thr_lock(thr_mutex * m) { EnterCriticalSection(m); }
static void thr_unlock(thr_mutex * m) { LeaveCriticalSection(m); }
static void thr_cond_init(thr_cond * c) { InitializeConditionVariable(c); }
static void thr_cond_free(thr_cond * c) { (void) c; }
static void thr_wait(thr_cond * c, thr_mutex * m) {
  SleepConditionVariableCS(c, m, INFINITE);
}
static void thr_wake(thr_cond * c) { WakeAllConditionVariable(c); }
typedef struct { void (* fn)(void *);  void * arg; } thr_start_;
static unsigned __stdcall thr_entry_(void * p) {
  thr_start_ s = *(thr_start_ *) p;
  free(p);
  s.fn(s.arg);
  return 0;
}
static int thr_create(thr_t * t, void (* fn)(void *), void * arg) {
  thr_start_ * s = malloc(sizeof *s);
  uintptr_t h;
  if (!s) return 0;
  s->fn = fn;  s->arg = arg;
  h = _beginthreadex(NULL, 0, thr_entry_, s, 0, NULL);
  if (!h) { free(s);  return 0; }
  *t = (HANDLE) h;
  return 1;
}
static void thr_join(thr_t t) {
  WaitForSingleObject(t, INFINITE);  CloseHandle(t);
}
#elif defined(BLR_THREADS)
#include <pthread.h>
typedef pthread_mutex_t thr_mutex;
typedef pthread_cond_t thr_cond;
typedef pthread_t thr_t;
#define THR_ON 1
static void thr_mutex_init(thr_mutex * m) { pthread_mutex_init(m, NULL); }
static void thr_mutex_free(thr_mutex * m) { pthread_mutex_destroy(m); }
static void thr_lock(thr_mutex * m) { pthread_mutex_lock(m); }
static void thr_unlock(thr_mutex * m) { pthread_mutex_unlock(m); }
static void thr_cond_init(thr_cond * c) { pthread_cond_init(c, NULL); }
static void thr_cond_free(thr_cond * c) { pthread_cond_destroy(c); }
static void thr_wait(thr_cond * c, thr_mutex * m) { pthread_cond_wait(c, m); }
static void thr_wake(thr_cond * c) { pthread_cond_broadcast(c); }
typedef struct { void (* fn)(void *);  void * arg; } thr_start_;
static void * thr_entry_(void * p) {
  thr_start_ s = *(thr_start_ *) p;
  free(p);
  s.fn(s.arg);
  return NULL;
}
static int thr_create(thr_t * t, void (* fn)(void *), void * arg) {
  thr_start_ * s = malloc(sizeof *s);
  if (!s) return 0;
  s->fn = fn;  s->arg = arg;
  if (pthread_create(t, NULL, thr_entry_, s)) { free(s);  return 0; }
  return 1;
}
static void thr_join(thr_t t) { pthread_join(t, NULL); }
#else
typedef int thr_mutex, thr_cond, thr_t;
#define THR_ON 0
#define thr_mutex_init(m) ((void) (m))
#define thr_mutex_free(m) ((void) (m))
#define thr_lock(m) ((void) (m))
#define thr_unlock(m) ((void) (m))
#define thr_cond_init(c) ((void) (c))
#define thr_cond_free(c) ((void) (c))
#define thr_wait(c, m) ((void) (c), (void) (m))
#define thr_wake(c) ((void) (c))
#define thr_create(t, fn, arg) ((void) (t), (void) (fn), (void) (arg), 0)
#define thr_join(t) ((void) (t))
#endif

#endif
