/* Per-story files keep only the currently displayed list in RAM. */
#define WA_STORIES 16
#define WA_VIEWERS 96
static struct {
    uint8_t owner[32];
    char id[64];
    uint32_t stamp, jpeg_size, count;
    char viewer[WA_VIEWERS][48];
} story;

static int story_read(unsigned slot, uint32_t now) {
    uint32_t h = wa_slot_file('T', slot, 0x31u), got = 0;
    if (!h) return 0;
    int rc = G->fs_read(h, &story, sizeof(story), &got);
    G->fs_close(h);
    return !rc && got == sizeof(story) && story.count <= WA_VIEWERS &&
        story.jpeg_size <= 16384 && !story.id[63] && story.stamp <= now &&
        now - story.stamp < 86400 && wa_signal_equal(story.owner, wa.sess.ident_pub, 32);
}

static int story_write(char kind, unsigned slot, const void *src, uint32_t size) {
    uint32_t h = wa_slot_file(kind, slot, 0x22u), wrote = 0;
    if (!h) h = wa_slot_file(kind, slot, 0x12u);
    if (!h) return 0;
    int rc = G->fs_write(h, src, size, &wrote);
    G->fs_close(h);
    return !rc && wrote == size;
}

static int story_find(const char *id, uint32_t now, int create) {
    int free_slot = -1;
    for (unsigned i = 0; i < WA_STORIES; i++) {
        if (story_read(i, now)) {
            if (wa_streq(id, story.id)) return i;
        } else if (free_slot < 0) free_slot = i;
    }
    if (!create || free_slot < 0) return -1;
    wa_memset(&story, 0, sizeof(story));
    wa_memcpy(story.owner, wa.sess.ident_pub, 32);
    wa_strlcpy(story.id, id, sizeof(story.id));
    return free_slot;
}

static int story_add_viewer(const uint8_t *jid, unsigned n) {
    if (!jid || !n || n >= sizeof(story.viewer[0]) || story.count >= WA_VIEWERS) return 0;
    for (unsigned i = 0; i < story.count; i++)
        if (wa_strlen(story.viewer[i]) == n && wa_signal_equal((const uint8_t *)story.viewer[i], jid, n)) return 0;
    wa_memcpy(story.viewer[story.count], jid, n);
    story.viewer[story.count++][n] = 0;
    return 1;
}

static void story_receipt(const char *id, const char *viewer) {
    if (!G->get_unix_time) return;
    int slot = story_find(id, G->get_unix_time(), 0);
    if (slot >= 0 && story_add_viewer((const uint8_t *)viewer, wa_strlen(viewer)))
        story_write('T', slot, &story, sizeof(story));
}

static void story_import(const uint8_t *info, uint32_t len) {
    uint32_t k, n, m;
    const uint8_t *key = wa_history_bytes(info, len, 1, &k);
    if (!key || !wa_history_number(key, k, 2) || !G->get_unix_time) return;
    const uint8_t *jid = wa_history_bytes(key, k, 1, &n);
    if (n != 16 || !wa_signal_equal(jid, (const uint8_t *)"status@broadcast", 16)) return;
    const uint8_t *raw = wa_history_bytes(key,k,3,&n);
    if (!raw || !n || n >= sizeof(story.id)) return;
    char id[64] = {0};
    wa_memcpy(id,raw,n);
    uint64_t stamp = wa_history_number(info,len,3);
    uint32_t now = G->get_unix_time();
    if (!stamp || stamp > now || now-stamp >= 86400) return;
    int slot = story_find(id,now,1);
    if (slot < 0) return;
    story.stamp = stamp;
    const uint8_t *msg = wa_history_bytes(info,len,2,&m);
    if (msg) {
        const uint8_t *media = wa_history_bytes(msg,m,3,&k);
        if (!media) media = wa_history_bytes(msg,m,9,&k);
        const uint8_t *jpeg = media ? wa_history_bytes(media,k,16,&n) : 0;
        if (jpeg && n && n <= 16384 && story_write('J',slot,jpeg,n)) story.jpeg_size=n;
    }
    for (uint32_t pos=0; pos<len;) {
        uint32_t f;
        const uint8_t *receipt;
        if (wa_history_field(info,len,&pos,&f,&receipt,&k)<0) return;
        if (f==40 && receipt && wa_history_number(receipt,k,3)) {
            jid=wa_history_bytes(receipt,k,1,&n);
            story_add_viewer(jid,n);
        }
    }
    story_write('T',slot,&story,sizeof(story));
}
