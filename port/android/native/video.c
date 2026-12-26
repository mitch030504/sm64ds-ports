// port/android/native/video.c: the part of Windows' Media Foundation with which Tango's launcher plays the videos of mods, on Android's own decoders. One library
// under three names (mfplat.dll, mfreadwrite.dll, ole32.dll). Objects are COM: a table of functions, places as in mfobjects.h and mfreadwrite.h.
#include <fcntl.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef TEST
#include <stdio.h>
#endif
#define FAIL ((int32_t)0x80004005)
#define NOT_THERE ((int32_t)0xC00D36E6)
typedef struct { uint32_t a, b, c, d; } Guid;
#define G(a, b, c, d) ((Guid){a, (b) | (uint32_t)(c) << 16, (uint32_t)((d) >> 32 & 0xff) << 24 | (uint32_t)((d) >> 40 & 0xff) << 16 | (uint32_t)((d) >> 48 & 0xff) << 8 | (uint32_t)((d) >> 56), \
    (uint32_t)((d) & 0xff) << 24 | (uint32_t)((d) >> 8 & 0xff) << 16 | (uint32_t)((d) >> 16 & 0xff) << 8 | (uint32_t)((d) >> 24 & 0xff)})
#define SUBTYPE   G(0xf7e34c9a, 0x42e8, 0x4714, 0xb74bcb29d72c35e5ull)
#define SIZE      G(0x1652c33d, 0xd6b2, 0x4012, 0xb83472030849a37dull)
#define STRIDE    G(0x644b4e48, 0x1e02, 0x4516, 0xb0ebc01ca9d49ac6ull)
#define MATRIX    G(0x3e23d450, 0x2c75, 0x4d25, 0xa00eb91670d12327ull)
#define RANGE     G(0xc21b8ee5, 0xb956, 0x4071, 0x8daf325edf5cab11ull)
#define CHANNELS  G(0x37e48bf5, 0x645e, 0x4c5b, 0x89deada9e29b696aull)
#define RATE      G(0x5faeeae7, 0x0290, 0x4c31, 0x9e8ac534f68d9dbaull)
#define BITS      G(0xf2deb57f, 0x40fa, 0x4764, 0xaa33ed4f2d1ff669ull)
#define DURATION  G(0x6c990d33, 0xbb8e, 0x477a, 0x85980d5d96fcd88aull)
#define NV12      G(0x3231564e, 0x0000, 0x0010, 0x800000aa00389b71ull)
#define PCM       G(0x00000001, 0x0000, 0x0010, 0x800000aa00389b71ull)
static int same(const Guid *a, Guid b) { return !memcmp(a, &b, sizeof b); }

typedef struct Obj { void **v; atomic_int refs; void (*end)(struct Obj *); } Obj;
static int32_t nothing(void) { return (int32_t)0x80004001; }
static uint32_t hold(Obj *o) { return (uint32_t)++o->refs; }
static uint32_t drop(Obj *o) { int n = --o->refs; if (!n) { if (o->end) o->end(o); free(o); } return (uint32_t)n; }
static void *obj(size_t n, void **table, void (*end)(Obj *))
{
    Obj *o = calloc(1, n);
    if (!o) return NULL;
    for (int i = 0; i < 48; ++i) if (!table[i]) table[i] = (void *)nothing;                        /* the same values every time: threads may cross here */
    table[1] = (void *)hold; table[2] = (void *)drop; o->v = table; o->refs = 1; o->end = end;
    return o;
}

