// QR code tests: codes the same, module for module, as those macOS makes
// (CoreImage's CIQRCodeGenerator), whose own reader (CIDetector) read
// hundreds of ours, of every version; and texts of many lengths read
// back from their codes, their checks worked out here.

struct QrRead {
    i32 mask;
    b32 ok;    // both copies of what it says of itself, and its checks
    Str text;
};

static QrRead qrread(Arena *a, QrCode *q)
{
    QrRead r = {};
    i32    n = q->size;
    u32    one = 0, two = 0;
    for (i32 i = 14; i >= 0; i--) {
        i32 k = i<6 ? i : i<8 ? i+1 : i==8 ? 7 : 14-i;
        one = one<<1 | q->dark[i<8 ? k*n + 8 : 8*n + k];
        two = two<<1 | q->dark[i<8 ? 8*n + n-1-i : (n-15+i)*n + 8];
    }
    u32 said = one ^ 0x5412;
    u32 left = said;
    for (i32 i = 14; i >= 10; i--) {
        left ^= left>>i & 1 ? (u32)0x537<<(i-10) : 0;
    }
    r.mask = said>>10 & 7;
    r.ok   = one==two && !left && !(said>>13);

    // The codewords, off the modules that are not fixed
    i32    version = (n - 17)/4;
    QrMake m       = {n, q->dark, alloc<u8>(a, (iz)n*n)};
    QrMake blank   = {n, alloc<u8>(a, (iz)n*n), m.fixed};
    qrfixed(&blank, version);
    i32 words = qrwords(version);
    u8 *w     = alloc<u8>(a, words+1);
    i32 at    = 0;
    b32 up    = 1;
    for (i32 right = n-1; right > 0; right -= right==8 ? 3 : 2, up = !up) {
        for (i32 i = 0; i < n; i++) {
            i32 y = up ? n-1-i : i;
            for (i32 x = right; x > right-2; x--) {
                if (!m.fixed[y*n + x] && at<8*words) {
                    b32 dark = q->dark[y*n + x] ^ (b32)qrmask(r.mask, x, y);
                    w[at/8] |= (u8)(dark << (7 - at%8));
                    at++;
                }
            }
        }
    }
    r.ok = r.ok && at==8*words;

    // Logarithms of the field, to have the checks' roots be roots
    u8 pow[255] = {}, lg[256] = {};
    for (i32 i = 0, v = 1; i < 255; i++) {
        pow[i] = (u8)v;
        lg[v]  = (u8)i;
        v = v<<1 ^ (v&0x80 ? 0x11d : 0);
    }
    i32 blocks = qrblocks[version-1];
    i32 check  = qrcheck[version-1];
    i32 room   = words - blocks*check;
    u8 *text   = alloc<u8>(a, room);
    i32 got    = 0;
    for (i32 b = 0; b < blocks; b++) {
        i32 len  = room/blocks;
        i32 less = blocks - room%blocks;  // blocks one shorter
        i32 all  = 0;
        u8  block[256] = {};
        for (i32 i = 0; i < len; i++) {
            block[all++] = w[i*blocks + b];
        }
        if (b >= less) {
            block[all++] = w[len*blocks + b-less];
        }
        for (i32 i = 0; i < all; i++) {
            text[got++] = block[i];
        }
        for (i32 i = 0; i < check; i++) {
            block[all++] = w[room + i*blocks + b];
        }
        for (i32 root = 0; root < check; root++) {
            u8 v = 0;
            for (i32 i = 0; i < all; i++) {
                v = (u8)((v ? pow[(lg[v] + root)%255] : 0) ^ block[i]);
            }
            r.ok = r.ok && !v;
        }
    }

    // Bytes, how many, and they, half a byte off
    iz  len  = version<10 ? (text[0]&15)<<4 | text[1]>>4
                          : (text[0]&15)<<12 | text[1]<<4 | text[2]>>4;
    iz  from = version<10 ? 1 : 2;
    r.ok = r.ok && text[0]>>4==4 && from+len+1<=room;
    if (r.ok) {
        u8 *s = alloc<u8>(a, len);
        for (iz i = 0; i < len; i++) {
            s[i] = (u8)(text[from+i]<<4 | text[from+i+1]>>4);
        }
        r.text = {s, len};
    }
    return r;
}

static Str qrabc(Arena *a, iz len)
{
    u8 *s = alloc<u8>(a, len);
    for (iz i = 0; i < len; i++) {
        s[i] = (u8)('a' + i%26);
    }
    return {s, len};
}

static void test_qr(Test *t)
{
    Arena scratch = t->perm;
    struct { Str text; i32 size; u32 crc; } const known[] = {
        {"Prospero",             21,  0xaafa0817},
        {"phones",               21,  0x054306f5},
        {qrabc(&scratch, 300),   69,  0x4e1270ab},
        {qrabc(&scratch, 500),   85,  0x096da425},
        {qrabc(&scratch, 1000),  121, 0xb4ed4b55},
    };
    for (iz i = 0; i < countof(known); i++) {
        Arena  a = scratch;
        QrCode q = qrencode(&a, known[i].text);
        expect(t, "qr known size", istr(&a, q.size), istr(&a, known[i].size));
        expect(t, "qr known", istr(&a, zcrc32(0, q.dark, (iz)q.size*q.size)),
               istr(&a, known[i].crc));
    }

    // Each length up to where the longest addresses are, then some up to
    // the most there can be
    i32 masks = 0;
    for (iz len = 0; len <= 2331; len += len<320 ? 1 : len<2300 ? 97 : 1) {
        Arena  a = scratch;
        u8    *s = alloc<u8>(&a, len);
        for (iz i = 0; i < len; i++) {
            s[i] = (u8)(i*i*7 + len*13 + i/3);
        }
        QrCode q = qrencode(&a, {s, len});
        QrRead r = q.size ? qrread(&a, &q) : QrRead{};
        masks |= 1<<r.mask;
        expect(t, "qr read back", r.ok ? r.text : Str("unreadable"), {s, len});
        i32 v = (q.size - 17)/4;
        expect(t, "qr no smaller", istr(&a, v>1 && qrfits(v-1, len)), "0");
    }
    expect(t, "qr every mask", istr(&scratch, masks), "255");
    expect(t, "qr too long", istr(&scratch, qrencode(&scratch, qrabc(&scratch, 2332)).size), "0");
}
