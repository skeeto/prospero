// QR codes (ISO/IEC 18004), which show a phone's camera an address: a
// text as bytes, in the smallest of the 40 versions that holds it, with
// the medium one of the four levels of error correction.
//
// A code is a square of modules, dark or light. Some are fixed: the
// finders in three corners, the timing lines between them, alignment
// marks, and what says which version, correction and mask it has. The
// others hold the text's codewords (bytes) and the check codewords of a
// Reed-Solomon code, in blocks that are interleaved, so that a smudge
// hurts each a little. A mask flips them in one of eight patterns, the
// one that looks least like a finder and has the fewest large areas.
//
// Pure: phoneui.cpp draws it.
//
// This is free and unencumbered software released into the public domain.

enum : i32 {
    QR_VERSIONS = 40,
    QR_QUIET    = 4,    // modules of light around it, which readers need
    QR_CHECKMAX = 30,   // check codewords of a block, at most
};

struct QrCode {
    i32 size;  // modules along a side, 0 if the text is too long
    u8 *dark;  // each row by row: 1 dark, 0 light
};

// Per version: a block's check codewords, and how many blocks there are
static u8 const qrcheck[QR_VERSIONS] = {
    10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
    26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28,
};
static u8 const qrblocks[QR_VERSIONS] = {
    1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16,
    17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49,
};

static i32 qrsize(i32 version)
{
    return 17 + 4*version;
}

// The alignment marks' middles, along either axis: 6, and then evenly up
// to 6 from the far side, but for the first gap, which takes what is over
static i32 qrmarks(i32 version, i32 *at)
{
    if (version == 1) {
        return 0;
    }
    i32 n    = version/7 + 2;
    i32 step = version==32 ? 26 : (2*version + 2 + n-2)/(n-1)*2;
    at[0] = 6;
    for (i32 i = 1; i < n; i++) {
        at[i] = qrsize(version) - 7 - (n-1-i)*step;
    }
    return n;
}

// The codewords a version holds, for text and checks: the modules that
// are not fixed, by the byte.
static i32 qrwords(i32 version)
{
    i32 size  = qrsize(version);
    i32 at[8] = {};
    i32 marks = qrmarks(version, at);
    i32 fixed = 3*8*8 + 2*(size - 16);        // finders, timing lines
    if (marks) {
        fixed += (marks*marks - 3)*25;        // all but where the finders are
        fixed -= 2*(marks - 2)*5;             // some lie across a timing line
    }
    fixed += 2*15 + 1 + (version>=7 ? 2*18 : 0);
    return (size*size - fixed)/8;
}

// And for text alone, with its header.
static i32 qrroom(i32 version)
{
    return qrwords(version) - qrcheck[version-1]*qrblocks[version-1];
}

static i32 qrlenbits(i32 version)
{
    return version<10 ? 8 : 16;
}

static b32 qrfits(i32 version, iz len)
{
    return 4 + qrlenbits(version) + 8*len <= 8*(iz)qrroom(version);
}

// A product in the field of 256 elements that the check codewords are in
static u8 qrmul(u8 x, u8 y)
{
    u32 r = 0;
    for (i32 i = 7; i >= 0; i--) {
        r = (r << 1) ^ (r>>7)*0x11d;
        r ^= (u32)(y>>i & 1)*x;
    }
    return (u8)r;
}

// The n check codewords of a block: what is left of it, as a polynomial,
// divided by the one with the roots 2^0 to 2^(n-1).
static void qrchecks(u8 *out, i32 n, u8 *data, i32 len)
{
    u8 gen[QR_CHECKMAX] = {};  // its coefficients below the leading 1
    gen[n-1] = 1;
    u8 root = 1;
    for (i32 i = 0; i < n; i++) {
        for (i32 k = 0; k < n; k++) {
            gen[k] = (u8)(qrmul(gen[k], root) ^ (k+1<n ? gen[k+1] : 0));
        }
        root = qrmul(root, 2);
    }
    __builtin_memset(out, 0, (uz)n);
    for (i32 i = 0; i < len; i++) {
        u8 lead = (u8)(data[i] ^ out[0]);
        for (i32 k = 0; k < n; k++) {
            out[k] = (u8)((k+1<n ? out[k+1] : 0) ^ qrmul(gen[k], lead));
        }
    }
}

