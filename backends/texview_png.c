/* texview_png backend implementation: PNG writer with stored deflate. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texview_png.h"

#define PNG_SIG_LEN 8
#define DEFLATE_STORED_MAX 65535u

static void be32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)((v >> 24) & 0xFF);
    p[1] = (unsigned char)((v >> 16) & 0xFF);
    p[2] = (unsigned char)((v >> 8) & 0xFF);
    p[3] = (unsigned char)(v & 0xFF);
}

static void le16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xFF);
    p[1] = (unsigned char)((v >> 8) & 0xFF);
}

/* CRC-32 (ISO 3309, polynomial 0xEDB88320). The table is built on the stack
 * per call: negligible cost here, and no mutable global state. */
static unsigned crc32_buf(const unsigned char *buf, size_t len)
{
    unsigned tab[256];
    for (unsigned n = 0; n < 256; n++) {
        unsigned c = n;
        for (int k = 0; k < 8; k++)
            c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : (c >> 1);
        tab[n] = c;
    }
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++)
        c = tab[(c ^ buf[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static unsigned adler32_buf(const unsigned char *buf, size_t len)
{
    unsigned a = 1u, b = 0u;
    for (size_t i = 0; i < len; i++) {
        a = (a + buf[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static unsigned char *put_chunk(unsigned char *out, const char type[4],
                                const unsigned char *data, size_t len)
{
    be32(out, (unsigned long)len);
    out[4] = (unsigned char)type[0];
    out[5] = (unsigned char)type[1];
    out[6] = (unsigned char)type[2];
    out[7] = (unsigned char)type[3];
    if (len && data)
        memcpy(out + 8, data, len);
    be32(out + 8 + len, crc32_buf(out + 4, len + 4));
    return out + 12 + len;
}

/* zlib stream wrapping `raw` in stored (BTYPE=00) deflate blocks. */
static unsigned char *zlib_stored(const unsigned char *raw, size_t raw_len,
                                  size_t *out_len)
{
    size_t nblocks = (raw_len + DEFLATE_STORED_MAX - 1) / DEFLATE_STORED_MAX;
    if (nblocks == 0)
        nblocks = 1;
    size_t zlen = 2 + raw_len + nblocks * 5 + 4;
    unsigned char *z = (unsigned char *)malloc(zlen);
    if (!z)
        return NULL;

    z[0] = 0x78; /* CMF: deflate, 32K window */
    z[1] = 0x01; /* FLG: check bits make (0x7801 % 31) == 0, fastest mode */
    size_t off = 2, pos = 0;
    do {
        size_t chunk = raw_len - pos;
        if (chunk > DEFLATE_STORED_MAX)
            chunk = DEFLATE_STORED_MAX;
        int final = (pos + chunk == raw_len);
        z[off++] = final ? 1 : 0;
        le16(z + off, (unsigned)chunk);
        off += 2;
        le16(z + off, (~((unsigned)chunk)) & 0xFFFFu);
        off += 2;
        memcpy(z + off, raw + pos, chunk);
        off += chunk;
        pos += chunk;
    } while (pos < raw_len);
    be32(z + off, adler32_buf(raw, raw_len));
    off += 4;

    *out_len = off;
    return z;
}

int tk_png_write(const char *path, const tk_canvas *cv)
{
    if (!path || !cv || !cv->pixels || cv->w <= 0 || cv->h <= 0)
        return -1;

    int bpp;
    unsigned char colortype;
    switch (cv->fmt) {
    case TK_FMT_RGBA8:
        bpp = 4;
        colortype = 6;
        break;
    case TK_FMT_A8:
        bpp = 1;
        colortype = 0;
        break;
    default:
        return -1;
    }
    if (cv->stride < (long long)cv->w * bpp)
        return -1;

    size_t row_bytes = (size_t)cv->w * (size_t)bpp;
    size_t raw_len = ((size_t)cv->h) * (row_bytes + 1);
    unsigned char *raw = (unsigned char *)malloc(raw_len);
    if (!raw)
        return -2;
    for (int y = 0; y < cv->h; y++) {
        unsigned char *drow = raw + (size_t)y * (row_bytes + 1);
        *drow = 0; /* PNG filter type 0 (None) */
        memcpy(drow + 1, cv->pixels + (size_t)y * (size_t)cv->stride, row_bytes);
    }

    size_t zlen = 0;
    unsigned char *z = zlib_stored(raw, raw_len, &zlen);
    free(raw);
    if (!z)
        return -2;

    size_t flen = PNG_SIG_LEN + (12 + 13) + (12 + zlen) + 12;
    unsigned char *f = (unsigned char *)malloc(flen);
    if (!f) {
        free(z);
        return -2;
    }

    static const unsigned char sig[PNG_SIG_LEN] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A
    };
    unsigned char ihdr[13];
    be32(ihdr, (unsigned long)cv->w);
    be32(ihdr + 4, (unsigned long)cv->h);
    ihdr[8] = 8;          /* bit depth */
    ihdr[9] = colortype;  /* 6 = RGBA, 0 = grayscale */
    ihdr[10] = 0;         /* compression: deflate */
    ihdr[11] = 0;         /* filter: adaptive off */
    ihdr[12] = 0;         /* no interlace */

    unsigned char *p = f;
    memcpy(p, sig, PNG_SIG_LEN);
    p += PNG_SIG_LEN;
    p = put_chunk(p, "IHDR", ihdr, 13);
    p = put_chunk(p, "IDAT", z, zlen);
    p = put_chunk(p, "IEND", NULL, 0);
    free(z);

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        free(f);
        return -2;
    }
    size_t written = fwrite(f, 1, flen, fp);
    int closed = fclose(fp); /* close even when the write failed */
    int rc = (written == flen && closed == 0) ? 0 : -2;
    free(f);
    return rc;
}