/* ---- a list of names and values: attributes and media types */
typedef struct { Obj o; int n; struct { Guid k; union { uint64_t u; Guid g; } v; } at[8]; } Attr;
static void *attr_v[48];
static int find(Attr *a, const Guid *k) { for (int i = 0; i < a->n; ++i) if (!memcmp(&a->at[i].k, k, sizeof *k)) return i; return -1; }
static int slot(Attr *a, const Guid *k) { int i = find(a, k); if (i < 0) { if (a->n == 8) return -1; i = a->n++; a->at[i].k = *k; } return i; }
static int32_t get32(Attr *a, const Guid *k, uint32_t *v) { int i = find(a, k); if (i < 0) return NOT_THERE; *v = (uint32_t)a->at[i].v.u; return 0; }
static int32_t get64(Attr *a, const Guid *k, uint64_t *v) { int i = find(a, k); if (i < 0) return NOT_THERE; *v = a->at[i].v.u; return 0; }
static int32_t get_guid(Attr *a, const Guid *k, Guid *v) { int i = find(a, k); if (i < 0) return NOT_THERE; *v = a->at[i].v.g; return 0; }
static int32_t set32(Attr *a, const Guid *k, uint32_t v) { int i = slot(a, k); if (i < 0) return FAIL; a->at[i].v.u = v; return 0; }
static int32_t set_guid(Attr *a, const Guid *k, const Guid *v) { int i = slot(a, k); if (i < 0) return FAIL; a->at[i].v.g = *v; return 0; }
static void put(Attr *a, Guid k, uint64_t v) { int i = slot(a, &k); if (i >= 0) a->at[i].v.u = v; }
static Attr *attr(void)
{
    attr_v[7] = (void *)get32; attr_v[8] = (void *)get64; attr_v[10] = (void *)get_guid; attr_v[21] = (void *)set32; attr_v[24] = (void *)set_guid;
    return obj(sizeof(Attr), attr_v, NULL);
}

/* ---- one decoded picture or piece of sound; it is its own buffer */
typedef struct { Obj o; uint32_t n; uint8_t *p; } Sample;
static void *sample_v[48], *buffer_v[48];
static void sample_end(Obj *o) { free(((Sample *)o)->p); }
static int32_t lock(Sample *s, uint8_t **p, uint32_t *max, uint32_t *n) { *p = s->p; if (max) *max = s->n; if (n) *n = s->n; return 0; }
static int32_t unlock(Sample *s) { (void)s; return 0; }
static int32_t contiguous(Sample *s, Sample **out)                           /* the bytes move to the buffer: the launcher asks once per sample */
{
    Sample *b = obj(sizeof *b, buffer_v, sample_end);
    if (!b) return FAIL;
    b->p = s->p; b->n = s->n; s->p = NULL; s->n = 0; *out = b;
    return 0;
}

