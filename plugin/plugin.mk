##  Copyright (C) 2026 Kamila Szewczyk
##
##  This program is free software; you can redistribute it and/or modify
##  it under the terms of the GNU General Public License as published by
##  the Free Software Foundation, version 3.
##
##  This program is distributed in the hope that it will be useful,
##  but WITHOUT ANY WARRANTY; without even the implied warranty of
##  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
##  GNU General Public License for more details.
##
##  You should have received a copy of the GNU General Public License
##  along with this program. If not, see <http://www.gnu.org/licenses/>.

##  The 7-Zip codec (balrogg.so or balrogg.dll) and the shared library
##  (libbalrogg.so), built from position-independent objects with the
##  normal C runtime.  GNU make; run through `make plugin` and
##  `make shared`, which pass the configured compiler and flags.

top_srcdir ?= .
top_builddir ?= .
OBJDIR = pic
WINDOWS ?= no

PIC_CPPFLAGS = -DHAVE_CONFIG_H -I$(top_builddir) -I$(top_srcdir)/src \
               -I$(top_srcdir)/plugin -DBLR_THREADS -DBLR_PLUGIN
ifeq ($(WINDOWS),yes)
PIC_CPPFLAGS += -D_WIN32_WINNT=0x0600 -DWINVER=0x0600 -D__USE_MINGW_ANSI_STDIO=1
PIC_CFLAGS = -std=c99 $(WARN_CFLAGS) $(CFLAGS)
PIC_LDFLAGS = -shared -static-libgcc -Wl,--kill-at $(LDFLAGS)
PIC_LIBS = -loleaut32
PLUGIN = balrogg.dll
SHARED = libbalrogg.dll
else
PIC_CFLAGS = -std=c99 -fPIC -fvisibility=hidden $(WARN_CFLAGS) $(CFLAGS)
PIC_LDFLAGS = -shared -Wl,--no-undefined -Wl,-z,defs $(LDFLAGS)
PIC_LIBS = -lpthread -lm
PLUGIN = balrogg.so
SHARED = libbalrogg.so
endif

BASE_OBJS = $(patsubst %.c,$(OBJDIR)/%.o,$(SOURCES))
SSE2_OBJS = $(patsubst %.c,$(OBJDIR)/sse2/%.o,$(SSE2_SOURCES))
AVX2_OBJS = $(patsubst %.c,$(OBJDIR)/avx2/%.o,$(AVX2_SOURCES))
SSE42_OBJS = $(patsubst %.c,$(OBJDIR)/sse42/%.o,$(SSE42_SOURCES))
CLMUL_OBJS = $(patsubst %.c,$(OBJDIR)/clmul/%.o,$(CLMUL_SOURCES))
ARMCRC_OBJS = $(patsubst %.c,$(OBJDIR)/armcrc/%.o,$(ARMCRC_SOURCES))
LIB_OBJS = $(BASE_OBJS) $(SSE2_OBJS) $(AVX2_OBJS) $(SSE42_OBJS) \
           $(CLMUL_OBJS) $(ARMCRC_OBJS)
PLUGIN_OBJS = $(OBJDIR)/plugin/frame.o $(OBJDIR)/plugin/7zip.o

all: $(PLUGIN)

plugin: $(PLUGIN)
shared: $(SHARED)

$(PLUGIN): $(LIB_OBJS) $(PLUGIN_OBJS)
	$(CC) $(PIC_CFLAGS) $(PIC_LDFLAGS) -o $@ $^ $(PIC_LIBS)

$(SHARED): $(filter-out $(OBJDIR)/src/api.o,$(LIB_OBJS)) $(OBJDIR)/shared/src/api.o
	$(CC) $(PIC_CFLAGS) $(PIC_LDFLAGS) -o $@ $^ $(PIC_LIBS)

$(OBJDIR)/shared/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) -DBLR_SHARED $(PIC_CFLAGS) -c -o $@ $<

$(OBJDIR)/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) $(PIC_CFLAGS) -c -o $@ $<

$(OBJDIR)/sse2/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) -DBLR_CM_SSE2 $(PIC_CFLAGS) $(SSE2_CFLAGS) -c -o $@ $<

$(OBJDIR)/avx2/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) -DBLR_CM_AVX2 $(PIC_CFLAGS) $(AVX2_CFLAGS) -c -o $@ $<

$(OBJDIR)/sse42/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) $(PIC_CFLAGS) $(SSE42_CFLAGS) -c -o $@ $<

$(OBJDIR)/clmul/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) $(PIC_CFLAGS) $(CLMUL_CFLAGS) -c -o $@ $<

$(OBJDIR)/armcrc/%.o: $(top_srcdir)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(PIC_CPPFLAGS) $(PIC_CFLAGS) $(ARMCRC_CFLAGS) -c -o $@ $<

clean:
	rm -rf $(OBJDIR) $(PLUGIN) $(SHARED)

.PHONY: all plugin shared clean
