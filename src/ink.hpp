#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <limits>
namespace ink {
constexpr double W=1000, H=688, step=1.6, pi=3.14159265358979323846;
inline double clamp(double x,double lo,double hi){return std::clamp(x,lo,hi);}
inline double mix(double a,double b,double t){return a+(b-a)*t;}
inline double smooth(double v){v=clamp(v,0,1);return v*v*(3-2*v);}
struct Point {double x=0,y=0,p=0,t=0,v=0;};
struct XY {double x=0,y=0; XY operator+(XY b)const{return{x+b.x,y+b.y};} XY operator-(XY b)const{return{x-b.x,y-b.y};} XY operator*(double k)const{return{x*k,y*k};}};
inline double norm(XY a){return std::hypot(a.x,a.y);}
inline double dist(const Point&a,const Point&b){return std::hypot(a.x-b.x,a.y-b.y);}
inline double angle(XY u,XY v){double d=norm(u)*norm(v);return d<1e-8?0:std::acos(clamp((u.x*v.x+u.y*v.y)/d,-1,1));}
struct Brush {double width=9,nib=107,aspect=.56,smoothing=.92,stabilization=.07,response=.83,speed=.36,polish=.92,taper=.29;};
enum class Origin {Mouse, Bluetooth, Usb};
struct Sample {double x=0,y=0,pressure=0,time_ms=0;bool down=false;Origin origin=Origin::Mouse;}; // normalized x,y,p in [0,1], milliseconds monotonic
struct Stroke {uint32_t color=0xff2f2315; std::vector<Point> points;};
class Document {
public:
 std::vector<Stroke> strokes;
 bool active=false; Origin origin=Origin::Mouse;
 size_t count=0; static constexpr size_t max_points=250000;
 bool push(Sample s,uint32_t color,bool split_color=false){
   if(!std::isfinite(s.x)||!std::isfinite(s.y)||!std::isfinite(s.pressure)||!std::isfinite(s.time_ms))return false;
   if(active && s.origin!=origin)return false;
   if(!s.down){if(active){active=false;return true;}return false;}
   if(count>=max_points)return false;
   Point p{clamp(s.x,0,1)*W,clamp(s.y,0,1)*H,clamp(s.pressure,0,1),s.time_ms,0};
   if(!active){active=true;origin=s.origin;strokes.push_back({color,{p}});++count;return true;}
   // Preserve the junction when the physical barrel switch changes while
   // the tip is still down. Completed strokes retain their original colors.
   if(split_color&&strokes.back().color!=color){
     if(count+2>max_points)return false;
     Point q=strokes.back().points.back();p.t=std::max(q.t,p.t);
     strokes.push_back({color,{q,p}});count+=2;return true;
   }
   auto &a=strokes.back().points;auto q=a.back();p.t=std::max(q.t,p.t);
   if(dist(p,q)<=.15&&std::abs(p.p-q.p)<.001)return false;
   a.push_back(p);++count;return true;
 }
 bool end(Origin o){if(active&&origin==o){active=false;return true;}return false;}
 void clear(){strokes.clear();count=0;active=false;}
};
// Only reject new hardware strokes. Once ink is down, preserve even very
// light strokes and the full pressure profile until the physical tip lifts.
inline Sample filter_pen_start(Sample s,const Document&doc,double minimum){
 if(s.origin!=Origin::Mouse&&s.down&&!(doc.active&&doc.origin==s.origin)&&s.pressure<minimum)
  s.down=false;
 return s;
}
// The same spatial kernel must not erase tiny punctuation or close loops.
// Scale only small strokes; ordinary strokes retain the original renderer.
struct StrokeDetail { double span=0, factor=0, spacing=0.65; bool stamp=false; };
inline StrokeDetail detail_for(const std::vector<Point>&raw){
 if(raw.empty())return {};
 double xmin=raw.front().x,xmax=xmin,ymin=raw.front().y,ymax=ymin,length=0;
 for(size_t i=0;i<raw.size();++i){auto &p=raw[i];xmin=std::min(xmin,p.x);xmax=std::max(xmax,p.x);ymin=std::min(ymin,p.y);ymax=std::max(ymax,p.y);if(i)length+=dist(raw[i-1],p);}
 double span=std::max(xmax-xmin,ymax-ymin);
 double f=smooth((span-5.)/27.);
 // Dense elliptical footprints avoid folded outlines in compact marks.
 return {span,f,mix(.65,step,f),span<=15.&&length<=65.};
}
inline std::vector<Point> arc(const std::vector<Point>&src,double target_step=step){
 if(src.size()<2)return src;std::vector<Point> p{src[0]};std::vector<double>d{0};double total=0;
 for(size_t i=1;i<src.size();++i){auto q=src[i];auto a=p.back();q.t=std::max(q.t,a.t);double len=dist(a,q);if(len<.01){p.back().p=q.p;p.back().t=q.t;continue;}total+=len;p.push_back(q);d.push_back(total);}
 if(total==0)return p;std::vector<Point> out;size_t j=1;
 // Bound sample count for pathological zig-zags. Normal handwriting uses the exact lab step.
 double spacing=std::max(target_step,total/60000.);
 for(double x=0;x<total;x+=spacing){while(j<d.size()-1&&d[j]<x)++j;auto a=p[j-1],b=p[j];double t=(x-d[j-1])/(d[j]-d[j-1]);out.push_back({mix(a.x,b.x,t),mix(a.y,b.y,t),mix(a.p,b.p,t),mix(a.t,b.t,t),0});}
 out.push_back(p.back());return out;
}
inline Point gauss(const std::vector<Point>&p,int i,int r,double sigma){
 Point q{};double z=0;for(int j=std::max(0,i-r);j<=std::min(int(p.size())-1,i+r);++j){double d=(j-i)/std::max(.1,sigma),w=std::exp(-.5*d*d);q.x+=w*p[j].x;q.y+=w*p[j].y;q.p+=w*p[j].p;q.v+=w*p[j].v;z+=w;}q.x/=z;q.y/=z;q.p/=z;q.v/=z;return q;
}
inline XY localfit(const std::vector<Point>&p,int i,int r){
 double a=0,b=0,c=0,d=0,e=0,x0=0,x1=0,x2=0,y0=0,y1=0,y2=0;
 for(int j=std::max(0,i-r);j<=std::min(int(p.size())-1,i+r);++j){double t=double(j-i)/r,tt=t*t,w=std::exp(-1.85*tt);a+=w;b+=w*t;c+=w*tt;d+=w*tt*t;e+=w*tt*tt;x0+=w*p[j].x;x1+=w*t*p[j].x;x2+=w*tt*p[j].x;y0+=w*p[j].y;y1+=w*t*p[j].y;y2+=w*tt*p[j].y;}
 double m0=c*e-d*d,m1=c*d-b*e,m2=b*d-c*c,den=a*m0+b*m1+c*m2;if(std::abs(den)<1e-10)return {p[i].x,p[i].y};return {(m0*x0+m1*x1+m2*x2)/den,(m0*y0+m1*y1+m2*y2)/den};
}
inline std::vector<Point> refine(const std::vector<Point>&raw,const Brush&b){
 const auto detail=detail_for(raw);auto p=arc(raw,detail.spacing);int n=int(p.size());if(n<3)return p;
 const double pos_strength=b.smoothing*mix(.20,1.,detail.factor),stab_strength=b.stabilization*mix(.15,1.,detail.factor);
 int r=1+int(std::lround(b.smoothing*12));if(detail.factor<1.)r=std::min(r,std::max(1,int(std::lround(mix(1.,double(r),detail.factor)))));
 // Speed follows traveled distance, not the chord between two samples:
 // a fast tight loop must not become artificially slow and excessively thick.
 std::vector<double> travel(n,0.);for(int i=1;i<n;++i)travel[i]=travel[i-1]+dist(p[i-1],p[i]);
 int vr=std::max(1,int(std::lround(mix(2.,5.,detail.factor))));
 for(int i=0;i<n;++i){int a=std::max(0,i-vr),z=std::min(n-1,i+vr);p[i].v=clamp((travel[z]-travel[a])/std::max(5.,p[z].t-p[a].t),0,3);}
 auto q=p;
 for(int i=1;i<n-1;++i){auto a=p[std::max(0,i-r)],z=p[std::min(n-1,i+r)];auto pt=p[i];double co=clamp(angle({pt.x-a.x,pt.y-a.y},{z.x-pt.x,z.y-pt.y})/(pi*.78),0,1);int rr=std::max(1,int(std::lround(r*(1-.64*co))));auto g=gauss(p,i,rr,std::max(1.,rr*.46));q[i].x=mix(pt.x,g.x,pos_strength);q[i].y=mix(pt.y,g.y,pos_strength);}
 if(stab_strength>0&&n>=8){p=q;int R=std::max(3,std::min(n/3,int(std::lround((8+104*stab_strength)/detail.spacing))));int base=std::max(3,std::min(16,int(std::lround(R*.4)))),edge=std::min(13,int(std::lround(R*.25)));
 for(int i=1;i<n-1;++i){auto a=p[std::max(0,i-base)],z=p[std::min(n-1,i+base)],pt=p[i];XY u{pt.x-a.x,pt.y-a.y},v{z.x-pt.x,z.y-pt.y};double co=smooth((angle(u,v)-.58)/1.2);if(norm(u)<2||norm(v)<2)co=0;int rr=std::max(3,int(std::lround(R*(1-.83*co))));auto g=localfit(p,i,rr);double blend=stab_strength*(1-.85*co)*smooth(double(std::min(i,n-1-i))/std::max(1,edge));q[i].x=mix(pt.x,g.x,blend);q[i].y=mix(pt.y,g.y,blend);}}
 p=q;r=2+int(std::lround(b.polish*16));if(detail.factor<1.)r=std::min(r,std::max(1,int(std::lround(mix(2.,double(r),detail.factor)))));for(int i=0;i<n;++i){auto g=gauss(p,i,r,r*.48);q[i].p=mix(p[i].p,g.p,b.polish);q[i].v=mix(p[i].v,g.v,b.polish);}return q;
}
struct Cap{XY c;double rx,ry,angle;};
struct Outline {std::vector<XY> left,right;std::vector<Cap> caps;};
inline double radius(const Point&p,int i,int n,const Brush&b){
 double pr=mix(1,std::pow(clamp(p.p,.05,1),.85),b.response),sv=1-b.speed*clamp(p.v/1.8,0,.7),fade=clamp(std::min(i,n-1-i)*step/std::max(4.,b.width*1.6),0,1);
 return std::max(.18,b.width*.5*pr*sv*(1-b.taper*(1-smooth(fade))));
}
inline Outline outline(const std::vector<Point>&raw,const Brush&b){
 Outline o;const auto detail=detail_for(raw);auto p=refine(raw,b);int n=int(p.size());if(n==0)return o;double theta=b.nib*pi/180,ux=std::cos(theta),uy=std::sin(theta),vx=-uy,vy=ux;int r=3+int(std::lround(b.polish*7));
 if(n==1){double ra=std::max(.5,b.width*.5*mix(1,std::pow(clamp(p[0].p,0,1),.85),b.response));o.caps.push_back({{p[0].x,p[0].y},ra,std::max(.16,ra*b.aspect),b.nib});return o;}
 // Tiny punctuation: sweep the physical elliptical nib instead of building
 // a self-intersecting left/right outline. Suppress excessive tip taper here.
 Brush local=b;local.taper*=mix(.12,1.,detail.factor);
 if(detail.stamp){for(int i=0;i<n;++i){double ra=radius(p[i],i,n,local);o.caps.push_back({{p[i].x,p[i].y},ra,std::max(.16,ra*b.aspect),b.nib});}return o;}
 if(detail.factor<1.)r=std::min(r,std::max(1,int(std::lround(mix(2.,double(r),detail.factor)))));
 for(int i=0;i<n;++i){auto a=p[std::max(0,i-r)],z=p[std::min(n-1,i+r)],q=p[i];XY v{z.x-a.x,z.y-a.y};double len=norm(v);if(len<.001){v={1,0};len=1;}double nx=-v.y/len,ny=v.x/len,ra=radius(q,i,n,local),rb=std::max(.16,ra*b.aspect),du=nx*ux+ny*uy,dv=nx*vx+ny*vy,den=std::sqrt(ra*ra*du*du+rb*rb*dv*dv);
 XY off{(ra*ra*du*ux+rb*rb*dv*vx)/den,(ra*ra*du*uy+rb*rb*dv*vy)/den},center{q.x,q.y};o.left.push_back(center+off);o.right.push_back(center-off);if(i==0||i==n-1)o.caps.push_back({center,ra,rb,b.nib});}
 int pr=int(std::lround(b.polish*4*mix(.15,1.,detail.factor)));auto polish=[pr](std::vector<XY>&v){if(pr<1)return;auto q=v;for(int i=1;i<int(v.size())-1;++i){XY s{};double w=0;for(int j=std::max(0,i-pr);j<=std::min(int(v.size())-1,i+pr);++j){double d=(j-i)/(pr*.65),a=std::exp(-.5*d*d);s=s+q[j]*a;w+=a;}v[i]=s*(1/w);}};polish(o.left);polish(o.right);return o;
}
inline XY limit(XY v,double m){double n=norm(v);return n>m&&n>0?v*(m/n):v;}
}
