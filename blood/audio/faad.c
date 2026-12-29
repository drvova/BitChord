// FAAD2 2.11.1, as one file to compile: the sources in vendor/faad, unchanged, that decoding AAC needs.
// YouTube's live broadcasts are AAC. Code from FAAD2 is copyright (c) Nero AG, www.nero.com
#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) && !defined(__OBJC__)
// On iOS it is compiled with the host: see ios/faad.m.
typedef int bc_faad_is_in_the_host;
#else
#define APPLY_DRC 1
#define HAVE_INTTYPES_H 1
#define HAVE_MEMCPY 1
#define HAVE_STRING_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define STDC_HEADERS 1
#define HAVE_LRINTF 1
#define PACKAGE_VERSION "2.11.1"
#include "vendor/faad/libfaad/bits.c"
#include "vendor/faad/libfaad/cfft.c"
#include "vendor/faad/libfaad/common.c"
#include "vendor/faad/libfaad/decoder.c"
#include "vendor/faad/libfaad/drc.c"
#include "vendor/faad/libfaad/error.c"
#include "vendor/faad/libfaad/filtbank.c"
#include "vendor/faad/libfaad/hcr.c"
#include "vendor/faad/libfaad/huffman.c"
#include "vendor/faad/libfaad/ic_predict.c"
#include "vendor/faad/libfaad/is.c"
#include "vendor/faad/libfaad/lt_predict.c"
#include "vendor/faad/libfaad/mdct.c"
#include "vendor/faad/libfaad/mp4.c"
#include "vendor/faad/libfaad/ms.c"
#include "vendor/faad/libfaad/output.c"
#include "vendor/faad/libfaad/pns.c"
#include "vendor/faad/libfaad/ps_dec.c"
#include "vendor/faad/libfaad/ps_syntax.c"
#include "vendor/faad/libfaad/pulse.c"
#include "vendor/faad/libfaad/rvlc.c"
#include "vendor/faad/libfaad/sbr_dct.c"
#include "vendor/faad/libfaad/sbr_dec.c"
#include "vendor/faad/libfaad/sbr_e_nf.c"
#include "vendor/faad/libfaad/sbr_fbt.c"
#include "vendor/faad/libfaad/sbr_hfadj.c"
#include "vendor/faad/libfaad/sbr_hfgen.c"
#include "vendor/faad/libfaad/sbr_huff.c"
#include "vendor/faad/libfaad/sbr_qmf.c"
#include "vendor/faad/libfaad/sbr_syntax.c"
#include "vendor/faad/libfaad/sbr_tf_grid.c"
#include "vendor/faad/libfaad/specrec.c"
#include "vendor/faad/libfaad/syntax.c"
#include "vendor/faad/libfaad/tns.c"
#endif
