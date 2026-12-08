/* PCM WAV, 44.1 kHz, 16-bit mono/stereo. Map the file for paced DL1 playback. */
static unsigned char *wav_map;
static unsigned wav_size, wav_cursor, wav_end, wav_channels;
static const char *wav_status = "";
static unsigned le16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned le32(const unsigned char *p) { return le16(p) | (le16(p+2) << 16); }
static int fourcc(const unsigned char *p, const char *s) {
    return p[0]==s[0] && p[1]==s[1] && p[2]==s[2] && p[3]==s[3];
}
static void wav_close(void) {
    if (wav_map) sc3(91, (long)wav_map, wav_size, 0);
    wav_map = 0;
}
static int wav_parse(const unsigned char *p, unsigned size) {
    if (size < 12 || !fourcc(p,"RIFF") || !fourcc(p+8,"WAVE")) return 0;
    unsigned riff = le32(p+4);
    if (riff < 4) return 0;
    if (riff > size-8) riff = size-8;   /* truncated file (ringtone cut to 60 s) */
    unsigned end = riff+8, channels = 0;
    for (unsigned i=12; end-i >= 8;) {
        unsigned len = le32(p+i+4);
        const unsigned char *tag = p+i;
        i += 8;
        if (len > end-i) {
            if (!fourcc(tag,"data") || !channels) return 0;
            len = (end-i) & ~(2*channels-1);     /* data cut short: play what is there */
        }
        if (fourcc(tag,"fmt ")) {
            if (len < 16 || le16(p+i)!=1 || le32(p+i+4)!=44100 || le16(p+i+14)!=16) return 0;
            channels = le16(p+i+2);
            if ((channels!=1 && channels!=2) || le16(p+i+12)!=2*channels) return 0;
        }
        if (fourcc(tag,"data") && channels && len && len%(2*channels)==0) {
            wav_channels=channels; wav_cursor=i; wav_end=i+len;
            return 1;
        }
        i += len;
        if (len & 1) { if (i==end) break; i++; }
    }
    return 0;
}
static void wav_play(const char *path) {
    wav_close();
    wav_status = "AUDIO NON INIZIALIZZATO";
    if (!audio_ok) return;
    wav_status = "FILE NON LEGGIBILE";
    int fd = sc3(5,(long)path,0,0);
    if (fd < 0) return;
    long size = sc3(19,fd,0,2);
    long addr = size > 0 ? sc6(192,0,size,1,2,fd,0) : -1;
    sc1(6,fd);
    if (addr < 0 && addr >= -4095) return;
    wav_map=(unsigned char *)addr; wav_size=size;
    if (!wav_parse(wav_map,wav_size)) {
        wav_close(); wav_status="SERVE WAV PCM 44100 HZ 16 BIT"; return;
    }
    wav_status="RIPRODUZIONE WAV";
}