// All of a code's codewords in the order they are placed: the text's, a
// block at a time, then their checks, each interleaved.
static u8 *qrdata(Arena *a, Str s, i32 version)
{
    i32 room = qrroom(version);
    u8 *text = allocbytes(a, room);
    __builtin_memset(text, 0, (uz)room);
    i32 at   = 0;
    i32 bits = qrlenbits(version);
    u32 head = (u32)4<<bits | (u32)s.len;  // bytes, and how many
    for (i32 i = 4+bits-1; i >= 0; i--, at++) {
        text[at/8] |= (u8)((head>>i & 1) << (7 - at%8));
    }
    for (iz i = 0; i < s.len; i++, at += 8) {  // always half a byte in
        text[at/8]     |= (u8)(s[i] >> 4);
        text[at/8 + 1] |= (u8)(s[i] << 4);
    }
    at = at/8 + 1;  // ended by the zeros left of it
    for (i32 i = 0; at+i < room; i++) {
        text[at+i] = i&1 ? 0x11 : 0xec;
    }

    // The blocks are of two lengths, the longer ones last
    i32 words  = qrwords(version);
    i32 blocks = qrblocks[version-1];
    i32 check  = qrcheck[version-1];
    i32 len    = room / blocks;           // the text of a shorter one
    i32 more   = blocks - room%blocks;    // the first of the longer ones
    u8 *out    = allocbytes(a, words);
    for (i32 b = 0, from = 0; b < blocks; b++) {
        i32 n = len + (b >= more);
        for (i32 i = 0; i < n; i++) {
            out[i<len ? i*blocks + b : len*blocks + b-more] = text[from+i];
        }
        u8 sums[QR_CHECKMAX];
        qrchecks(sums, check, text+from, n);
        for (i32 i = 0; i < check; i++) {
            out[room + i*blocks + b] = sums[i];
        }
        from += n;
    }
    return out;
}

// The code as it is made: its modules, and which of them are fixed
struct QrMake {
    i32 size;
    u8 *dark;
    u8 *fixed;
};

static void qrfix(QrMake *q, i32 x, i32 y, b32 dark)
{
    if (x>=0 && x<q->size && y>=0 && y<q->size) {
        q->dark[y*q->size + x]  = dark != 0;
        q->fixed[y*q->size + x] = 1;
    }
}

// A finder or an alignment mark around (x, y): rings around a dot, the
// one at light light, as is all of the outermost at out, if any.
static void qrrings(QrMake *q, i32 x, i32 y, i32 light, i32 out, i32 reach)
{
    for (i32 dy = -reach; dy <= reach; dy++) {
        for (i32 dx = -reach; dx <= reach; dx++) {
            i32 ax   = dx<0 ? -dx : dx;
            i32 ay   = dy<0 ? -dy : dy;
            i32 ring = ax>ay ? ax : ay;
            qrfix(q, x+dx, y+dy, ring!=light && ring!=out);
        }
    }
}

// v and the n bits that check it, as the generator gen (of n+1 bits)
// leaves them.
static u32 qrbch(u32 v, i32 n, u32 gen)
{
    u32 r = v << n;
    for (i32 i = 31; i >= n; i--) {
        r ^= r>>i & 1 ? gen<<(i-n) : 0;
    }
    return v<<n | r;
}

// The level (medium is 0) and the mask, twice, beside the finders
static void qrformat(QrMake *q, i32 mask)
{
    u32 v = qrbch((u32)mask, 10, 0x537) ^ 0x5412;
    i32 n = q->size;
    for (i32 i = 0; i < 15; i++) {
        b32 dark = v>>i & 1;
        i32 k    = i + (i >= 6);      // past the timing line
        if (i < 8) {
            qrfix(q, 8, k, dark);
            qrfix(q, n-1-i, 8, dark);
        } else {
            qrfix(q, i==8 ? 7 : 14-i, 8, dark);
            qrfix(q, 8, n-15+i, dark);
        }
    }
    qrfix(q, 8, n-8, 1);
}

static void qrfixed(QrMake *q, i32 version)
{
    i32 n = q->size;
    for (i32 i = 0; i < n; i++) {
        qrfix(q, 6, i, !(i & 1));
        qrfix(q, i, 6, !(i & 1));
    }
    i32 at[8] = {};
    i32 marks = qrmarks(version, at);
    for (i32 i = 0; i < marks; i++) {
        for (i32 k = 0; k < marks; k++) {
            b32 corner = (!i && !k) || (!i && k==marks-1) || (i==marks-1 && !k);
            if (!corner) {
                qrrings(q, at[i], at[k], 1, -1, 2);
            }
        }
    }
    qrrings(q, 3, 3, 2, 4, 4);
    qrrings(q, n-4, 3, 2, 4, 4);
    qrrings(q, 3, n-4, 2, 4, 4);
    qrformat(q, 0);  // for now, to have its place
    u32 v = version>=7 ? qrbch((u32)version, 12, 0x1f25) : 0;
    for (i32 i = 0; v && i < 18; i++) {
        b32 dark = v>>i & 1;
        qrfix(q, n-11 + i%3, i/3, dark);
        qrfix(q, i/3, n-11 + i%3, dark);
    }
}

