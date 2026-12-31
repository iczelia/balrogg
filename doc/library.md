# The balrogg library

GitHub Releases has the library with its header for GNU/Linux (glibc 2.28 or
later), Windows and macOS, as `libbalrogg-*.zip`.

`make shared` builds `libbalrogg.so.0` with the link `libbalrogg.so`
(`libbalrogg.0.dylib` on macOS, `libbalrogg.dll` on Windows). Configure with
`--enable-shared-lib` to build it with `make`; `make install` then installs it with
`balrogg.pc` for pkg-config. `make check-shared` tests it. The API is in
[src/balrogg.h](../src/balrogg.h). Use a separate handle for each thread.

```c
blr_options o;
blr * h;
void * arc;
size_t n;
blr_options_default(&o);  o.level = 8;
h = blr_new(&o);
if (blr_encode(h, data, len, &arc, &n) != BLR_OK)
  fprintf(stderr, "%s\n", blr_message(h));
blr_release(arc);  blr_free(h);
```

## Packets without a container

Vorbis or Opus packets without a container, such as the frames of a Matroska
track, go through `blr_encode_packets` and `blr_decode_packets`. Pass the
packets one after another with an array of their lengths, and the codec headers
in the same way: three packets for Vorbis, only `OpusHead` for Opus. The result
is a normal archive that `balrogg d` expands to an Ogg file.

```c
blr_encode_packets(h, BLR_KIND_OPUS, head, &head_len, 1,
                   packets, lens, count, &arc, &n);
blr_decode_packets(h, arc, n, &kind, &headers, &header_lens, &nheaders,
                   &out, &out_lens, &out_count);
```

## Streams and file details

`blr_encode_cb` and `blr_decode_cb` read the input through a callback that sets
`*got` to the bytes it read, 0 at the end, and returns nonzero on error. Both
keep the input and output in temporary files in `TMPDIR` when they can, so a
large file does not have to fit in memory.

`blr_set_meta` gives the modification time, mode and owner that later encodes
store in the archive. After a decode, `blr_get_meta` returns the details the
archive kept. The library does not change any file itself.

Set `size` with `blr_options_default` before changing fields of
`blr_options`. Later versions only append fields, and `blr_new` uses the
defaults for fields past `size`.
