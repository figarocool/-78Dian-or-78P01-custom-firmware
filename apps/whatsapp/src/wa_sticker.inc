/* Embedded PNG previews. Reuse the inactive history buffer while viewing. */
static uint32_t sticker_be32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24) | ((uint32_t)p[1]<<16) | ((uint32_t)p[2]<<8) | p[3];
}

static unsigned sticker_paeth(int left, int above, int corner) {
    int a = above - corner, b = left - corner, c = a + b;
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    if (c < 0) c = -c;
    return a <= b && a <= c ? left : b <= c ? above : corner;
}

static int wa_draw_sticker(uint8_t *png, unsigned size) {
    if (size < 33 || !wa_signal_equal(png,(const uint8_t *)"\x89PNG\r\n\x1a\n",8) ||
        sticker_be32(png+8) != 13 || sticker_be32(png+12) != 0x49484452) return -1;
    unsigned w = sticker_be32(png+16), h = sticker_be32(png+20);
    unsigned depth = png[24], type = png[25];
    if (!w || w > 256 || !h || h > 256 || png[26] || png[27] || png[28]) return -1;
    unsigned channels;
    switch (type) {
        case 0: case 3: channels = 1; break;
        case 2: channels = 3; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return -1;
    }
    if (depth != 8 && !(channels == 1 && (depth == 1 || depth == 2 || depth == 4))) return -1;
    unsigned stride = (w * channels * depth + 7)/8;
    unsigned bytes = h * (stride + 1);
    if (bytes > sizeof(history_workspace.sticker_rows)) return -1;
    uint8_t palette[768], alpha[256];
    unsigned colors = 0, data = 0, pos = 33;
    int ended = 0;
    wa_memset(alpha,255,sizeof(alpha));
    while (size-pos >= 12) {
        unsigned n = sticker_be32(png+pos), chunk = sticker_be32(png+pos+4);
        if (n > size-pos-12) return -1;
        const uint8_t *src = png+pos+8;
        if (chunk == 0x504c5445) { /* PLTE */
            if (n > sizeof(palette) || n % 3) return -1;
            wa_memcpy(palette,src,n);
            colors = n/3;
        } else if (chunk == 0x74524e53 && type == 3) { /* tRNS */
            if (n > sizeof(alpha)) return -1;
            wa_memcpy(alpha,src,n);
        } else if (chunk == 0x49444154) { /* IDAT, compact forward */
            for (unsigned i=0; i<n; i++) png[data++] = src[i];
        } else if (chunk == 0x49454e44) {
            ended = n == 0;
            break;
        }
        pos += n+12;
    }
    uint8_t *rows = history_workspace.sticker_rows;
    if (!ended || !G->fb || G->screen_h <= 48 || !G->screen_w ||
        wa_inflate_zlib(png,data,rows,bytes) != (int)bytes) return -1;
    unsigned scale = G->screen_w / w;
    unsigned vertical = (G->screen_h-48) / h;
    if (scale > vertical) scale = vertical;
    if (scale > 3) scale = 3;
    /* Oversized previews are sampled at half resolution. */
    unsigned step = scale ? 1 : 2;
    if (!scale) scale = 1;
    unsigned dw = ((w+step-1)/step)*scale, dh = ((h+step-1)/step)*scale;
    if (dw > G->screen_w || dh > (unsigned)G->screen_h-48) return -1;
    unsigned x0 = (G->screen_w-dw)/2, y0 = (G->screen_h-dh)/2;
    G->clear(COL_WHITE);
    for (unsigned y=0; y<h; y++) {
        uint8_t *row = rows+y*(stride+1)+1;
        unsigned filter = row[-1];
        if (filter > 4) return -1;
        for (unsigned i=0; i<stride; i++) {
            int l = i>=channels ? row[i-channels] : 0;
            int a = y ? (row-stride-1)[i] : 0;
            int c = y && i>=channels ? (row-stride-1)[i-channels] : 0;
            row[i] += filter==1 ? l : filter==2 ? a : filter==3 ? (l+a)/2 :
                      filter==4 ? sticker_paeth(l,a,c) : 0;
        }
        if (y % step) continue;
        for (unsigned x=0; x<w; x+=step) {
            unsigned r,g,b,opacity=255;
            if (channels == 1) {
                unsigned mask = (1u<<depth)-1;
                unsigned v = (row[x*depth/8] >> (8-depth-(x*depth%8))) & mask;
                if (type == 3) {
                    if (v >= colors) return -1;
                    r=palette[3*v]; g=palette[3*v+1]; b=palette[3*v+2]; opacity=alpha[v];
                } else r=g=b=v*255/mask;
            } else {
                const uint8_t *pixel=row+x*channels;
                r=pixel[0]; g=channels==2?r:pixel[1]; b=channels==2?r:pixel[2];
                if (type==4 || type==6) opacity=pixel[channels-1];
            }
            r=255-(255-r)*opacity/255; g=255-(255-g)*opacity/255; b=255-(255-b)*opacity/255;
            for (unsigned dy=0; dy<scale; dy++) {
                uint16_t *dst=G->fb+(y0+y/step*scale+dy)*G->screen_w+x0+x/step*scale;
                for (unsigned dx=0; dx<scale; dx++) dst[dx]=RGB565(r,g,b);
            }
        }
    }
    return 0;
}

static void wa_show_sticker(const char *path) {
    uint16_t wide[48];
    to_u16(path,wide,48);
    uint32_t h = path[0] ? G->fs_open(wide,0x31u) : 0, got=0;
    uint32_t rc = h ? G->fs_read(h,wa_jpeg_buffer,sizeof(wa_jpeg_buffer),&got) : 1;
    if (h) G->fs_close(h);
    if (rc || wa_draw_sticker(wa_jpeg_buffer,got) < 0) {
        G->popup_message("Sticker","Anteprima non disponibile","",0);
        return;
    }
    wa_softkeys("Sticker","Indietro");
    G->present();
    (void)wa_wait_key();
}
