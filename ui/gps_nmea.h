#ifndef PSP_GPS_NMEA_H
#define PSP_GPS_NMEA_H

/* Only report a fix from a complete, checksum-verified navigation sentence. */
struct gps_nmea {
    char line[128];
    unsigned length;
    unsigned last_sentence_ms;
    unsigned last_fix_ms;
    double latitude;
    double longitude;
    int seen_sentence;
    int has_fix;
};

static int gps_nmea_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int gps_nmea_coordinate(const char *p, const char *end) {
    unsigned digits = 0;
    int decimal = 0;
    for (; p < end; ++p) {
        if (*p >= '0' && *p <= '9') ++digits;
        else if (*p == '.' && !decimal) decimal = 1;
        else return 0;
    }
    return digits >= 4;
}

static int gps_nmea_degrees(const char *p, const char *end, char hemisphere,
                            double *degrees_out) {
    double raw = 0.0, fraction = 0.1;
    int after_dot = 0, whole_degrees;
    for (; p < end; ++p) {
        if (*p == '.') { after_dot = 1; continue; }
        if (*p < '0' || *p > '9') return 0;
        if (!after_dot) raw = raw * 10.0 + (*p - '0');
        else { raw += (*p - '0') * fraction; fraction *= 0.1; }
    }
    whole_degrees = (int)(raw / 100.0);
    *degrees_out = whole_degrees + (raw - whole_degrees * 100.0) / 60.0;
    if (hemisphere == 'S' || hemisphere == 'W') *degrees_out = -*degrees_out;
    return 1;
}

static void gps_nmea_sentence(struct gps_nmea *gps, unsigned now) {
    const char *s = gps->line;
    unsigned n = gps->length;
    if (n < 10 || s[0] != '$' || s[6] != ',' || s[n - 3] != '*') return;
    int hi = gps_nmea_hex(s[n - 2]), lo = gps_nmea_hex(s[n - 1]);
    if (hi < 0 || lo < 0) return;
    unsigned checksum = 0;
    for (unsigned i = 1; i < n - 3; ++i) checksum ^= (unsigned char)s[i];
    if (checksum != (unsigned)(16 * hi + lo)) return;
    gps->seen_sentence = 1;
    gps->last_sentence_ms = now;

    int rmc = s[3] == 'R' && s[4] == 'M' && s[5] == 'C';
    int gga = s[3] == 'G' && s[4] == 'G' && s[5] == 'A';
    if (!rmc && !gga) return;
    const char *field[8], *end[8];
    const char *p = s + 7, *limit = s + n - 3;
    unsigned count = 0;
    while (count < 8 && p < limit) {
        field[count] = p;
        while (p < limit && *p != ',') ++p;
        end[count++] = p;
        if (p < limit) ++p;
    }
    unsigned lat = rmc ? 2 : 1, lon = lat + 2, status = rmc ? 1 : 5;
    if (count < 6) return;
    int valid = end[status] == field[status] + 1 &&
        (rmc ? *field[status] == 'A' :
         (*field[status] >= '1' && *field[status] <= '5'));
    gps->has_fix = valid &&
        gps_nmea_coordinate(field[lat], end[lat]) &&
        end[lat + 1] == field[lat + 1] + 1 &&
        (*field[lat + 1] == 'N' || *field[lat + 1] == 'S') &&
        gps_nmea_coordinate(field[lon], end[lon]) &&
        end[lon + 1] == field[lon + 1] + 1 &&
        (*field[lon + 1] == 'E' || *field[lon + 1] == 'W');
    if (gps->has_fix &&
        gps_nmea_degrees(field[lat], end[lat], *field[lat + 1], &gps->latitude) &&
        gps_nmea_degrees(field[lon], end[lon], *field[lon + 1], &gps->longitude)) {
        gps->last_fix_ms = now;
    } else {
        gps->has_fix = 0;
    }
}

static void gps_nmea_feed(struct gps_nmea *gps, char byte, unsigned now) {
    if (byte == '$') {
        gps->line[0] = byte;
        gps->length = 1;
    } else if (gps->length && (byte == '\r' || byte == '\n')) {
        gps_nmea_sentence(gps, now);
        gps->length = 0;
    } else if (gps->length && gps->length < sizeof(gps->line)) {
        gps->line[gps->length++] = byte;
    } else {
        gps->length = 0;
    }
}

#endif
