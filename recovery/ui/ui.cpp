// DelayOS recovery console. Linux framebuffer + VT, no GPU, compositor or networking.
// The shell is the sole owner of recovery actions and their confirmation policy.
#include <algorithm>
#include <cstdint>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fcntl.h>
#include <fstream>
#include <linux/fb.h>
#include <xf86drmMode.h>
#include <drm.h>
#include <sys/wait.h>
#include <cerrno>
#include <linux/input.h>
#include <linux/kd.h>
#include <map>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>
#include <vector>
using namespace std;
using U=uint32_t;
using Text=wstring;
static Text decode(const string &s) {
    Text r;
    for (size_t i=0;i<s.size();) {
        wchar_t ch=0;
        int n=mbtowc(&ch,s.data()+i,s.size()-i);
        if (n<=0) {ch=L'?';n=1;}
        i+=n;
        if(ch==L'\\' && i<s.size() && s[i]=='n') {ch=L'\n';i++;}
        if(ch==L'\n' || ch>=32) r+=ch;
        if(ch==L'\t') r+=L"    ";
    }
    return r;
}
static bool ko;
static Text t(const wchar_t *k,const wchar_t *e){return ko?k:e;}
static const U ink=0xf4f6ff, dim=0xb9c5e3, pale=0x99aacc, accent=0x95aaff;
static int clampi(int v,int lo,int hi){return min(max(lo,v),hi);}
static U mix(U a,U b,double p) {
    unsigned f=clampi(int(p*256+.5),0,256), g=256-f;
    return (((a&0xff00ff)*g+(b&0xff00ff)*f)&0xff00ff00)>>8 |
           (((a&0x00ff00)*g+(b&0x00ff00)*f)&0x00ff0000)>>8;
}
struct Glyph { int16_t w,h,left,top,adv; vector<unsigned char> buf; };
struct Canvas {
    int w=0,h=0,x0=0,y0=0;
    double s=1;
    vector<U> px,background;
    map<U,Glyph> font;
    bool init(int width,int height,const char *glyphs) {
        if(width<640||height<480||width>8192||height>4320||uint64_t(width)*height>18000000) return false;
        w=width;h=height;s=min(w/1120.,h/738.);
        x0=round((w-1120*s)/2);y0=round((h-738*s)/2);
        ifstream f(glyphs,ios::binary);
        U c;
        while(f.read((char*)&c,4)) {
            auto &g=font[c];
            int16_t d[5];
            if(!f.read((char*)d,sizeof d) || unsigned(d[0])>64 || unsigned(d[1])>64 || d[4]<1 || d[4]>85) return false;
            g.w=d[0];g.h=d[1];g.left=d[2];g.top=d[3];g.adv=d[4];g.buf.resize(g.w*g.h);
            if(!f.read((char*)g.buf.data(),g.buf.size())) return false;
        }
        return font.count('?') && font.count(L'복') && font.count(L'구');
    }
    void sky(){
        background.resize(w*h);
        for(int y=0;y<h;y++) for(int x=0;x<w;x++){
            double u=(x-w*.5)/double(h), v=y/double(h);
            double d=hypot(u-.92,v-1.24)-.96;
            double light=max(0.,1.-abs(d)*3.);
            U base=mix(0x080e21,0x142145,v);
            if(d>0) base=mix(base,0x263e92,.36*light*light);
            else base=mix(0x101b41,0x3857be,light*light*.82);
            if(abs(d)<.004)base=mix(base,0x94b4ff,.8*(1.-abs(d)*250.));
            background[y*w+x]=base;
        }
        U r=48191;
        for(int i=0;i<230;i++){
            r=r*1103515245u+12345;int x=r%w;r=r*1103515245u+12345;int y=r%h;
            background[y*w+x]=mix(background[y*w+x],ink,(i%11+1)*.032);
        }
        px=background;
    }
    void dot(int x,int y,U c,double a=1){
        if((unsigned)x<(unsigned)w && (unsigned)y<(unsigned)h) {
            U &d=px[y*w+x];d=a>=1?c:mix(d,c,a);
        }
    }
    void box(double x,double y,double width,double height,double rad,U c,double opacity=1){
        double X=x0+x*s,Y=y0+y*s,R=rad*s,W=width*s,H=height*s;
        for(int j=max(0,int(Y));j<min(h,int(ceil(Y+H)));j++) {
            double v=max(0.,abs(j+.5-Y-H/2)-H/2+R);
            double inset=R-sqrt(max(0.,R*R-v*v));
            for(int i=max(0,int(X+inset));i<min(w,int(ceil(X+W-inset)));i++)
                dot(i,j,c,opacity*min({1.,i+1-X-inset,X+W-inset-i}));
        }
    }
    void line(double x,double y,double a,double b,U c,double thick=2){
        x=x*s+x0;y=y*s+y0;a=a*s+x0;b=b*s+y0;
        double dx=a-x,dy=b-y,r=thick*s/2+.5;
        for(int j=int(min(y,b)-r);j<=max(y,b)+r;j++)for(int i=int(min(x,a)-r);i<=max(x,a)+r;i++){
            double u=clamp(((i-x)*dx+(j-y)*dy)/max(.001,dx*dx+dy*dy),0.,1.);
            double opacity=r-hypot(i-x-u*dx,j-y-u*dy);
            if(opacity>0) dot(i,j,c,opacity);
        }
    }
    void arc(int x,int y,int r,U c,int a=0,int b=360,double width=2){
        auto rad=[](int i){return i*3.14159265/180;};
        for(int i=a;i<b;i+=10) line(x+r*cos(rad(i)),y+r*sin(rad(i)),x+r*cos(rad(i+10)),y+r*sin(rad(i+10)),c,width);
    }
    void logo(int x,int y,int r){
        int n=ceil(r*s);
        for(int j=-n;j<=n;j++) for(int i=-n;i<=n;i++){
            double u=i/(s*r),v=j/(s*r),d=v-.15*sin(3.35*u);
            U c=d<-.28?mix(0xb5c4ff,0x8296ff,(1+u)*.5):d<.25?mix(0x6c8bff,0x465ffd,(1+u)*.5):mix(0x3858e0,0x20369e,(1+u)*.5);
            double edge=min({1.-hypot(u,v),abs(d+.28)-.044,abs(d-.25)-.044});
            if(edge*s*r>-.5)dot(x0+round(x*s)+i,y0+round(y*s)+j,c,edge*s*r+.5);
        }
    }
    const Glyph& get(wchar_t c) const {
        auto it=font.find(c);return it==font.end()?font.at('?'):it->second;
    }
    double width(const Text &a,int size) const {
        double z=0; for(auto ch:a)z+=get(ch).adv;return z*size/36.;
    }
    Text clip(Text a,int size,int room) const {
        if(width(a,size)<=room)return a;
        double left=room-width(L"…",size);
        for(size_t i=0;i<a.size();++i)if((left-=get(a[i]).adv*size/36.)<0)return a.substr(0,i)+L"…";
        return a;
    }
    void label(double x,double cy,const Text &a,int size,U color,int room=1100,bool bold=false){
        double k=s*size/36., start=x0+x*s;
        int base=round(y0+(cy+size*.366)*s);
        for(auto ch:clip(a,size,room)){
            auto &g=get(ch);
            int X=round(start+g.left*k),Y=base-round(g.top*k);
            for(int j=0;j<g.h*k;j++)for(int i=0;i<g.w*k;i++){
                unsigned sum=0;
                for(int b=0;b<3;b++)for(int q=0;q<3;q++){
                    int u=int((i+(q+.5)/3)/k),v=int((j+(b+.5)/3)/k);
                    if(u<g.w&&v<g.h)sum+=g.buf[v*g.w+u];
                }
                if(sum){
                    dot(X+i,Y+j,color,sum/2295.);
                    if(bold) dot(X+i+1,Y+j,color,.58*sum/2295.);
                }
            }
            start+=g.adv*k;
        }
    }
    void icon(int n,int x,int y,U c){
        auto l=[&](int a,int b,int u,int v){line(x+a,y+b,x+u,y+v,c,2.25);};
        auto ring=[&](int a,int b,int r,int i=0,int j=360){arc(x+a,y+b,r,c,i,j,2.2);};
        if(n==0){ring(0,1,12,-55,235);l(0,-14,0,0);}
        if(n==1){l(-9,-13,4,-13);l(4,-13,11,-6);l(4,-13,4,-6);l(4,-6,11,-6);l(11,-6,11,13);l(11,13,-9,13);l(-9,13,-9,-13);l(-4,2,-1,5);l(-1,5,6,-1);}
        if(n==2){ring(0,0,12,-152,156);l(-12,-11,-11,-4);l(-11,-4,-4,-5);l(0,-6,0,0);l(0,0,5,4);}
        if(n==3){l(-13,-10,13,-10);l(-13,-10,-13,8);l(-13,8,13,8);l(13,8,13,-10);l(0,9,0,13);l(-6,13,6,13);ring(0,-1,5,-130,175);l(-5,-5,-5,-1);l(-5,-1,-1,-1);}
        if(n==4){l(-11,-8,-3,0);l(-3,0,-11,8);l(1,8,11,8);}
        if(n==5){for(int r:{10,4}){l(-r,-r,r,-r);l(r,-r,r,r);l(r,r,-r,r);l(-r,r,-r,-r);}
            for(int i:{-5,0,5})for(int j:{-1,1}){l(i,11*j,i,14*j);l(11*j,i,14*j,i);}}
    }
};

