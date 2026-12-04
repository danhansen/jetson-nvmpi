#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static int (*next_ioctl)(int,unsigned long,...);
static int logfd;
static atomic_ulong serial;
static pthread_once_t once=PTHREAD_ONCE_INIT;
static void init(void) {
    void *lib=dlopen("libv4l2.so.0", RTLD_NOW | RTLD_NOLOAD); next_ioctl=lib ? dlsym(lib,"v4l2_ioctl") : NULL;
    const char *path=getenv("MMAPI_TRACE_FILE");
    logfd=open(path ? path : "/out/api.tsv",O_WRONLY|O_APPEND|O_CREAT|O_CLOEXEC,0600);
    if (!next_ioctl || logfd<0) _exit(126);
}
#define CASE(x) case x:return #x
static const char *name(unsigned long op) {
    switch(op){
    CASE(VIDIOC_QUERYCAP); CASE(VIDIOC_ENUM_FMT); CASE(VIDIOC_S_FMT); CASE(VIDIOC_G_FMT);
    CASE(VIDIOC_REQBUFS); CASE(VIDIOC_QUERYBUF); CASE(VIDIOC_EXPBUF); CASE(VIDIOC_QBUF); CASE(VIDIOC_DQBUF);
    CASE(VIDIOC_STREAMON); CASE(VIDIOC_STREAMOFF); CASE(VIDIOC_SUBSCRIBE_EVENT); CASE(VIDIOC_DQEVENT);
    CASE(VIDIOC_S_EXT_CTRLS); CASE(VIDIOC_G_EXT_CTRLS); CASE(VIDIOC_G_CROP); CASE(VIDIOC_G_CTRL);
    default:return "OTHER";}
}
static void record(unsigned long id,int fd,unsigned long op,void *arg,int done,int rc,int err) {
    struct timespec now; clock_gettime(CLOCK_REALTIME,&now);
    char detail[768]="";
    if (arg && (op==VIDIOC_QBUF || op==VIDIOC_DQBUF)) {
        struct v4l2_buffer *b=arg;
        int usable=op==VIDIOC_QBUF || (done && rc==0);
        if(usable) {
            unsigned used=b->bytesused;
            if(V4L2_TYPE_IS_MULTIPLANAR(b->type) && b->m.planes && b->length) used=b->m.planes[0].bytesused;
            snprintf(detail,sizeof detail,"type=%u index=%u flags=%#x bytes=%u",b->type,b->index,b->flags,used);
        } else snprintf(detail,sizeof detail,"type=%u",b->type);
    } else if(arg && (op==VIDIOC_S_FMT || op==VIDIOC_G_FMT)) {
        const struct v4l2_format *f=arg;
        if(V4L2_TYPE_IS_MULTIPLANAR(f->type) && ((op==VIDIOC_S_FMT && !done) || (done && rc==0))) {
            const struct v4l2_pix_format_mplane *m=&f->fmt.pix_mp;
            const unsigned fourcc=m->pixelformat;
            snprintf(detail,sizeof detail,"type=%u format=%c%c%c%c width=%u height=%u planes=%u",
                f->type,fourcc&255,(fourcc>>8)&255,(fourcc>>16)&255,(fourcc>>24)&255,m->width,m->height,m->num_planes);
            for(unsigned i=0;i<m->num_planes && i<VIDEO_MAX_PLANES;i++) {
                size_t offset=strlen(detail);
                snprintf(detail+offset,sizeof detail-offset," plane%u(stride=%u,size=%u)",i,m->plane_fmt[i].bytesperline,m->plane_fmt[i].sizeimage);
            }
        } else snprintf(detail,sizeof detail,"type=%u",f->type);
    } else if(arg && op==VIDIOC_REQBUFS) {
        const struct v4l2_requestbuffers *b=arg;
        snprintf(detail,sizeof detail,"type=%u count=%u memory=%u", b->type,b->count,b->memory);
    } else if(arg && (op==VIDIOC_STREAMON || op==VIDIOC_STREAMOFF)) {
        snprintf(detail,sizeof detail,"type=%u",*(enum v4l2_buf_type*)arg);
    } else if(arg && op==VIDIOC_G_CTRL) {
        const struct v4l2_control *c=arg;
        if(done && rc==0) snprintf(detail,sizeof detail,"id=%#x value=%d",c->id,c->value);
        else snprintf(detail,sizeof detail,"id=%#x",c->id);
    } else if(arg && (op==VIDIOC_S_EXT_CTRLS || op==VIDIOC_G_EXT_CTRLS)){
        struct v4l2_ext_controls *c=arg;
        if(c->count && c->controls) snprintf(detail,sizeof detail,"count=%u first_id=%#x",c->count,c->controls[0].id);
    } else if(arg && op==VIDIOC_DQEVENT && done && !rc) {
        snprintf(detail,sizeof detail,"event=%#x",((struct v4l2_event*)arg)->type);
    }
    char line[1024];
    int n=snprintf(line,sizeof line,"%ld.%09ld\t%ld\t%lu\t%s\t%d\t%#lx\t%s\t%d\t%d\t%s\n",
        now.tv_sec,now.tv_nsec,syscall(SYS_gettid),id,done?"return":"call",fd,op,name(op),rc,err,detail);
    if(n<=0 || n>=(int)sizeof line || write(logfd,line,n)!=n) _exit(125);
}
int v4l2_ioctl(int fd,unsigned long op,...) {
    int before=errno;
    va_list ap; va_start(ap,op);void *arg=va_arg(ap,void*);va_end(ap);
    pthread_once(&once,init);
    unsigned long id=atomic_fetch_add(&serial,1)+1;
    record(id,fd,op,arg,0,0,0);
    errno=before;int rc=next_ioctl(fd,op,arg);int after=errno;
    record(id,fd,op,arg,1,rc,rc<0?after:0);
    errno=after;return rc;
}
