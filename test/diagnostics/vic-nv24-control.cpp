#include <nvbufsurface.h>
#include <nvbufsurftransform.h>
#include <cstdio>
#include <stdexcept>
#include <cstring>
#include <memory>
static void check(int rc,const char *op){if(rc){std::fprintf(stderr,"%s returned %d\n",op,rc); throw std::runtime_error(op);}}
using Surface=std::unique_ptr<NvBufSurface,decltype(&NvBufSurfaceDestroy)>;
static Surface surface(NvBufSurfaceColorFormat fmt,NvBufSurfaceLayout layout){
 NvBufSurfaceCreateParams p{};p.width=1280;p.height=720;p.colorFormat=fmt;p.layout=layout;p.memType=NVBUF_MEM_SURFACE_ARRAY;
 NvBufSurface *s=nullptr;check(NvBufSurfaceCreate(&s,1,&p),"allocate");s->numFilled=1;return Surface(s,NvBufSurfaceDestroy);
}
static void transfer(FILE *f,NvBufSurface *s,bool write_to_surface){
 auto &p=s->surfaceList[0]; auto &planes=p.planeParams;
 if(planes.num_planes!=2)throw std::runtime_error("plane count");
 for(unsigned i=0;i<2;i++){
  unsigned h=i && !write_to_surface?360:720, bytes=i && write_to_surface?2560:1280;
  if(planes.pitch[i]<bytes || planes.height[i]<h)throw std::runtime_error("plane capacity");
  check(NvBufSurfaceMap(s,0,i,write_to_surface?NVBUF_MAP_WRITE:NVBUF_MAP_READ),"map");
  check(NvBufSurfaceSyncForCpu(s,0,i),"sync for CPU");
  auto *row=static_cast<unsigned char*>(p.mappedAddr.addr[i]);
  for(unsigned j=0;j<h;j++,row+=planes.pitch[i]){
    size_t n=write_to_surface?std::fread(row,1,bytes,f):std::fwrite(row,1,bytes,f);
    if(n!=bytes)throw std::runtime_error("short frame I/O");
  }
  if(write_to_surface)check(NvBufSurfaceSyncForDevice(s,0,i),"sync for VIC");
  check(NvBufSurfaceUnMap(s,0,i),"unmap");
 }
}
int main(){try{
 FILE *input=std::fopen("/w/reference-nv24.raw","rb"),*out=std::fopen("/w/vic-nv12.raw","wb");
 if(!input||!out)return 1;
 NvBufSurfTransformConfigParams cfg{};cfg.compute_mode=NvBufSurfTransformCompute_VIC;
 check(NvBufSurfTransformSetSessionParams(&cfg),"VIC session");
 auto staging=surface(NVBUF_COLOR_FORMAT_NV24,NVBUF_LAYOUT_PITCH);
 auto capture=surface(NVBUF_COLOR_FORMAT_NV24,NVBUF_LAYOUT_BLOCK_LINEAR);
 auto result=surface(NVBUF_COLOR_FORMAT_NV12,NVBUF_LAYOUT_PITCH);
 NvBufSurfTransformParams x{}; x.transform_flag=NVBUFSURF_TRANSFORM_FILTER;x.transform_filter=NvBufSurfTransformInter_Nearest;
 for(int i=0;i<12;i++){
  transfer(input,staging.get(),true);
  check(NvBufSurfTransform(staging.get(),capture.get(),&x),"NV24 pitch to block linear");
  check(NvBufSurfTransform(capture.get(),result.get(),&x),"NV24 block linear to NV12");
  transfer(out,result.get(),false);
 }
 if(std::fgetc(input)!=EOF || std::fclose(out))return 1;
 std::fclose(input);std::puts("12 frames converted");return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}}