// The codewords' bits, two modules wide up and down from the right,
// past the timing line. The few modules left over stay light.
static void qrplace(QrMake *q, u8 *words, i32 nwords)
{
    i32 n  = q->size;
    i32 at = 0;
    b32 up = 1;
    for (i32 right = n-1; right > 0; right -= 2, up = !up) {
        right -= right == 6;
        for (i32 i = 0; i < 2*n; i++) {
            i32 x = right - (i & 1);
            i32 y = up ? n-1 - i/2 : i/2;
            if (!q->fixed[y*n + x] && at<8*nwords) {
                q->dark[y*n + x] = words[at/8]>>(7 - at%8) & 1;
                at++;
            }
        }
    }
}

static b32 qrmask(i32 mask, i32 x, i32 y)
{
    switch (mask) {
    case 0: return (x + y)%2 == 0;
    case 1: return y%2 == 0;
    case 2: return x%3 == 0;
    case 3: return (x + y)%3 == 0;
    case 4: return (x/3 + y/2)%2 == 0;
    case 5: return x*y%2 + x*y%3 == 0;
    case 6: return (x*y%2 + x*y%3)%2 == 0;
    }
    return ((x + y)%2 + x*y%3)%2 == 0;
}

// Flip what a mask flips; again, and it is as before.
static void qrflip(QrMake *q, i32 mask)
{
    for (i32 y = 0; y < q->size; y++) {
        for (i32 x = 0; x < q->size; x++) {
            i32 i = y*q->size + x;
            q->dark[i] ^= !q->fixed[i] && qrmask(mask, x, y);
        }
    }
}

// How hard a code is to read, by the standard's measure: for long runs
// of one color, for squares of one, for what looks like a finder, and
// for more of one color than of the other.
static i64 qrbad(QrMake *q)
{
    i32 n    = q->size;
    i64 bad  = 0;
    i64 dark = 0;
    for (i32 across = 0; across < 2; across++) {
        for (i32 i = 0; i < n; i++) {
            i32 run  = 0;
            u32 last = 0;  // the latest 11 modules
            for (i32 k = 0; k < n; k++) {
                u32 m = q->dark[across ? i*n + k : k*n + i];
                run  = k && m==(last & 1) ? run+1 : 1;
                last = (last<<1 | m) & 0x7ff;
                bad += run==5 ? 3 : run>5;
                bad += k>=10 && (last==0x5d0 || last==0x05d) ? 40 : 0;
                dark += across & m;
            }
        }
    }
    for (i32 y = 0; y+1 < n; y++) {
        for (i32 x = 0; x+1 < n; x++) {
            u8 *m = q->dark + y*n + x;
            bad += m[0]==m[1] && m[0]==m[n] && m[0]==m[n+1] ? 3 : 0;
        }
    }
    i64 off = 20*dark - 10*(i64)n*n;  // twentieths of all, from half
    off = off<0 ? -off : off;
    return bad + off/((i64)n*n)*10;
}

static QrCode qrencode(Arena *a, Str s)
{
    i32 version = 1;
    for (; version<=QR_VERSIONS && !qrfits(version, s.len); version++) {}
    if (version > QR_VERSIONS) {
        return {};
    }

    QrMake q = {};
    q.size  = qrsize(version);
    q.dark  = allocbytes(a, (iz)q.size*q.size);
    q.fixed = allocbytes(a, (iz)q.size*q.size);
    __builtin_memset(q.dark, 0, (uz)q.size*(uz)q.size);
    __builtin_memset(q.fixed, 0, (uz)q.size*(uz)q.size);
    qrfixed(&q, version);
    qrplace(&q, qrdata(a, s, version), qrwords(version));

    i32 best  = 0;
    i64 least = 0;
    for (i32 mask = 0; mask < 8; mask++) {
        qrflip(&q, mask);
        qrformat(&q, mask);
        i64 bad = qrbad(&q);
        qrflip(&q, mask);
        if (!mask || bad<least) {
            best  = mask;
            least = bad;
        }
    }
    qrflip(&q, best);
    qrformat(&q, best);

    QrCode r = {};
    r.size = q.size;
    r.dark = q.dark;
    return r;
}