/* ---- a file being read, for its picture or for its sound */
typedef struct { Obj o; AMediaExtractor *x; AMediaCodec *c; AMediaFormat *f; int fd, video, w, h, ch, from, rate, fed, over; int64_t dur; } Reader;       /* f: what the decoder says of its output; from: its channels */
static void *reader_v[48];
static int32_t number(AMediaFormat *f, const char *k, int32_t none) { int32_t v; return f && AMediaFormat_getInt32(f, k, &v) ? v : none; }
static void closed(Reader *r) { if (r->c) AMediaCodec_delete(r->c); if (r->f) AMediaFormat_delete(r->f); r->c = NULL; r->f = NULL; }
static void reader_end(Obj *o)
{
    Reader *r = (Reader *)o;
    closed(r);
    if (r->x) AMediaExtractor_delete(r->x);
    if (r->fd >= 0) close(r->fd);
}
static void seen(Reader *r, AMediaFormat *f)                                 /* what comes out from now on */
{
    int32_t a, b, c, d;
    if (r->f) AMediaFormat_delete(r->f);
    r->f = f;
    if (r->video) {
        r->w = number(f, "width", r->w) & ~1; r->h = number(f, "height", r->h) & ~1;
        if (AMediaFormat_getRect(f, "crop", &a, &b, &c, &d) && c > a && d > b) { r->w = (c - a + 1) & ~1; r->h = (d - b + 1) & ~1; }
    } else { r->from = number(f, "channel-count", r->from); r->rate = number(f, "sample-rate", r->rate); }
}
static int32_t choose(Reader *r, uint32_t which, int on)
{
    if (which == 0xfffffffeu || !on) return 0;                               /* "all of them off": nothing is on before it is chosen */
    r->video = which == 0xfffffffcu;
    const char *const want = r->video ? "video/avc" : "audio/mp4a-latm", *mime;        /* strangers' files: only what Tango's catalogue allows */
    closed(r);
    for (size_t i = 0; i < AMediaExtractor_getTrackCount(r->x); ++i) {
        AMediaFormat *f = AMediaExtractor_getTrackFormat(r->x, i);
        if (!f || !AMediaFormat_getString(f, "mime", &mime) || strcmp(mime, want)) { if (f) AMediaFormat_delete(f); continue; }
        AMediaExtractor_selectTrack(r->x, i);
        AMediaFormat_getInt64(f, "durationUs", &r->dur);
        if (r->video) AMediaFormat_setInt32(f, "color-format", 0x7F420888);           /* three planes or two, but none of a chip's own kinds */
        else AMediaFormat_setInt32(f, "aac-max-output-channel_count", 2);
        /* Android's own decoder first: what it gives looks the same on every phone, and small clips cost it nothing */
        if (!(r->c = AMediaCodec_createCodecByName(r->video ? "c2.android.avc.decoder" : "c2.android.aac.decoder"))) r->c = AMediaCodec_createDecoderByType(want);
        seen(r, f);
        r->ch = r->from > 2 ? 2 : r->from; r->fed = r->over = 0;
        return r->c && !AMediaCodec_configure(r->c, f, NULL, NULL, 0) && !AMediaCodec_start(r->c) ? 0 : FAIL;
    }
    return FAIL;
}
static int32_t set_type(Reader *r, uint32_t which, uint32_t *res, Attr *t)
{
    Guid g = {0}; uint32_t ch = 0; (void)which; (void)res;
    if (!r->c) return FAIL;
    get_guid(t, &SUBTYPE, &g);
    if (r->video) return same(&g, NV12) && r->w > 0 && r->h > 0 ? 0 : FAIL;
    if (!same(&g, PCM)) return FAIL;
    if (!get32(t, &CHANNELS, &ch)) r->ch = (int)ch;
    return r->ch < 1 || r->ch > 2 ? FAIL : 0;
}
static int32_t get_type(Reader *r, uint32_t which, Attr **out)
{
    Attr *a = attr(); Guid k = SUBTYPE, g = r->video ? NV12 : PCM; (void)which;
    if (!a || !r->c) { if (a) drop(&a->o); return FAIL; }
    set_guid(a, &k, &g);
    if (r->video) {
        const int32_t std = number(r->f, "color-standard", 0);
        put(a, SIZE, (uint64_t)r->w << 32 | (uint32_t)r->h); put(a, STRIDE, (uint64_t)r->w);
        if (std == 1) put(a, MATRIX, 1); else if (std == 2 || std == 4) put(a, MATRIX, 2);
        put(a, RANGE, number(r->f, "color-range", 2) == 1 ? 1 : 2);
    } else { put(a, CHANNELS, (uint64_t)r->ch); put(a, RATE, (uint64_t)r->rate); put(a, BITS, 16); }
    *out = a;
    return 0;
}
static int32_t position(Reader *r, const Guid *fmt, const uint8_t *var)
{
    int64_t t; (void)fmt; memcpy(&t, var + 8, 8);
    if (AMediaExtractor_seekTo(r->x, t / 10, AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC) || (r->c && AMediaCodec_flush(r->c))) return FAIL;
    r->fed = r->over = 0;
    return 0;
}
static int picture(Reader *r, Sample *s, const uint8_t *p, size_t n)
{
    /* "image-data", what Java's Image is made from too: kind, planes, width, height, bits twice, then for each plane where it starts, to the next pixel, to the next row, how much smaller it is */
    struct { uint32_t kind, planes, w, h, bits[2]; struct { uint32_t at; int32_t pixel, row; uint32_t less_x, less_y; } p[4]; } i, *seen_i;
    int32_t x = 0, y = 0, c, d;
    size_t len;
    const int32_t w = r->w, h = r->h, stride = number(r->f, "stride", w), rows = number(r->f, "slice-height", number(r->f, "height", h));
    if (AMediaFormat_getBuffer(r->f, "image-data", (void **)&seen_i, &len) && len >= sizeof i) {
        memcpy(&i, seen_i, sizeof i);
        if (i.planes < 3 || i.p[1].less_x != 2 || i.p[1].less_y != 2) return 0;
    } else if (number(r->f, "color-format", 19) == 21) {                     /* the colours in pairs */
        i.p[0].at = 0; i.p[0].pixel = 1; i.p[0].row = stride; i.p[1].at = (uint32_t)(stride * rows); i.p[1].pixel = 2; i.p[1].row = stride; i.p[2] = i.p[1]; ++i.p[2].at;
    } else {                                                                 /* three planes one after the other */
        i.p[0].at = 0; i.p[0].pixel = 1; i.p[0].row = stride; i.p[1].at = (uint32_t)(stride * rows); i.p[1].pixel = 1; i.p[1].row = stride / 2; i.p[2] = i.p[1]; i.p[2].at += (uint32_t)(stride / 2 * (rows / 2));
    }
    if (!AMediaFormat_getRect(r->f, "crop", &x, &y, &c, &d) || x < 0 || y < 0) x = y = 0;
    for (int k = 0; k < 3; ++k) {                                            /* a file must not lead outside of what was decoded */
        const int64_t far = i.p[k].at + (int64_t)((y + h) / (k ? 2 : 1) - 1) * i.p[k].row + (int64_t)((x + w) / (k ? 2 : 1) - 1) * i.p[k].pixel;
        if (i.p[k].row < 0 || i.p[k].pixel < 1 || far < 0 || (uint64_t)far >= n) return 0;
    }
    if (!(s->p = malloc((size_t)w * (size_t)h * 3 / 2))) return 0;
    s->n = (uint32_t)(w * h * 3 / 2);
    uint8_t *o = s->p;
    for (int v = 0; v < h; ++v, o += w) { const uint8_t *a = p + i.p[0].at + (int64_t)(y + v) * i.p[0].row + x * i.p[0].pixel; if (i.p[0].pixel == 1) memcpy(o, a, (size_t)w); else for (int u = 0; u < w; ++u) o[u] = a[u * i.p[0].pixel]; }
    for (int v = 0; v < h / 2; ++v) for (int k = 1; k < 3; ++k) { const uint8_t *a = p + i.p[k].at + (int64_t)(y / 2 + v) * i.p[k].row + x / 2 * i.p[k].pixel; for (int u = 0; u < w / 2; ++u) o[v * w + 2 * u + k - 1] = a[u * i.p[k].pixel]; }
    return 1;
}
static int sound(Reader *r, Sample *s, const uint8_t *p, size_t n)
{
    const int from = r->from, to = r->ch;
    if (from < 1 || number(r->f, "pcm-encoding", 2) != 2) return 0;
    const size_t k = n / 2 / (size_t)from;
    if (!(s->p = malloc(k * 2 * (size_t)to + 1))) return 0;
    s->n = (uint32_t)(k * 2 * (size_t)to);
    for (size_t i = 0; i < k; ++i) for (int c = 0; c < to; ++c) memcpy(s->p + 2 * (i * (size_t)to + (size_t)c), p + 2 * (i * (size_t)from + (size_t)(c < from ? c : from - 1)), 2);
    return 1;
}
static int32_t read_sample(Reader *r, uint32_t which, uint32_t control, uint32_t *actual, uint32_t *flags, int64_t *time, Sample **out)
{
    (void)which; (void)control; *actual = 0; *flags = 0; *out = NULL; *time = 0;
    if (!r->c) return FAIL;
    if (r->over) { *flags = 2; return 0; }                                   /* the last piece may have said so itself */
    for (int idle = 0; idle < 200;) {                                        /* 2 seconds without anything: it hangs */
        AMediaCodecBufferInfo i;
        size_t room;
        const ssize_t in = r->fed ? -1 : AMediaCodec_dequeueInputBuffer(r->c, 0);
        if (in >= 0) {
            uint8_t *b = AMediaCodec_getInputBuffer(r->c, (size_t)in, &room);
            const ssize_t n = b ? AMediaExtractor_readSampleData(r->x, b, room) : -1;
            const int64_t t = AMediaExtractor_getSampleTime(r->x);
            r->fed = n < 0;
            if (AMediaCodec_queueInputBuffer(r->c, (size_t)in, 0, n < 0 ? 0 : (size_t)n, n < 0 ? 0 : (uint64_t)t, n < 0 ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0)) { *flags = 1; return FAIL; }
            if (n >= 0) AMediaExtractor_advance(r->x);
        }
        const ssize_t at = AMediaCodec_dequeueOutputBuffer(r->c, &i, in >= 0 ? 0 : 10000);
        if (at == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            const int w = r->w, h = r->h;
            seen(r, AMediaCodec_getOutputFormat(r->c));
            if (r->video && (r->w != w || r->h != h)) *flags |= 0x20;        /* another size from here on: the launcher asks again */
            continue;
        }
        if (at == AMEDIACODEC_INFO_TRY_AGAIN_LATER) { idle += in < 0; continue; }
        if (at == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
        if (at < 0) { *flags = 1; return FAIL; }
        idle = 0;
        if (i.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) r->over = 1;
        const uint8_t *p = i.size > 0 ? AMediaCodec_getOutputBuffer(r->c, (size_t)at, &room) : NULL;
        if (!p) { AMediaCodec_releaseOutputBuffer(r->c, (size_t)at, false); if (r->over) { *flags = 2; return 0; } continue; }
        Sample *s = obj(sizeof *s, sample_v, sample_end);
        const int ok = s && (r->video ? picture : sound)(r, s, p + i.offset, (size_t)i.size);
        AMediaCodec_releaseOutputBuffer(r->c, (size_t)at, false);
#ifdef TEST
        if (!ok) { fprintf(stderr, "%s\n", AMediaFormat_toString(r->f)); }
#endif
        if (!ok) { if (s) drop(&s->o); *flags = 1; return FAIL; }
        *time = i.presentationTimeUs * 10; *out = s;
        return 0;
    }
    *flags = 1;
    return FAIL;
}
static int32_t about(Reader *r, uint32_t which, const Guid *k, uint8_t *var)
{
    (void)which;
    int64_t us = r->dur;
    if (!same(k, DURATION)) return NOT_THERE;
    for (size_t i = 0; !us && i < AMediaExtractor_getTrackCount(r->x); ++i) { AMediaFormat *f = AMediaExtractor_getTrackFormat(r->x, i); if (f) { AMediaFormat_getInt64(f, "durationUs", &us); AMediaFormat_delete(f); } }
    if (us <= 0) return NOT_THERE;
    const uint64_t d = (uint64_t)us * 10; var[0] = 21; var[1] = 0; memcpy(var + 8, &d, 8);
    return 0;
}

int32_t MFStartup(uint32_t version, uint32_t flags) { (void)version; (void)flags; return 0; }
int32_t MFCreateAttributes(Attr **a, uint32_t n) { (void)n; return (*a = attr()) ? 0 : FAIL; }
int32_t MFCreateMediaType(Attr **a) { return (*a = attr()) ? 0 : FAIL; }
int32_t CoInitializeEx(void *r, uint32_t how) { (void)r; (void)how; return 0; }
void CoUninitialize(void) {}
int32_t MFCreateSourceReaderFromURL(const uint16_t *name, Attr *a, Reader **out)
{
    char path[4096]; size_t n = 0; (void)a; *out = NULL;
    for (; *name; ++name) {                                                  /* UTF-16 to UTF-8 */
        uint32_t c = *name;
        if (c >> 10 == 0x36 && name[1] >> 10 == 0x37) c = 0x10000 + ((c & 0x3ff) << 10) + (*++name & 0x3ff);
        if (n + 5 > sizeof path) return FAIL;
        if (c < 0x80) path[n++] = (char)c;
        else if (c < 0x800) { path[n++] = (char)(0xc0 | c >> 6); path[n++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { path[n++] = (char)(0xe0 | c >> 12); path[n++] = (char)(0x80 | (c >> 6 & 63)); path[n++] = (char)(0x80 | (c & 63)); }
        else { path[n++] = (char)(0xf0 | c >> 18); path[n++] = (char)(0x80 | (c >> 12 & 63)); path[n++] = (char)(0x80 | (c >> 6 & 63)); path[n++] = (char)(0x80 | (c & 63)); }
    }
    path[n] = 0;
    reader_v[4] = (void *)choose; reader_v[6] = (void *)get_type; reader_v[7] = (void *)set_type; reader_v[8] = (void *)position; reader_v[9] = (void *)read_sample; reader_v[12] = (void *)about;
    sample_v[41] = (void *)contiguous; buffer_v[3] = (void *)lock; buffer_v[4] = (void *)unlock;
    Reader *r = obj(sizeof *r, reader_v, reader_end);
    struct stat st;
    if (!r) return FAIL;
    if ((r->fd = open(path, O_RDONLY | O_CLOEXEC)) < 0 || fstat(r->fd, &st) || !(r->x = AMediaExtractor_new()) || AMediaExtractor_setDataSourceFd(r->x, r->fd, 0, st.st_size)) { drop(&r->o); return FAIL; }
    *out = r;
    return 0;
}

#ifdef TEST   /* a program on the phone: aarch64-linux-android29-clang -DTEST video.c -lmediandk: reads it as the launcher does, twice, with a jump between */
#include <assert.h>
#include <stdio.h>
int main(int c, char **v)
{
    uint16_t name[4096] = {0}; assert(c == 2);
    for (size_t i = 0; v[1][i]; ++i) name[i] = (uint8_t)v[1][i];
    assert(same(&(Guid){0xf7e34c9a, 0x471442e8, 0x29cb4bb7, 0xe5352cd7}, SUBTYPE)); MFStartup(0, 0);
    for (int video = 1; video >= 0; --video) {
        Reader *r; Attr *t; Sample *s, *b; uint32_t x, fl, w = 0; int64_t at, last = -1; uint64_t size = 0, dur; uint8_t var[24] = {0}; int n = 0; Guid k = SUBTYPE, g = video ? NV12 : PCM;
        assert(!MFCreateSourceReaderFromURL(name, NULL, &r)); uint32_t st = video ? 0xfffffffcu : 0xfffffffdu;
        if (((int32_t(*)(Reader *, uint32_t, int))r->o.v[4])(r, st, 1)) { printf("no %s\n", video ? "video" : "sound"); drop(&r->o); continue; }
        MFCreateMediaType(&t); set_guid(t, &k, &g); assert(!set_type(r, st, NULL, t)); drop(&t->o); assert(!get_type(r, st, &t)); get64(t, &SIZE, &size); get32(t, &RATE, &w); drop(&t->o);
        assert(!about(r, ~0u, &DURATION, var)); memcpy(&dur, var + 8, 8);
        for (int round = 0; round < 2; ++round, last = -1) {
            for (;; ++n) { assert(!read_sample(r, st, 0, &x, &fl, &at, &s)); if (fl & 2) break; assert(s && at >= last); last = at; contiguous(s, &b); uint8_t *p; uint32_t m, len; lock(b, &p, &m, &len); assert(len); if (video && n == 60 && getenv("OUT")) { FILE *o = fopen(getenv("OUT"), "w"); fwrite(p, 1, len, o); fclose(o); } drop(&s->o); drop(&b->o); }
            memset(var, 0, 24); int64_t mid = (int64_t)dur / 2; memcpy(var + 8, &mid, 8); assert(!position(r, &k, var));
        }
        printf("%s: %d pieces, %ux%u, %u Hz, %.1f s\n", video ? "video" : "sound", n, (unsigned)(size >> 32), (unsigned)size, w, dur / 1e7); drop(&r->o);
    }
}
#endif