enum Key {UP=256,DOWN,LEFT,RIGHT,HOME,END,PAGEUP,PAGEDOWN,CLICK,MOVE,FALLBACK};
struct Display {
    int drm=-1;
    U buffer=0,controller=0,connector=0;
    drmModeModeInfo timing{};
    bool shown=false;
    int tty=-1,fb=-1, mx=-1,my=-1;
    bool raw=false,preview=false;
    fb_var_screeninfo v{};
    fb_fix_screeninfo f{};
    termios saved{};
    unsigned char* map=nullptr;
    vector<pollfd> events;
    struct Mouse{input_absinfo x{},y{};};
    vector<Mouse> mouse;
    ~Display(){
        if(drm>=0&&shown)drmModeCloseFB(drm,buffer);
        if(raw)tcsetattr(tty,TCSANOW,&saved);
        if(map)munmap(map,f.smem_len);
    }
    bool openDrm(Canvas &a){
        // With simpledrm the fbdev surface may be detached from the active
        // connector after GRUB. Present a CPU-drawn buffer on that connector.
        for(int i=0;i<16;i++){
            string name="/dev/dri/card"+to_string(i);
            int fd=open(name.c_str(),O_RDWR|O_CLOEXEC);
            if(fd<0)continue;
            auto res=drmModeGetResources(fd);
            if(!res){close(fd);continue;}
            // A previous renderer can have released master while keeping
            // the device open for the lifetime of the menu.
            if(ioctl(fd,DRM_IOCTL_SET_MASTER,0)<0&&errno!=EINVAL){
                drmModeFreeResources(res);close(fd);continue;
            }
            bool ready=false;
            for(int j=0;j<res->count_connectors&&!ready;j++){
                auto c=drmModeGetConnector(fd,res->connectors[j]);
                if(!c)continue;
                U crtc=0;
                if(c->connection==DRM_MODE_CONNECTED&&c->count_modes){
                    for(int k=0;k<c->count_encoders&&!crtc;k++){
                        auto enc=drmModeGetEncoder(fd,c->encoders[k]);
                        if(!enc)continue;
                        crtc=enc->crtc_id;
                        for(int z=0;z<min(32,res->count_crtcs)&&!crtc;z++)
                            if(enc->possible_crtcs&(1u<<z))crtc=res->crtcs[z];
                        drmModeFreeEncoder(enc);
                    }
                }
                if(crtc){
                    drmModeModeInfo mode=c->modes[0];
                    auto cur=drmModeGetCrtc(fd,crtc);
                    if(cur&&cur->mode_valid)mode=cur->mode;
                    if(cur)drmModeFreeCrtc(cur);
                    U pitch,handle,id;
                    uint64_t len,offset;
                    if(a.init(mode.hdisplay,mode.vdisplay,"/usr/share/delayos-re/glyphs")&&
                       !drmModeCreateDumbBuffer(fd,a.w,a.h,32,0,&handle,&pitch,&len)&&
                       len>=uint64_t(a.h)*pitch && len<=536870912 && pitch>=4u*a.w&&
                       !drmModeMapDumbBuffer(fd,handle,&offset)&&
                       !drmModeAddFB(fd,a.w,a.h,24,32,pitch,handle,&id)){
                        auto ptr=mmap(nullptr,len,PROT_READ|PROT_WRITE,MAP_SHARED,fd,offset);
                        if(ptr!=MAP_FAILED){
                            drm=fd;buffer=id;controller=crtc;connector=c->connector_id;timing=mode;
                            map=(unsigned char*)ptr;f.smem_len=len;f.line_length=pitch;
                            ready=true;
                        }
                    }
                }
                drmModeFreeConnector(c);
            }
            drmModeFreeResources(res);
            if(ready)return true;
            close(fd);
        }
        return false;
    }
    bool openDevice(Canvas& a){
        tty=open("/dev/tty",O_RDWR|O_CLOEXEC|O_NOCTTY);
        if(tty<0||tcgetattr(tty,&saved))return false;
        if(openDrm(a))return true;
        fb=open("/dev/fb0",O_RDWR|O_CLOEXEC);
        if(fb<0||ioctl(fb,FBIOGET_VSCREENINFO,&v)||
          ioctl(fb,FBIOGET_FSCREENINFO,&f)||v.bits_per_pixel!=32||v.red.offset!=16||
          v.green.offset!=8||v.blue.offset!=0||uint64_t(v.xres+uint64_t(v.xoffset))*4>f.line_length||
          (uint64_t(v.yoffset)+v.yres)*f.line_length>f.smem_len||f.smem_len>536870912) return false;
        if(!a.init(v.xres,v.yres,"/usr/share/delayos-re/glyphs"))return false;
        auto p=mmap(nullptr,f.smem_len,PROT_READ|PROT_WRITE,MAP_SHARED,fb,0);
        if(p==MAP_FAILED)return false;
        map=(unsigned char*)p;
        return true;
    }
    bool enable(){
        termios tr=saved;
        cfmakeraw(&tr);
        if(tcsetattr(tty,TCSAFLUSH,&tr))return false;
        raw=true;
        events.push_back({tty,POLLIN,0});
        for(int i=0;i<48;i++){
            string name="/dev/input/event"+to_string(i);
            int dev=open(name.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
            if(dev<0)continue;
            unsigned long keys[KEY_MAX/64+1]{};
            if(ioctl(dev,EVIOCGBIT(EV_KEY,sizeof(keys)),keys)<0||
               !(keys[BTN_LEFT/64]&(1UL<<(BTN_LEFT%64)))){close(dev);continue;}
            Mouse m;
            ioctl(dev,EVIOCGABS(ABS_X),&m.x);ioctl(dev,EVIOCGABS(ABS_Y),&m.y);
            mouse.push_back(m);events.push_back({dev,POLLIN,0});
        }
        return ioctl(tty,KDSETMODE,KD_GRAPHICS)==0;
    }
    void present(Canvas& a) {
        if(preview){
            printf("P6\n%d %d\n255\n",a.w,a.h);
            for(U c:a.px){putchar(c>>16);putchar((c>>8)&255);putchar(c&255);}
            return;
        }
        if(mx>=0){
            for(int j=0;j<19*a.s;j++) for(int i=0;i<=min(j,int(12*a.s));i++){
                if(i+j>21*a.s)continue;
                a.dot(mx+i,my+j,i<=1||i>=j-1||i+j>19*a.s||j>17*a.s?0x101830:0xffffff);
            }
        }
        for(int j=0;j<a.h;j++)
            memcpy(map+(v.yoffset+j)*f.line_length+v.xoffset*4,&a.px[j*a.w],4*a.w);
        if(drm>=0){
            if(!shown&&drmModeSetCrtc(drm,controller,buffer,0,0,&connector,1,&timing)){
                tcsetattr(tty,TCSANOW,&saved);
                _exit(70);
            }
            shown=true;
            drmModeClip clip{0,0,(uint16_t)a.w,(uint16_t)a.h};
            drmModeDirtyFB(drm,buffer,&clip,1);
        }
    }
    int key(const Canvas &a){
        for(;;){
            if(poll(events.data(),events.size(),-1)<1)return -1;
            if(events[0].revents){
                unsigned char c;
                if(read(tty,&c,1)!=1)return -1;
                if(c!=27)return c;
                string seq;
                while(seq.size()<9 && poll(&events[0],1,44)>0 && read(tty,&c,1)==1){
                    seq+=c;
                    if(seq.size()>1 && ((c>='A'&&c<='Z')||c=='~'))break;
                }
                if(seq=="[A"||seq=="OA")return UP;
                if(seq=="[B"||seq=="OB")return DOWN;
                if(seq=="[C"||seq=="OC")return RIGHT;
                if(seq=="[D"||seq=="OD")return LEFT;
                if(seq=="[1~"||seq=="[H")return HOME;
                if(seq=="[4~"||seq=="[F")return END;
                if(seq=="[5~")return PAGEUP;
                if(seq=="[6~")return PAGEDOWN;
                if(seq=="[19~")return FALLBACK;
                if(seq.empty())return 27;
            }
            bool moved=false,click=false;
            for(size_t i=1;i<events.size();i++){
                auto &e=events[i];auto &m=mouse[i-1];
                if(e.revents&(POLLERR|POLLHUP|POLLNVAL)){close(e.fd);e.fd=-1;continue;}
                if(!(e.revents&POLLIN))continue;
                auto axis=[](int x,input_absinfo z,int n){return int((int64_t(x)-z.minimum)*(n-1)/max(1,z.maximum-z.minimum));};
                input_event r{};
                while(read(e.fd,&r,sizeof(r))==sizeof(r)){
                    if(r.type==EV_KEY&&r.code==BTN_LEFT&&r.value==1)click=true;
                    if(r.type==EV_REL&&r.code==REL_WHEEL)return r.value>0?UP:DOWN;
                    if((r.type==EV_REL||r.type==EV_ABS)&&r.code<=1){
                        if(mx<0){mx=a.w/2;my=a.h/2;}
                        int &q=r.code?my:mx;
                        int limit=r.code?a.h:a.w;
                        int val=r.type==EV_REL?q+r.value:axis(r.value,r.code?m.y:m.x,limit);
                        q=clampi(val,0,limit-1);moved=true;
                    }
                }
            }
            if(click)return CLICK;
            if(moved)return MOVE;
        }
    }
};
struct Rect{int x,y,w,h,id;};
struct Page:Canvas{
    Display d;
    vector<Rect> hits;
    int hit(){
        double x=(d.mx-x0)/s,y=(d.my-y0)/s;
        for(auto r:hits)if(x>=r.x&&y>=r.y&&x<r.x+r.w&&y<r.y+r.h)return r.id;
        return -1;
    }
    void header(const Text& title,const Text& target){
        px=background;hits.clear();
        logo(78,76,18);label(108,75,L"DelayOS",23,ink,245,true);
        if(!target.empty()){
            Text device=clip(target,16,540);int left=1056-int(width(device,16));
            box(left-38,54,1101-left,43,21,0x243357,.69);
            box(left-21,72,9,9,4.5,0x86e8cd);label(left,76,device,16,0xdbe4ff);
        }
        label(59,151,title,38,ink,995,true);
    }
    void button(int id,int x,int y,int w,const Text& str,bool selected,bool strong=false){
        hits.push_back({x,y,w,54,id});
        box(x,y,w,54,15,selected?0xbcd2ff:0x435273);
        box(x+2,y+2,w-4,50,13,selected?0x405acf:strong?0x2c407a:0x1e2a48);
        label(x+(w-width(str,18))*.5,y+26,str,18,ink,w-14,true);
    }
    void hint(const Text& text){label(61,647,text,16,0xb8c7eb,570);}
    int home(const Text& target,bool efi,int sel=0) {
        const Text names[]={t(L"시동 복구",L"Startup repair"),t(L"시스템 파일 검사",L"Check system files"),
          t(L"스냅샷 복원",L"Restore a snapshot"),t(L"이 PC 초기화",L"Reset this PC"),
          t(L"명령 프롬프트",L"Command prompt"),t(L"UEFI 펌웨어 설정",L"UEFI firmware settings")};
        const Text help[]={t(L"개인 파일을 유지하고 부팅 문제를 해결합니다",L"Fix boot issues and keep personal files"),
          t(L"손상되거나 누락된 파일을 찾아 복구합니다",L"Find and repair missing or damaged files"),
          t(L"개인 파일을 유지하고 시스템을 되돌립니다",L"Roll back the system and keep personal files"),
          t(L"개인 파일을 유지할지 삭제할지 선택합니다",L"Choose to keep or remove personal files"),
          t(L"관리자 권한으로 셸을 엽니다",L"Open a shell with administrator privileges"),
          t(L"다시 시작하여 펌웨어 설정을 엽니다",L"Restart to change firmware settings")};
        const U colors[]={0x93afff,0x6ce5cf,0xc1a7ff,0xf8bd84,0x91c9ff,0xa9b8fe};
        int count=efi?6:5;
        for(;;){
            header(t(L"시스템 복구",L"System recovery"),target);
            for(int i=0;i<count;i++){
                int x=60+508*(i/3), y=216+124*(i%3);
                bool on=sel==i;
                hits.push_back({x,y,492,108,i});
                box(x,y,492,108,20,on?0xa5bcff:0x465784,on?1:.64);
                box(x+(on?2:1),y+(on?2:1),on?488:490,on?104:106,18,on?0x253e86:0x14203c,.985);
                box(x+20,y+26,56,56,16,mix(0x1a2846,colors[i],on?.32:.14));
                icon(i,x+48,y+54,on?ink:colors[i]);
                label(x+95,y+38,names[i],21,ink,354,true);
                label(x+95,y+72,help[i],16,on?0xdde8ff:dim,366);
                line(x+461,y+49,x+466,y+54,on?ink:pale);
                line(x+461,y+59,x+466,y+54,on?ink:pale);
            }
            hint(t(L"방향키로 이동     Enter 선택     F8 문자 모드",L"Arrow keys to move     Enter to select     F8 text mode"));
            button(count+1,674,621,142,t(L"PC 끄기",L"Shut down"),sel==count+1);
            button(count,832,621,228,t(L"DelayOS 시작",L"Start DelayOS"),sel==count,true);
            d.present(*this);
            if(d.preview)return 0;
            int k=d.key(*this);
            if(k<0||k==FALLBACK)return 70;
            if(k==MOVE||k==CLICK){int pos=hit();if(pos>=0){sel=pos;if(k==CLICK)k=13;}}
            if(k==13||k==10){printf("%d\n",sel+1);return 0;}
            if(k=='\t')sel=(sel+1)%(count+2);
            if(k==UP)sel=sel>=count?(sel==count?count-1:2):(sel%3==0?sel:sel-1);
            if(k==DOWN&&sel<count)sel=sel==2?count+1:sel+1;
            if(k==LEFT)sel=sel>=count?count+1:sel>=3?sel-3:sel;
            if(k==RIGHT)sel=sel>=count?count:sel<3?min(sel+3,count-1):sel;
            if(k==HOME)sel=0;
            if(k==END)sel=count;
            if(k>='1'&&k<='0'+count+2)sel=k-'1';
        }
    }
    vector<Text> wrap(const Text& body,int size,int room) {
        vector<Text> rows;
        Text line;
        double n=0;
        for(auto c:body){
            double z=get(c).adv*size/36.;
            if(c==L'\n'||n+z>room){
                auto cut=line.rfind(L' ');
                if(c!=L'\n'&&cut!=Text::npos&&cut>line.size()/2){
                    rows.push_back(line.substr(0,cut));line.erase(0,cut+1);n=width(line,size);
                }else{rows.push_back(line);line.clear();n=0;}
                if(c==L'\n')continue;
            }
            n+=z;line+=c;
        }
        rows.push_back(line);return rows;
    }
    int dialog(vector<string> args){
        string mode;Text title,body,ok=t(L"확인",L"OK");
        bool no=false;
        int sel=0,scroll=0,first=0;
        vector<pair<string,Text>> items;
        for(size_t i=0;i<args.size();i++){
            if(args[i]=="--title")title=decode(args.at(++i));
            else if(args[i]=="--exit-label")ok=decode(args.at(++i));
            else if(args[i]=="--defaultno")no=true;
            else if(args[i]=="--stdout"||args[i]=="--insecure")continue;
            else {
                mode=args[i];
                string text=args.at(i+1);
                if(mode=="--textbox"){
                    ifstream in(text);if(!in)return 1;
                    for(string line;getline(in,line)&&body.size()<131072;)body+=decode(line)+L"\n";
                }else body=decode(text);
                if(mode=="--menu")for(size_t j=i+5;j+1<args.size();j+=2)
                    items.emplace_back(args[j],decode(args[j+1]));
                break;
            }
        }
        bool list=mode=="--menu",ask=mode=="--yesno",prog=mode=="--programbox";
        bool wait=mode=="--infobox",hide=mode=="--passwordbox",input=hide||mode=="--inputbox";
        if((list&&items.empty())||(!list&&!ask&&!prog&&!input&&!wait&&mode!="--msgbox"&&mode!="--textbox"))return 70;
        if(ask&&no)sel=1;
        if(ask)ok=t(L"예",L"Yes");
        string value;
        int sz=(prog||mode=="--textbox")?17:20,step=sz+11;
        auto rows=wrap(body,sz,919);
        bool running=prog;
        if(ask&&rows.size()>10){sz=18;step=26;rows=wrap(body,sz,915);}
        if(prog)rows.clear();
        int page=0;
        auto render=[&](){
            header(title,L"");
            box(60,214,1000,376,22,0x374972);
            box(61,215,998,374,21,0x141f39);
            page=list?min(4,int(rows.size())):input?7:330/step;
            scroll=clampi(scroll,0,max(0,int(rows.size())-page));
            for(int i=0;i<page&&scroll+i<int(rows.size());i++)
                label(97,255+step*i,rows[scroll+i],sz,ink,918);
            if(int(rows.size())>page){
                int len=max(14,312*page/(int)rows.size());
                box(1032,246,5,312,2,0x334465);
                box(1032,246+(312-len)*scroll/(rows.size()-page),5,len,2,accent);
            }
            if(list){
                int y=248+step*page+9,visible=max(1,(565-y)/57);
                first=clampi(first,sel-visible+1,sel);
                for(int j=first;j<(int)items.size()&&j<first+visible;j++,y+=57){
                    hits.push_back({93,y,930,50,j});
                    box(93,y,930,50,12,sel==j?0x3655b0:0x213050);
                    label(112,y+24,items[j].second,18,ink,888);
                }
            }
            if(input){
                Text val=hide?Text(decode(value).size(),L'•'):decode(value);
                while(width(val,21)>812)val.erase(0,1);
                box(97,488,915,65,12,accent);
                box(99,490,911,61,10,0x0e172b);
                label(120,519,val+L"│",21,ink,876);
            }
            if(wait||running){
                hint(t(L"진행 중입니다. 전원을 끄지 마세요.",L"Working. Keep the PC powered on."));
                return;
            }
            if(list||input||ask){
                hint(ask?t(L"방향키로 이동     Enter 선택     Esc 취소",L"Arrow keys to move     Enter to select     Esc to cancel"):
                          t(L"Enter 선택     Esc 취소",L"Enter to select     Esc to cancel"));
                int other=list?-2:1;
                button(other,730,621,154,ask?t(L"아니요",L"No"):t(L"취소",L"Cancel"),!list&&sel==1);
            }else if(int(rows.size())>page)hint(t(L"방향키로 스크롤     Enter 계속",L"Scroll with arrow keys     Enter to continue"));
            button(list?-3:0,900,621,160,ok,list||sel==0);
        };
        if(prog){
            render();d.present(*this);
            char data[2048];
            // Consume the entire pipe even for long repairs, retaining only recent lines.
            while(fgets(data,sizeof(data),stdin)){
                auto part=wrap(decode(data),sz,915);
                if(!part.empty()&&part.back().empty())part.pop_back();
                if(!strncmp(data,"RESULT ",7))continue; // machine-readable values remain in the log
                rows.insert(rows.end(),part.begin(),part.end());
                if(rows.size()>400)rows.erase(rows.begin(),rows.end()-400);
                pollfd p{0,POLLIN,0};
                if(poll(&p,1,0)>0 && (p.revents&POLLIN))continue;
                scroll=rows.size();render();d.present(*this);
            }
            running=false;scroll=rows.size();
            if(!d.preview)tcflush(d.tty,TCIFLUSH);
        }
        for(;;){
            render();d.present(*this);
            if(wait||d.preview)return 0;
            int k=d.key(*this);
            if(k<0||k==27)return 1;
            if(k==CLICK||k==MOVE){
                int pos=hit();if(pos==-1)continue;
                if(list&&pos<0){if(k==MOVE)continue;if(pos==-2)return 1;}
                else if(k==CLICK||list)sel=pos;
                if(k==CLICK)k=13;
            }
            if(k==10||k==13){
                if(!list&&sel==1)return 1;
                if(list)fputs(items[sel].first.c_str(),stdout);
                if(input)fputs(value.c_str(),stdout);
                return 0;
            }
            if(k==PAGEUP)scroll-=page;
            if(k==PAGEDOWN)scroll+=page;
            if(list){
                if(k==UP||k==LEFT)sel=max(0,sel-1);
                if(k==DOWN||k==RIGHT||k==9)sel=min((int)items.size()-1,sel+1);
                if(k==HOME)sel=0;
                if(k==END)sel=items.size()-1;
            }else{
                if(k==UP)--scroll;
                if(k==DOWN)++scroll;
                if((ask||input)&&k==9)sel=1-sel;
                if((ask||input)&&k==LEFT)sel=1;
                if((ask||input)&&k==RIGHT)sel=0;
                if(input&&k>=32&&k<=255&&k!=127&&value.size()<1024)value+=char(k);
                if(input&&(k==8||k==127)&&!value.empty()){
                    size_t x=value.size()-1;
                    while(x&&(value[x]&0xc0)==0x80)x--;
                    value.resize(x);
                }
            }
        }
    }
};
int main(int argc,char**argv){
    if(!setlocale(LC_CTYPE,"C.UTF-8")||argc<2)return 70;
    ko=getenv("DELAY_RE_LANG")&&string(getenv("DELAY_RE_LANG"))=="ko";
    Page page;string op=argv[1];
    // Keep a non-master DRM client alive until the menu exits. Otherwise
    // lastclose restores the text surface between two adjacent pages.
    if(op=="--session"){
        for(int i=0;i<16;i++){
            string file="/dev/dri/card"+to_string(i);
            int fd=open(file.c_str(),O_RDWR|O_CLOEXEC);
            if(fd>=0&&ioctl(fd,DRM_IOCTL_DROP_MASTER,0)<0)close(fd);
        }
        pid_t child=fork();
        if(!child){
            execl("/usr/local/bin/delay-recovery","delay-recovery",(char*)nullptr);
            _exit(70);
        }
        if(child<0)return 70;
        int status;
        while(waitpid(child,&status,0)<0)if(errno!=EINTR)return 70;
        return WIFEXITED(status)?WEXITSTATUS(status):70;
    }
    if(op=="--leave"){
        int fd=open("/dev/tty",O_RDWR|O_CLOEXEC);
        return fd<0||ioctl(fd,KDSETMODE,KD_TEXT)<0;
    }
#ifdef UI_PREVIEW
    if(argc<5||!page.init(atoi(argv[2]),atoi(argv[3]),argv[4]))return 70;
    page.sky();page.d.preview=true;
    if(op=="--home")return page.home(L"DelayOS (delayos-pc)",true);
    return page.dialog(vector<string>(argv+5,argv+argc));
#else
    if(!page.d.openDevice(page))return 70;
    if(op=="--probe")return 0;
    page.sky();
    if(!page.d.enable())return 70;
    if(op=="--home"&&argc==4)return page.home(decode(argv[2]),string(argv[3])=="7");
    return page.dialog(vector<string>(argv+1,argv+argc));
#endif
}
