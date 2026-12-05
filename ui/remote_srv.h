/*
 * remote_srv.h - Optional SSH (Dropbear + SCP, port 22) and FTP (BusyBox ftpd,
 * port 21) servers with customizable username/password stored in /persist/remote_srv.cfg.
 * Both servers are OFF by default and only run when enabled in Settings.
 */
#ifndef REMOTE_SRV_H
#define REMOTE_SRV_H

static int  remote_ssh_en = 0;          /* 0=OFF (default), 1=ON */
static int  remote_ftp_en = 0;          /* 0=OFF (default), 1=ON */
static int  remote_samba_en = 0;
static int  remote_view_en = 0;
static long remote_ssh_pid = -1;
static long remote_ftp_pid = -1;
static long remote_smbd_pid = -1, remote_nmbd_pid = -1;
static long remote_view_pid = -1;
static volatile uint8_t *remote_view_keys;
static volatile uint32_t *remote_view_touch;
static uint32_t remote_view_touch_seq;
static char remote_user[25] = "psp";
static char remote_pass[33] = "psp78p01";

static void remote_strcpy(char *d, const char *s, int cap) {
    int i = 0;
    while (s && s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int remote_streq(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return *a == 0 && *b == 0;
}

static void remote_save_cfg(void) {
    char buf[160];
    char *o = buf, *e = buf + sizeof(buf) - 1;
    const char *p;
    p = remote_ssh_en ? "ssh=1\n" : "ssh=0\n"; while (*p && o < e) *o++ = *p++;
    p = remote_ftp_en ? "ftp=1\n" : "ftp=0\n"; while (*p && o < e) *o++ = *p++;
    p = remote_samba_en ? "samba=1\n" : "samba=0\n"; while (*p && o < e) *o++ = *p++;
    p = remote_view_en ? "view=1\n" : "view=0\n"; while (*p && o < e) *o++ = *p++;
    p = "user="; while (*p && o < e) *o++ = *p++;
    p = remote_user; while (*p && o < e) *o++ = *p++;
    if (o < e) *o++ = '\n';
    p = "pass="; while (*p && o < e) *o++ = *p++;
    p = remote_pass; while (*p && o < e) *o++ = *p++;
    if (o < e) *o++ = '\n';
    *o = 0;
    write_file_str(persist_mounted ? "/persist/remote_srv.cfg" : "/mnt/internal/remote_srv.cfg", buf);
}

static void remote_load_cfg(void) {
    int fd = (int)sc3(5, (long)"/persist/remote_srv.cfg", 0, 0);
    if (fd < 0) fd = (int)sc3(5, (long)"/mnt/internal/remote_srv.cfg", 0, 0);
    if (fd < 0) return;
    char buf[160];
    long n = sc3(3, fd, (long)buf, sizeof(buf) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    buf[n] = 0;
    char *p = buf;
    while (*p) {
        char *line = p;
        while (*p && *p != '\n' && *p != '\r') p++;
        while (*p == '\n' || *p == '\r') *p++ = 0;
        if (line[0]=='s'&&line[1]=='s'&&line[2]=='h'&&line[3]=='=') remote_ssh_en = (line[4] == '1');
        else if (line[0]=='f'&&line[1]=='t'&&line[2]=='p'&&line[3]=='=') remote_ftp_en = (line[4] == '1');
        else if (line[0]=='s'&&line[1]=='a'&&line[2]=='m'&&line[3]=='b'&&line[4]=='a'&&line[5]=='=') remote_samba_en = (line[6] == '1');
        else if (line[0]=='v'&&line[1]=='i'&&line[2]=='e'&&line[3]=='w'&&line[4]=='=') remote_view_en = (line[5] == '1');
        else if (line[0]=='u'&&line[1]=='s'&&line[2]=='e'&&line[3]=='r'&&line[4]=='=' && line[5])
            remote_strcpy(remote_user, line + 5, sizeof(remote_user));
        else if (line[0]=='p'&&line[1]=='a'&&line[2]=='s'&&line[3]=='s'&&line[4]=='=' && line[5])
            remote_strcpy(remote_pass, line + 5, sizeof(remote_pass));
    }
}

static void remote_run_sh(const char *cmd) {
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/bin/busybox", "sh", "-c", cmd, (const char *)0 };
        const char *envp[] = { "PATH=/system/bin:/bin:/sbin:/usr/bin", "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) {
        int st = 0;
        for (int i = 0; i < 60; i++) {
            if (sc4(114, pid, (long)&st, 1 /* WNOHANG */, 0) == pid) break;
            sleep_ms(20);
        }
    }
}

/* Populate /etc/passwd, /etc/shadow, /etc/group, /etc/shells and hash password via busybox chpasswd. */
static void remote_sync_user(void) {
    char pw[256], sh[192], chp[96];
    char *o, *e;
    const char *p;

    write_file_str("/etc/group", "root:x:0:\n");
    write_file_str("/etc/shells", "/bin/sh\n/bin/ash\n");

    o = pw; e = pw + sizeof(pw) - 1;
    p = "root:x:0:0:root:/root:/bin/sh\n"; while (*p && o < e) *o++ = *p++;
    if (!remote_streq(remote_user, "root")) {
        p = remote_user; while (*p && o < e) *o++ = *p++;
        p = ":x:0:0:PSP User:/mnt/internal:/bin/sh\n"; while (*p && o < e) *o++ = *p++;
    }
    *o = 0;
    write_file_str("/etc/passwd", pw);

    o = sh; e = sh + sizeof(sh) - 1;
    p = "root:*:19000:0:99999:7:::\n"; while (*p && o < e) *o++ = *p++;
    if (!remote_streq(remote_user, "root")) {
        p = remote_user; while (*p && o < e) *o++ = *p++;
        p = ":*:19000:0:99999:7:::\n"; while (*p && o < e) *o++ = *p++;
    }
    *o = 0;
    write_file_str("/etc/shadow", sh);

    o = chp; e = chp + sizeof(chp) - 1;
    p = remote_user; while (*p && o < e) *o++ = *p++;
    if (o < e) *o++ = ':';
    p = remote_pass; while (*p && o < e) *o++ = *p++;
    if (o < e) *o++ = '\n';
    *o = 0;
    write_file_str("/tmp/.chp", chp);
    remote_run_sh("mkdir -p /root /persist/ssh /etc && ln -sfn /persist/ssh /etc/dropbear && /bin/busybox chpasswd < /tmp/.chp; rm -f /tmp/.chp");
}

static void remote_stop_pid(long *pid) {
    if (*pid > 0) {
        sc3(37, *pid, 15 /* SIGTERM */, 0);
        int st = 0;
        for (int i = 0; i < 10; i++) {
            if (sc4(114, *pid, (long)&st, 1, 0) == *pid) { *pid = -1; return; }
            sleep_ms(15);
        }
        sc3(37, *pid, 9 /* SIGKILL */, 0);
        sc4(114, *pid, (long)&st, 0, 0);
        *pid = -1;
    }
}

static void remote_ssh_start(void) {
    if (remote_ssh_pid > 0) return;
    remote_sync_user();
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/system/bin/dropbear", "-R", "-F", "-E", "-p", "22", (const char *)0 };
        const char *envp[] = {
            "PATH=/system/bin:/bin:/sbin:/usr/bin",
            "LD_LIBRARY_PATH=/system/lib",
            "HOME=/mnt/internal",
            (const char *)0
        };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) remote_ssh_pid = pid;
}

static void remote_ftp_start(void) {
    if (remote_ftp_pid > 0) return;
    remote_sync_user();
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = {
            "/system/bin/busybox-extras", "tcpsvd", "-E", "0.0.0.0", "21",
            "/system/bin/busybox-extras", "ftpd", "-w", "/mnt/internal",
            (const char *)0
        };
        const char *envp[] = {
            "PATH=/system/bin:/bin:/sbin:/usr/bin",
            "LD_LIBRARY_PATH=/system/lib",
            (const char *)0
        };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) remote_ftp_pid = pid;
}

static void remote_samba_start(void) {
    if(remote_smbd_pid>0 && remote_nmbd_pid>0)return;
    static const char conf[] =
        "[global]\n"
        "workgroup = WORKGROUP\nnetbios name = PSPPHONE\nserver role = standalone server\n"
        "security = user\nmap to guest = Bad User\nguest account = root\n"
        "server min protocol = SMB2_02\nserver max protocol = SMB3\n"
        "smb ports = 445 139\ninterfaces = lo wlan0\nbind interfaces only = yes\n"
        "disable netbios = no\nload printers = no\nprinting = bsd\nprintcap name = /dev/null\n"
        "private dir = /persist/samba/private\nstate directory = /persist/samba/state\n"
        "cache directory = /tmp/samba/cache\nlock directory = /tmp/samba/lock\n"
        "pid directory = /tmp/samba\nmodules dir = /system/lib/samba\n"
        "log file = /tmp/samba/log.%m\nmax log size = 100\n"
        "[MemoryStick]\npath = /mnt/internal\nbrowseable = yes\nread only = no\n"
        "guest ok = yes\nforce user = root\ncreate mask = 0666\ndirectory mask = 0777\n"
        "[MicroSD]\npath = /mnt/sdcard\nbrowseable = yes\nread only = no\n"
        "guest ok = yes\nforce user = root\ncreate mask = 0666\ndirectory mask = 0777\n";
    write_file_str("/tmp/pspphone-smb.conf",conf);
    remote_run_sh("mkdir -p /tmp/samba/cache /tmp/samba/lock /persist/samba/private /persist/samba/state; chmod 0777 /mnt/internal /mnt/sdcard 2>/dev/null");
    long pid=sc1(2,0);
    if(pid==0){const char *argv[]={"/system/bin/smbd","-F","--no-process-group","-s","/tmp/pspphone-smb.conf",(const char*)0};
        const char *envp[]={"PATH=/system/bin:/bin:/sbin:/usr/bin","LD_LIBRARY_PATH=/system/lib:/system/lib/samba",(const char*)0};
        sc3(11,(long)argv[0],(long)argv,(long)envp);sc1(248,127);}
    if(pid>0)remote_smbd_pid=pid;
    pid=sc1(2,0);
    if(pid==0){const char *argv[]={"/system/bin/nmbd","-F","--no-process-group","-s","/tmp/pspphone-smb.conf",(const char*)0};
        const char *envp[]={"PATH=/system/bin:/bin:/sbin:/usr/bin","LD_LIBRARY_PATH=/system/lib:/system/lib/samba",(const char*)0};
        sc3(11,(long)argv[0],(long)argv,(long)envp);sc1(248,127);}
    if(pid>0)remote_nmbd_pid=pid;
}

static void remote_view_start(void) {
    if(remote_view_pid>0)return;
    if(!remote_view_keys){
        int fd=(int)sc3(5,(long)"/tmp/psp_remote_keys",2|0100,0600);
        if(fd<0)return;
        sc3(93,fd,200,0);
        long map=sc6(192,0,4096,3,1,fd,0);
        sc1(6,fd);
        if(map<0&&map>-4096)return;
        remote_view_keys=(volatile uint8_t*)map;
        for(int i=0;i<200;i++)remote_view_keys[i]=0;
    }
    if(!remote_view_touch){
        int fd=(int)sc3(5,(long)"/tmp/psp_remote_touch",2|0100,0600);
        if(fd<0)return;
        sc3(93,fd,20,0);
        long map=sc6(192,0,4096,3,1,fd,0);
        sc1(6,fd);
        if(map<0&&map>-4096)return;
        remote_view_touch=(volatile uint32_t*)map;
        for(int i=0;i<5;i++)remote_view_touch[i]=0;
        remote_view_touch_seq=0;
    }
    long pid=sc1(2,0);
    if(pid==0){
        const char *argv[]={"/system/bin/psp_remote_view",(const char*)0};
        const char *envp[]={"PATH=/system/bin:/bin:/sbin:/usr/bin","LD_LIBRARY_PATH=/system/lib",(const char*)0};
        sc3(11,(long)argv[0],(long)argv,(long)envp);sc1(248,127);
    }
    if(pid>0)remote_view_pid=pid;
}

static void remote_view_toggle(void) {
    remote_view_en=!remote_view_en;
    if(remote_view_en){remote_view_touch_seq=0;remote_view_start();}
    else {remote_stop_pid(&remote_view_pid);if(remote_view_keys)for(int i=0;i<200;i++)remote_view_keys[i]=0;if(remote_view_touch){remote_view_touch[0]=0;remote_view_touch_seq=remote_view_touch[4];}}
    remote_save_cfg();
}

static int remote_view_key_down(int pin) {
    return remote_view_keys && pin>=0 && pin<200 && remote_view_keys[pin];
}

static int remote_view_touch_read(int *x, int *y) {
    if(!remote_view_touch)return 0;
    uint32_t stamp=remote_view_touch[3];
    uint32_t seq=remote_view_touch[4];
    if(seq==remote_view_touch_seq)return 0;
    remote_view_touch_seq=seq;
    if((uint32_t)(now_ms()-stamp)>3000u)return 0;
    if(x)*x=(int)(((uint64_t)remote_view_touch[1]*PW)>>16);
    if(y)*y=(int)(((uint64_t)remote_view_touch[2]*PH)>>16);
    return 1;
}

static void remote_ssh_toggle(void) {
    remote_ssh_en = !remote_ssh_en;
    if (remote_ssh_en) remote_ssh_start();
    else remote_stop_pid(&remote_ssh_pid);
    remote_save_cfg();
}

static void remote_ftp_toggle(void) {
    remote_ftp_en = !remote_ftp_en;
    if (remote_ftp_en) remote_ftp_start();
    else remote_stop_pid(&remote_ftp_pid);
    remote_save_cfg();
}

static void remote_samba_toggle(void) {
    remote_samba_en=!remote_samba_en;
    if(remote_samba_en)remote_samba_start();
    else {remote_stop_pid(&remote_smbd_pid);remote_stop_pid(&remote_nmbd_pid);}
    remote_save_cfg();
}

static void remote_apply_creds(const char *user, const char *pass) {
    if (user && user[0]) remote_strcpy(remote_user, user, sizeof(remote_user));
    if (pass && pass[0]) remote_strcpy(remote_pass, pass, sizeof(remote_pass));
    remote_save_cfg();
    remote_sync_user();
}

static void remote_init(void) {
    remote_load_cfg();
    if (remote_ssh_en) remote_ssh_start();
    if (remote_ftp_en) remote_ftp_start();
    if (remote_samba_en) remote_samba_start();
    if (remote_view_en) remote_view_start();
}

static void remote_poll(void) {
    int st = 0;
    if (remote_ssh_pid > 0 && sc4(114, remote_ssh_pid, (long)&st, 1, 0) == remote_ssh_pid)
        remote_ssh_pid = -1;
    if (remote_ftp_pid > 0 && sc4(114, remote_ftp_pid, (long)&st, 1, 0) == remote_ftp_pid)
        remote_ftp_pid = -1;
    if (remote_smbd_pid > 0 && sc4(114, remote_smbd_pid, (long)&st, 1, 0) == remote_smbd_pid) remote_smbd_pid=-1;
    if (remote_nmbd_pid > 0 && sc4(114, remote_nmbd_pid, (long)&st, 1, 0) == remote_nmbd_pid) remote_nmbd_pid=-1;
    if (remote_view_pid > 0 && sc4(114, remote_view_pid, (long)&st, 1, 0) == remote_view_pid) remote_view_pid=-1;
}

static const char *remote_summary(void) {
    int smb = remote_smbd_pid > 0 && remote_nmbd_pid > 0;
    if (smb && remote_ssh_pid > 0 && remote_ftp_pid > 0) return "SAMBA + SSH + FTP";
    if (smb && remote_ssh_pid > 0) return "SAMBA + SSH ATTIVI";
    if (smb && remote_ftp_pid > 0) return "SAMBA + FTP ATTIVI";
    if (remote_ssh_pid > 0 && remote_ftp_pid > 0) return "SSH + FTP ATTIVI";
    if (remote_ssh_pid > 0) return "SSH ATTIVO (:22)";
    if (remote_ftp_pid > 0) return "FTP ATTIVO (:21)";
    if (smb) return "SAMBA ATTIVO (:445)";
    return "OFF";
}

#endif
