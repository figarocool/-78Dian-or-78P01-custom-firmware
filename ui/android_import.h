/* One-shot import published by tools/import_android_backup.py. Keep existing
 * records, including activity logged between the USB copy and the next boot. */
static int p_merge_rows(unsigned char *dst, int old_count, int capacity, int size,
                        const unsigned char *src, unsigned rows) {
    unsigned char matched[P_CONTACTS_MAX] = {0};
    int count = old_count;
    for (unsigned i = 0; i < rows; ++i, src += size) {
        int found = 0;
        for (int j = 0; j < old_count && !found; ++j) {
            if (matched[j]) continue;
            const unsigned char *prior = dst + j * size;
            int k = 0;
            while (k < size && prior[k] == src[k]) ++k;
            if (k == size) { matched[j] = 1; found = 1; }
        }
        if (found) continue;
        if (count >= capacity) return -1;
        memcpy(dst + count * size, src, size);
        ++count;
    }
    return count;
}

static void p_import_android(void) {
    const char *path = "/persist/motorola-pending.bin";
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) return;
    uint32_t header[7];
    static unsigned char payload[P_CONTACTS_MAX * sizeof(p_contact_t) +
                                 3 * P_CALLS_MAX * sizeof(p_call_entry_t) +
                                 2 * P_SMS_MAX * sizeof(p_sms_t)];
    long n = sc3(3, fd, (long)header, sizeof(header));
    if (n != sizeof(header) || header[0] != 0x31444e41u) { sc1(6, fd); return; }
    struct {
        void *data;
        int *count;
        unsigned capacity, size;
    } lists[] = {
        {p_contacts, &p_contacts_cnt, P_CONTACTS_MAX, sizeof(p_contact_t)},
        {p_calls_rx, &p_calls_rx_cnt, P_CALLS_MAX, sizeof(p_call_entry_t)},
        {p_calls_missed, &p_calls_missed_cnt, P_CALLS_MAX, sizeof(p_call_entry_t)},
        {p_calls_tx, &p_calls_tx_cnt, P_CALLS_MAX, sizeof(p_call_entry_t)},
        {p_sms_rx, &p_sms_rx_cnt, P_SMS_MAX, sizeof(p_sms_t)},
        {p_sms_tx, &p_sms_tx_cnt, P_SMS_MAX, sizeof(p_sms_t)}
    };
    unsigned bytes = 0;
    for (int i = 0; i < 6; ++i) {
        if (header[i+1] > lists[i].capacity) { sc1(6, fd); return; }
        bytes += header[i+1] * lists[i].size;
    }
    unsigned char trailing;
    int complete = sc3(3, fd, (long)payload, bytes) == (long)bytes &&
                   sc3(3, fd, (long)&trailing, 1) == 0;
    sc1(6, fd);
    if (!complete) return;
    unsigned offset = 0;
    int counts[6];
    for (int i = 0; i < 6; ++i) {
        counts[i] = p_merge_rows(lists[i].data, *lists[i].count, lists[i].capacity,
                                 lists[i].size, payload + offset, header[i+1]);
        if (counts[i] < 0) return;
        offset += header[i+1] * lists[i].size;
    }
    for (int i = 0; i < 6; ++i) *lists[i].count = counts[i];
    for (int i = 0; i < P_SMS_MAX; ++i) p_sms_rx_new[i] = 0; /* imported history: already read */
    p_sms_new_count();
    p_sms_new_save();
    p_pb_rebuild_filter();
    if (p_save_contacts() && p_save_calls_and_sms()) {
        sc1(36, 0); /* persist renames before removing the retry marker */
        sc1(10, (long)path);
    }
}
