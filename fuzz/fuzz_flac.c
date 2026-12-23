#define FZ_TAG "flac"
#include "harness.h"
#include "fzcfg.h"

static int cfg;

static int enc(void) { FZ_JOB(FZ_OUT, flac_pack(FZ_IN, FZ_OUT, cfg)); }
static int dec(void) { FZ_JOB(FZ_OUT2, flac_unpack(FZ_OUT, FZ_OUT2)); }

/*  The first byte picks the configuration; the rest is the file.  */
int LLVMFuzzerTestOneInput(const uint8_t * data, size_t size) {
  if (size < 2 || size > (1u << 20)) return 0;
  fz_paths();
  cfg = fz_flac_cfg(data[0]);
  fz_put(FZ_IN, data + 1, size - 1);
  fz_pack_trip(enc, dec);
  return 0;
}
