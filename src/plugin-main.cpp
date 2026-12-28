#include <obs-module.h>
#include <obs-frontend-api.h>
#include <graphics/graphics.h>
#include "ink.hpp"
#include "transport.hpp"
#include "status-overlay.hpp"
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QPainterPath>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QSaveFile>
#include <QFileInfo>
#include <QMainWindow>
#include <QStatusBar>
#include <QLabel>
#include <QTimer>
#include <QPointer>
#include <QPixmap>
#include <vector>
#include <memory>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <array>
OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-boogieboard-source", "en-US")
MODULE_EXPORT const char *obs_module_description(){return "Boogieboard: transparent pressure-sensitive ink with shared mouse and hardware input.";}
namespace {
constexpr uint32_t width=2000,height=1376;
constexpr double mouse_test_pressure=8./9.;
double nowms(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
QPointF qp(ink::XY a){return QPointF(a.x,a.y);}
QColor color_from_obs(uint32_t c){return QColor(int(c&255),int(c>>8&255),int(c>>16&255),255);}
void curve(QPainterPath&path,const std::vector<ink::XY>&a){
 for(size_t i=0;i+1<a.size();++i){auto p=a[i?i-1:0],q=a[i],r=a[i+1],s=a[std::min(a.size()-1,i+2)];double m=ink::norm(r-q)*.48;auto c1=ink::limit((r-p)*(1./6),m),c2=ink::limit((s-q)*(1./6),m);path.cubicTo(qp(q+c1),qp(r-c2),qp(r));}
}
void paint(QPainter&p,const ink::Stroke&s,const ink::Brush&b,int factor){
 auto o=ink::outline(s.points,b);p.save();p.setRenderHint(QPainter::Antialiasing,true);p.setPen(Qt::NoPen);p.setBrush(color_from_obs(s.color));p.scale(2.*factor,2.*factor);
 if(!o.left.empty()){QPainterPath path;path.setFillRule(Qt::WindingFill);path.moveTo(qp(o.left.front()));curve(path,o.left);std::reverse(o.right.begin(),o.right.end());path.lineTo(qp(o.right.front()));curve(path,o.right);path.closeSubpath();p.drawPath(path);}
 for(auto cap:o.caps){p.save();p.translate(qp(cap.c));p.rotate(cap.angle);p.drawEllipse(QPointF(0,0),cap.rx,cap.ry);p.restore();}p.restore();
}
// Diagnostic raw view is reconstructed directly from the original x/y/p
// samples: straight segments, round nib, only measured pressure. It never
// modifies the document or any of the user's calligraphy settings.
void paint_raw(QPainter&p,const ink::Stroke&s,const ink::Brush&b,int factor){
 if(s.points.empty())return;p.save();p.setRenderHint(QPainter::Antialiasing,true);p.scale(2.*factor,2.*factor);
 const QColor color=color_from_obs(s.color);auto diameter=[&b](const ink::Point&q){return std::max(.4,b.width*ink::clamp(q.p,.05,1.));};
 for(size_t i=1;i<s.points.size();++i){const auto&a=s.points[i-1];const auto&z=s.points[i];QPen pen(color,(diameter(a)+diameter(z))*.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);p.setPen(pen);p.drawLine(QPointF(a.x,a.y),QPointF(z.x,z.y));}
 p.setPen(Qt::NoPen);p.setBrush(color);for(auto&q:s.points){double r=diameter(q)*.5;p.drawEllipse(QPointF(q.x,q.y),r,r);}p.restore();
}
struct PainterCache {
 QImage completed;
 size_t count=0;uint64_t revision=0;int factor=0;bool raw_mode=false;
 void invalidate(){completed=QImage();count=0;factor=0;}
 QImage render(const ink::Document&doc,const ink::Brush&b,int quality,uint64_t rev,bool exact,bool raw=false){
   int f=doc.active&&!exact?std::min(quality,2):quality;
   size_t n=doc.strokes.size()-(doc.active&&!doc.strokes.empty()?1:0);
   if(completed.isNull()||factor!=f||revision!=rev||count>n||raw_mode!=raw){completed=QImage(int(width)*f,int(height)*f,QImage::Format_RGBA8888_Premultiplied);if(completed.isNull())return {};completed.fill(0);count=0;factor=f;revision=rev;raw_mode=raw;}
   if(count<n){QPainter painter(&completed);for(;count<n;++count){if(raw)paint_raw(painter,doc.strokes[count],b,f);else paint(painter,doc.strokes[count],b,f);}}
   QImage pixels=completed;
   if(doc.active&&!doc.strokes.empty()){QPainter painter(&pixels);if(raw)paint_raw(painter,doc.strokes.back(),b,f);else paint(painter,doc.strokes.back(),b,f);}
   if(f==1)return pixels;
   // Qt's downsampling averages premultiplied pixels; independent of the final
   // OBS source size. High quality is resolved only on pen up or explicit save.
   return pixels.scaled(int(width),int(height),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
 }
};
enum class Action {Black,Red,Green,Blue,White,Save,Clear};
// Separate lightweight snapshot for the OBS GUI (never locks the ink renderer).
struct UiStatus {
 std::mutex mutex;
 ConnectionState connection=ConnectionState::Disconnected;
 bool usb=false;uint32_t color=0xff000000;double activity=0;SaveFlash save;
};
std::mutex ui_registry_mutex;
std::vector<UiStatus*> ui_registry;
QPointer<QLabel> status_label;
void register_ui_status(UiStatus*status){
 std::lock_guard<std::mutex>l(ui_registry_mutex);ui_registry.push_back(status);
}
void unregister_ui_status(UiStatus*status){
 std::lock_guard<std::mutex>l(ui_registry_mutex);
 ui_registry.erase(std::remove(ui_registry.begin(),ui_registry.end(),status),ui_registry.end());
}
struct UiSnapshot {
 bool present=false,usb=false,saved=false;ConnectionState connection=ConnectionState::Disconnected;uint32_t color=0xff000000;
};
bool connected(ConnectionState state){return state==ConnectionState::Bluetooth||state==ConnectionState::Usb;}
UiSnapshot statusbar_snapshot(){
 UiSnapshot result;double newest=-1;bool saved=false;const double now=nowms();
 std::lock_guard<std::mutex>l(ui_registry_mutex);
 for(auto*entry:ui_registry){
  std::lock_guard<std::mutex>q(entry->mutex);
  saved=saved||entry->save.visible(now);
  if(!result.present||(connected(entry->connection)&&!connected(result.connection))||
     (connected(entry->connection)==connected(result.connection)&&entry->activity>=newest)){
   result.present=true;result.connection=entry->connection;result.usb=entry->usb;result.color=entry->color;newest=entry->activity;
  }
 }
 result.saved=saved;return result;
}
struct Source {
 obs_source_t*source=nullptr;std::mutex mutex; ink::Document doc;ink::Brush brush;PainterCache cache;
 uint64_t revision=1,change=1,rendered=0;uint32_t color=0xff000000,color2=0xff0000ff;int quality=4;
 bool mouse_down=false,have_mouse=false,raw_preview=false;double mx=0,my=0;bool board_erase=true;
 std::string address,save_dir;double pressure_max=430,minimum_pen_pressure=.035;uint8_t last_flags=0;syncproto::PenColorToggle pen_color;syncproto::SaveButton save_button;
 BluetoothInput bluetooth;HidInput hid;ObexProbe obex;int transport=0;bool verbose=false,request_capture=true;
 ConnectionState connection=ConnectionState::Disconnected;
 ConnectionLog connection_log;bool stopping_hardware=false;
 bool show_pen_pointer=false;PenPointer pen_pointer;UiStatus ui_status;
 gs_texture_t*tex=nullptr,*pen_tex=nullptr;QImage image;
 std::array<obs_hotkey_id,7> hotkeys{};
 std::array<std::pair<Source*,Action>,7> contexts{};
 std::chrono::steady_clock::time_point last_render{};
 explicit Source(obs_source_t*s):source(s){hotkeys.fill(OBS_INVALID_HOTKEY_ID);}
};
// Caller holds Source::mutex; UI reads only its small independent snapshot.
void publish_ui_status(Source*d,bool activity=false){
 std::lock_guard<std::mutex>l(d->ui_status.mutex);
 d->ui_status.connection=d->connection;d->ui_status.usb=d->transport==2;
 d->ui_status.color=d->pen_color.secondary?d->color2:d->color;
 if(activity)d->ui_status.activity=nowms();
}
ink::Brush read_brush(obs_data_t*s){return {
 ink::clamp(obs_data_get_double(s,"width"),1,36),ink::clamp(obs_data_get_double(s,"nib"),0,180),ink::clamp(obs_data_get_double(s,"aspect"),.12,1),
 ink::clamp(obs_data_get_double(s,"smoothing")/100,0,1),ink::clamp(obs_data_get_double(s,"stabilization")/100,0,1),
 ink::clamp(obs_data_get_double(s,"response")/100,0,1),ink::clamp(obs_data_get_double(s,"speed")/100,0,1),ink::clamp(obs_data_get_double(s,"polish")/100,0,1),ink::clamp(obs_data_get_double(s,"taper")/100,0,1)};}
void update(void*opaque,obs_data_t*s){
 auto*d=static_cast<Source*>(opaque);std::lock_guard<std::mutex> l(d->mutex);
 d->brush=read_brush(s);d->raw_preview=obs_data_get_bool(s,"raw_preview");d->show_pen_pointer=obs_data_get_bool(s,"show_pen_pointer");d->color=uint32_t(obs_data_get_int(s,"ink_color"));d->color2=uint32_t(obs_data_get_int(s,"ink_color2"));
 int q=int(obs_data_get_int(s,"quality"));d->quality=(q==1||q==4)?q:2;
 d->address=obs_data_get_string(s,"bt_address");d->save_dir=obs_data_get_string(s,"save_dir");d->pressure_max=ink::clamp(obs_data_get_double(s,"pressure_max"),1,65535);d->minimum_pen_pressure=ink::clamp(obs_data_get_double(s,"minimum_pen_pressure")/100.,0.,.50);
 d->board_erase=obs_data_get_bool(s,"board_erase");d->transport=std::clamp(int(obs_data_get_int(s,"transport")),0,2);d->verbose=obs_data_get_bool(s,"verbose");d->request_capture=obs_data_get_bool(s,"request_capture");++d->revision;++d->change;publish_ui_status(d);
}
void defaults(obs_data_t*s){
 obs_data_set_default_double(s,"width",9);obs_data_set_default_double(s,"nib",107);obs_data_set_default_double(s,"aspect",.56);obs_data_set_default_double(s,"smoothing",92);obs_data_set_default_double(s,"stabilization",7);
 obs_data_set_default_double(s,"response",83);obs_data_set_default_double(s,"speed",36);obs_data_set_default_double(s,"polish",92);obs_data_set_default_double(s,"taper",29);
 obs_data_set_default_int(s,"ink_color",0xff000000);obs_data_set_default_int(s,"ink_color2",0xff0000ff);obs_data_set_default_int(s,"quality",4);obs_data_set_default_int(s,"preset",1);obs_data_set_default_bool(s,"raw_preview",false);obs_data_set_default_bool(s,"show_pen_pointer",false);obs_data_set_default_double(s,"pressure_max",430);obs_data_set_default_double(s,"minimum_pen_pressure",3.5);obs_data_set_default_bool(s,"board_erase",true);obs_data_set_default_bool(s,"verbose",false);obs_data_set_default_bool(s,"request_capture",true);obs_data_set_default_int(s,"transport",0);
}
// Use a unique filename and publish only a completely written PNG. QSaveFile
// protects the previous file if encoding or disk writes fail.
enum class SaveReason {Manual,BeforeErase,BoardButton};
bool save_image(const QImage&out,QString dir,SaveReason kind=SaveReason::Manual){
 const char*reason=kind==SaveReason::BeforeErase?"Auto-save before erase":kind==SaveReason::BoardButton?"Board SAVE":"Manual save";
 const char*retained=kind!=SaveReason::Manual?"; digital canvas retained":"";
 if(dir.isEmpty())dir=QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
 if(out.isNull()||dir.isEmpty()||!QDir().mkpath(dir)){blog(LOG_WARNING,"[Boogieboard] %s: no usable PNG image or save directory%s",reason,retained);return false;}
 static std::atomic<uint64_t> serial{0};
 const QString base="Boogieboard-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
 QString path;
 do{path=QDir(dir).filePath(base+"-"+QString::number(qulonglong(++serial))+".png");}while(QFileInfo::exists(path));
 QSaveFile file(path);
 if(!file.open(QIODevice::WriteOnly)||!out.save(&file,"PNG")||!file.commit()){
   blog(LOG_WARNING,"[Boogieboard] %s: Save PNG failed: %s (%s)%s",reason,path.toUtf8().constData(),file.errorString().toUtf8().constData(),retained);return false;
 }
 blog(LOG_INFO,"[Boogieboard] %s: %s",kind==SaveReason::BeforeErase?"Page automatically saved before erase":kind==SaveReason::BoardButton?"Page saved by board SAVE button":"PNG saved",QFileInfo(path).fileName().toUtf8().constData());return true;
}
void notify_saved(Source*d,bool success){
 if(!success)return;std::lock_guard<std::mutex>l(d->ui_status.mutex);const double now=nowms();d->ui_status.save.record(true,now);d->ui_status.activity=now;
}
void save(Source*d){
 QImage out;QString dir;
 {std::lock_guard<std::mutex>l(d->mutex);out=d->cache.render(d->doc,d->brush,d->quality,d->revision,true);dir=QString::fromStdString(d->save_dir);}
 notify_saved(d,save_image(out,dir));
}
void act(Source*d,Action a){
 if(a==Action::Save){save(d);return;}
 uint32_t color=0;switch(a){case Action::Black:color=0xff000000;break;case Action::Red:color=0xff3021ba;break;case Action::Green:color=0xff538411;break;case Action::Blue:color=0xffba4b28;break;case Action::White:color=0xffffffff;break;default:break;}
 if(a==Action::Clear){std::lock_guard<std::mutex>l(d->mutex);d->doc.clear();d->cache.invalidate();d->mouse_down=false;++d->change;return;}
 if(color){auto*s=obs_source_get_settings(d->source);obs_data_set_int(s,"ink_color",color);obs_source_update(d->source,s);obs_data_release(s);std::lock_guard<std::mutex>l(d->mutex);d->color=color;d->pen_color.primary();publish_ui_status(d,true);}
}
void hotkey(void*data,obs_hotkey_id,obs_hotkey_t*,bool pressed){if(pressed){auto*p=static_cast<std::pair<Source*,Action>*>(data);act(p->first,p->second);}}
void start_hardware(Source*d);
void stop_hardware(Source*d){
 {std::lock_guard<std::mutex>l(d->mutex);d->stopping_hardware=true;}
 d->bluetooth.stop();d->hid.stop();d->obex.stop();
}
void*create(obs_data_t*s,obs_source_t*source){
 auto*d=new Source(source);update(d,s);register_ui_status(&d->ui_status);
 const char* names[]={"black","red","green","blue","white","save","clear"};
 const char* labels[]={"Boogieboard: Black ink","Boogieboard: Red ink","Boogieboard: Green ink","Boogieboard: Blue ink","Boogieboard: White ink","Boogieboard: Save PNG","Boogieboard: Clear ink"};
 for(size_t i=0;i<d->hotkeys.size();++i){d->contexts[i]={d,static_cast<Action>(i)};std::string name="boogieboard."+std::string(names[i]);d->hotkeys[i]=obs_hotkey_register_source(source,name.c_str(),labels[i],hotkey,&d->contexts[i]);}
 start_hardware(d); // Connect asynchronously on every source initialization.
 return d;
}
void destroy(void*opaque){auto*d=static_cast<Source*>(opaque);unregister_ui_status(&d->ui_status);for(auto h:d->hotkeys)if(h!=OBS_INVALID_HOTKEY_ID)obs_hotkey_unregister(h);stop_hardware(d);obs_enter_graphics();if(d->tex)gs_texture_destroy(d->tex);if(d->pen_tex)gs_texture_destroy(d->pen_tex);obs_leave_graphics();delete d;}
// Hardware erase-completed is received only after the physical LCD cleared.
 // The digital strokes still exist: capture the exact transparent image first,
 // write it atomically, and clear only after the save has succeeded. Repeated
 // flag reports do not save again. The hardware reader is serial; release the
 // document lock during PNG encoding so OBS can keep rendering.
void receive_sample(Source*d,const ink::Sample&s,uint8_t flags){
 QImage snapshot;QString dir;uint64_t change=0;bool mirror=false,board_save=false;
 {
  std::lock_guard<std::mutex>l(d->mutex);
  if(!d->stopping_hardware&&d->connection_log.ready())blog(LOG_INFO,"[Boogieboard] Ready to write");
  d->pen_pointer.update(s.x,s.y,s.down,flags,nowms());
  const bool erase=syncproto::erase_completed_edge(d->last_flags,flags);d->last_flags=flags;
  const bool save_pressed=d->save_button.update(flags);
  if(!erase){
   if(d->pen_color.update(flags)&&d->verbose)blog(LOG_INFO,"[Boogieboard] Pen switched to Color %d",d->pen_color.secondary?2:1);
   publish_ui_status(d,s.down||(flags&0x04));
   const auto color=d->pen_color.secondary?d->color2:d->color;if(d->doc.push(ink::filter_pen_start(s,d->doc,d->minimum_pen_pressure),color,true))++d->change;
   if(!save_pressed)return;
   if(d->doc.strokes.empty()){if(d->verbose)blog(LOG_INFO,"[Boogieboard] SAVE: canvas already empty");return;}
   board_save=true;
  }else{
   mirror=d->board_erase;
   if(d->doc.strokes.empty()){if(mirror){d->doc.clear();d->cache.invalidate();d->mouse_down=false;++d->change;}if(d->verbose)blog(LOG_INFO,"[Boogieboard] ERASE: canvas already empty");return;}
   if(d->doc.active){d->doc.end(d->doc.origin);++d->change;}
  }
  snapshot=d->cache.render(d->doc,d->brush,d->quality,d->revision,true);
  dir=QString::fromStdString(d->save_dir);change=d->change;
 }
 if(board_save){notify_saved(d,save_image(snapshot,dir,SaveReason::BoardButton));return;}
 if(!save_image(snapshot,dir,SaveReason::BeforeErase))return;
 notify_saved(d,true);
 if(mirror){std::lock_guard<std::mutex>l(d->mutex);if(d->change!=change){blog(LOG_WARNING,"[Boogieboard] Canvas changed during save; retained to avoid data loss");return;}d->doc.clear();d->cache.invalidate();d->mouse_down=false;++d->change;}
}
void receive(Source*d,syncproto::Report r){
 double max_pressure;{std::lock_guard<std::mutex>l(d->mutex);max_pressure=d->pressure_max;}
 receive_sample(d,syncproto::normalize(r,ink::Origin::Bluetooth,nowms(),max_pressure),r.flags);
}
void receive_hid(Source*d,ink::Sample s,uint8_t flags){receive_sample(d,s,flags);}
void start_hardware(Source*d){std::string address;int transport;bool verbose,request_capture;double pressure_max;
 stop_hardware(d);{std::lock_guard<std::mutex>l(d->mutex);d->stopping_hardware=false;d->connection_log.reset();address=d->address;d->last_flags=0;d->pen_color.reconnect();d->save_button.reconnect();d->connection=ConnectionState::Connecting;d->pen_pointer.reset();transport=d->transport;verbose=d->verbose;request_capture=d->request_capture;pressure_max=d->pressure_max;
 if(d->doc.end(ink::Origin::Bluetooth)||d->doc.end(ink::Origin::Usb))++d->change;publish_ui_status(d);}
 auto log=[d](std::string m){bool verbose_now;{std::lock_guard<std::mutex>l(d->mutex);verbose_now=d->verbose;}if(verbose_now)blog(LOG_INFO,"[Boogieboard] %s",m.c_str());};
 blog(LOG_INFO,"[Boogieboard] Connecting via %s",transport==2?"USB":"Bluetooth");
 if(verbose)blog(LOG_INFO,"[Boogieboard] Starting input transport=%d verbose=%d optional_capture=%d",transport,verbose,request_capture);
 auto connection=[d,address,verbose,log,probe_started=std::make_shared<std::atomic<bool>>(false)](ConnectionState state){bool probe=false;{std::lock_guard<std::mutex>l(d->mutex);d->connection=state;d->pen_pointer.reset();
  auto message=d->connection_log.transition(state,d->stopping_hardware);if(!message.empty())blog(LOG_INFO,"[Boogieboard] %s",message.c_str());
  if(state==ConnectionState::Disconnected){if(d->doc.end(ink::Origin::Bluetooth)||d->doc.end(ink::Origin::Usb))++d->change;}
  if(state==ConnectionState::Bluetooth||state==ConnectionState::Usb){d->last_flags=0;d->pen_color.reconnect();d->save_button.reconnect();}publish_ui_status(d);
  probe=state==ConnectionState::Bluetooth&&verbose&&!d->stopping_hardware&&!probe_started->exchange(true);
  }
  if(probe)d->obex.start(address,log);
 };
 if(transport==1)d->bluetooth.start(address,verbose,[d](auto r){receive(d,r);},log,connection);
 else d->hid.start(transport==2,verbose,request_capture,pressure_max,[d](ink::Sample s,uint8_t f){receive_hid(d,s,f);},log,connection);
}
bool connect_clicked(obs_properties_t*,obs_property_t*,void*opaque){if(opaque)start_hardware(static_cast<Source*>(opaque));return false;}
bool disconnect_clicked(obs_properties_t*,obs_property_t*,void*opaque){auto*d=static_cast<Source*>(opaque);if(!d)return false;stop_hardware(d);std::lock_guard<std::mutex>l(d->mutex);d->connection=ConnectionState::Disconnected;d->pen_pointer.reset();if(d->doc.end(ink::Origin::Bluetooth)||d->doc.end(ink::Origin::Usb))++d->change;publish_ui_status(d);blog(LOG_INFO,"[Boogieboard] Disconnected. Automatic reconnect stopped.");return false;}
bool clear_clicked(obs_properties_t*,obs_property_t*,void*opaque){if(opaque)act(static_cast<Source*>(opaque),Action::Clear);return false;}
bool save_clicked(obs_properties_t*,obs_property_t*,void*opaque){if(opaque)act(static_cast<Source*>(opaque),Action::Save);return false;}
bool preset_clicked(obs_properties_t*,obs_property_t*,void*opaque){
 auto*d=static_cast<Source*>(opaque);if(!d)return false;auto*s=obs_source_get_settings(d->source);if(!s)return false;int n=std::clamp(int(obs_data_get_int(s,"preset")),0,4);
 const double v[5][9]={{9,42,.45,79,70,80,10,90,30},{9,107,.56,92,7,83,36,92,29},{3,0,1,69,65,15,0,80,12},{13,60,.75,60,55,20,0,85,5},{8,5,.9,48,35,55,8,55,9}};
 const char*names[]={"width","nib","aspect","smoothing","stabilization","response","speed","polish","taper"};
 for(int i=0;i<9;++i)obs_data_set_double(s,names[i],v[n][i]);obs_source_update(d->source,s);obs_data_release(s);return true;
}

void mouse_click(void*opaque,const obs_mouse_event*e,int32_t type,bool up,uint32_t){
 if(type!=MOUSE_LEFT)return;auto*d=static_cast<Source*>(opaque);std::lock_guard<std::mutex>l(d->mutex);
 d->mx=double(e->x)/width;d->my=double(e->y)/height;d->have_mouse=true;
 if(up){if(d->mouse_down&&d->doc.active&&d->doc.origin==ink::Origin::Mouse)d->doc.push({d->mx,d->my,mouse_test_pressure,nowms(),true,ink::Origin::Mouse},d->color);d->mouse_down=false;if(d->doc.end(ink::Origin::Mouse))++d->change;return;}
 d->mouse_down=true;if(d->doc.push({d->mx,d->my,mouse_test_pressure,nowms(),true,ink::Origin::Mouse},d->color))++d->change;
}
void mouse_move(void*opaque,const obs_mouse_event*e,bool leave){auto*d=static_cast<Source*>(opaque);std::lock_guard<std::mutex>l(d->mutex);if(leave){d->mouse_down=false;if(d->doc.end(ink::Origin::Mouse))++d->change;return;}d->mx=double(e->x)/width;d->my=double(e->y)/height;d->have_mouse=true;if(d->mouse_down&&d->doc.push({d->mx,d->my,mouse_test_pressure,nowms(),true,ink::Origin::Mouse},d->color))++d->change;}
void focus(void*opaque,bool focused){if(!focused){auto*d=static_cast<Source*>(opaque);std::lock_guard<std::mutex>l(d->mutex);d->mouse_down=false;if(d->doc.end(ink::Origin::Mouse))++d->change;}}
obs_properties_t*properties(void*opaque){auto*p=obs_properties_create();
 obs_properties_add_button2(p,"clear","Clear",clear_clicked,opaque);obs_properties_add_button2(p,"save","Save",save_clicked,opaque);obs_properties_add_bool(p,"raw_preview","Raw view (comparison only; saved PNG stays polished)");obs_properties_add_bool(p,"show_pen_pointer","Show live pen pointer (including hover)");
 obs_properties_add_text(p,"help","Right-click source → Interact to draw with mouse. Press the pen side button while in range to toggle ink colors. The board SAVE button saves a PNG without clearing. Use OBS Settings → Hotkeys for ink colors, Save PNG and Clear.",OBS_TEXT_INFO);
 obs_properties_add_color(p,"ink_color","Ink color 1 (initial)");obs_properties_add_color(p,"ink_color2","Ink color 2 (toggle with pen button)");
 auto*b=obs_properties_create();auto*pres=obs_properties_add_list(b,"preset","Brush preset",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
 const char*pnames[]={"Fountain pen","Broad nib / calligraphy","Fineliner","Marker","Chalk-like solid ink"};for(int i=0;i<5;++i)obs_property_list_add_int(pres,pnames[i],i);obs_properties_add_button2(b,"apply_preset","Apply preset",preset_clicked,opaque);
 obs_properties_add_float_slider(b,"width","Maximum width",1,36,.5);obs_properties_add_float_slider(b,"nib","Nib angle",0,180,1);obs_properties_add_float_slider(b,"aspect","Nib shape",.12,1,.01);obs_properties_add_float_slider(b,"smoothing","Stroke smoothing (%)",0,100,1);obs_properties_add_float_slider(b,"stabilization","Hand stabilization (%)",0,100,1);obs_properties_add_float_slider(b,"response","Pressure response (%)",0,100,1);obs_properties_add_float_slider(b,"speed","Speed influence (%)",0,100,1);obs_properties_add_float_slider(b,"polish","Contour polish (%)",0,100,1);obs_properties_add_float_slider(b,"taper","Tip taper (%)",0,100,1);
 obs_properties_add_group(p,"brush","Calligraphy",OBS_GROUP_NORMAL,b);
 auto*q=obs_properties_add_list(p,"quality","Raster quality",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);obs_property_list_add_int(q,"1x",1);obs_property_list_add_int(q,"2x (recommended)",2);obs_property_list_add_int(q,"4x (maximum; 2x while drawing)",4);
 auto*bt=obs_properties_create();auto*tr=obs_properties_add_list(bt,"transport","Hardware transport",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);obs_property_list_add_int(tr,"Bluetooth HID (recommended diagnostic)",0);obs_property_list_add_int(tr,"Bluetooth RFCOMM (HID over SPP)",1);obs_property_list_add_int(tr,"USB HID (experimental)",2);
 obs_properties_add_bool(bt,"verbose","Verbose Logging (all incoming packets)");
 obs_properties_add_bool(bt,"request_capture","Enable live HID capture (Windows VDC mode 4)");
 obs_properties_add_text(bt,"bt_address","Paired Sync MAC (blank = auto)",OBS_TEXT_DEFAULT);obs_properties_add_float_slider(bt,"pressure_max","Hardware pressure maximum (calibrate)",1,2048,1);obs_properties_add_float_slider(bt,"minimum_pen_pressure","Minimum pen pressure to start stroke (%)",0,50,.5);
 obs_properties_add_bool(bt,"board_erase","Mirror physical erase (always saves PNG first)");obs_properties_add_button2(bt,"bt_connect","Connect hardware (close VDC first)",connect_clicked,opaque);obs_properties_add_button2(bt,"bt_disconnect","Disconnect hardware",disconnect_clicked,opaque);
 obs_properties_add_text(bt,"bt_info","Experimental Windows HID and RFCOMM input. Pair Bluetooth in Windows first. Close VDC completely before connecting. Automatically retries every 3 seconds after loss; Disconnect stops retries until Connect. Enable verbose logging for device diagnostics. USB capture remains unvalidated.",OBS_TEXT_INFO);obs_properties_add_group(p,"bluetooth","Hardware input",OBS_GROUP_NORMAL,bt);
 obs_properties_add_path(p,"save_dir","PNG save folder (default Pictures)",OBS_PATH_DIRECTORY,nullptr,nullptr);return p;
}
// Ink and the tiny UI sprites are independent textures. Hover motion and
// color toggling never invalidate/resample the calligraphy cache or saved PNG.
void upload_sprite(gs_texture_t*&tex,const QImage&image){
 if(image.isNull())return;
 if(tex&&(gs_texture_get_width(tex)!=uint32_t(image.width())||gs_texture_get_height(tex)!=uint32_t(image.height()))){gs_texture_destroy(tex);tex=nullptr;}
 const uint8_t*data=image.constBits();
 if(!tex){const uint8_t*planes[]={data};tex=gs_texture_create(image.width(),image.height(),GS_RGBA,1,planes,GS_DYNAMIC);}
 else gs_texture_set_image(tex,data,uint32_t(image.bytesPerLine()),false);
}
void draw_sprite_at(gs_effect_t*e,gs_texture_t*tex,int x,int y,int sx,int sy,int w,int h){
 if(!tex||w<=0||h<=0)return;gs_matrix_push();gs_matrix_translate3f(float(x),float(y),0.f);
 gs_effect_set_texture(gs_effect_get_param_by_name(e,"image"),tex);
 while(gs_effect_loop(e,"Draw"))gs_draw_sprite_subregion(tex,0,uint32_t(sx),uint32_t(sy),uint32_t(w),uint32_t(h));
 gs_matrix_pop();
}
void render(void*opaque,gs_effect_t*){
 auto*d=static_cast<Source*>(opaque);QImage fresh;bool show_pen=false;PenPointer pointer;
 {std::lock_guard<std::mutex>l(d->mutex);auto now=std::chrono::steady_clock::now();
 show_pen=d->show_pen_pointer&&connected(d->connection)&&d->pen_pointer.visible(nowms());pointer=d->pen_pointer;
 if(d->change!=d->rendered&&(!d->doc.active||now-d->last_render>=std::chrono::milliseconds(30))){fresh=d->cache.render(d->doc,d->brush,d->quality,d->revision,false,d->raw_preview);if(!fresh.isNull()){d->rendered=d->change;d->last_render=now;}}}
 if(!fresh.isNull()){d->image=fresh;upload_sprite(d->tex,d->image);}
 if(show_pen&&!d->pen_tex)upload_sprite(d->pen_tex,pen_sprite());
 if(!d->tex)return;
 gs_effect_t*e=obs_get_base_effect(OBS_EFFECT_DEFAULT);gs_eparam_t*param=gs_effect_get_param_by_name(e,"image");gs_effect_set_texture(param,d->tex);
 gs_blend_state_push();gs_enable_blending(true);gs_blend_function_separate(GS_BLEND_ONE,GS_BLEND_INVSRCALPHA,GS_BLEND_ONE,GS_BLEND_INVSRCALPHA);
 while(gs_effect_loop(e,"Draw"))gs_draw_sprite(d->tex,0,width,height);
 if(show_pen){const auto r=pen_region(pointer.x,pointer.y,int(width),int(height));draw_sprite_at(e,d->pen_tex,r.x,r.y,r.sx,r.sy,r.w,r.h);}
 gs_blend_state_pop();
}
void init_statusbar(){
 if(status_label)return;
 auto*window=qobject_cast<QMainWindow*>(static_cast<QObject*>(obs_frontend_get_main_window()));
 if(!window)return;
 auto*bar=window->statusBar();if(!bar)return;
 auto*label=new QLabel(bar);status_label=label;label->setObjectName("BoogieboardStatus");
 constexpr int display_width=62,display_height=20;
 label->setFixedSize(display_width,display_height);label->setAlignment(Qt::AlignCenter);
 bar->addPermanentWidget(label);label->hide();
 auto*timer=new QTimer(label);
 // No graphics or document calls here; only the tiny snapshot and icon image.
 QObject::connect(timer,&QTimer::timeout,label,[label,previous=UiSnapshot{},previous_dpr=0.0]() mutable{
  auto view=statusbar_snapshot();
  if(!view.present){label->hide();previous=view;return;}
  double dpr=label->devicePixelRatioF();
  if(view.present!=previous.present||view.connection!=previous.connection||view.usb!=previous.usb||
     view.color!=previous.color||view.saved!=previous.saved||dpr!=previous_dpr){
   auto pixels=statusbar_sprite(view.connection,view.usb,color_from_obs(view.color),view.saved);
   auto pixmap=QPixmap::fromImage(pixels.scaled(qRound(display_width*dpr),qRound(display_height*dpr),Qt::IgnoreAspectRatio,Qt::SmoothTransformation));pixmap.setDevicePixelRatio(dpr);
   label->setPixmap(pixmap);
   QString connection=view.connection==ConnectionState::Bluetooth?"Bluetooth connected":view.connection==ConnectionState::Usb?"USB connected":view.connection==ConnectionState::Connecting?"Connecting":"Disconnected";
   label->setToolTip(QString("Boogieboard: %1 | Ink: %2%3").arg(connection,color_from_obs(view.color).name(),view.saved?" | PNG saved":""));
   previous=view;previous_dpr=dpr;
  }
  if(label->isHidden())label->show();
 });
 timer->setInterval(50);timer->start();
}
void destroy_statusbar(){if(status_label)delete status_label.data();status_label.clear();}
}
bool obs_module_load(){
 static obs_source_info info{};info.id="boogieboard_source";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_VIDEO|OBS_SOURCE_CUSTOM_DRAW|OBS_SOURCE_INTERACTION;
 info.get_name=[](void*)->const char*{return "Boogieboard";};info.create=create;info.destroy=destroy;info.update=update;info.get_defaults=defaults;info.get_properties=properties;
 info.get_width=[](void*)->uint32_t{return width;};info.get_height=[](void*)->uint32_t{return height;};info.video_render=render;info.mouse_click=mouse_click;info.mouse_move=mouse_move;info.focus=focus;obs_register_source(&info);
 blog(LOG_INFO,"[Boogieboard] loaded version %s",PLUGIN_BUILD_VERSION);return true;
}

MODULE_EXPORT void obs_module_post_load(void){init_statusbar();}
MODULE_EXPORT void obs_module_unload(void){destroy_statusbar();}
