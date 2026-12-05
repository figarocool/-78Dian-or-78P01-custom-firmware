#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <jpeglib.h>
#include <linux/fb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define PORT 8080
#define KEY_BYTES 200
#define PAGE "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no'><title>PSP Phone Remote</title><style>*{box-sizing:border-box}body{margin:0;background:#101827;color:#fff;font:16px sans-serif;display:flex;justify-content:center;min-height:100vh}.wrap{width:min(100vw,78vh);height:100vh;padding:8px;position:relative;display:flex;align-items:center;justify-content:center}img{max-width:100%;max-height:calc(100vh - 16px);width:auto;height:auto;object-fit:contain;display:block;background:#000;touch-action:none;user-select:none}.pad{position:absolute;inset:auto 8px 18px;display:flex;justify-content:space-between;align-items:end;pointer-events:none}.group{display:grid;grid-template-columns:repeat(3,54px);grid-template-rows:repeat(3,54px);gap:4px;pointer-events:auto}.btn{border:1px solid #a8d7ff;border-radius:12px;background:#102d52dd;color:white;font-size:17px;touch-action:none;user-select:none}.ab{border-radius:50%;width:54px;height:54px}.aux{display:flex;gap:6px;justify-content:center;margin-top:8px}#msg{text-align:center;font-size:12px;color:#b9d9ff;padding:5px;position:absolute;bottom:0;background:#101827cc;width:100%}</style><div class=wrap><img id=s src=/frame.jpg draggable=false><div class=pad><div class=group><i></i><button class=btn data-pin=114>▲</button><i></i><button class=btn data-pin=83>◀</button><button class=btn data-pin=167>●</button><button class=btn data-pin=81>▶</button><i></i><button class=btn data-pin=82>▼</button><i></i></div><div><div class=group><i></i><button class='btn ab' data-pin=5>△</button><i></i><button class='btn ab' data-pin=168>□</button><button class='btn ab' data-pin=92>○</button><button class='btn ab' data-pin=118>R</button><i></i><button class='btn ab' data-pin=117>L</button><i></i></div><div class=aux><button class=btn data-pin=3>HOME / PHONE</button><button class=btn data-pin=74>SELECT</button><button class=btn data-pin=11>START</button></div></div></div><div id=msg>Mouse: tocca lo schermo — frecce e tasti PSP per i giochi — tastiera: frecce, Z/X, A/S</div></div><script>const img=document.querySelector('#s');function refresh(){img.onload=()=>setTimeout(refresh,35);img.onerror=()=>setTimeout(refresh,250);img.src='/frame.jpg?t='+Date.now()}refresh();let inputQueue=Promise.resolve();function sendInput(url){inputQueue=inputQueue.then(()=>fetch(url,{cache:'no-store'})).catch(()=>{});return inputQueue}function key(pin,down){return sendInput('/key?pin='+pin+'&down='+down)}function touch(e,down){const r=img.getBoundingClientRect();const x=Math.max(0,Math.min(65535,Math.round((e.clientX-r.left)*65535/r.width)));const y=Math.max(0,Math.min(65535,Math.round((e.clientY-r.top)*65535/r.height)));return sendInput('/touch?x='+x+'&y='+y+'&down='+down)}img.onpointerdown=e=>{e.preventDefault();img.setPointerCapture(e.pointerId);touch(e,1)};img.onpointermove=e=>{if(e.buttons)touch(e,1)};img.onpointerup=img.onpointercancel=e=>touch(e,0);document.querySelectorAll('[data-pin]').forEach(b=>{let p=b.dataset.pin;b.onpointerdown=e=>{e.preventDefault();b.setPointerCapture(e.pointerId);key(p,1)};b.onpointerup=b.onpointercancel=b.onlostpointercapture=()=>key(p,0)});const km={ArrowUp:114,ArrowDown:82,ArrowLeft:83,ArrowRight:81,Enter:167,Escape:92,z:167,x:92,a:5,s:168,q:117,w:118,' ':167,Tab:74,Backspace:11};let down={};onkeydown=e=>{let p=km[e.key];if(p&&!down[p]){e.preventDefault();down[p]=1;key(p,1)}};onkeyup=e=>{let p=km[e.key];if(p){e.preventDefault();down[p]=0;key(p,0)}};onblur=()=>{Object.keys(down).forEach(p=>{key(p,0);down[p]=0});sendInput('/touch?x=0&y=0&down=0')};</script>"
static volatile sig_atomic_t running=1;
static volatile uint8_t *keys;
static volatile uint32_t *touch_state;
static uint64_t key_deadline[KEY_BYTES];
static int fbfd=-1,listenfd=-1;
static uint16_t *fb;
static size_t fb_bytes;
static int width=720,height=1280,stride=720*2;
static void stop_server(int sig){(void)sig;running=0;}
static uint64_t ms_now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static void send_all(int fd,const void *data,size_t n){const char *p=data;while(n){ssize_t z=send(fd,p,n,MSG_NOSIGNAL);if(z<=0)return;p+=z;n-=z;}}
static void response(int fd,const char *type,const void *body,size_t n){char h[256];int z=snprintf(h,sizeof(h),"HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\nAccess-Control-Allow-Origin: *\r\n\r\n",type,n);send_all(fd,h,(size_t)z);send_all(fd,body,n);}
static int pin_ok(int pin){static const int pins[]={3,5,11,74,81,82,83,92,114,117,118,167,168};for(unsigned i=0;i<sizeof(pins)/sizeof(pins[0]);i++)if(pins[i]==pin)return 1;return 0;}
static void clear_expired(void){uint64_t now=ms_now();for(int i=0;i<KEY_BYTES;i++)if(keys[i]&&key_deadline[i]&&now>key_deadline[i]){keys[i]=0;key_deadline[i]=0;}}
static void send_frame(int fd){
    struct jpeg_compress_struct c;struct jpeg_error_mgr e;c.err= jpeg_std_error(&e);jpeg_create_compress(&c);unsigned char *jpg=NULL;unsigned long len=0;jpeg_mem_dest(&c,&jpg,&len);
    c.image_width=(JDIMENSION)width;c.image_height=(JDIMENSION)height;c.input_components=3;c.in_color_space=JCS_RGB;jpeg_set_defaults(&c);jpeg_set_quality(&c,68,TRUE);jpeg_start_compress(&c,TRUE);
    unsigned char *row=malloc((size_t)width*3);if(!row){jpeg_destroy_compress(&c);return;}
    while(c.next_scanline<c.image_height){int y=(int)c.next_scanline;const uint16_t *src=(const uint16_t*)((const char*)fb+(size_t)y*stride);for(int x=0;x<width;x++){uint16_t p=src[x];row[x*3]=(unsigned char)(((p>>11)&31)*255/31);row[x*3+1]=(unsigned char)(((p>>5)&63)*255/63);row[x*3+2]=(unsigned char)((p&31)*255/31);}JSAMPROW rp=row;jpeg_write_scanlines(&c,&rp,1);}
    jpeg_finish_compress(&c);free(row);response(fd,"image/jpeg",jpg,(size_t)len);free(jpg);jpeg_destroy_compress(&c);
}
static void handle(int fd){char req[2048];ssize_t n=recv(fd,req,sizeof(req)-1,0);if(n<=0)return;req[n]=0;
    if(!strncmp(req,"GET /frame.jpg",14)){send_frame(fd);return;}
    if(!strncmp(req,"GET /key?",9)){int pin=-1,down=0;char *p=strstr(req,"pin="),*d=strstr(req,"down=");if(p)pin=atoi(p+4);if(d)down=atoi(d+5);if(pin_ok(pin)){keys[pin]=(uint8_t)(down!=0);key_deadline[pin]=down?ms_now()+3000:0;}response(fd,"text/plain","ok",2);return;}
    if(!strncmp(req,"GET /touch?",11)){int x=0,y=0,down=0;char *p=strstr(req,"x="),*q=strstr(req,"y="),*d=strstr(req,"down=");if(p)x=atoi(p+2);if(q)y=atoi(q+2);if(d)down=atoi(d+5);if(x<0)x=0;if(x>65535)x=65535;if(y<0)y=0;if(y>65535)y=65535;if(down&&!touch_state[0])touch_state[4]++;touch_state[0]=0;touch_state[1]=(uint32_t)x;touch_state[2]=(uint32_t)y;touch_state[3]=(uint32_t)ms_now();touch_state[0]=(uint32_t)(down!=0);response(fd,"text/plain","ok",2);return;}
    if(!strncmp(req,"GET / ",6)||!strncmp(req,"GET /HTTP",9)){response(fd,"text/html; charset=utf-8",PAGE,sizeof(PAGE)-1);return;}
    response(fd,"text/plain","not found",9);
}
int main(void){
    signal(SIGTERM,stop_server);signal(SIGINT,stop_server);signal(SIGPIPE,SIG_IGN);
    int kfd=open("/tmp/psp_remote_keys",O_RDWR|O_CREAT,0600);if(kfd<0)return 2;if(ftruncate(kfd,KEY_BYTES)<0){close(kfd);return 2;}keys=mmap(NULL,KEY_BYTES,PROT_READ|PROT_WRITE,MAP_SHARED,kfd,0);if(keys==MAP_FAILED){close(kfd);return 2;}memset((void*)keys,0,KEY_BYTES);
    int tfd=open("/tmp/psp_remote_touch",O_RDWR|O_CREAT,0600);if(tfd<0)return 2;if(ftruncate(tfd,5*sizeof(uint32_t))<0){close(tfd);return 2;}touch_state=mmap(NULL,5*sizeof(uint32_t),PROT_READ|PROT_WRITE,MAP_SHARED,tfd,0);if(touch_state==MAP_FAILED){close(tfd);return 2;}memset((void*)touch_state,0,5*sizeof(uint32_t));
    fbfd=open("/dev/fb0",O_RDONLY);if(fbfd<0)return 3;struct fb_var_screeninfo v;struct fb_fix_screeninfo f;if(ioctl(fbfd,FBIOGET_VSCREENINFO,&v)==0&&ioctl(fbfd,FBIOGET_FSCREENINFO,&f)==0){width=(int)v.xres;height=(int)v.yres;stride=(int)f.line_length;}if(width<=0||height<=0||stride<width*2)return 3;fb_bytes=(size_t)stride*height;fb=mmap(NULL,fb_bytes,PROT_READ,MAP_SHARED,fbfd,0);if(fb==MAP_FAILED)return 3;
    listenfd=socket(AF_INET,SOCK_STREAM,0);if(listenfd<0)return 4;int one=1;setsockopt(listenfd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one));struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(PORT),.sin_addr.s_addr=htonl(INADDR_ANY)};if(bind(listenfd,(struct sockaddr*)&a,sizeof(a))<0||listen(listenfd,8)<0)return 4;fcntl(listenfd,F_SETFL,fcntl(listenfd,F_GETFL)|O_NONBLOCK);
    while(running){clear_expired();fd_set r;FD_ZERO(&r);FD_SET(listenfd,&r);struct timeval tv={0,150000};if(select(listenfd+1,&r,NULL,NULL,&tv)>0){int fd=accept(listenfd,NULL,NULL);if(fd>=0){struct timeval to={2,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&to,sizeof(to));handle(fd);close(fd);}}}
    for(int i=0;i<KEY_BYTES;i++)keys[i]=0;touch_state[0]=0;munmap((void*)keys,KEY_BYTES);munmap((void*)touch_state,5*sizeof(uint32_t));munmap(fb,fb_bytes);close(kfd);close(tfd);close(fbfd);close(listenfd);return 0;
}
